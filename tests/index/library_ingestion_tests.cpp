#include "app/index/LibraryIngestionService.h"
#include "app/index/NativeFileIdentityProvider.h"
#include "app/index/NativeLibraryEnumerator.h"
#include "app/index/SqliteLibraryIndex.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

using namespace atlas::index;

void require(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string{message});
}

class TemporaryDirectory final {
public:
    TemporaryDirectory() {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        path_ = std::filesystem::temp_directory_path()
            / ("atlas-ingestion-test-" + std::to_string(nonce));
        std::filesystem::create_directory(path_);
    }
    ~TemporaryDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    [[nodiscard]] const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

class FixtureInspector final : public ILibraryDocumentInspector {
public:
    [[nodiscard]] LibraryDocumentInspection inspect(
        const std::filesystem::path& source) const override {
        return {
            source,
            source.stem().string(),
            "Fixture Author",
            atlas::document::Availability::available,
            std::filesystem::file_size(source),
            std::nullopt,
            1,
        };
    }
};

void writeFixture(const std::filesystem::path& path, std::string_view marker) {
    std::ofstream output{path, std::ios::binary | std::ios::trunc};
    output << "%PDF-1.4\n" << marker << '\n';
}

void checkNewMoveCopyAndReplacementFlow() {
    TemporaryDirectory temporary;
    const auto library = temporary.path() / "library";
    std::filesystem::create_directory(library);
    const auto original = library / "original.pdf";
    const auto renamed = library / "کتاب-renamed.pdf";
    const auto copied = library / "copy.pdf";
    writeFixture(original, "original");

    SqliteLibraryIndex index{temporary.path() / "profile.sqlite3"};
    index.registerRoot({"root", library, LibraryRootAvailability::available});
    auto enumerator = std::make_shared<NativeLibraryEnumerator>();
    LibraryScanner scanner{enumerator, {.batchSize = 2, .maximumDepth = 8, .maximumFiles = 20}};
    NativeFileIdentityProvider identities;
    LibraryScanService scanService{scanner, index, identities};
    FixtureInspector inspector;
    int nextId = 1;
    LibraryIngestionService ingestion{scanService, index, inspector, [&] {
        return "id-" + std::to_string(nextId++);
    }};
    std::atomic_bool cancelled{};

    auto summary = ingestion.ingest({{"root", library}}, cancelled, 1000);
    require(summary.documentsAdded == 1 && summary.reconciliationProposalsAdded == 0,
        "A newly discovered PDF must receive one stable Atlas document ID.");
    auto records = index.allRecords();
    require(records.size() == 1 && records.front().id == "id-1" && records.front().source == original,
        "The first ingestion must persist the inspected document and its original path.");
    require(index.recordsForRoot("root").size() == 1,
        "Folder navigation must return the documents linked to the selected root.");

    std::filesystem::rename(original, renamed);
    summary = ingestion.ingest({{"root", library}}, cancelled, 2000);
    require(summary.documentsAdded == 0 && summary.reconciliationProposalsAdded == 1,
        "A native-identity rename must become a reviewable reconciliation proposal.");
    records = index.allRecords();
    require(records.size() == 1 && records.front().source == original,
        "A move proposal must not mutate the document before explicit application.");
    const auto moveProposal = index.reconciliationProposals().back();
    require(moveProposal.decision == IdentityDecision::confidentMove
            && moveProposal.candidateSource == renamed,
        "The rename proposal must identify a confident move to the Unicode path.");
    index.applyReconciliation(moveProposal.id);
    records = index.allRecords();
    require(records.front().id == "id-1" && records.front().source == renamed,
        "Applying the move must preserve the Atlas document ID at the renamed path.");

    std::filesystem::copy_file(renamed, copied);
    summary = ingestion.ingest({{"root", library}}, cancelled, 3000);
    require(summary.documentsAdded == 1 && index.allRecords().size() == 2,
        "A byte-identical copy with a different native identity must become a distinct document.");

    const auto replacement = library / "replacement.tmp";
    writeFixture(replacement, "replacement");
    std::filesystem::remove(renamed);
    std::filesystem::rename(replacement, renamed);
    summary = ingestion.ingest({{"root", library}}, cancelled, 4000);
    // Most programs save by putting a new file in the old one's place.
    require(summary.reconciliationProposalsAdded == 0 && index.allRecords().size() == 2,
        "A saved book stays the same book, with nothing to answer.");
    for (const auto& record : index.allRecords())
        require(record.availability == atlas::document::Availability::available, "And it is not missing.");

    // Two known books that changed places: which is which is the reader's answer.
    const auto aside = library / "aside.tmp";
    std::filesystem::rename(renamed, aside);
    std::filesystem::rename(copied, renamed);
    std::filesystem::rename(aside, copied);
    summary = ingestion.ingest({{"root", library}}, cancelled, 5000);
    require(summary.reconciliationProposalsAdded == 2, "Each asks.");
    for (const auto& proposal : index.reconciliationProposals())
        if (proposal.state == ReconciliationProposalState::pending)
            require(!proposal.mayRelinkAutomatically, "A swap is never settled by itself.");
    require(index.allRecords().size() == 2, "Nothing is overwritten or doubled.");
}

} // namespace

void checkOpenedBooksAndPartlyReadableFolders() {
    TemporaryDirectory temporary;
    const auto library = temporary.path() / "library";
    std::filesystem::create_directories(library / "deep" / "deeper");
    const auto opened = library / "opened-first.pdf";
    writeFixture(opened, "opened");
    writeFixture(library / "deep" / "found.pdf", "found");
    writeFixture(library / "deep" / "deeper" / "too-deep.pdf", "deep");

    SqliteLibraryIndex index{temporary.path() / "profile.sqlite3"};
    // The reader opened this PDF before its folder was ever added.
    index.registerOpenedFile("opened-doc", opened);
    require(index.roots().empty() && index.openedFiles().size() == 1 && index.allRecords().size() == 1,
            "A book opened on its own is a book, and adds no folder.");

    index.registerRoot({"root", library, LibraryRootAvailability::available});
    auto enumerator = std::make_shared<NativeLibraryEnumerator>();
    // Depth 1: "deeper" cannot be read, so the folder's scan is only partial.
    LibraryScanner scanner{enumerator, {.batchSize = 2, .maximumDepth = 1, .maximumFiles = 20}};
    NativeFileIdentityProvider identities;
    LibraryScanService scanService{scanner, index, identities};
    FixtureInspector inspector;
    int nextId = 1;
    LibraryIngestionService ingestion{scanService, index, inspector, [&] {
        return "generated-" + std::to_string(nextId++);
    }};
    const std::atomic_bool cancelled{false};
    const auto summary = ingestion.ingest({{"root", library}}, cancelled, 1000);
    require(summary.scan.roots.front().scan.outcome == LibraryScanOutcome::partial,
            "The fixture folder is only partly readable.");
    require(summary.documentsAdded == 1 && index.allRecords().size() == 2,
            "Books found in a partly readable folder are still added.");
    require(index.openedFiles().empty() && index.documentsAtPath(opened) == std::vector<std::string>{"opened-doc"}
                && index.recordsForRoot("root").size() == 2,
            "A book opened on its own joins its folder and keeps its identity.");
    require(index.reconciliationProposals().empty(), "Joining a folder raises no question for the user.");
}

int main() {
    try {
        checkNewMoveCopyAndReplacementFlow();
        checkOpenedBooksAndPartlyReadableFolders();
    } catch (const std::exception& error) {
        std::cerr << "Library ingestion test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Library ingestion new, move, copy, replacement and explicit-apply checks passed.\n";
}
