#pragma once

// N6.2 annotation repository: one document's annotations in the Atlas profile
// database (schema owned by SqliteLibraryIndex, migration 6). Every change is
// one SQLite transaction (WAL, synchronous=FULL), so after a crash the store has
// either everything a change did or nothing of it. Same rules as the bookmark
// overlay: SQLite stays private to this file, an annotation of the PDF is never
// dropped by an edit, and Atlas's own ones leave a tombstone.
// Thread-safe; call it from a worker thread, never the UI thread (AGENTS.md §2).

#include "core/annotations/AnnotationEditor.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace atlas::annotations {

// Which PDF the annotations were last read from. A changed revision with the
// same file ID is an edit of the same book; a different ID may be another book.
struct SourceStamp final {
    std::string revision;
    std::string fileId; // the PDF's own permanent /ID, empty when it has none
    std::uint32_t pageCount{};
    std::uint32_t readerVersion{}; // of the reader that read it
    friend bool operator==(const SourceStamp&, const SourceStamp&) = default;
};

struct StoreSnapshot final {
    StoredAnnotations stored; // revision 0: nothing stored yet for this document
    SourceStamp source;       // empty revision: the PDF has not been read yet
    std::vector<std::string> damaged;         // rows that cannot be read, left out here
    std::vector<std::string> damagedVersions; // the same, of what the PDF had
};

// Everything the store must hold after reading the PDF or after a verified save.
struct ReplaceCommit final {
    std::vector<Annotation> annotations;
    std::vector<Annotation> pdfVersions; // of changed, deleted and conflicting ones
    SourceStamp source;
    std::vector<std::string> discarded; // conflicting ones the reader chose to drop
};

// The stored revision is not the caller's: load the document again.
class StoreRevisionConflict final : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The change breaks a storage rule; reason() is a stable machine name.
class StoreRuleViolation final : public std::runtime_error {
public:
    explicit StoreRuleViolation(const std::string& reason)
        : std::runtime_error{"The annotation change was refused: " + reason}, reason_{reason} {}
    [[nodiscard]] const std::string& reason() const noexcept { return reason_; }

private:
    std::string reason_;
};

class SqliteAnnotationStore final {
public:
    explicit SqliteAnnotationStore(const std::filesystem::path& databasePath);
    ~SqliteAnnotationStore();
    SqliteAnnotationStore(const SqliteAnnotationStore&) = delete;
    SqliteAnnotationStore& operator=(const SqliteAnnotationStore&) = delete;

    [[nodiscard]] StoreSnapshot load(std::string_view documentId) const;
    // Stores one change of the editor and returns the new revision.
    std::int64_t apply(std::string_view documentId, std::int64_t expectedRevision, const AnnotationChange& change);
    // Puts a reconciled or saved set in place of the stored one.
    std::int64_t replace(std::string_view documentId, std::int64_t expectedRevision, const ReplaceCommit& commit);

    // Damaged rows stay in the profile but no longer count, so the others can be used.
    // Comments that share a place get one of their own. The PDF is read again after this.
    void setAside(std::string_view documentId, const std::vector<std::string>& rows,
                  const std::vector<std::string>& versions, const std::vector<std::string>& samePlace);

    // Documents with work that is only in Atlas.
    [[nodiscard]] std::vector<std::string> documentsWithLocalWork() const;

    // Called inside each transaction just before it commits, to test a crash there.
    void setFaultHookForTesting(std::function<void(std::string_view)> hook);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace atlas::annotations
