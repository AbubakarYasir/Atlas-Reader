#include "app/index/LibraryIngestionService.h"

#include "app/index/SqliteLibraryIndex.h"

#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace atlas::index {
namespace {

struct PendingDiscovery final {
    LibraryScanRoot root;
    DiscoveredLibraryFile file;
};

class WithoutWaiting final {
public:
    explicit WithoutWaiting(SqliteLibraryIndex& index) : index_{index} { index_.waitForDisk(false); }
    ~WithoutWaiting() {
        try {
            index_.waitForDisk(true);
        } catch (const std::exception&) { // the next start sets it again
        }
    }
    WithoutWaiting(const WithoutWaiting&) = delete;
    WithoutWaiting& operator=(const WithoutWaiting&) = delete;

private:
    SqliteLibraryIndex& index_;
};

[[nodiscard]] bool hasIdentity(const DiscoveredLibraryFile& file) {
    return file.filesystemIdentity.state == FileIdentityState::available && !file.filesystemIdentity.identity.empty();
}

[[nodiscard]] std::string candidateKey(
    const std::string& rootId,
    const std::filesystem::path& source) {
    const auto utf8 = source.generic_u8string();
    return rootId + '\n' + std::string{reinterpret_cast<const char*>(utf8.data()), utf8.size()};
}

} // namespace

LibraryIngestionService::LibraryIngestionService(
    const LibraryScanService& scanService,
    SqliteLibraryIndex& index,
    const ILibraryDocumentInspector& documentInspector,
    IdFactory idFactory)
    : scanService_{scanService},
      index_{index},
      documentInspector_{documentInspector},
      idFactory_{std::move(idFactory)} {
    if (!idFactory_) throw std::invalid_argument("Library ingestion needs a stable ID factory.");
}

LibraryDocumentInspection LibraryIngestionService::inspect(const DiscoveredLibraryFile& file) const {
    if (!file.filesystemIdentity.cloudOnly) return documentInspector_.inspect(file.source);
    // Reading it would download it: its name is all Atlas shows until it is opened.
    const auto stem = file.source.stem().u8string();
    LibraryDocumentInspection result;
    result.source = file.source;
    result.title = {reinterpret_cast<const char*>(stem.data()), stem.size()};
    result.availability = document::Availability::cloudPlaceholder;
    return result;
}

void LibraryIngestionService::addBook(const std::string& rootId, const DiscoveredLibraryFile& file) const {
    const auto inspected = inspect(file);
    const auto documentId = idFactory_();
    index_.upsertRecord({documentId, inspected.source, inspected.title, inspected.author, inspected.availability}, rootId);
    const auto& identity = file.filesystemIdentity;
    if (hasIdentity(file)) index_.setLocationFilesystemIdentity(documentId, rootId, file.source, identity.identity);
    index_.recordInspection(documentId, inspected.title, inspected.author, inspected.availability,
                            identity.cloudOnly ? -1 : identity.sizeBytes, identity.modifiedUtcMs);
}

LibraryIngestionSummary LibraryIngestionService::ingest(
    const std::vector<LibraryScanRoot>& roots,
    const std::atomic_bool& cancelled,
    std::int64_t completedAtUtcMs,
    const std::function<void()>& onBooksAdded) const {
    LibraryIngestionSummary result;
    const WithoutWaiting fast{index_};
    const auto readAgain = [&](const DiscoveredLibraryFile& file) {
        const auto inspected = inspect(file);
        index_.recordInspection(file.previousDocumentId, inspected.title, inspected.author, inspected.availability,
                                file.filesystemIdentity.cloudOnly ? -1 : file.filesystemIdentity.sizeBytes,
                                file.filesystemIdentity.modifiedUtcMs);
    };

    // Files no book is known for are added as they are found. One that may be a known
    // book in a new place waits until every folder was read.
    std::vector<PendingDiscovery> waiting;
    result.scan = scanService_.scan(roots, cancelled, completedAtUtcMs,
        [&](const auto& root, const auto& batch, const auto&) {
            const auto before = result.documentsAdded;
            for (const auto& file : batch) {
                if (cancelled.load()) break;
                try {
                    if (file.kind == DiscoveredLibraryFileKind::changedAtKnownPath) {
                        readAgain(file);
                    } else if (file.kind == DiscoveredLibraryFileKind::newPath
                               && (!hasIdentity(file) || index_.locationsByFilesystemIdentity(file.filesystemIdentity.identity).empty())) {
                        addBook(root.id, file);
                        ++result.documentsAdded;
                    } else {
                        waiting.push_back({root, file});
                    }
                } catch (const std::exception&) {
                    ++result.inspectionFailures; // one file never stops the rest of the scan
                }
            }
            if (onBooksAdded && result.documentsAdded != before) onBooksAdded();
        });

    // Moves and replacements need a folder that was read to the end.
    std::map<std::string, std::int64_t> completedGenerations;
    for (const auto& root : result.scan.roots) {
        if (!root.failure.empty()) ++result.rootFailures;
        if (root.scan.outcome == LibraryScanOutcome::complete) completedGenerations.emplace(root.root.id, root.generation);
    }

    std::set<std::string> pendingCandidates;
    for (const auto& proposal : index_.reconciliationProposals()) {
        if (proposal.state == ReconciliationProposalState::pending) {
            pendingCandidates.insert(candidateKey(proposal.candidateRootId, proposal.candidateSource));
        }
    }

    // Known books whose own file now has another name or place.
    std::set<std::string> foundElsewhere;
    for (const auto& [root, file] : waiting) {
        if (file.kind != DiscoveredLibraryFileKind::newPath) continue;
        for (const auto& location : index_.locationsByFilesystemIdentity(file.filesystemIdentity.identity))
            foundElsewhere.insert(location.documentId);
    }

    for (const auto& [root, file] : waiting) {
        if (cancelled.load()) break;
        const auto generation = completedGenerations.find(root.id);
        if (generation == completedGenerations.end()) continue;
        try {
            const auto matches = index_.locationsByFilesystemIdentity(file.filesystemIdentity.identity);
            const bool replacement = file.kind == DiscoveredLibraryFileKind::replacementAtKnownPath;
            if (replacement && matches.empty() && !foundElsewhere.contains(file.previousDocumentId)) {
                // Most programs save by putting a new file in the old one's place.
                index_.acceptReplacement(root.id, file.source, generation->second, file.filesystemIdentity.identity);
                readAgain(file);
                continue;
            }
            const auto key = candidateKey(root.id, file.source);
            if (pendingCandidates.contains(key)
                && index_.refreshProposal(root.id, file.source, file.filesystemIdentity.identity, generation->second)) {
                ++result.repeatedCandidatesSkipped;
                continue;
            }
            IdentityDecision decision = IdentityDecision::newDocument;
            if (replacement) {
                decision = index_.proposeReconciliation(
                    idFactory_(), file.previousDocumentId, root.id, file.source, root.id, file.source,
                    generation->second, file.filesystemIdentity.identity).decision;
            } else if (matches.size() == 1) {
                const auto& previous = matches.front();
                decision = index_.proposeReconciliation(
                    idFactory_(), previous.documentId, previous.rootId, previous.source, root.id, file.source,
                    generation->second, file.filesystemIdentity.identity).decision;
            }
            if (replacement || matches.size() == 1) {
                pendingCandidates.insert(key);
                ++result.reconciliationProposalsAdded;
            }
            if (!replacement && (decision == IdentityDecision::newDocument || decision == IdentityDecision::distinctCopy)) {
                addBook(root.id, file);
                ++result.documentsAdded;
            }
        } catch (const std::exception&) {
            ++result.inspectionFailures;
        }
    }
    return result;
}

} // namespace atlas::index

