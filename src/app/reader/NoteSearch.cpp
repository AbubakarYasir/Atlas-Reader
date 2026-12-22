#include "app/reader/NoteSearch.h"

#include "app/annotations/SqliteAnnotationStore.h"
#include "app/bookmarks/SqliteBookmarkOverlay.h"
#include "app/index/SqliteLibraryIndex.h"
#include "app/reader/SearchSnippet.h"
#include "core/bookmarks/LocationEnvelope.h"

#include <algorithm>

namespace atlas::app {

QVariantList bookmarksWith(const std::vector<const bookmarks::BookmarkNode*>& nodes, const QString& text, const reader::SearchOptions& options) {
    QVariantList result;
    for (const auto* node : nodes) {
        QStringList places{QString::fromStdString(node->title), QString::fromStdString(node->description)};
        for (const auto& tag : node->tags) places << QString::fromStdString(tag);
        QVariantMap found;
        for (const QString& place : places) {
            if (found = findInText(place, text, options); !found.isEmpty()) break;
        }
        if (found.isEmpty()) continue;
        const auto place = bookmarks::placeOf(node->location);
        found.insert(QStringLiteral("source"), QStringLiteral("bookmark"));
        found.insert(QStringLiteral("nodeId"), QString::fromStdString(node->id));
        found.insert(QStringLiteral("page"), place ? static_cast<int>(place->pageIndex) : -1);
        found.insert(QStringLiteral("fx"), place ? place->left.value_or(0.0) : 0.0);
        found.insert(QStringLiteral("fy"), place ? place->top.value_or(0.0) : 0.0);
        result.append(found);
    }
    return result;
}

QVariantList commentsWith(const std::vector<const annotations::Annotation*>& comments, const QString& text, const reader::SearchOptions& options) {
    QVariantList result;
    for (const auto* comment : comments) {
        QVariantMap found = findInText(QString::fromStdString(comment->contents), text, options);
        if (found.isEmpty()) continue;
        found.insert(QStringLiteral("source"), QStringLiteral("comment"));
        found.insert(QStringLiteral("id"), QString::fromStdString(comment->replyTo.empty() ? comment->id : comment->replyTo)); // a reply is read with its comment
        found.insert(QStringLiteral("page"), static_cast<int>(comment->page));
        result.append(found);
    }
    return result;
}

struct StoredNotes::Stores final {
    explicit Stores(const std::filesystem::path& database) : library{database}, bookmarks{database}, comments{database} {}
    index::SqliteLibraryIndex library;
    atlas::bookmarks::SqliteBookmarkOverlay bookmarks;
    annotations::SqliteAnnotationStore comments;
};

StoredNotes::StoredNotes(std::filesystem::path database) : database_{std::move(database)} {}
StoredNotes::~StoredNotes() = default;

QVariantList StoredNotes::find(const QString& path, const QString& text, const reader::SearchOptions& options, bool bookmarks, bool comments) {
    if (database_.empty() || (!bookmarks && !comments)) return {};
    QVariantList found;
    try {
        if (!stores_) stores_ = std::make_unique<Stores>(database_);
        const auto books = stores_->library.documentsAtPath(std::filesystem::path{path.toStdU16String()});
        if (books.size() != 1) return {};
        if (bookmarks) {
            const auto stored = stores_->bookmarks.load(books.front());
            std::vector<const atlas::bookmarks::BookmarkNode*> nodes;
            for (const auto& node : stored.nodes) {
                if (node.state != atlas::bookmarks::StorageState::locallyHidden) nodes.push_back(&node);
            }
            found = bookmarksWith(nodes, text, options);
        }
        if (comments) {
            const auto stored = stores_->comments.load(books.front());
            std::vector<const annotations::Annotation*> written;
            for (const auto& comment : stored.stored.annotations) {
                if (comment.state != annotations::StorageState::locallyHidden && !comment.hiddenInPdf && !comment.contents.empty()) written.push_back(&comment);
            }
            found += commentsWith(written, text, options);
        }
    } catch (const std::exception&) {
        return {}; // the profile is in use or damaged: the text is still searched
    }
    std::ranges::stable_sort(found, {}, [](const QVariant& hit) { return hit.toMap().value(QStringLiteral("page")).toInt(); });
    return found;
}

} // namespace atlas::app
