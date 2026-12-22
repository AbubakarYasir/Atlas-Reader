#pragma once

// N6.3: draws annotations with QPainter, for the page, its thumbnails and copies.
// A stroke looks the same while it is drawn and afterwards, because both are this.

#include "core/annotations/PagePaint.h"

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

// `painter` works in page points (PageRaster::fromPoints).
void paintAnnotation(QPainter& painter, const annotations::Annotation& annotation, annotations::PageSize page);

// Draws them on `image`, a part of the page image that starts at `origin`.
void paintAnnotations(QImage& image, QPoint origin, const std::vector<annotations::Annotation>& list,
                      const PageRaster& raster);

} // namespace atlas::app
