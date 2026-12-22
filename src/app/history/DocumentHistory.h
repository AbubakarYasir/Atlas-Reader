#pragma once

// N6.4: one Undo and Redo for an open book. Bookmarks and annotations keep their
// own steps; this takes back whichever was made last (core/EditStamp.h).

#include "app/annotations/AnnotationDocument.h"
#include "app/bookmarks/BookmarkModel.h"

#include <QObject>
#include <QPointer>

namespace atlas::app {

// Not final: QML registration subclasses it.
class DocumentHistory : public QObject {
    Q_OBJECT
    Q_PROPERTY(atlas::app::BookmarkModel* bookmarks READ bookmarks WRITE setBookmarks NOTIFY sourcesChanged)
    Q_PROPERTY(atlas::app::AnnotationDocument* annotations READ annotations WRITE setAnnotations NOTIFY sourcesChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    // What the next step takes back or brings back: "comment.move", "bookmark.rename", ... or "".
    Q_PROPERTY(QString undoKind READ undoKind NOTIFY changed)
    Q_PROPERTY(QString redoKind READ redoKind NOTIFY changed)

public:
    explicit DocumentHistory(QObject* parent = nullptr) : QObject(parent) {}

    [[nodiscard]] BookmarkModel* bookmarks() const { return bookmarks_; }
    void setBookmarks(BookmarkModel* bookmarks);
    [[nodiscard]] AnnotationDocument* annotations() const { return annotations_; }
    void setAnnotations(AnnotationDocument* annotations);
    [[nodiscard]] bool canUndo() const { return next(true) != Source::none; }
    [[nodiscard]] bool canRedo() const { return next(false) != Source::none; }
    [[nodiscard]] QString undoKind() const { return kindOf(true); }
    [[nodiscard]] QString redoKind() const { return kindOf(false); }

    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    // Back to what the PDF has, one step to undo; false when nothing differs from it.
    Q_INVOKABLE bool backToPdf();

signals:
    void sourcesChanged();
    void changed();

private:
    enum class Source : std::uint8_t { none, bookmarks, annotations };
    [[nodiscard]] Source next(bool undo) const;
    [[nodiscard]] QString kindOf(bool undo) const;
    [[nodiscard]] bool joined(std::uint64_t annotationStamp, std::uint64_t bookmarkStamp) const;

    QPointer<BookmarkModel> bookmarks_;
    QPointer<AnnotationDocument> annotations_;
    std::uint64_t reverted_{}; // stamp of the comments' half; the bookmarks' half has the next one
};

} // namespace atlas::app
