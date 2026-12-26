#pragma once

#include "core/index/LibraryRecord.h"
#include "core/index/DocumentIdentityReconciler.h"

#include <filesystem>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace atlas::index {

// Why the library database cannot be opened. The file is left as it is.
enum class ProfileProblem { newer, damaged, busy, unusable };
class ProfileError final : public std::runtime_error {
public:
    ProfileError(ProfileProblem problem, const std::string& message) : std::runtime_error{message}, problem_{problem} {}
    [[nodiscard]] ProfileProblem problem() const noexcept { return problem_; }

private:
    ProfileProblem problem_;
};

enum class LibraryRootAvailability {
    available,
    offline,
    partiallyAvailable,
    permissionDenied,
};

struct LibraryRootRecord final {
    std::string id;
    std::filesystem::path source;
    LibraryRootAvailability availability{LibraryRootAvailability::available};
    std::int64_t scanGeneration{};
    std::optional<std::int64_t> lastCompletedScanUtcMs;
    std::int64_t lastCompletedScanGeneration{};
};

enum class ReconciliationProposalState {
    pending,
    applied,
    dismissed,
};

struct ReconciliationProposalRecord final {
    std::string id;
    std::string documentId;
    std::string previousRootId;
    std::filesystem::path previousSource;
    std::string candidateRootId;
    std::filesystem::path candidateSource;
    std::int64_t candidateScanGeneration{};
    IdentityDecision decision{IdentityDecision::ambiguous};
    bool mayRelinkAutomatically{};
    ReconciliationProposalState state{ReconciliationProposalState::pending};
};

enum class IndexedLocationObservationState {
    unlinked,
    unchanged,
    identityInitialized,
    replaced,
};

struct IndexedLocationObservation final {
    IndexedLocationObservationState state{IndexedLocationObservationState::unlinked};
    std::string documentId;
};

struct IndexedLocationRecord final {
    std::string documentId;
    std::string rootId;
    std::filesystem::path source;
    std::string filesystemIdentity;
    std::int64_t lastSeenScanGeneration{};
};

// SQLite-backed persistence adapter. SQLite and its statements stay private to
// this application-layer implementation; callers use Atlas-owned index types.
class SqliteLibraryIndex final {
public:
    explicit SqliteLibraryIndex(std::filesystem::path databasePath);
    ~SqliteLibraryIndex();

    SqliteLibraryIndex(const SqliteLibraryIndex&) = delete;
    SqliteLibraryIndex& operator=(const SqliteLibraryIndex&) = delete;

    [[nodiscard]] int schemaVersion() const;
    void registerRoot(LibraryRootRecord root);
    void setRootAvailability(std::string rootId, LibraryRootAvailability availability);
    [[nodiscard]] std::vector<LibraryRootRecord> roots() const;
    // The folder is no longer looked at. No file is touched. Books that are also in another
    // library folder go with it; books the reader opened, marked or wrote in stay as opened
    // files, with all their work; the rest leave the library.
    void removeRoot(const std::string& rootId);
    // The reader says this folder is somewhere else now: its books go with it, by their names
    // inside it. A file there that is a book of its own already stays one. Gives the books that
    // were opened before, by their old and new places.
    std::vector<std::pair<std::filesystem::path, std::filesystem::path>> moveRoot(const std::string& rootId, const std::filesystem::path& to);
    [[nodiscard]] std::vector<std::filesystem::path> filesOfRoot(const std::string& rootId) const;

    // Scan generations prevent an older/cancelled scan from overwriting the
    // outcome of a newer scan. Only a complete scan may provide a completion
    // timestamp; partial/offline outcomes preserve the preceding timestamp.
    [[nodiscard]] std::int64_t beginRootScan(std::string rootId);
    [[nodiscard]] bool markExistingLocationSeen(
        std::string rootId,
        const std::filesystem::path& source,
        std::int64_t scanGeneration);
    [[nodiscard]] IndexedLocationObservation observeLocation(
        std::string rootId,
        const std::filesystem::path& source,
        std::int64_t scanGeneration,
        std::optional<std::string> filesystemIdentity);
    // While a scan runs, each found book need not wait for the disk: after a power cut the
    // last few are found again by the next scan, and the database stays whole.
    void waitForDisk(bool wait);
    void finishRootScan(
        std::string rootId,
        std::int64_t scanGeneration,
        LibraryRootAvailability availability,
        std::optional<std::int64_t> completedAtUtcMs = std::nullopt);

    // Adding a location already associated with a different document is a
    // reconciliation conflict, not an implicit identity change.
    void upsertRecord(LibraryRecord record, std::string rootId = {});
    [[nodiscard]] std::vector<LibraryRecord> allRecords() const;
    [[nodiscard]] std::vector<LibraryRecord> recordsForRoot(std::string rootId) const;
    [[nodiscard]] std::vector<IndexedLocationRecord> locationsByFilesystemIdentity(
        std::string filesystemIdentity) const;
    void setLocationFilesystemIdentity(
        std::string documentId,
        std::string rootId,
        const std::filesystem::path& source,
        std::string filesystemIdentity);
    [[nodiscard]] ReconciliationProposalRecord proposeReconciliation(
        std::string proposalId,
        std::string documentId,
        std::string previousRootId,
        const std::filesystem::path& previousSource,
        std::string candidateRootId,
        const std::filesystem::path& candidateSource,
        std::int64_t candidateScanGeneration,
        std::string candidateFilesystemIdentity);
    [[nodiscard]] std::vector<ReconciliationProposalRecord> reconciliationProposals() const;
    void applyReconciliation(std::string proposalId);
    void dismissReconciliation(std::string proposalId);
    void setFavorite(std::string documentId, bool favorite);
    void recordOpened(std::string documentId, std::int64_t openedAtUtcMs);
    [[nodiscard]] std::vector<LibraryRecord> favorites() const;
    // N5.3: the documents indexed at exactly this path (generic UTF-8 form). If
    // none match exactly, an ASCII case-insensitive match is tried (Windows
    // paths). Callers treat anything but exactly one result as "not known":
    // ambiguous identity never attaches research to a book.
    [[nodiscard]] std::vector<std::string> documentsAtPath(const std::filesystem::path& source) const;
    // Bookmarks or comments that only Atlas has.
    [[nodiscard]] bool holdsWork(const std::string& documentId) const;
    // The book leaves the lists. Its file, bookmarks and comments stay, no scan brings it
    // back, and it is listed again once it is opened or its folder is added anew.
    void takeOutBook(const std::string& documentId);
    void showBooksIn(const std::filesystem::path& folder);

    // Books opened from outside every library folder (File > Open, a double
    // click in Explorer). They are kept under a built-in root that is never
    // scanned and never listed as a folder, so bookmarks and favourites
    // work for any PDF without asking for a folder.
    static constexpr std::string_view openedFilesRootId{"atlas:opened-files"};
    void registerOpenedFile(std::string documentId, const std::filesystem::path& source,
                            const std::string& filesystemIdentity = {});
    // A folder scan found a file that was first opened on its own: the book
    // moves under that folder and keeps its ID, bookmarks and history.
    // Empty when the file was not opened before.
    std::string adoptOpenedFile(std::string rootId, const std::filesystem::path& source, std::int64_t scanGeneration);
    // The file at this place now has this identity (it was opened, or Atlas saved it).
    void noteFileIdentity(const std::string& documentId, const std::filesystem::path& source, const std::string& filesystemIdentity);
    // The same file, now at another place: the book follows it, with all its work.
    void moveBook(const std::string& documentId, const std::filesystem::path& source, const std::string& filesystemIdentity);
    // The file at this place is another book: it gets a record of its own, and the
    // earlier book keeps its work and shows as missing.
    void separateBook(const std::string& documentId, const std::filesystem::path& source,
                      const std::string& newDocumentId, const std::string& filesystemIdentity);
    // Several records of one file, made by an earlier version: `keepId` stays.
    void keepOneRecord(const std::string& keepId, const std::filesystem::path& source);
    [[nodiscard]] std::vector<IndexedLocationRecord> openedFiles() const;
    // A different file is at this place, and nothing says it is another book: it stays
    // this one's until it is opened and compared.
    void acceptReplacement(const std::string& rootId, const std::filesystem::path& source, std::int64_t scanGeneration,
                           const std::string& filesystemIdentity);
    // Whether the file changed since its title and author were read, and what was read now.
    [[nodiscard]] bool needsInspection(const std::string& documentId, std::int64_t sizeBytes, std::int64_t modifiedUtcMs) const;
    void recordInspection(const std::string& documentId, const std::string& title, const std::string& author,
                          atlas::document::Availability availability, std::int64_t sizeBytes, std::int64_t modifiedUtcMs);
    // A move that waits for the reader was seen again by this scan. False when another
    // file is there now, and the old offer is withdrawn.
    bool refreshProposal(const std::string& rootId, const std::filesystem::path& source, const std::string& filesystemIdentity,
                         std::int64_t scanGeneration);
    void setDocumentAvailability(std::string documentId, atlas::document::Availability availability);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace atlas::index
