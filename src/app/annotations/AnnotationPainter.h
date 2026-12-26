#pragma once

// N6.3: draws annotations with QPainter, for the page, its thumbnails and copies.
// A stroke looks the same while it is drawn, afterwards and in the saved PDF,
// because all three are the shapes made here.

#include "core/annotations/PagePaint.h"

#include <QColor>
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRect>
#include <QSize>
#include <QTransform>

#include <vector>

namespace atlas::app {

// A page image: its size in pixels as shown, and the reader's view rotation.
struct PageRaster final {
    QSize pixels;
    int quarterTurns{};            // clockwise, on top of the page's own /Rotate
    annotations::PageSize points;  // of the page before that rotation
    [[nodiscard]] double scale() const;             // pixels per point
    [[nodiscard]] QTransform fromPoints() const;    // page points to image pixels
    [[nodiscard]] QRect toPixels(const annotations::Rect& area) const; // covers it, inside the image
};

// The line an ink stroke is drawn along, smoothed between its points, in page points.
[[nodiscard]] QPainterPath strokePath(const annotations::Stroke& stroke, annotations::PageSize page);
// The filled outline of a stroke whose width follows the pen's pressure.
[[nodiscard]] QPainterPath pressureOutline(const annotations::Stroke& stroke, double width, annotations::PageSize page);

// One thing an annotation puts on the page, in page points.
struct PaintedShape final {
    QPainterPath path;
    QColor color;      // its alpha is the annotation's opacity
    double width{-1};  // of the line; negative: the inside is filled; 0: nothing shows
    Qt::PenCapStyle cap{Qt::FlatCap};
    Qt::PenJoinStyle join{Qt::RoundJoin};
    std::vector<float> dash{}; // lengths of line and gap in page points; empty: unbroken
    bool words{false};         // letters, kept inside their box
};
// In drawing order. Letters come as shapes, so a PDF needs no font to show them.
[[nodiscard]] std::vector<PaintedShape> shapesOf(const annotations::Annotation& annotation, annotations::PageSize page);
// From where it would stand upright to where it is, in page points.
[[nodiscard]] QTransform turnOf(const annotations::Annotation& annotation, annotations::PageSize page);
// The font of typed words, 100 pixels high.
[[nodiscard]] QFont fontOf(const annotations::TextLook& look);
[[nodiscard]] Qt::Alignment alignmentOf(annotations::TextAlign align, bool rightToLeft);
// Whether these words begin at the right: as the look says, or else as they are written.
[[nodiscard]] bool readsRightToLeft(const annotations::TextLook& look, const QString& words);
// From a text box's edge to its words, in points; 0 for the typewriter.
[[nodiscard]] double textInset(const annotations::Annotation& annotation);
// A marker darkens the paper and leaves the letters under it black.
[[nodiscard]] bool darkensPaper(const annotations::Annotation& annotation);

// `painter` works in page points (PageRaster::fromPoints).
void paintAnnotation(QPainter& painter, const annotations::Annotation& annotation, annotations::PageSize page);

// Draws them on `image`, a part of the page image that starts at `origin`.
void paintAnnotations(QImage& image, QPoint origin, const std::vector<annotations::Annotation>& list,
                      const PageRaster& raster);

} // namespace atlas::app
