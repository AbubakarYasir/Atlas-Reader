#include "app/reader/PdfRenderWorker.h"

#include "app/platform/FreeMemory.h"

#include <QEventLoop>
#include <QRgb>
#include <QFile>
#include <QFileInfo>
#include <QPdfDocument>
#include <QPdfDocumentRenderOptions>
#include <QThread>

#include <algorithm>
#include <array>
#include <atomic>

namespace atlas::app {

namespace {

QPdfDocumentRenderOptions::Rotation toQtRotation(int quarterTurns) {
    switch (((quarterTurns % 4) + 4) % 4) {
    case 1: return QPdfDocumentRenderOptions::Rotation::Clockwise90;
    case 2: return QPdfDocumentRenderOptions::Rotation::Clockwise180;
    case 3: return QPdfDocumentRenderOptions::Rotation::Clockwise270;
    default: return QPdfDocumentRenderOptions::Rotation::None;
    }
}

// The engine leaves the paper see-through. Markers and reading colours work on
// what the reader sees, which is ink on white paper.
QImage onWhite(const QImage& page) {
    if (page.isNull()) return page;
    QImage paper{page.size(), QImage::Format_ARGB32_Premultiplied};
    paper.fill(Qt::white);
    QPainter{&paper}.drawImage(0, 0, page);
    return paper;
}

struct PaperAndInk final {
    std::array<int, 3> paper; // luminance 255
    std::array<int, 3> ink;   // luminance 0
};
std::atomic<quint64> ownColors{0xFFFFFFull << 24}; // paper, then ink, 24 bits each

PaperAndInk paperAndInk(int readingColors) {
    static constexpr std::array<PaperAndInk, 8> known{{{{255, 255, 255}, {0, 0, 0}},
                                                       {{244, 236, 216}, {67, 52, 34}},
                                                       {{27, 27, 29}, {222, 220, 214}},
                                                       {{0, 0, 0}, {255, 255, 255}},
                                                       {{204, 232, 207}, {30, 50, 36}},
                                                       {}, // kOwnColors
                                                       {{0, 0, 0}, {255, 255, 255}},
                                                       {{255, 255, 255}, {0, 0, 0}}}};
    if (readingColors != kOwnColors) return known[static_cast<std::size_t>(std::clamp(readingColors, 0, kLastReadingColors))];
    const quint64 own = ownColors.load();
    const auto part = [own](int shift) { return static_cast<int>(own >> shift & 0xFF); };
    return {{part(40), part(32), part(24)}, {part(16), part(8), part(0)}};
}

} // namespace

void setOwnReadingColors(QRgb paper, QRgb ink) { ownColors.store(static_cast<quint64>(paper & 0xFFFFFF) << 24 | (ink & 0xFFFFFF)); }

bool isDarkPaper(int readingColors) {
    const auto paper = paperAndInk(readingColors).paper;
    return paper[0] * 299 + paper[1] * 587 + paper[2] * 114 < 128 * 1000;
}

// Reading colours remap luminance between a background and a text colour so
// text, line art and images stay legible (Foxit's "replace document colours"
// concept). Rendering only.
void applyReadingColors(QImage& image, int readingColors) {
    if (readingColors <= 0 || readingColors > kLastReadingColors) return;
    if (readingColors == kInverted) { // every colour turned to its opposite, pictures too
        for (int y = 0; y < image.height(); ++y) {
            auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
            for (int x = 0; x < image.width(); ++x) {
                const int alpha = qAlpha(line[x]);
                line[x] = qRgba(alpha - qRed(line[x]), alpha - qGreen(line[x]), alpha - qBlue(line[x]), alpha);
            }
        }
        return;
    }
    const auto [bg, fg] = paperAndInk(readingColors);
    const bool blackOnWhite = readingColors == 7;
    const bool contrast = readingColors == 3 || blackOnWhite;
    for (int y = 0; y < image.height(); ++y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const QRgb px = line[x];
            const int alpha = qAlpha(px);
            int lum = (qRed(px) * 299 + qGreen(px) * 587 + qBlue(px) * 114) / 1000;
            if (contrast && lum > (blackOnWhite ? 160 : 96)) {
                // Coloured paper, a highlight above all, keeps its colour, dark enough for white letters on it.
                const int most = std::max({qRed(px), qGreen(px), qBlue(px)});
                if (most - std::min({qRed(px), qGreen(px), qBlue(px)}) > 60) {
                    if (blackOnWhite) continue; // light enough for black ones
                    line[x] = qRgba(qRed(px) * 110 / most * alpha / 255, qGreen(px) * 110 / most * alpha / 255, qBlue(px) * 110 / most * alpha / 255, alpha);
                    continue;
                }
            }
            if (contrast) lum = lum > 160 ? 255 : (lum < 96 ? 0 : (lum - 96) * 4);
            // Keep some of the original colour so figures stay recognisable.
            const int sat = contrast ? 0 : 35; // percent of original chroma kept
            const int r = fg[0] + (bg[0] - fg[0]) * lum / 255;
            const int g = fg[1] + (bg[1] - fg[1]) * lum / 255;
            const int b = fg[2] + (bg[2] - fg[2]) * lum / 255;
            const int cr = qRed(px) - lum;
            const int cg = qGreen(px) - lum;
            const int cb = qBlue(px) - lum;
            line[x] = qRgba(std::clamp(r + cr * sat / 100, 0, 255) * alpha / 255,
                            std::clamp(g + cg * sat / 100, 0, 255) * alpha / 255,
                            std::clamp(b + cb * sat / 100, 0, 255) * alpha / 255, alpha);
        }
    }
}

QColor readingColor(const QColor& color, int readingColors) {
    QImage one{1, 1, QImage::Format_ARGB32_Premultiplied};
    one.fill(QColor{color.red(), color.green(), color.blue()});
    applyReadingColors(one, readingColors);
    QColor out = one.pixelColor(0, 0);
    out.setAlpha(color.alpha());
    return out;
}

PageRaster rasterOf(const QPdfDocument& document, int page, QSize pixels, int quarterTurns) {
    const QSizeF points = document.pagePointSize(page);
    return {pixels, quarterTurns, {points.width(), points.height()}};
}

QImage renderPage(QPdfDocument& document, int page, QSize pixels, int quarterTurns, const annotations::PagePaint* paint,
                  const std::function<bool()>& stop, QRect part) {
    const QSize size = part.isEmpty() ? pixels : part.size();
    // The picture itself, a second one to paint on, and what the engine unpacks for it.
    if (!memoryFor(4LL * 3 * size.width() * size.height())) return {};
    QPdfDocumentRenderOptions options;
    options.setRotation(toQtRotation(quarterTurns));
    if (!part.isEmpty()) {
        // For a part, the PDFium of Qt 6.10 (Chromium 134) takes the page for as large as its whole points and
        // draws it too small by the fraction. Later versions do not: this goes when Qt has one.
        const QSizeF points = document.pagePointSize(page);
        const auto made = [](int side, qreal length) { return length < 1 ? side : qRound(side * length / std::floor(length)); };
        options.setScaledSize({made(pixels.width(), points.width()), made(pixels.height(), points.height())});
        // Qt measures the area from its first to its last pixel, one less than it is wide.
        options.setScaledClipRect(part.adjusted(0, 0, 1, 1));
    }
    options.setRenderFlags(QPdfDocumentRenderOptions::RenderFlag::Annotations);
    QImage image = document.render(page, size, options);
    if (image.isNull() || (stop && stop())) return {};
    image = onWhite(image);
    if (paint == nullptr || paint->mask.empty()) return image;
    // Under a changed annotation the page is shown without the PDF's version.
    QPdfDocumentRenderOptions plain = options;
    plain.setRenderFlags(QPdfDocumentRenderOptions::RenderFlag::None);
    const QImage bare = onWhite(document.render(page, size, plain));
    if (stop && stop()) return {};
    if (bare.size() != image.size()) return image;
    const QImage full = paint->keep.empty() ? QImage{} : image.copy();
    const PageRaster raster = rasterOf(document, page, pixels, quarterTurns);
    QPainter painter{&image};
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    const auto inPicture = [&](const annotations::Rect& area) {
        const QRect r = raster.toPixels(area);
        return part.isEmpty() ? r : r.intersected(part).translated(-part.topLeft());
    };
    for (const auto& area : paint->mask) {
        const QRect r = inPicture(area);
        if (!r.isEmpty()) painter.drawImage(r.topLeft(), bare, r); // an empty one would mean all of it
    }
    for (const auto& area : paint->keep) {
        const QRect r = inPicture(area);
        if (!r.isEmpty()) painter.drawImage(r.topLeft(), full, r);
    }
    return image;
}

PdfRenderWorker::PdfRenderWorker(std::shared_ptr<RenderCancellation> cancellation)
    : cancellation_{std::move(cancellation)} {}

PdfRenderWorker::~PdfRenderWorker() { close(); }

void PdfRenderWorker::close() {
    if (document_) {
        document_->close();
        delete document_;
        document_ = nullptr;
    }
    if (buffer_.isOpen()) buffer_.close();
    buffer_.setData(QByteArray{});
    bytes_.clear();
    bytes_.squeeze();
}

void PdfRenderWorker::open(const QString& sourcePath, const QString& password,
                           quint64 documentRevision) {
    close();
    revision_ = documentRevision;

    {
        // Read once and release the file immediately: Atlas must never keep a
        // handle that blocks rename/move, and never writes during reading.
        QFile file{sourcePath};
        if (!QFileInfo::exists(sourcePath) || !file.open(QIODevice::ReadOnly)) {
            emit opened(documentRevision, static_cast<int>(OpenError::missing), {});
            return;
        }
        const auto refuse = [&](OpenError why) {
            close();
            emit opened(documentRevision, static_cast<int>(why), {});
        };
        if (file.size() > kLargestPdf) return refuse(OpenError::tooLarge);
        if (!memoryFor(file.size())) return refuse(OpenError::noMemory);
        try {
            // In pieces: a tab can be closed while its book still comes from a slow place.
            bytes_.reserve(file.size());
            while (!file.atEnd()) {
                if (QThread::currentThread()->isInterruptionRequested()) return;
                const QByteArray piece = file.read(4 * 1024 * 1024);
                if (piece.isEmpty()) break;
                bytes_.append(piece);
            }
        } catch (const std::bad_alloc&) { return refuse(OpenError::noMemory); }
    }

    buffer_.setData(bytes_);
    if (!buffer_.open(QIODevice::ReadOnly)) {
        emit opened(documentRevision, static_cast<int>(OpenError::failed), {});
        return;
    }

    document_ = new QPdfDocument{this};
    if (!password.isEmpty()) document_->setPassword(password);
    document_->load(&buffer_);
    if (document_->status() == QPdfDocument::Status::Loading) {
        // A complete in-memory buffer normally loads synchronously; wait if not.
        QEventLoop loop;
        connect(document_, &QPdfDocument::statusChanged, &loop, [&loop](QPdfDocument::Status status) {
            if (status != QPdfDocument::Status::Loading) loop.quit();
        });
        if (document_->status() == QPdfDocument::Status::Loading) loop.exec();
    }

    OpenError error = OpenError::none;
    switch (document_->error()) {
    case QPdfDocument::Error::None: break;
    case QPdfDocument::Error::FileNotFound: error = OpenError::missing; break;
    case QPdfDocument::Error::IncorrectPassword: error = OpenError::password; break;
    case QPdfDocument::Error::UnsupportedSecurityScheme:
        error = OpenError::unsupportedSecurity;
        break;
    case QPdfDocument::Error::InvalidFileFormat: error = OpenError::malformed; break;
    case QPdfDocument::Error::DataNotYetAvailable:
    case QPdfDocument::Error::Unknown: error = OpenError::failed; break;
    }
    if (error == OpenError::none && document_->status() != QPdfDocument::Status::Ready) {
        error = OpenError::failed;
    }

    QList<QSizeF> sizes;
    if (error == OpenError::none) {
        const int count = document_->pageCount();
        sizes.reserve(count);
        for (int page = 0; page < count; ++page) {
            // Qt PDF reports the page size with the page's /Rotate applied.
            sizes.push_back(document_->pagePointSize(page));
        }
    } else {
        close();
    }
    emit opened(documentRevision, static_cast<int>(error), sizes);
    if (error == OpenError::none) emit documentBytes(documentRevision, bytes_, password, sourcePath);
}

void PdfRenderWorker::makePicture(quint64 id, quint64 documentRevision, QSize size, int dpi, int rotationQuarterTurns, const std::vector<PicturePart>& parts) {
    QImage picture{size, QImage::Format_RGB32};
    if (!document_ || documentRevision != revision_ || picture.isNull()) {
        emit pictureReady(id, {});
        return;
    }
    picture.fill(Qt::white);
    QPainter painter{&picture};
    for (const PicturePart& part : parts) {
        QImage page = renderPage(*document_, part.page, part.pixels, rotationQuarterTurns, part.paint.get());
        if (page.isNull()) {
            painter.end();
            emit pictureReady(id, {});
            return;
        }
        if (part.paint) paintAnnotations(page, {}, part.paint->draw, rasterOf(*document_, part.page, part.pixels, rotationQuarterTurns));
        painter.drawImage(part.to, page, part.area);
    }
    painter.end();
    // Its real size on paper, for programs that ask.
    picture.setDotsPerMeterX(qRound(dpi / 0.0254));
    picture.setDotsPerMeterY(qRound(dpi / 0.0254));
    emit pictureReady(id, picture);
}

void PdfRenderWorker::render(quint64 ticket, quint64 documentRevision, int page, QSize pixelSize,
                             int rotationQuarterTurns, int readingColors,
                             const std::shared_ptr<const annotations::PagePaint>& paint) {
    bool cancelled = cancellation_->take(ticket);
    if (cancelled) return; // superseded before it started
    if (!document_ || documentRevision != revision_ || page < 0 ||
        page >= document_->pageCount() || pixelSize.isEmpty()) {
        emit renderFailed(ticket, documentRevision, page);
        return;
    }
    const auto stop = [&] { return cancelled = cancelled || cancellation_->take(ticket); };
    QImage image = renderPage(*document_, page, pixelSize, rotationQuarterTurns, paint.get(), stop);
    if (cancelled) return;
    if (image.isNull()) {
        emit renderFailed(ticket, documentRevision, page);
        return;
    }
    const QImage base = image;
    if (paint) paintAnnotations(image, {}, paint->draw, rasterOf(*document_, page, pixelSize, rotationQuarterTurns));
    applyReadingColors(image, readingColors);
    emit rendered(ticket, documentRevision, page, image, base);
}

void PdfRenderWorker::renderPart(quint64 ticket, quint64 documentRevision, int page, QSize pixelSize, QRect area, int readingColors,
                                 const std::shared_ptr<const annotations::PagePaint>& paint) {
    bool cancelled = cancellation_->take(ticket);
    if (cancelled || !document_ || documentRevision != revision_ || page < 0 || page >= document_->pageCount() || area.isEmpty()) return;
    const auto stop = [&] { return cancelled = cancelled || cancellation_->take(ticket); };
    QImage image = renderPage(*document_, page, pixelSize, 0, paint.get(), stop, area);
    if (cancelled) return;
    if (!image.isNull()) {
        if (paint) paintAnnotations(image, area.topLeft(), paint->draw, rasterOf(*document_, page, pixelSize, 0));
        applyReadingColors(image, readingColors);
    }
    emit partRendered(ticket, page, image);
}

} // namespace atlas::app
