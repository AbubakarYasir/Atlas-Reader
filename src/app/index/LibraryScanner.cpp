#include "app/index/LibraryScanner.h"
#include "app/index/LibraryPathKey.h"

#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace atlas::index {
namespace {

// What Atlas was writing when it was ended, as versions before this one named it.
[[nodiscard]] bool isUnfinishedSave(const std::filesystem::path& path) {
    const auto name = path.filename().u8string();
    return name.find(u8".pdf.atlas-restore-") != name.npos
        || (name.starts_with(u8'.') && (name.find(u8".atlas-save-") != name.npos || name.find(u8".atlas-copy-") != name.npos));
}

[[nodiscard]] bool isPdf(const std::filesystem::path& path) {
    // Compared as the system stores it: a name can end in letters its code page does not have.
    const auto extension = path.extension();
    const auto& text = extension.native();
    constexpr std::string_view pdf{".pdf"};
    return std::equal(text.begin(), text.end(), pdf.begin(), pdf.end(), [](auto a, char b) {
        return a == static_cast<decltype(a)>(b) || (b != '.' && a == static_cast<decltype(a)>(b - 'a' + 'A'));
    });
}

} // namespace

LibraryScanner::LibraryScanner(std::shared_ptr<const ILibraryEnumerator> enumerator, LibraryScanLimits limits)
    : enumerator_{std::move(enumerator)}, limits_{limits} {
    if (!enumerator_) throw std::invalid_argument("A library directory enumerator is required.");
    if (limits_.batchSize == 0 || limits_.maximumDepth == 0 || limits_.maximumDirectories == 0 || limits_.maximumFiles == 0) {
        throw std::invalid_argument("Library scan limits must be greater than zero.");
    }
}

LibraryScanSummary LibraryScanner::scan(
    const std::filesystem::path& root,
    const std::atomic_bool& cancelled,
    const BatchHandler& onBatch) const {
    if (root.empty() || !onBatch) throw std::invalid_argument("A root and batch callback are required for scanning.");

    LibraryScanSummary summary;
    std::vector<std::filesystem::path> pendingDirectories{root};
    std::vector<std::filesystem::path> batch;
    batch.reserve(limits_.batchSize);
    bool sawReadableDirectory = false;
    bool denied = false;
    bool incomplete = false;
    bool hitLimit = false;

    const auto publish = [&] {
        if (!batch.empty()) {
            onBatch(batch, summary.progress);
            batch.clear();
        }
    };

    while (!pendingDirectories.empty()) {
        if (cancelled.load(std::memory_order_relaxed)) {
            publish();
            summary.outcome = LibraryScanOutcome::cancelled;
            return summary;
        }

        auto directory = std::move(pendingDirectories.back());
        pendingDirectories.pop_back();
        const auto relative = directory.lexically_relative(root);
        const auto depth = relative == std::filesystem::path{"."}
            ? std::size_t{0}
            : static_cast<std::size_t>(std::distance(relative.begin(), relative.end()));
        if (depth > limits_.maximumDepth) {
            incomplete = true;
            continue;
        }

        ++summary.progress.directoriesVisited;
        bool stopped = false;
        const auto listing = enumerator_->forEachEntry(directory, [&](const EnumeratedEntry& entry) {
            if (cancelled.load(std::memory_order_relaxed)) {
                stopped = true;
                return false;
            }
            switch (entry.kind) {
            case EnumeratedEntryKind::directory:
                if (depth >= limits_.maximumDepth) incomplete = true;
                else if (summary.progress.directoriesVisited + pendingDirectories.size() >= limits_.maximumDirectories) {
                    stopped = true;
                    hitLimit = true;
                    return false;
                } else pendingDirectories.push_back(entry.path);
                break;
            case EnumeratedEntryKind::regularFile:
                if (isPdf(entry.path) && !isUnfinishedSave(entry.path)) {
                    if (summary.progress.pdfFilesFound >= limits_.maximumFiles) {
                        stopped = true;
                        return false;
                    }
                    batch.push_back(entry.path);
                    ++summary.progress.pdfFilesFound;
                    if (batch.size() >= limits_.batchSize) publish();
                }
                break;
            case EnumeratedEntryKind::inaccessible:
                ++summary.progress.inaccessibleEntries;
                incomplete = true;
                break;
            case EnumeratedEntryKind::symlink:
            case EnumeratedEntryKind::other:
                break;
            }
            return true;
        });

        sawReadableDirectory = sawReadableDirectory || listing.opened;
        denied = denied || listing.denied;
        if (!listing.opened || !listing.complete) incomplete = true;
        if (cancelled.load(std::memory_order_relaxed)) {
            publish();
            summary.outcome = LibraryScanOutcome::cancelled;
            return summary;
        }
        if (hitLimit || (stopped && summary.progress.pdfFilesFound >= limits_.maximumFiles)) {
            publish();
            summary.outcome = LibraryScanOutcome::limitReached;
            return summary;
        }
    }

    publish();
    summary.denied = !sawReadableDirectory && denied;
    if (!sawReadableDirectory) summary.outcome = LibraryScanOutcome::unavailable;
    else summary.outcome = incomplete ? LibraryScanOutcome::partial : LibraryScanOutcome::complete;
    return summary;
}

LibraryMultiScanSummary LibraryScanner::scanRoots(
    const std::vector<LibraryScanRoot>& roots,
    const std::atomic_bool& cancelled,
    const RootBatchHandler& onBatch) const {
    if (roots.empty() || !onBatch) {
        throw std::invalid_argument("At least one library root and a batch callback are required for scanning.");
    }

    std::unordered_set<std::string> rootIds;
    for (const auto& root : roots) {
        if (root.id.empty() || root.source.empty()) {
            throw std::invalid_argument("Every library scan root needs an ID and a source path.");
        }
        if (!rootIds.insert(root.id).second) {
            throw std::invalid_argument("Library scan root IDs must be unique.");
        }
    }

    LibraryMultiScanSummary result;
    result.roots.reserve(roots.size());
    std::unordered_set<std::string> publishedPaths;

    for (const auto& root : roots) {
        LibraryRootScanSummary rootResult;
        rootResult.root = root;
        rootResult.scan = scan(root.source, cancelled, [&](const auto& batch, const auto& progress) {
            std::vector<std::filesystem::path> uniqueBatch;
            uniqueBatch.reserve(batch.size());
            for (const auto& path : batch) {
                if (publishedPaths.insert(libraryPathKey(path)).second) {
                    uniqueBatch.push_back(path);
                    ++result.uniquePdfFilesFound;
                } else {
                    ++rootResult.duplicatePdfFilesSkipped;
                    ++result.duplicatePdfFilesSkipped;
                }
            }
            if (!uniqueBatch.empty()) onBatch(root, uniqueBatch, progress);
        });
        result.roots.push_back(std::move(rootResult));
        if (result.roots.back().scan.outcome == LibraryScanOutcome::cancelled) break;
    }
    return result;
}

} // namespace atlas::index
