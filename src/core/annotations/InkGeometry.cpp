#include "core/annotations/InkGeometry.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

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

void simplifyRange(const std::vector<Vec>& points, std::size_t first, std::size_t last, double tolerance,
                   std::vector<bool>& keep) {
    if (last <= first + 1) return;
    double worst = -1.0;
    std::size_t index = first;
    for (std::size_t i = first + 1; i < last; ++i) {
        const double d = distanceToSegment(points[i], points[first], points[last]);
        if (d > worst) {
            worst = d;
            index = i;
        }
    }
    if (worst > tolerance) {
        keep[index] = true;
        simplifyRange(points, first, index, tolerance, keep);
        simplifyRange(points, index, last, tolerance, keep);
    }
}

Point clampPoint(Point p) { return {std::clamp(p.x, 0.0, 1.0), std::clamp(p.y, 0.0, 1.0)}; }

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
        for (Stroke& stroke : annotation.strokes) {
            for (Point& p : stroke.points) f(p);
        }
        break;
    case Kind::highlight:
    case Kind::underline:
    case Kind::strikeout:
    case Kind::squiggly:
        for (Rect& quad : annotation.quads) mapRect(quad);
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
        break;
    }
}

} // namespace

Stroke simplify(const Stroke& stroke, PageSize page, double tolerance) {
    const std::size_t n = stroke.points.size();
    if (n <= 2) return stroke;
    std::vector<Vec> points;
    points.reserve(n);
    for (const Point& p : stroke.points) points.push_back(inPoints(p, page));
    std::vector<bool> keep(n, false);
    keep.front() = true;
    keep.back() = true;
    simplifyRange(points, 0, n - 1, tolerance, keep);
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
    const Vec p = inPoints(at, page);
    switch (annotation.kind) {
    case Kind::ink: {
        double best = std::numeric_limits<double>::infinity();
        for (const Stroke& stroke : annotation.strokes) best = std::min(best, distanceToPolyline(p, stroke.points, page));
        return best;
    }
    case Kind::highlight:
    case Kind::underline:
    case Kind::strikeout:
    case Kind::squiggly: {
        double best = std::numeric_limits<double>::infinity();
        for (const Rect& quad : annotation.quads) best = std::min(best, distanceToRectArea(p, quad, page));
        return best;
    }
    case Kind::line:
    case Kind::arrow:
        return distanceToSegment(p, inPoints(annotation.from, page), inPoints(annotation.to, page));
    case Kind::rectangle: return distanceToRectOutline(p, annotation.rect, page);
    case Kind::ellipse: return distanceToEllipse(p, annotation.rect, page);
    case Kind::note:
    case Kind::freeText:
    case Kind::other: return distanceToRectArea(p, annotation.rect, page);
    }
    return std::numeric_limits<double>::infinity();
}

bool hits(const Annotation& annotation, Point at, PageSize page, double slop) {
    return distanceTo(annotation, at, page) <= static_cast<double>(annotation.width) / 2.0 + slop;
}

std::vector<Stroke> eraseAlong(const std::vector<Stroke>& strokes, std::span<const Point> eraser, double radius,
                               PageSize page) {
    std::vector<Stroke> result;
    if (eraser.empty()) return strokes;
    // Densify so no gap between kept points is wider than the eraser.
    const double step = std::max(radius / 2.0, 0.25);
    for (const Stroke& stroke : strokes) {
        const bool withPressure = stroke.pressure.size() == stroke.points.size();
        Stroke dense;
        for (std::size_t i = 0; i < stroke.points.size(); ++i) {
            const float pressure = withPressure ? stroke.pressure[i] : 0.0f;
            if (i > 0) {
                const Point a = stroke.points[i - 1];
                const Point b = stroke.points[i];
                const Vec va = inPoints(a, page);
                const Vec vb = inPoints(b, page);
                const double length = std::hypot(vb.x - va.x, vb.y - va.y);
                const auto parts = static_cast<int>(std::floor(length / step));
                const float previousPressure = withPressure ? stroke.pressure[i - 1] : 0.0f;
                for (int k = 1; k < parts; ++k) {
                    const double t = static_cast<double>(k) / static_cast<double>(parts);
                    dense.points.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
                    if (withPressure) {
                        dense.pressure.push_back(previousPressure
                                                 + (pressure - previousPressure) * static_cast<float>(t));
                    }
                }
            }
            dense.points.push_back(stroke.points[i]);
            if (withPressure) dense.pressure.push_back(pressure);
        }
        const bool untouched = std::none_of(dense.points.begin(), dense.points.end(), [&](const Point& p) {
            return distanceToPolyline(inPoints(p, page), eraser, page) <= radius;
        });
        if (untouched) {
            result.push_back(stroke); // keep the original points exactly
            continue;
        }
        Stroke piece;
        const auto flush = [&] {
            if (piece.points.size() >= 2) result.push_back(std::move(piece));
            piece = Stroke{};
        };
        for (std::size_t i = 0; i < dense.points.size(); ++i) {
            if (distanceToPolyline(inPoints(dense.points[i], page), eraser, page) <= radius) {
                flush();
                continue;
            }
            piece.points.push_back(dense.points[i]);
            if (withPressure) piece.pressure.push_back(dense.pressure[i]);
        }
        flush();
    }
    return result;
}

bool touchedBy(const Annotation& annotation, std::span<const Point> eraser, double radius, PageSize page) {
    if (eraser.empty()) return false;
    if (annotation.kind == Kind::ink) {
        for (const Stroke& stroke : annotation.strokes) {
            for (const Point& p : stroke.points) {
                if (distanceToPolyline(inPoints(p, page), eraser, page) <= radius) return true;
            }
            for (const Point& e : eraser) {
                if (distanceToPolyline(inPoints(e, page), stroke.points, page) <= radius) return true;
            }
        }
        return false;
    }
    return std::any_of(eraser.begin(), eraser.end(), [&](const Point& e) {
        return distanceTo(annotation, e, page) <= radius + static_cast<double>(annotation.width) / 2.0;
    });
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
    if (annotation.kind == Kind::ink) {
        for (const Stroke& stroke : annotation.strokes) {
            for (const Point& p : stroke.points) {
                if (pointInPolygon(p, lasso)) return true;
            }
        }
        return false;
    }
    const Rect box = bounds(annotation);
    const Point probes[] = {{box.left, box.top}, {box.right, box.top}, {box.right, box.bottom},
                            {box.left, box.bottom}, {(box.left + box.right) / 2, (box.top + box.bottom) / 2}};
    return std::any_of(std::begin(probes), std::end(probes), [&](const Point& p) { return pointInPolygon(p, lasso); });
}

bool intersects(const Annotation& annotation, const Rect& area) {
    const Rect box = bounds(annotation);
    return box.left <= area.right && box.right >= area.left && box.top <= area.bottom && box.bottom >= area.top;
}

Point translate(Annotation& annotation, double dx, double dy) {
    const Rect box = bounds(annotation);
    // Never pushes something further off the page; something already partly
    // off may still move back.
    dx = std::clamp(dx, std::min(0.0, -box.left), std::max(0.0, 1.0 - box.right));
    dy = std::clamp(dy, std::min(0.0, -box.top), std::max(0.0, 1.0 - box.bottom));
    forEachPoint(annotation, [&](Point& p) { p = {p.x + dx, p.y + dy}; });
    return {dx, dy};
}

void scale(Annotation& annotation, const Rect& from, const Rect& to) {
    const double sx = from.width() > 0 ? to.width() / from.width() : 1.0;
    const double sy = from.height() > 0 ? to.height() / from.height() : 1.0;
    forEachPoint(annotation, [&](Point& p) {
        p = clampPoint({to.left + (p.x - from.left) * sx, to.top + (p.y - from.top) * sy});
    });
}

} // namespace atlas::annotations
