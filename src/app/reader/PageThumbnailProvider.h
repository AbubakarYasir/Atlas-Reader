#pragma once

// Page thumbnails for the Pages panel (N4.4), served to QML as
// "image://atlasthumb/<sessionId>/<revision>/<page>/<readingColors>/<comments>", where
// <comments> is what ReaderViewport::pagePicture() gave: 0, or the number of what Atlas
// draws on that page (its comments that are not in the PDF as they are now).
// Rendering runs on one background thread; documents are opened from an
// in-memory copy so the file is never locked, exactly like the viewport.

#include "core/annotations/PagePaint.h"

#include <QHash>
#include <QMutex>
#include <QQuickAsyncImageProvider>
#include <QString>
#include <QThreadPool>

#include <memory>
#include <utility>

namespace atlas::app {

class ReaderController;

class PageThumbnailProvider final : public QQuickAsyncImageProvider {
public:
    struct Source {
        QString path;
        QString password; // memory only, never logged
        quint64 revision{};
    };
    struct Document;

    // GUI thread: a number for `paint`, good while the caller keeps it.
    [[nodiscard]] static quint64 offer(const std::shared_ptr<const annotations::PagePaint>& paint);

    PageThumbnailProvider();
    ~PageThumbnailProvider() override;

    // GUI thread: copy the open sessions' render sources (called on every
    // change of the reader model).
    void refresh(const ReaderController& controller);

    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requestedSize) override;

    [[nodiscard]] std::pair<std::shared_ptr<Document>, Source> documentFor(qulonglong sessionId);

private:
    QMutex mutex_;
    QHash<qulonglong, Source> sources_;
    QHash<qulonglong, std::shared_ptr<Document>> documents_;
    QThreadPool pool_;
};

} // namespace atlas::app
