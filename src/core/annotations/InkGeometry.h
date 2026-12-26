#pragma once

// N6.1 geometry on annotations (pure C++): stroke simplification, hit tests,
// partial erasing, lasso and rectangle selection, move and resize.
//
// Distances are measured in points on the displayed page, so "near" means the
// same thing on a tall page and a wide one. PageSize is the displayed size.

#include "core/annotations/Annotation.h"

#include <optional>
#include <span>
#include <vector>

namespace atlas::annotations {

struct PageSize final {
    double width{612};  // points
    double height{792};
};
// Finite and larger than zero. The functions below find, select, erase and
// change nothing when the page size (or a radius or tolerance) is not usable.
[[nodiscard]] bool isUsable(PageSize page) noexcept;

// Fewer points, same shape: drops points closer than `tolerance` points to the
// line through their neighbours (Ramer–Douglas–Peucker). Ends are kept, and so
// is every 1,024th point, which bounds the time a long scribble can take.
// Pressure follows the kept points.
[[nodiscard]] Stroke simplify(const Stroke& stroke, PageSize page, double tolerance);

// Distance in points from `at` to the nearest part of the annotation's drawn
// shape (outline for shapes and markup, the strokes for ink). 0 inside a note,
// text box or filled markup quad.
[[nodiscard]] double distanceTo(const Annotation& annotation, Point at, PageSize page);
// True when `at` is within half the line width plus `slop` points of it.
[[nodiscard]] bool hits(const Annotation& annotation, Point at, PageSize page, double slop);

// Moves it as told, off the page too.
void shift(Annotation& annotation, Point by);
// Turns the whole annotation round a point of its page, in degrees clockwise.
void rotate(Annotation& annotation, Point middle, double degrees, PageSize page);

// The eraser is a disc of `radius` points swept along the straight lines between
// its positions, and the ink is `width` points wide: they touch when the stroke's
// centre line comes within radius + width / 2 of the path.
//
// Partial eraser: cuts away the touched parts, exactly where the eraser's edge
// crosses the line; a stroke cut through the middle becomes two. nullopt when the
// pieces would need more than maxPointsPerAnnotation points.
[[nodiscard]] std::optional<std::vector<Stroke>> eraseAlong(const std::vector<Stroke>& strokes, double width,
                                                            std::span<const Point> eraser, double radius,
                                                            PageSize page);
// Whole-stroke eraser: true when the eraser touches any of the strokes.
[[nodiscard]] bool touchedBy(const std::vector<Stroke>& strokes, double width, std::span<const Point> eraser,
                             double radius, PageSize page);

// Lasso: ink and lines are selected when any part of them is inside the polygon;
// others when a corner or the centre is. Rectangle: bounds intersect.
[[nodiscard]] bool insideLasso(const Annotation& annotation, std::span<const Point> lasso);
[[nodiscard]] bool intersects(const Annotation& annotation, const Rect& area);
[[nodiscard]] bool pointInPolygon(Point at, std::span<const Point> polygon);

// How the bumps of a cloud lie along its outline, in points: the usual length of
// one, and how far they reach out of the shape.
[[nodiscard]] double cloudStep(const Annotation& annotation) noexcept;
[[nodiscard]] double cloudReach(const Annotation& annotation) noexcept;
// How far what is at a line's end reaches from it, in points.
[[nodiscard]] double lineEndSize(double width) noexcept;

// The points a reader can take hold of: a line's ends, a polygon's corners, a
// callout's tip. None for anything else.
[[nodiscard]] std::vector<Point> gripsOf(const Annotation& annotation);
// Puts one of them somewhere else. False when there is no such point.
bool moveGrip(Annotation& annotation, std::size_t index, Point to);

// The part of a move that keeps `box` on the page. A box already partly off may
// move back but not further off.
[[nodiscard]] Point limitMove(const Rect& box, double dx, double dy);
// Alone, a callout is moved and sized by its box, and keeps pointing where it did.
void moveBox(Annotation& callout, const Rect& box);
// Moves by (dx, dy) page fractions, limited so the annotation stays on the
// page. Returns the move actually applied.
Point translate(Annotation& annotation, double dx, double dy);
// Maps the `from` box onto the `to` box (resize handles). Line widths stay. A
// side of `from` with no length only moves.
void scale(Annotation& annotation, const Rect& from, const Rect& to);

} // namespace atlas::annotations
