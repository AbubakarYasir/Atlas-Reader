#include "core/annotations/InkGeometry.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

namespace atlas::annotations {
namespace {

struct Vec final {
    double x{};
    double y{};
};

Vec inPoints(Point p, PageSize page) { return {p.x * page.width, p.y * page.height}; }

double distanceToSegment(Vec p, Vec a, Vec b) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double length2 = dx * dx + dy * dy;
    double t = 0.0;
    if (length2 > 0.0) t = std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length2, 0.0, 1.0);
    const double cx = a.x + t * dx - p.x;
    const double cy = a.y + t * dy - p.y;
    return std::sqrt(cx * cx + cy * cy);
}

double distanceToPolyline(Vec p, std::span<const Point> points, PageSize page) {
    if (points.empty()) return std::numeric_limits<double>::infinity();
    if (points.size() == 1) return distanceToSegment(p, inPoints(points[0], page), inPoints(points[0], page));
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t i = 1; i < points.size(); ++i) {
        best = std::min(best, distanceToSegment(p, inPoints(points[i - 1], page), inPoints(points[i], page)));
    }
    return best;
}

double distanceToRectOutline(Vec p, const Rect& r, PageSize page) {
    const Vec a = inPoints({r.left, r.top}, page);
    const Vec b = inPoints({r.right, r.top}, page);
    const Vec c = inPoints({r.right, r.bottom}, page);
    const Vec d = inPoints({r.left, r.bottom}, page);
    return std::min({distanceToSegment(p, a, b), distanceToSegment(p, b, c), distanceToSegment(p, c, d),
                     distanceToSegment(p, d, a)});
}

double distanceToRectArea(Vec p, const Rect& r, PageSize page) {
    const Vec a = inPoints({r.left, r.top}, page);
    const Vec c = inPoints({r.right, r.bottom}, page);
    const double dx = std::max({a.x - p.x, 0.0, p.x - c.x});
    const double dy = std::max({a.y - p.y, 0.0, p.y - c.y});
    return std::sqrt(dx * dx + dy * dy);
}

double distanceToQuadArea(Vec p, Point at, const Quad& quad, PageSize page) {
    const Point corners[] = {quad.topLeft, quad.topRight, quad.bottomRight, quad.bottomLeft};
    if (pointInPolygon(at, corners)) return 0.0;
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < 4; ++i) {
        best = std::min(best, distanceToSegment(p, inPoints(corners[i], page), inPoints(corners[(i + 1) % 4], page)));
    }
    return best;
}

bool insideEllipse(Point at, const Rect& r) {
    if (r.empty()) return false;
    const double x = (at.x - (r.left + r.right) / 2) / (r.width() / 2);
    const double y = (at.y - (r.top + r.bottom) / 2) / (r.height() / 2);
    return x * x + y * y <= 1.0;
}

// Distance to an ellipse's outline, approximated by a 64-sided polygon.
double distanceToEllipse(Vec p, const Rect& r, PageSize page) {
    constexpr int sides = 64;
    const double cx = (r.left + r.right) / 2.0;
    const double cy = (r.top + r.bottom) / 2.0;
    const double rx = r.width() / 2.0;
    const double ry = r.height() / 2.0;
    double best = std::numeric_limits<double>::infinity();
    Vec previous = inPoints({cx + rx, cy}, page);
    for (int i = 1; i <= sides; ++i) {
        const double angle = 2.0 * 3.14159265358979323846 * static_cast<double>(i) / sides;
        const Vec next = inPoints({cx + rx * std::cos(angle), cy + ry * std::sin(angle)}, page);
        best = std::min(best, distanceToSegment(p, previous, next));
        previous = next;
    }
    return best;
}

// Marks the points to keep between `first` and `last`, with its own work list:
// a long scribble would overflow the call stack.
void simplifyRange(const std::vector<Vec>& points, std::size_t first, std::size_t last, double tolerance,
                   std::vector<bool>& keep) {
    std::vector<std::pair<std::size_t, std::size_t>> ranges{{first, last}};
    while (!ranges.empty()) {
        const auto [from, to] = ranges.back();
        ranges.pop_back();
        double worst = -1.0;
        std::size_t index = from;
        for (std::size_t i = from + 1; i < to; ++i) {
            const double d = distanceToSegment(points[i], points[from], points[to]);
            if (d > worst) {
                worst = d;
                index = i;
            }
        }
        if (worst > tolerance) {
            keep[index] = true;
            ranges.emplace_back(from, index);
            ranges.emplace_back(index, to);
        }
    }
}

// A box around points, for skipping work that cannot matter.
struct Box final {
    double left{std::numeric_limits<double>::infinity()};
    double top{std::numeric_limits<double>::infinity()};
    double right{-std::numeric_limits<double>::infinity()};
    double bottom{-std::numeric_limits<double>::infinity()};
    void add(Vec p) {
        left = std::min(left, p.x);
        top = std::min(top, p.y);
        right = std::max(right, p.x);
        bottom = std::max(bottom, p.y);
    }
    void grow(double by) {
        left -= by;
        top -= by;
        right += by;
        bottom += by;
    }
    [[nodiscard]] bool meets(const Box& other) const {
        return left <= other.right && right >= other.left && top <= other.bottom && bottom >= other.top;
    }
};

Box boxOf(Vec a, Vec b) {
    Box box;
    box.add(a);
    box.add(b);
    return box;
}

// A part of a segment, as fractions of its length.
struct Range final {
    double from{};
    double to{};
};

// Cuts shorter than this many points are ignored, so erasing twice in the same
// place does not nibble at the ends the first pass left.
constexpr double kSmallestCut = 1e-4;

// The part of segment a-b within `reach` of segment c-d. The area within reach is
// convex, so it is one range: from the first to the last crossing of the discs
// around c and d and of the strip between them.
std::optional<Range> partWithin(Vec a, Vec b, Vec c, Vec d, double reach) {
    const Vec along{b.x - a.x, b.y - a.y};
    const double length2 = along.x * along.x + along.y * along.y;
    if (length2 <= kSmallestCut * kSmallestCut) {
        if (distanceToSegment(a, c, d) <= reach) return Range{0.0, 1.0};
        return std::nullopt;
    }
    Range part{1.0, 0.0};
    const auto include = [&part](double from, double to) {
        from = std::max(from, 0.0);
        to = std::min(to, 1.0);
        if (!(from <= to)) return;
        part = {std::min(part.from, from), std::max(part.to, to)};
    };
    for (const Vec& centre : {c, d}) {
        const Vec offset{a.x - centre.x, a.y - centre.y};
        const double half = offset.x * along.x + offset.y * along.y;
        const double rest = offset.x * offset.x + offset.y * offset.y - reach * reach;
        const double root = half * half - length2 * rest;
        if (!(root >= 0.0)) continue;
        include((-half - std::sqrt(root)) / length2, (-half + std::sqrt(root)) / length2);
    }
    const double pathLength = std::hypot(d.x - c.x, d.y - c.y);
    if (pathLength > 0.0) {
        const Vec unit{(d.x - c.x) / pathLength, (d.y - c.y) / pathLength};
        const Vec offset{a.x - c.x, a.y - c.y};
        double from = 0.0;
        double to = 1.0;
        // Keeps the fractions where start + t * slope is between low and high.
        const auto clip = [&](double start, double slope, double low, double high) {
            if (slope == 0.0) {
                if (start < low || start > high) to = -1.0;
                return;
            }
            const double t0 = (low - start) / slope;
            const double t1 = (high - start) / slope;
            from = std::max(from, std::min(t0, t1));
            to = std::min(to, std::max(t0, t1));
        };
        clip(offset.x * unit.x + offset.y * unit.y, along.x * unit.x + along.y * unit.y, 0.0, pathLength);
        clip(offset.y * unit.x - offset.x * unit.y, along.y * unit.x - along.x * unit.y, -reach, reach);
        include(from, to);
    }
    if (part.from > part.to) return std::nullopt;
    return part;
}

// The eraser's path in points, with the distance at which it touches the ink.
class Sweep final {
public:
    Sweep(std::span<const Point> eraser, double reach, PageSize page) : reach_{reach} {
        path_.reserve(eraser.size());
        for (const Point& p : eraser) {
            path_.push_back(inPoints(p, page));
            box_.add(path_.back());
        }
        box_.grow(reach);
    }

    // The touched parts of segment a-b, in order and without overlaps.
    void touched(Vec a, Vec b, std::vector<Range>& parts) const {
        parts.clear();
        Box segment = boxOf(a, b);
        if (!segment.meets(box_)) return;
        segment.grow(reach_);
        const std::size_t legs = std::max<std::size_t>(path_.size() - 1, 1);
        for (std::size_t i = 0; i < legs; ++i) {
            const Vec c = path_[i];
            const Vec d = path_[std::min(i + 1, path_.size() - 1)];
            if (!segment.meets(boxOf(c, d))) continue;
            if (const auto part = partWithin(a, b, c, d, reach_)) parts.push_back(*part);
        }
        std::sort(parts.begin(), parts.end(), [](const Range& x, const Range& y) { return x.from < y.from; });
        std::size_t kept = 0;
        for (const Range& part : parts) {
            if (kept > 0 && part.from <= parts[kept - 1].to) {
                parts[kept - 1].to = std::max(parts[kept - 1].to, part.to);
            } else {
                parts[kept++] = part;
            }
        }
        parts.resize(kept);
    }

private:
    std::vector<Vec> path_;
    Box box_;
    double reach_{};
};

bool canErase(double width, std::span<const Point> eraser, double radius, PageSize page) {
    return isUsable(page) && std::isfinite(radius) && radius > 0.0 && std::isfinite(width) && width >= 0.0
        && !eraser.empty()
        && std::all_of(eraser.begin(), eraser.end(), [](Point p) { return std::isfinite(p.x) && std::isfinite(p.y); });
}

// Adds one stroke without its touched parts to `result`, and its points to
// `total`. False when that passes the limit for one annotation.
bool eraseStroke(const Stroke& stroke, const Sweep& sweep, PageSize page, std::vector<Stroke>& result,
                 std::size_t& total) {
    std::vector<Range> parts;
    const std::vector<Point>& points = stroke.points;
    if (points.size() < 2) {
        if (!points.empty()) sweep.touched(inPoints(points[0], page), inPoints(points[0], page), parts);
        if (parts.empty()) {
            result.push_back(stroke);
            total += points.size();
        }
        return total <= maxPointsPerAnnotation;
    }
    const bool withPressure = stroke.pressure.size() == points.size();
    Stroke piece;
    const auto flush = [&] {
        if (piece.points.size() >= 2) result.push_back(std::move(piece));
        piece = Stroke{};
    };
    for (std::size_t i = 1; i < points.size(); ++i) {
        const Point a = points[i - 1];
        const Point b = points[i];
        const auto append = [&](double t) {
            ++total;
            if (t <= 0.0 || t >= 1.0) { // an original point stays exactly where it was
                const std::size_t at = t <= 0.0 ? i - 1 : i;
                piece.points.push_back(points[at]);
                if (withPressure) piece.pressure.push_back(stroke.pressure[at]);
                return;
            }
            piece.points.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
            if (withPressure) piece.pressure.push_back(std::lerp(stroke.pressure[i - 1], stroke.pressure[i], static_cast<float>(t)));
        };
        const Vec va = inPoints(a, page);
        const Vec vb = inPoints(b, page);
        const double length = std::hypot(vb.x - va.x, vb.y - va.y);
        sweep.touched(va, vb, parts);
        double position = 0.0;
        for (const Range& part : parts) {
            if (length > kSmallestCut && (part.to - part.from) * length <= kSmallestCut) continue;
            if (part.from > position) {
                if (piece.points.empty()) append(position);
                append(part.from);
            }
            flush();
            position = part.to;
        }
        if (position < 1.0) {
            if (piece.points.empty()) append(position);
            append(1.0);
        }
        if (total > maxPointsPerAnnotation) return false;
    }
    flush();
    return true;
}

// Which side of the line a-b the point is on: positive, negative or 0 on it.
double side(Point a, Point b, Point p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x); }

// True when a line drawn through the points passes through the polygon.
bool passesThrough(std::span<const Point> points, std::span<const Point> polygon) {
    if (points.empty() || polygon.size() < 3) return false;
    Box area;
    for (const Point& p : polygon) area.add({p.x, p.y});
    const std::size_t segments = std::max<std::size_t>(points.size() - 1, 1);
    for (std::size_t i = 0; i < segments; ++i) {
        const Point a = points[i];
        const Point b = points[std::min(i + 1, points.size() - 1)];
        const Box segment = boxOf({a.x, a.y}, {b.x, b.y});
        if (!segment.meets(area)) continue;
        if (pointInPolygon(a, polygon) || pointInPolygon(b, polygon)) return true;
        for (std::size_t j = 0; j < polygon.size(); ++j) {
            const Point c = polygon[j];
            const Point d = polygon[(j + 1) % polygon.size()];
            if (!segment.meets(boxOf({c.x, c.y}, {d.x, d.y}))) continue;
            if (side(a, b, c) * side(a, b, d) <= 0.0 && side(c, d, a) * side(c, d, b) <= 0.0) return true;
        }
    }
    return false;
}

// Applies f to every coordinate the annotation's kind uses.
template <typename F> void forEachPoint(Annotation& annotation, F&& f) {
    const auto mapRect = [&](Rect& r) {
        Point a{r.left, r.top};
        Point b{r.right, r.bottom};
        f(a);
        f(b);
        r = {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
    };
    switch (annotation.kind) {
    case Kind::ink:
    case Kind::polygon:
    case Kind::polyline:
        for (Stroke& stroke : annotation.strokes) {
            for (Point& p : stroke.points) f(p);
        }
        break;
    case Kind::highlight:
    case Kind::underline:
    case Kind::strikeout:
    case Kind::squiggly:
    case Kind::caret:
        for (Quad& quad : annotation.quads) {
            f(quad.topLeft);
            f(quad.topRight);
            f(quad.bottomRight);
            f(quad.bottomLeft);
        }
        if (annotation.kind == Kind::caret) mapRect(annotation.rect);
        break;
    case Kind::line:
    case Kind::arrow:
        f(annotation.from);
        f(annotation.to);
        break;
    case Kind::note:
    case Kind::freeText:
    case Kind::rectangle:
    case Kind::ellipse:
    case Kind::other:
        mapRect(annotation.rect);
        for (Stroke& stroke : annotation.strokes) { // a callout's pointer
            for (Point& p : stroke.points) f(p);
        }
        break;
    }
}

} // namespace

bool isUsable(PageSize page) noexcept {
    return std::isfinite(page.width) && std::isfinite(page.height) && page.width > 0.0 && page.height > 0.0;
}

Stroke simplify(const Stroke& stroke, PageSize page, double tolerance) {
    const std::size_t n = stroke.points.size();
    if (n <= 2 || !isUsable(page) || !std::isfinite(tolerance) || tolerance < 0.0) return stroke;
    std::vector<Vec> points;
    points.reserve(n);
    for (const Point& p : stroke.points) points.push_back(inPoints(p, page));
    std::vector<bool> keep(n, false);
    keep.front() = true;
    constexpr std::size_t block = 1024;
    for (std::size_t first = 0; first < n - 1; first += block) {
        const std::size_t last = std::min(first + block, n - 1);
        keep[last] = true;
        simplifyRange(points, first, last, tolerance, keep);
    }
    Stroke out;
    const bool withPressure = stroke.pressure.size() == n;
    for (std::size_t i = 0; i < n; ++i) {
        if (!keep[i]) continue;
        out.points.push_back(stroke.points[i]);
        if (withPressure) out.pressure.push_back(stroke.pressure[i]);
    }
    return out;
}

double distanceTo(const Annotation& annotation, Point at, PageSize page) {
    // Seen from a turned one, the point is turned the other way.
    if (annotation.turn != 0.0f) at = turned(at, middleOf(annotation.rect), -annotation.turn, page.width / page.height);
    const Vec p = inPoints(at, page);
    switch (annotation.kind) {
    case Kind::ink:
    case Kind::polyline: {
        double best = std::numeric_limits<double>::infinity();
        for (const Stroke& stroke : annotation.strokes) best = std::min(best, distanceToPolyline(p, stroke.points, page));
        return best;
    }
    case Kind::highlight:
    case Kind::underline:
    case Kind::strikeout:
    case Kind::squiggly:
    case Kind::caret: {
        double best = annotation.kind == Kind::caret ? distanceToRectArea(p, annotation.rect, page) : std::numeric_limits<double>::infinity();
        for (const Quad& quad : annotation.quads) best = std::min(best, distanceToQuadArea(p, at, quad, page));
        return best;
    }
    case Kind::polygon: {
        if (annotation.strokes.empty() || annotation.strokes.front().points.empty()) break;
        const std::vector<Point>& corners = annotation.strokes.front().points;
        if (annotation.fill != 0 && pointInPolygon(at, corners)) return 0.0;
        return std::min(distanceToPolyline(p, corners, page),
                        distanceToSegment(p, inPoints(corners.back(), page), inPoints(corners.front(), page)));
    }
    case Kind::line:
    case Kind::arrow:
        return distanceToSegment(p, inPoints(annotation.from, page), inPoints(annotation.to, page));
    case Kind::rectangle:
        if (annotation.fill != 0) return distanceToRectArea(p, annotation.rect, page);
        return distanceToRectOutline(p, annotation.rect, page);
    case Kind::ellipse:
        if (annotation.fill != 0 && insideEllipse(at, annotation.rect)) return 0.0;
        return distanceToEllipse(p, annotation.rect, page);
    case Kind::freeText: {
        double best = distanceToRectArea(p, annotation.rect, page);
        for (const Stroke& stroke : annotation.strokes) best = std::min(best, distanceToPolyline(p, stroke.points, page));
        return best;
    }
    case Kind::note:
    case Kind::other: return distanceToRectArea(p, annotation.rect, page);
    }
    return std::numeric_limits<double>::infinity();
}

bool hits(const Annotation& annotation, Point at, PageSize page, double slop) {
    const double reach = annotation.cloud > 0 ? cloudReach(annotation) : 0.0;
    return isUsable(page) && distanceTo(annotation, at, page) <= static_cast<double>(annotation.width) / 2.0 + reach + slop;
}

std::optional<std::vector<Stroke>> eraseAlong(const std::vector<Stroke>& strokes, double width,
                                              std::span<const Point> eraser, double radius, PageSize page) {
    if (!canErase(width, eraser, radius, page)) return strokes;
    const Sweep sweep{eraser, radius + width / 2.0, page};
    std::vector<Stroke> result;
    std::size_t total = 0;
    for (const Stroke& stroke : strokes) {
        if (!eraseStroke(stroke, sweep, page, result, total)) return std::nullopt;
    }
    return result;
}

bool touchedBy(const std::vector<Stroke>& strokes, double width, std::span<const Point> eraser, double radius,
               PageSize page) {
    if (!canErase(width, eraser, radius, page)) return false;
    const Sweep sweep{eraser, radius + width / 2.0, page};
    std::vector<Range> parts;
    for (const Stroke& stroke : strokes) {
        const std::size_t count = stroke.points.size();
        for (std::size_t i = 0; i < count; ++i) {
            if (i + 1 == count && count > 1) break; // the last point ends the segment before it
            sweep.touched(inPoints(stroke.points[i], page), inPoints(stroke.points[std::min(i + 1, count - 1)], page), parts);
            if (!parts.empty()) return true;
        }
    }
    return false;
}

bool pointInPolygon(Point at, std::span<const Point> polygon) {
    if (polygon.size() < 3) return false;
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const Point a = polygon[i];
        const Point b = polygon[j];
        if ((a.y > at.y) != (b.y > at.y)) {
            const double crossX = (b.x - a.x) * (at.y - a.y) / (b.y - a.y) + a.x;
            if (at.x < crossX) inside = !inside;
        }
    }
    return inside;
}

bool insideLasso(const Annotation& annotation, std::span<const Point> lasso) {
    if (annotation.kind == Kind::ink || annotation.kind == Kind::polygon || annotation.kind == Kind::polyline) {
        return std::any_of(annotation.strokes.begin(), annotation.strokes.end(),
                           [&](const Stroke& stroke) { return passesThrough(stroke.points, lasso); });
    }
    if (annotation.kind == Kind::line || annotation.kind == Kind::arrow) {
        const Point ends[] = {annotation.from, annotation.to};
        return passesThrough(ends, lasso);
    }
    if (isTextMarkup(annotation.kind) || (annotation.kind == Kind::caret && !annotation.quads.empty())) {
        return std::any_of(annotation.quads.begin(), annotation.quads.end(), [&](const Quad& q) {
            const Point probes[] = {q.topLeft, q.topRight, q.bottomRight, q.bottomLeft,
                                    {(q.topLeft.x + q.bottomRight.x) / 2, (q.topLeft.y + q.bottomRight.y) / 2}};
            return std::any_of(std::begin(probes), std::end(probes),
                               [&](const Point& p) { return pointInPolygon(p, lasso); });
        });
    }
    const Rect box = frameOf(annotation);
    Point probes[] = {{box.left, box.top}, {box.right, box.top}, {box.right, box.bottom}, {box.left, box.bottom}, middleOf(box)};
    if (annotation.turn != 0.0f) for (Point& p : probes) p = turned(p, middleOf(box), annotation.turn, annotation.aspect);
    return std::any_of(std::begin(probes), std::end(probes), [&](const Point& p) { return pointInPolygon(p, lasso); });
}

bool intersects(const Annotation& annotation, const Rect& area) {
    const Rect box = bounds(annotation);
    return box.left <= area.right && box.right >= area.left && box.top <= area.bottom && box.bottom >= area.top;
}

double cloudStep(const Annotation& a) noexcept { return 8.0 * a.cloud + 2.0 * a.width; }

// A bump is at most half as long again as the usual one, and 0.45 of its length high.
double cloudReach(const Annotation& a) noexcept { return a.cloud > 0 ? 0.675 * cloudStep(a) + a.width / 2.0 : 0.0; }

double lineEndSize(double width) noexcept { return 5.0 + width * 3.0; }

std::vector<Point> gripsOf(const Annotation& a) {
    if (a.kind == Kind::line || a.kind == Kind::arrow) return {a.from, a.to};
    if (a.strokes.empty() || a.strokes.front().points.empty()) return {};
    if (a.kind == Kind::polygon || a.kind == Kind::polyline) return a.strokes.front().points;
    if (isCallout(a)) return {a.strokes.front().points.front()};
    return {};
}

bool moveGrip(Annotation& a, std::size_t index, Point to) {
    if (index >= gripsOf(a).size()) return false;
    if (a.kind == Kind::line || a.kind == Kind::arrow) (index == 0 ? a.from : a.to) = to;
    else if (isCallout(a)) a.strokes.front() = Stroke{{to, pointerStart(a.rect, to)}, {}};
    else a.strokes.front().points[index] = to;
    return true;
}

void moveBox(Annotation& callout, const Rect& box) {
    callout.rect = box;
    static_cast<void>(moveGrip(callout, 0, callout.strokes.front().points.front()));
}

Point limitMove(const Rect& box, double dx, double dy) {
    return {std::clamp(dx, std::min(0.0, -box.left), std::max(0.0, 1.0 - box.right)),
            std::clamp(dy, std::min(0.0, -box.top), std::max(0.0, 1.0 - box.bottom))};
}

Point translate(Annotation& annotation, double dx, double dy) {
    const Point move = limitMove(bounds(annotation), dx, dy);
    shift(annotation, move);
    return move;
}

void shift(Annotation& annotation, Point by) {
    forEachPoint(annotation, [&](Point& p) { p = {p.x + by.x, p.y + by.y}; });
}

void scale(Annotation& annotation, const Rect& from, const Rect& to) {
    const double sx = from.width() > 0 ? to.width() / from.width() : 1.0;
    const double sy = from.height() > 0 ? to.height() / from.height() : 1.0;
    forEachPoint(annotation, [&](Point& p) {
        p = {to.left + (p.x - from.left) * sx, to.top + (p.y - from.top) * sy};
    });
}

void rotate(Annotation& a, Point middle, double degrees, PageSize page) {
    const double aspect = page.width / page.height;
    if (a.kind != Kind::rectangle && a.kind != Kind::ellipse && a.kind != Kind::freeText) {
        forEachPoint(a, [&](Point& p) { p = turned(p, middle, degrees, aspect); });
        return;
    }
    const Point was = middleOf(a.rect);
    const Point is = turned(was, middle, degrees, aspect);
    double turn = std::fmod(a.turn + degrees, 360.0);
    if (turn < 0) turn += 360.0;
    double width = a.rect.width();
    double height = a.rect.height();
    const double quarters = std::round(turn / 90.0);
    if (std::abs(turn - quarters * 90.0) < 0.05) { // as near as the hand can tell
        turn = quarters * 90.0;
        if (a.kind != Kind::freeText) { // a shape on its side is only another shape
            if (static_cast<int>(quarters) % 2 != 0) {
                const double across = height / aspect;
                height = width * aspect;
                width = across;
            }
            turn = 0;
        }
        if (turn >= 360.0) turn = 0;
    }
    a.rect = {is.x - width / 2, is.y - height / 2, is.x + width / 2, is.y + height / 2};
    a.turn = static_cast<float>(turn);
    a.aspect = turn == 0 ? 1.0f : static_cast<float>(aspect);
}

} // namespace atlas::annotations
