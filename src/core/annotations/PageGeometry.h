#pragma once

// N6.1: page fractions <-> PDF user space, for every /Rotate (pure C++).
//
// Atlas keeps annotation geometry in fractions of the displayed page (see
// Annotation.h). A save writes PDF user-space coordinates, which depend on the
// page's crop box and /Rotate; reading PDF annotations goes the other way.

#include "core/annotations/Annotation.h"

namespace atlas::annotations {

struct PdfPoint final {
    double x{};
    double y{};
};

struct PdfRect final { // user space, y up
    double x0{};
    double y0{};
    double x1{};
    double y1{};
};

struct PageFrame final {
    PdfRect box{0, 0, 612, 792}; // crop box (media box when there is none), normalized x0<x1, y0<y1
    int rotate{0};               // the page's /Rotate: 0, 90, 180 or 270 (others are normalized)

    // Size of the page as displayed, in points.
    [[nodiscard]] double displayedWidth() const noexcept;
    [[nodiscard]] double displayedHeight() const noexcept;
    [[nodiscard]] PdfPoint toPdf(Point fraction) const noexcept;
    [[nodiscard]] Point fromPdf(PdfPoint point) const noexcept;
    // Axis-aligned in both frames (rotations are multiples of 90°).
    [[nodiscard]] PdfRect toPdf(const Rect& fraction) const noexcept;
    [[nodiscard]] Rect fromPdf(const PdfRect& rect) const noexcept;
};

// /Rotate as written in a PDF (any multiple of 90, negative too) -> 0/90/180/270.
[[nodiscard]] int normalizedRotation(int rotate) noexcept;

} // namespace atlas::annotations
