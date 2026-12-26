#pragma once

// Background page renderer for the reader viewport (N4.2).
//
// Lives on its own thread. The PDF is read once into memory and opened from a
// buffer, so the source file is never held open (N4.1 file-release guarantee)
// and the source bytes are never written. Qt PDF serialises engine calls
// internally; one worker per open tab keeps documents independent.

#include "app/annotations/AnnotationPainter.h"

#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QObject>
#include <QSize>
#include <QSizeF>
#include <QString>

#include <functional>
#include <memory>
#include <mutex>
#include <unordered_set>
#include <vector>

class QPdfDocument;

namespace atlas::app {

// Tickets the GUI thread has cancelled; checked before each render starts.
class RenderCancellation final {
public:
    void cancel(quint64 ticket) {
        const std::scoped_lock lock{mutex_};
        cancelled_.insert(ticket);
    }
    [[nodiscard]] bool take(quint64 ticket) {
        const std::scoped_lock lock{mutex_};
        return cancelled_.erase(ticket) > 0;
    }
    void clear() {
        const std::scoped_lock lock{mutex_};
        cancelled_.clear();
    }

private:
    std::mutex mutex_;
    std::unordered_set<quint64> cancelled_;
};

// Reading colours (0 Paper … 3 High contrast) applied to a rendered page
// image (ARGB32 premultiplied). Rendering only; the PDF is never changed.
void applyReadingColors(QImage& image, int readingColors);
// The reader's own pair of colours (kOwnColors), for every page drawn from now on.
inline constexpr int kOwnColors = 5;
inline constexpr int kInverted = 6;
inline constexpr int kLastReadingColors = 7;
void setOwnReadingColors(QRgb paper, QRgb ink);
[[nodiscard]] bool isDarkPaper(int readingColors);
[[nodiscard]] QColor readingColor(const QColor& color, int readingColors); // the same for one

// The page on white paper, without the PDF's version of what `paint` changes. Null when
// it cannot be drawn, or when `stop` says so.
[[nodiscard]] QImage renderPage(QPdfDocument& document, int page, QSize pixels, int quarterTurns, const annotations::PagePaint* paint,
                                const std::function<bool()>& stop = {}, QRect part = {}); // `part` of it, only without quarter turns
[[nodiscard]] PageRaster rasterOf(const QPdfDocument& document, int page, QSize pixels, int quarterTurns);

// A part of a page in a picture made to be copied.
struct PicturePart final {
    int page{};
    QSize pixels; // of the whole page
    QRect area;   // of the page, in those pixels
    QPoint to;    // where it goes in the picture
    std::shared_ptr<const annotations::PagePaint> paint;
};

class PdfRenderWorker final : public QObject {
    Q_OBJECT

public:
    enum class OpenError { none, missing, password, unsupportedSecurity, malformed, failed, tooLarge, noMemory };
    Q_ENUM(OpenError)

    explicit PdfRenderWorker(std::shared_ptr<RenderCancellation> cancellation);
    ~PdfRenderWorker() override;

public slots:
    // `password` lives only in this process for the session; it is never logged
    // or persisted.
    void open(const QString& sourcePath, const QString& password, quint64 documentRevision);
    // `rotationQuarterTurns` is the user view rotation (0-3) applied on top of
    // the page's own /Rotate. `pixelSize` already reflects that rotation.
    // `readingColors`: 0 Paper (unchanged), 1 Sepia, 2 Night, 3 High contrast, 4 Green, 5 the reader's own,
    // 6 Inverted, 7 High contrast, black on white.
    // Applied to the rendered image only; the PDF is never modified.
    // `paint`: the annotations Atlas draws on this page, or null for none.
    void render(quint64 ticket, quint64 documentRevision, int page, QSize pixelSize,
                int rotationQuarterTurns, int readingColors,
                const std::shared_ptr<const atlas::annotations::PagePaint>& paint = {});
    // Only `area` of a page that is too large for one picture. `pixelSize` is that of the whole page.
    void renderPart(quint64 ticket, quint64 documentRevision, int page, QSize pixelSize, QRect area, int readingColors,
                    const std::shared_ptr<const atlas::annotations::PagePaint>& paint);
    // A picture of parts of the pages on white, in the book's own colours.
    void makePicture(quint64 id, quint64 documentRevision, QSize size, int dpi, int rotationQuarterTurns, const std::vector<atlas::app::PicturePart>& parts);
    void close();

signals:
    void pictureReady(quint64 id, const QImage& picture); // null when it cannot be made
    // Page sizes are in points with each page's /Rotate already applied.
    void opened(quint64 documentRevision, int error, const QList<QSizeF>& pageSizes);
    // The in-memory bytes (implicitly shared, read-only) for the text worker.
    void documentBytes(quint64 documentRevision, const QByteArray& bytes, const QString& password, const QString& path);
    // `base` is the page before Atlas's annotations and the reading colours, to
    // repaint parts of it while drawing. It shares `image` when they are the same.
    void rendered(quint64 ticket, quint64 documentRevision, int page, const QImage& image, const QImage& base);
    void renderFailed(quint64 ticket, quint64 documentRevision, int page);
    void partRendered(quint64 ticket, int page, const QImage& image); // null when it cannot be made

private:
    std::shared_ptr<RenderCancellation> cancellation_;
    QByteArray bytes_;
    QBuffer buffer_;
    QPdfDocument* document_{};
    quint64 revision_{};
};

} // namespace atlas::app
