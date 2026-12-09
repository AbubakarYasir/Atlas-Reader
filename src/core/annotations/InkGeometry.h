#pragma once

// N6.1 geometry on annotations (pure C++): stroke simplification, hit tests,
// partial erasing, lasso and rectangle selection, move and resize.
//
// Distances are measured in points on the displayed page, so "near" means the
// same thing on a tall page and a wide one. PageSize is the displayed size.

#include "core/annotations/Annotation.h"

#include <span>
#include <vector>

namespace atlas::annotations {

struct PageSize final {
    double width{612};  // points
    double height{792};
};

// Fewer points, same shape: drops points closer than `tolerance` points to the
// line through their neighbours (Ramer–Douglas–Peucker). Ends are kept.
// Pressure follows the kept points.
[[nodiscard]] Stroke simplify(const Stroke& stroke, PageSize page, double tolerance);

// Distance in points from `at` to the nearest part of the annotation's drawn
// shape (outline for shapes and markup, the strokes for ink). 0 inside a note,
// text box or filled markup quad.
[[nodiscard]] double distanceTo(const Annotation& annotation, Point at, PageSize page);
// True when `at` is within half the line width plus `slop` points of it.
[[nodiscard]] bool hits(const Annotation& annotation, Point at, PageSize page, double slop);

// Partial eraser: the parts of the ink strokes within `radius` points of the
// eraser's path are removed; a stroke cut through the middle becomes two.
// Pieces shorter than two points disappear. Returns the new strokes.
[[nodiscard]] std::vector<Stroke> eraseAlong(const std::vector<Stroke>& strokes, std::span<const Point> eraser,
                                             double radius, PageSize page);
// Whole-stroke eraser: true when the eraser's path touches the annotation.
[[nodiscard]] bool touchedBy(const Annotation& annotation, std::span<const Point> eraser, double radius,
                             PageSize page);

// Lasso: any drawn point inside the polygon selects it (ink: a stroke point;
// others: a corner or the centre of its bounds). Rectangle: bounds intersect.
[[nodiscard]] bool insideLasso(const Annotation& annotation, std::span<const Point> lasso);
[[nodiscard]] bool intersects(const Annotation& annotation, const Rect& area);
[[nodiscard]] bool pointInPolygon(Point at, std::span<const Point> polygon);

// Moves by (dx, dy) page fractions, limited so the annotation stays on the
// page. Returns the move actually applied.
Point translate(Annotation& annotation, double dx, double dy);
// Maps the `from` box onto the `to` box (resize handles). Line widths stay.
void scale(Annotation& annotation, const Rect& from, const Rect& to);

} // namespace atlas::annotations
