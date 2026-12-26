#include "core/annotations/PageGeometry.h"

#include <algorithm>

namespace atlas::annotations {

int normalizedRotation(int rotate) noexcept {
    int r = rotate % 360;
    if (r < 0) r += 360;
    // Not a multiple of 90 is invalid in a PDF; readers round to the nearest.
    r = ((r + 45) / 90 % 4) * 90;
    return r;
}

double PageFrame::displayedWidth() const noexcept {
    const double w = box.x1 - box.x0;
    const double h = box.y1 - box.y0;
    const int r = normalizedRotation(rotate);
    return r == 90 || r == 270 ? h : w;
}

double PageFrame::displayedHeight() const noexcept {
    const double w = box.x1 - box.x0;
    const double h = box.y1 - box.y0;
    const int r = normalizedRotation(rotate);
    return r == 90 || r == 270 ? w : h;
}

// The displayed page is the crop box turned clockwise by /Rotate. u runs left
// to right and v top to bottom on the displayed page.
PdfPoint PageFrame::toPdf(Point fraction) const noexcept {
    const double w = box.x1 - box.x0;
    const double h = box.y1 - box.y0;
    const double u = fraction.x;
    const double v = fraction.y;
    switch (normalizedRotation(rotate)) {
    case 90: return {box.x0 + v * w, box.y0 + u * h};
    case 180: return {box.x1 - u * w, box.y0 + v * h};
    case 270: return {box.x1 - v * w, box.y1 - u * h};
    default: return {box.x0 + u * w, box.y1 - v * h};
    }
}

Point PageFrame::fromPdf(PdfPoint point) const noexcept {
    const double w = box.x1 - box.x0;
    const double h = box.y1 - box.y0;
    if (!(w > 0) || !(h > 0)) return {};
    const double a = (point.x - box.x0) / w; // 0 at the box's left edge
    const double b = (point.y - box.y0) / h; // 0 at the box's bottom edge
    switch (normalizedRotation(rotate)) {
    case 90: return {b, a};
    case 180: return {1.0 - a, b};
    case 270: return {1.0 - b, 1.0 - a};
    default: return {a, 1.0 - b};
    }
}

PdfRect PageFrame::toPdf(const Rect& fraction) const noexcept {
    const PdfPoint p = toPdf(Point{fraction.left, fraction.top});
    const PdfPoint q = toPdf(Point{fraction.right, fraction.bottom});
    return {std::min(p.x, q.x), std::min(p.y, q.y), std::max(p.x, q.x), std::max(p.y, q.y)};
}

Rect PageFrame::fromPdf(const PdfRect& rect) const noexcept {
    const Point p = fromPdf(PdfPoint{rect.x0, rect.y0});
    const Point q = fromPdf(PdfPoint{rect.x1, rect.y1});
    return {std::min(p.x, q.x), std::min(p.y, q.y), std::max(p.x, q.x), std::max(p.y, q.y)};
}

} // namespace atlas::annotations
