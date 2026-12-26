#include "app/reader/PageThumbnailProvider.h"

#include "app/platform/FreeMemory.h"
#include "app/reader/PdfRenderWorker.h"
#include "app/reader/ReaderController.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QPointer>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QPdfDocument>
#include <QQuickTextureFactory>
#include <QRunnable>

#include <algorithm>

namespace atlas::app {

struct PageThumbnailProvider::Document {
    QMutex mutex;
    quint64 revision{};
    bool failed{};
    QByteArray bytes;
    std::unique_ptr<QBuffer> buffer;
    std::unique_ptr<QPdfDocument> pdf;
};

namespace {

// What Atlas draws on the pages, waiting for their pictures.
struct Offers final {
    QMutex mutex;
    QHash<quint64, std::weak_ptr<const annotations::PagePaint>> paints;
    quint64 last{};
};
Offers& offers() {
    static Offers all;
    return all;
}

class ThumbnailResponse final : public QQuickImageResponse {
public:
    void deliver(QImage image) {
        image_ = std::move(image);
        emit finished();
    }
    QQuickTextureFactory* textureFactory() const override {
        return QQuickTextureFactory::textureFactoryForImage(image_);
    }

private:
    QImage image_;
};

class ThumbnailJob final : public QRunnable {
public:
    ThumbnailJob(std::shared_ptr<PageThumbnailProvider::Document> document, PageThumbnailProvider::Source source, int page, int colors,
                 std::shared_ptr<const annotations::PagePaint> paint, QSize size, ThumbnailResponse* response)
        : document_{std::move(document)}, source_{std::move(source)}, page_{page}, colors_{colors}, paint_{std::move(paint)}, size_{size},
          response_{response} {}

    void run() override {
        QImage image;
        if (document_) image = render();
        // Deliver on the GUI thread; the engine may already have dropped the response.
        QMetaObject::invokeMethod(QCoreApplication::instance(), [response = response_, image] {
            if (response) response->deliver(image);
        }, Qt::QueuedConnection);
    }

private:
    QImage render() {
        const QMutexLocker lock{&document_->mutex};
        auto& doc = *document_;
        if (!doc.pdf || doc.revision != source_.revision) {
            doc.pdf.reset();
            doc.buffer.reset();
            doc.failed = false;
            QFile file{source_.path};
            if (!file.open(QIODevice::ReadOnly)) {
                doc.failed = true;
                return {};
            }
            if (file.size() > kLargestPdf || !memoryFor(file.size())) return {}; // tried again with the next picture
            doc.bytes = file.readAll(); // read once; the file is released at once
            file.close();
            doc.buffer = std::make_unique<QBuffer>(&doc.bytes);
            doc.buffer->open(QIODevice::ReadOnly);
            doc.pdf = std::make_unique<QPdfDocument>();
            if (!source_.password.isEmpty()) doc.pdf->setPassword(source_.password);
            doc.pdf->load(doc.buffer.get());
            if (doc.pdf->status() == QPdfDocument::Status::Loading) {
                QEventLoop loop;
                QObject::connect(doc.pdf.get(), &QPdfDocument::statusChanged, &loop,
                                 [&loop](QPdfDocument::Status status) {
                                     if (status != QPdfDocument::Status::Loading) loop.quit();
                                 });
                if (doc.pdf->status() == QPdfDocument::Status::Loading) loop.exec();
            }
            doc.revision = source_.revision;
            doc.failed = doc.pdf->status() != QPdfDocument::Status::Ready;
        }
        if (doc.failed || page_ < 0 || page_ >= doc.pdf->pageCount()) return {};
        const QSizeF points = doc.pdf->pagePointSize(page_);
        if (points.isEmpty()) return {};
        const int width = std::clamp(size_.width() > 0 ? size_.width() : 160, 16, 1024);
        // As it is asked for: the panel knows how many pixels the page takes on the screen.
        const int height = size_.height() > 0 ? std::min(size_.height(), 2048) : std::max(1, qRound(width * points.height() / points.width()));
        QImage image = renderPage(*doc.pdf, page_, {width, height}, 0, paint_.get());
        if (image.isNull()) return {};
        if (paint_) paintAnnotations(image, {}, paint_->draw, rasterOf(*doc.pdf, page_, {width, height}, 0));
        applyReadingColors(image, colors_);
        return image;
    }

    std::shared_ptr<PageThumbnailProvider::Document> document_;
    PageThumbnailProvider::Source source_;
    int page_;
    int colors_;
    std::shared_ptr<const annotations::PagePaint> paint_;
    QSize size_;
    QPointer<ThumbnailResponse> response_;
};

} // namespace

quint64 PageThumbnailProvider::offer(const std::shared_ptr<const annotations::PagePaint>& paint) {
    Offers& all = offers();
    const QMutexLocker lock{&all.mutex};
    all.paints.removeIf([](const auto& entry) { return entry.value().expired(); });
    all.paints.insert(++all.last, paint);
    return all.last;
}

PageThumbnailProvider::PageThumbnailProvider() {
    pool_.setMaxThreadCount(1);   // one background renderer; never the GUI thread
    pool_.setExpiryTimeout(-1);   // keep the thread that owns the documents
}

PageThumbnailProvider::~PageThumbnailProvider() {
    pool_.clear();
    pool_.waitForDone();
}

void PageThumbnailProvider::refresh(const ReaderController& controller) {
    QHash<qulonglong, Source> next;
    for (int row = 0; row < controller.rowCount(); ++row) {
        const auto id = controller.data(controller.index(row), ReaderController::SessionIdRole).toULongLong();
        if (const auto source = controller.renderSource(id)) {
            next.insert(id, Source{source->path, source->password, source->revision});
        }
    }
    const QMutexLocker lock{&mutex_};
    sources_ = std::move(next);
    for (auto it = documents_.begin(); it != documents_.end();) {
        if (!sources_.contains(it.key())) it = documents_.erase(it); // closed tab frees memory
        else ++it;
    }
}

std::pair<std::shared_ptr<PageThumbnailProvider::Document>, PageThumbnailProvider::Source> PageThumbnailProvider::documentFor(qulonglong sessionId) {
    const QMutexLocker lock{&mutex_};
    const auto source = sources_.find(sessionId);
    if (source == sources_.end()) return {};
    auto& document = documents_[sessionId];
    if (!document) document = std::make_shared<Document>();
    return {document, *source}; // never waits for a page being drawn: the window needs this lock
}

QQuickImageResponse* PageThumbnailProvider::requestImageResponse(const QString& id, const QSize& requestedSize) {
    // id: sessionId/revision/page(1-based)/readingColors/comments
    const auto parts = id.split(QLatin1Char('/'));
    auto* response = new ThumbnailResponse;
    if (parts.size() < 5) {
        QMetaObject::invokeMethod(response, [response] { response->deliver({}); }, Qt::QueuedConnection);
        return response;
    }
    const auto sessionId = parts.at(0).toULongLong();
    const int page = parts.at(2).toInt() - 1;
    const int colors = parts.at(3).toInt();
    std::shared_ptr<const annotations::PagePaint> paint;
    {
        const QMutexLocker lock{&offers().mutex};
        paint = offers().paints.value(parts.at(4).toULongLong()).lock();
    }
    auto [document, source] = documentFor(sessionId);
    pool_.start(new ThumbnailJob{std::move(document), std::move(source), page, colors, std::move(paint), requestedSize, response});
    return response;
}

} // namespace atlas::app
