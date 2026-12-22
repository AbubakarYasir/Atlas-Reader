#include "app/index/LibraryScanService.h"

#include "app/index/LibraryPathKey.h"
#include "app/index/SqliteLibraryIndex.h"

#include <stdexcept>
#include <optional>
#include <unordered_set>
#include <utility>

namespace atlas::index {

LibraryScanService::LibraryScanService(
    const LibraryScanner& scanner,
    SqliteLibraryIndex& index,
    const IFileIdentityProvider& fileIdentityProvider)
    : scanner_{scanner}, index_{index}, fileIdentityProvider_{fileIdentityProvider} {}

IntegratedLibraryScanSummary LibraryScanService::scan(
    const std::vector<LibraryScanRoot>& roots,
    const std::atomic_bool& cancelled,
    std::int64_t completedAtUtcMs,
    const NewFilesHandler& onNewFiles) const {
    if (roots.empty() || !onNewFiles || completedAtUtcMs < 0) {
        throw std::invalid_argument("Library scanning needs roots, a callback and a nonnegative UTC timestamp.");
    }

    std::unordered_set<std::string> rootIds;
    for (const auto& root : roots) {
        if (root.id.empty() || root.source.empty() || !rootIds.insert(root.id).second) {
            throw std::invalid_argument("Every library root needs a unique ID and source path.");
        }
    }

    IntegratedLibraryScanSummary result;
    result.roots.reserve(roots.size());
    std::unordered_set<std::string> newPathsPublished;

    for (const auto& root : roots) {
        IntegratedRootScanSummary rootResult;
        rootResult.root = root;
        try {
        rootResult.generation = index_.beginRootScan(root.id);
        rootResult.scan = scanner_.scan(root.source, cancelled, [&](const auto& batch, const auto& progress) {
            std::vector<DiscoveredLibraryFile> newFiles;
            newFiles.reserve(batch.size());
            for (const auto& path : batch) {
                auto identity = fileIdentityProvider_.inspect(path);
                std::optional<std::string> availableIdentity;
                if (identity.state == FileIdentityState::available && !identity.identity.empty()) {
                    availableIdentity = identity.identity;
                }
                const auto observation = index_.observeLocation(
                    root.id, path, rootResult.generation, std::move(availableIdentity));
                std::string known;
                if (observation.state == IndexedLocationObservationState::unchanged
                    || observation.state == IndexedLocationObservationState::identityInitialized) {
                    known = observation.documentId;
                } else if (observation.state == IndexedLocationObservationState::unlinked) {
                    // Opened on its own earlier: the same book, now under this folder.
                    known = index_.adoptOpenedFile(root.id, path, rootResult.generation);
                }
                if (!known.empty()) {
                    ++rootResult.knownLocationsSeen;
                    if (index_.needsInspection(known, identity.sizeBytes, identity.modifiedUtcMs))
                        newFiles.push_back({path, std::move(identity), DiscoveredLibraryFileKind::changedAtKnownPath, known});
                } else if (observation.state == IndexedLocationObservationState::unlinked
                           && !index_.documentsAtPath(path).empty()) {
                    // Another library folder that holds this one already has it.
                    ++rootResult.duplicateNewFilesSkipped;
                    ++result.duplicateNewFilesSkipped;
                } else if (newPathsPublished.insert(libraryPathKey(path)).second) {
                    const bool replacement = observation.state == IndexedLocationObservationState::replaced;
                    newFiles.push_back({
                        path,
                        std::move(identity),
                        replacement
                            ? DiscoveredLibraryFileKind::replacementAtKnownPath
                            : DiscoveredLibraryFileKind::newPath,
                        observation.documentId,
                    });
                    if (replacement) {
                        ++rootResult.replacedLocationsFound;
                        ++result.replacedLocationsFound;
                    } else {
                        ++rootResult.newFilesFound;
                        ++result.uniqueNewFilesFound;
                    }
                } else {
                    ++rootResult.duplicateNewFilesSkipped;
                    ++result.duplicateNewFilesSkipped;
                }
            }
            if (!newFiles.empty()) onNewFiles(root, newFiles, progress);
        });

        switch (rootResult.scan.outcome) {
        case LibraryScanOutcome::complete:
            index_.finishRootScan(
                root.id, rootResult.generation, LibraryRootAvailability::available, completedAtUtcMs);
            break;
        case LibraryScanOutcome::partial:
        case LibraryScanOutcome::limitReached:
            index_.finishRootScan(
                root.id, rootResult.generation, LibraryRootAvailability::partiallyAvailable);
            break;
        case LibraryScanOutcome::unavailable:
            index_.finishRootScan(root.id, rootResult.generation, rootResult.scan.denied ? LibraryRootAvailability::permissionDenied
                                                                                   : LibraryRootAvailability::offline);
            break;
        case LibraryScanOutcome::cancelled:
            break;
        }
        } catch (const std::exception& error) {
            // The folder keeps its last completed scan: nothing is marked missing.
            rootResult.failure = error.what();
            rootResult.scan.outcome = LibraryScanOutcome::partial;
        }

        result.roots.push_back(std::move(rootResult));
        if (result.roots.back().scan.outcome == LibraryScanOutcome::cancelled) break;
    }
    return result;
}

} // namespace atlas::index
