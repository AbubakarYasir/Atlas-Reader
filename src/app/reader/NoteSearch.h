#pragma once

// Search in what was added to a book: its bookmarks and its comments. For the book in
// front the panels give them; for others they are read from the Atlas profile, which has
// those of every book that was opened in Atlas.

#include "core/annotations/Annotation.h"
#include "core/bookmarks/BookmarkOverlay.h"
#include "core/reader/TextSearch.h"

#include <QString>
#include <QVariantList>

#include <filesystem>
#include <memory>
#include <vector>

namespace atlas::app {

// As snippetMap, with source "bookmark", nodeId, page (-1 for none), fx and fy.
[[nodiscard]] QVariantList bookmarksWith(const std::vector<const bookmarks::BookmarkNode*>& nodes, const QString& text, const reader::SearchOptions& options);
// As snippetMap, with source "comment", id and page.
[[nodiscard]] QVariantList commentsWith(const std::vector<const annotations::Annotation*>& comments, const QString& text, const reader::SearchOptions& options);

// Used on one worker thread.
class StoredNotes final {
public:
    explicit StoredNotes(std::filesystem::path database);
    ~StoredNotes();
    StoredNotes(const StoredNotes&) = delete;
    StoredNotes& operator=(const StoredNotes&) = delete;

    // Of the book at this path, by page; nothing for a book Atlas does not know.
    [[nodiscard]] QVariantList find(const QString& path, const QString& text, const reader::SearchOptions& options, bool bookmarks, bool comments);

private:
    struct Stores;
    std::filesystem::path database_;
    std::unique_ptr<Stores> stores_;
};

} // namespace atlas::app
