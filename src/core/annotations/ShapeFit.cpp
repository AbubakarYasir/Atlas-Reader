#include "core/annotations/ShapeFit.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

namespace atlas::annotations {
namespace {

struct Vec final {
    double x{};
    double y{};
};
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y}; }
double length(Vec v) { return std::hypot(v.x, v.y); }
double degrees(double radians) { return radians * 180.0 / std::numbers::pi; }

double distance(Vec p, Vec a, Vec b) {
    const Vec along = b - a;
    const double square = along.x * along.x + along.y * along.y;
    const double t = square > 0 ? std::clamp(((p.x - a.x) * along.x + (p.y - a.y) * along.y) / square, 0.0, 1.0) : 0.0;
    return length(p - Vec{a.x + along.x * t, a.y + along.y * t});
}

// The points a line through them cannot do without, for what lies further off than `off`.
void corners(const std::vector<Vec>& points, std::size_t first, std::size_t last, double off, std::vector<std::size_t>& out) {
    double most = off;
    std::size_t at = 0;
    for (std::size_t i = first + 1; i < last; ++i) {
        if (const double d = distance(points[i], points[first], points[last]); d > most) {
            most = d;
            at = i;
        }
    }
    if (at == 0) return;
    corners(points, first, at, off, out);
    out.push_back(at);
    corners(points, at, last, off, out);
}

// How sharply the way turns at `b`, 0 for straight on.
double turnAt(Vec a, Vec b, Vec c) {
    const Vec in = b - a;
    const Vec out = c - b;
    return std::abs(degrees(std::atan2(in.x * out.y - in.y * out.x, in.x * out.x + in.y * out.y)));
}

// How far from level or upright, 0 to 45.
double slant(Vec a, Vec b) {
    const double angle = std::abs(degrees(std::atan2(b.y - a.y, b.x - a.x)));
    const double past = std::fmod(angle, 90.0);
    return std::min(past, 90.0 - past);
}

struct Judged final {
    std::vector<Vec> marks; // its corners
    double fromSides{1};    // how far off the straight lines between them, as a share of its size
    double fromOval{1};     // and off an oval
};

// `points` go once round. A corner lies further than `cut` of the size off the line past it, and
// `apart` of the size from the next.
Judged judge(const std::vector<Vec>& points, double cut, double apart) {
    Vec least = points.front();
    Vec most = points.front();
    for (const Vec& p : points) {
        least = {std::min(least.x, p.x), std::min(least.y, p.y)};
        most = {std::max(most.x, p.x), std::max(most.y, p.y)};
    }
    const double wide = most.x - least.x;
    const double tall = most.y - least.y;
    const double across = std::hypot(wide, tall);
    const Vec from = points.front();
    std::vector<Vec> ring = points;
    if (length(points.back() - from) > across * 0.02) ring.push_back(from);
    // From the point furthest from the beginning both ways, so that a corner cannot hide in a cut.
    std::size_t half = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        if (length(ring[i] - from) > length(ring[half] - from)) half = i;
    }
    std::vector<std::size_t> found{0};
    corners(ring, 0, half, across * cut, found);
    found.push_back(half);
    corners(ring, half, ring.size() - 1, across * cut, found);

    Judged out;
    std::vector<Vec>& marks = out.marks;
    for (const std::size_t i : found) marks.push_back(ring[i]);
    // A corner is where the way really turns, and two close together are one.
    for (bool again = true; again && marks.size() > 2;) {
        again = false;
        for (std::size_t i = 0; i < marks.size(); ++i) {
            const Vec before = marks[(i + marks.size() - 1) % marks.size()];
            const Vec after = marks[(i + 1) % marks.size()];
            if (turnAt(before, marks[i], after) > 25 && length(after - marks[i]) > across * apart) continue;
            marks.erase(marks.begin() + static_cast<std::ptrdiff_t>(i));
            again = true;
            break;
        }
    }
    const double share = static_cast<double>(points.size()) * across;
    if (marks.size() >= 3) {
        double off = 0;
        for (const Vec& p : points) {
            double nearest = across;
            for (std::size_t i = 0; i < marks.size(); ++i) nearest = std::min(nearest, distance(p, marks[i], marks[(i + 1) % marks.size()]));
            off += nearest;
        }
        out.fromSides = off / share;
    }
    const Vec middle{(least.x + most.x) / 2, (least.y + most.y) / 2};
    double off = 0;
    for (const Vec& p : points) off += std::abs(std::hypot((p.x - middle.x) / (wide / 2), (p.y - middle.y) / (tall / 2)) - 1) * std::min(wide, tall) / 2;
    out.fromOval = off / share;
    return out;
}

} // namespace

std::optional<Annotation> tidied(const Annotation& ink, PageSize page) {
    if (ink.kind != Kind::ink || ink.strokes.empty() || !isUsable(page)) return std::nullopt;
    std::vector<Vec> points;
    for (const Point& p : ink.strokes.back().points) points.push_back({p.x * page.width, p.y * page.height});
    if (points.size() < 2) return std::nullopt;
    double way = 0;
    Vec least = points.front();
    Vec most = points.front();
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (i > 0) way += length(points[i] - points[i - 1]);
        least = {std::min(least.x, points[i].x), std::min(least.y, points[i].y)};
        most = {std::max(most.x, points[i].x), std::max(most.y, points[i].y)};
    }
    const double wide = most.x - least.x;
    const double tall = most.y - least.y;
    const double across = std::hypot(wide, tall);
    if (across < 18) return std::nullopt; // a quarter of an inch: a letter, not a shape

    Annotation shape = ink;
    shape.strokes.clear();
    const auto fraction = [&page](Vec v) { return Point{std::clamp(v.x / page.width, 0.0, 1.0), std::clamp(v.y / page.height, 0.0, 1.0)}; };

    const Vec from = points.front();
    Vec to = points.back();
    double bend = 0;
    for (const Vec& p : points) bend = std::max(bend, distance(p, from, to));
    if (bend <= std::max(3.0, across * 0.06) && way <= length(to - from) * 1.15) {
        // Nearly level or upright is meant to be so.
        if (slant(from, to) < 4) (std::abs(to.x - from.x) > std::abs(to.y - from.y) ? to.y : to.x) = std::abs(to.x - from.x) > std::abs(to.y - from.y) ? from.y : from.x;
        shape.kind = Kind::line;
        shape.from = fraction(from);
        shape.to = fraction(to);
        return shape;
    }

    // The others come back to where they began, once round.
    const double gap = length(to - from);
    if (gap > across * 0.3 || way < across * 1.6 || way > across * 4.2 || std::min(wide, tall) < 8) return std::nullopt;

    const Vec middle{(least.x + most.x) / 2, (least.y + most.y) / 2};
    const Rect box{fraction(least).x, fraction(least).y, fraction(most).x, fraction(most).y};
    // A box round one line of text is so flat that its corners do not stand out: it is judged
    // drawn out to a square.
    const double flat = std::min(wide, tall) / std::max(wide, tall);
    if (flat < 0.35) {
        std::vector<Vec> drawnOut = points;
        for (Vec& p : drawnOut) (wide > tall ? p.y : p.x) /= flat;
        const Judged seen = judge(drawnOut, 0.14, 0.25);
        if (seen.fromOval <= seen.fromSides && seen.fromOval < 0.06) {
            shape.kind = Kind::ellipse;
            shape.rect = box;
            return shape;
        }
        const Vec centre{wide > tall ? middle.x : middle.x / flat, wide > tall ? middle.y / flat : middle.y};
        bool quarters[4]{}; // a corner in each
        for (const Vec& m : seen.marks) quarters[(m.x > centre.x ? 1 : 0) + (m.y > centre.y ? 2 : 0)] = true;
        if (seen.marks.size() == 4 && seen.fromSides < 0.08 && std::ranges::all_of(quarters, [](bool there) { return there; })) {
            shape.kind = Kind::rectangle;
            shape.rect = box;
            return shape;
        }
        if (seen.marks.size() != 3 || seen.fromSides >= 0.05 || std::min(wide, tall) < 12) return std::nullopt;
        shape.kind = Kind::polygon;
        Stroke outline;
        for (Vec m : seen.marks) {
            (wide > tall ? m.y : m.x) *= flat;
            outline.points.push_back(fraction(m));
        }
        shape.strokes = {std::move(outline)};
        return shape;
    }

    const auto [marks, fromSides, fromOval] = judge(points, 0.07, 0.12);
    constexpr double rough = 0.045; // of the size: how far off a hand may be
    if (fromOval <= fromSides && fromOval < rough) {
        shape.kind = Kind::ellipse;
        shape.rect = box;
        // Nearly as wide as high is meant to be a circle.
        if (std::abs(wide - tall) < 0.12 * std::max(wide, tall)) {
            const double half = (wide + tall) / 4;
            shape.rect = {fraction({middle.x - half, 0}).x, fraction({0, middle.y - half}).y, fraction({middle.x + half, 0}).x, fraction({0, middle.y + half}).y};
        }
        return shape;
    }
    if (marks.size() < 3 || marks.size() > 6 || fromSides >= rough) return std::nullopt;
    bool upright = marks.size() == 4;
    for (std::size_t i = 0; i < marks.size() && upright; ++i) upright = slant(marks[i], marks[(i + 1) % marks.size()]) < 14;
    if (upright) {
        // Through the middle of each side rather than its furthest shake.
        std::vector<double> xs;
        std::vector<double> ys;
        for (const Vec& m : marks) {
            xs.push_back(m.x);
            ys.push_back(m.y);
        }
        std::ranges::sort(xs);
        std::ranges::sort(ys);
        const Vec low{(xs[0] + xs[1]) / 2, (ys[0] + ys[1]) / 2};
        const Vec high{(xs[2] + xs[3]) / 2, (ys[2] + ys[3]) / 2};
        shape.kind = Kind::rectangle;
        shape.rect = {fraction(low).x, fraction(low).y, fraction(high).x, fraction(high).y};
        return shape;
    }
    shape.kind = Kind::polygon;
    Stroke outline;
    for (const Vec& m : marks) outline.points.push_back(fraction(m));
    shape.strokes = {std::move(outline)};
    return shape;
}

} // namespace atlas::annotations
