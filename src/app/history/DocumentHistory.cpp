#include "app/history/DocumentHistory.h"

#include <algorithm>

namespace atlas::app {

void DocumentHistory::setBookmarks(BookmarkModel* bookmarks) {
    if (bookmarks_ == bookmarks) return;
    if (bookmarks_) disconnect(bookmarks_, nullptr, this, nullptr);
    bookmarks_ = bookmarks;
    if (bookmarks_) connect(bookmarks_, &BookmarkModel::historyChanged, this, &DocumentHistory::changed);
    emit sourcesChanged();
    emit changed();
}

void DocumentHistory::setAnnotations(AnnotationDocument* annotations) {
    if (annotations_ == annotations) return;
    if (annotations_) disconnect(annotations_, nullptr, this, nullptr);
    annotations_ = annotations;
    if (annotations_) connect(annotations_, &AnnotationDocument::historyChanged, this, &DocumentHistory::changed);
    emit sourcesChanged();
    emit changed();
}

DocumentHistory::Source DocumentHistory::next(bool undo) const {
    const auto bookmarkUndo = bookmarks_ ? bookmarks_->undoStamp() : 0;
    const auto annotationUndo = annotations_ && annotations_->canUndo() ? annotations_->editor().undoStamp() : 0;
    if (undo) {
        if (bookmarkUndo == 0 && annotationUndo == 0) return Source::none;
        return bookmarkUndo > annotationUndo ? Source::bookmarks : Source::annotations;
    }
    // What was undone first comes back last. A step older than the newest edit is
    // gone: something else was done after it was undone.
    const auto newest = std::max(bookmarkUndo, annotationUndo);
    auto bookmarkRedo = bookmarks_ ? bookmarks_->redoStamp() : 0;
    auto annotationRedo = annotations_ && annotations_->canRedo() ? annotations_->editor().redoStamp() : 0;
    if (bookmarkRedo < newest) bookmarkRedo = 0;
    if (annotationRedo < newest) annotationRedo = 0;
    if (bookmarkRedo == 0 && annotationRedo == 0) return Source::none;
    if (bookmarkRedo == 0) return Source::annotations;
    if (annotationRedo == 0) return Source::bookmarks;
    return bookmarkRedo < annotationRedo ? Source::bookmarks : Source::annotations;
}

void DocumentHistory::undo() {
    const Source source = next(true);
    if (source == Source::bookmarks) bookmarks_->undo();
    else if (source == Source::annotations) annotations_->undo();
}

void DocumentHistory::redo() {
    const Source source = next(false);
    if (source == Source::bookmarks) bookmarks_->redo();
    else if (source == Source::annotations) annotations_->redo();
}

} // namespace atlas::app
