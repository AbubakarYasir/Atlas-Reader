// N6.5: rough shapes made tidy. The hand here shakes by a known amount, from fixed seeds.

#include "core/annotations/ShapeFit.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace atlas::annotations;

constexpr PageSize a4{595, 842};
using Way = std::vector<std::pair<double, double>>; // in points

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

Annotation drawn(const Way& way, unsigned seed, double shake, double overshoot = 0) {
    std::mt19937 random{seed};
    std::uniform_real_distribution<double> off{-shake, shake};
    Annotation ink;
    ink.kind = Kind::ink;
    ink.color = 0x112233FF;
    ink.width = 2.5F;
    Stroke stroke;
    const auto add = [&](double x, double y) { stroke.points.push_back({(x + off(random)) / a4.width, (y + off(random)) / a4.height}); };
    for (std::size_t i = 0; i + 1 < way.size(); ++i) {
        const auto [x1, y1] = way[i];
        const auto [x2, y2] = way[i + 1];
        const int steps = std::max(1, static_cast<int>(std::hypot(x2 - x1, y2 - y1) / 3));
        const double end = i + 2 == way.size() ? 1 + overshoot : 1;
        for (int s = 0; s < steps; ++s) add(x1 + (x2 - x1) * end * s / steps, y1 + (y2 - y1) * end * s / steps);
    }
    add(way.back().first, way.back().second);
    ink.strokes = {stroke};
    return ink;
}

Way oval(double x, double y, double across, double down, double turns = 1.0) {
    Way way;
    for (int i = 0; i <= 60; ++i) {
        const double angle = 0.7 + i * turns * 2 * std::numbers::pi / 60;
        way.emplace_back(x + across * std::cos(angle), y + down * std::sin(angle));
    }
    return way;
}

std::string named(const std::optional<Annotation>& shape) { return shape ? kindName(shape->kind) : "nothing"; }

void check() {
    int wrong = 0;
    const auto expect = [&wrong](const char* what, const Way& way, const char* kind, double shake, std::size_t corners = 0) {
        for (unsigned seed = 1; seed <= 40; ++seed) {
            const Annotation ink = drawn(way, seed, shake);
            const auto shape = tidied(ink, a4);
            const bool right = named(shape) == kind && (corners == 0 || shape->strokes.front().points.size() == corners);
            if (!right) {
                ++wrong;
                std::cout << what << ", hand " << seed << ": " << named(shape)
                          << (shape && shape->kind == Kind::polygon ? " of " + std::to_string(shape->strokes.front().points.size()) : "") << '\n';
            } else if (shape) {
                require(shape->color == ink.color && shape->width == ink.width, "It keeps the pen's colour and width.");
            }
        }
    };
    expect("a line", {{100, 100}, {300, 180}}, "line", 1.5);
    expect("a level line", {{100, 100}, {300, 106}}, "line", 1.5);
    expect("a short line", {{100, 100}, {130, 100}}, "line", 0.8);
    expect("a rectangle", {{100, 100}, {300, 104}, {303, 220}, {98, 215}, {102, 104}}, "rectangle", 2);
    expect("a square that does not quite close", {{100, 100}, {200, 100}, {200, 200}, {100, 200}, {100, 118}}, "rectangle", 1.5);
    expect("a rectangle begun in the middle of a side", {{200, 100}, {300, 100}, {300, 220}, {100, 220}, {100, 100}, {195, 100}}, "rectangle", 1.5);
    expect("a box round one line of text", {{100, 100}, {400, 101}, {400, 122}, {100, 121}, {100, 101}}, "rectangle", 1.5);
    expect("a sloping box round one line", {{100, 100}, {400, 106}, {401, 128}, {99, 121}, {101, 101}}, "rectangle", 1.2);
    expect("a tall flat box", {{100, 100}, {118, 101}, {119, 300}, {100, 299}, {101, 102}}, "rectangle", 1.2);
    expect("a flat triangle", {{100, 140}, {300, 140}, {200, 95}, {100, 140}}, "polygon", 1.2, 3);
    expect("a flat oval", oval(300, 300, 150, 12), "ellipse", 1.2);
    expect("there and back under a line", {{100, 100}, {300, 102}, {102, 109}}, "nothing", 0.8);
    expect("a circle", oval(300, 300, 60, 60), "ellipse", 1.5);
    expect("an oval", oval(300, 300, 110, 45), "ellipse", 2);
    expect("a circle drawn a little too far", oval(300, 300, 50, 52, 1.06), "ellipse", 1.5);
    expect("a triangle", {{200, 100}, {300, 260}, {90, 250}, {200, 100}}, "polygon", 2, 3);
    expect("a diamond", {{200, 100}, {280, 200}, {200, 300}, {120, 200}, {200, 100}}, "polygon", 2, 4);
    expect("a letter", {{100, 100}, {104, 110}, {108, 100}, {112, 110}}, "nothing", 0.3);
    expect("a tick", {{100, 100}, {120, 130}, {180, 40}}, "nothing", 1);
    expect("a wave", {{100, 100}, {130, 130}, {160, 100}, {190, 130}, {220, 100}, {250, 130}}, "nothing", 1);
    expect("a scribble", {{100, 100}, {200, 110}, {100, 120}, {200, 130}, {100, 140}, {200, 150}, {100, 160}, {110, 100}}, "nothing", 1);
    require(wrong == 0, std::to_string(wrong) + " shapes were taken for something else.");

    const auto level = tidied(drawn({{100, 100}, {300, 106}}, 3, 0), a4);
    require(level && level->from.y == level->to.y, "Nearly level is level.");
    const auto circle = tidied(drawn(oval(300, 300, 60, 57), 3, 0.5), a4);
    require(circle && std::abs(circle->rect.width() * a4.width - circle->rect.height() * a4.height) < 0.01, "Nearly round is round.");
    Annotation empty;
    require(!tidied(empty, a4) && !tidied(drawn({{1, 1}, {90, 90}}, 1, 0), PageSize{0, 0}), "Nothing from nothing.");
}

} // namespace

int main() {
    try {
        check();
    } catch (const std::exception& error) {
        std::cerr << "Shape test failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cout << "Rough shapes are made tidy.\n";
    return EXIT_SUCCESS;
}
