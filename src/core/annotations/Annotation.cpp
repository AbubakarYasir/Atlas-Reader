#include "core/annotations/Annotation.h"

#include <algorithm>
#include <array>
#include <limits>
#include <utility>

namespace atlas::annotations {
namespace {

constexpr std::array<std::pair<Kind, const char*>, 12> kNames{{
    {Kind::ink, "ink"},
    {Kind::highlight, "highlight"},
    {Kind::underline, "underline"},
    {Kind::strikeout, "strikeout"},
    {Kind::squiggly, "squiggly"},
    {Kind::note, "note"},
    {Kind::freeText, "freeText"},
    {Kind::line, "line"},
    {Kind::arrow, "arrow"},
    {Kind::rectangle, "rectangle"},
    {Kind::ellipse, "ellipse"},
    {Kind::other, "other"},
}};

} // namespace

bool isFromPdf(const Annotation& annotation) noexcept {
    return !annotation.pdfRef.empty() || annotation.pdfIndex.has_value();
}

bool matchesPdf(const Annotation& annotation, const Annotation& pdfVersion) {
    Annotation asRead = pdfVersion;
    asRead.hidden = annotation.hidden;
    asRead.modified = annotation.modified;
    asRead.order = annotation.order;
    asRead.state = annotation.state;
    return asRead == annotation;
}

Quad quadFromRect(const Rect& rect) noexcept {
    return {{rect.left, rect.top}, {rect.right, rect.top}, {rect.right, rect.bottom}, {rect.left, rect.bottom}};
}

// An all-zero rect means "nothing" (no bounds yet).
Rect unite(const Rect& a, const Rect& b) {
    if (a == Rect{}) return b;
    if (b == Rect{}) return a;
    return Rect{std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right),
                std::max(a.bottom, b.bottom)};
}

Rect bounds(const Annotation& annotation) {
    constexpr double inf = std::numeric_limits<double>::infinity();
    Rect box{inf, inf, -inf, -inf};
    bool any = false;
    const auto add = [&](Point p) {
        box.left = std::min(box.left, p.x);
        box.top = std::min(box.top, p.y);
        box.right = std::max(box.right, p.x);
        box.bottom = std::max(box.bottom, p.y);
        any = true;
    };
    switch (annotation.kind) {
    case Kind::ink:
        for (const Stroke& stroke : annotation.strokes) {
            for (const Point& p : stroke.points) add(p);
        }
        break;
    case Kind::highlight:
    case Kind::underline:
    case Kind::strikeout:
    case Kind::squiggly:
        for (const Quad& quad : annotation.quads) {
            for (const Point& corner : {quad.topLeft, quad.topRight, quad.bottomRight, quad.bottomLeft}) add(corner);
        }
        break;
    case Kind::line:
    case Kind::arrow:
        add(annotation.from);
        add(annotation.to);
        break;
    case Kind::note:
    case Kind::freeText:
    case Kind::rectangle:
    case Kind::ellipse:
    case Kind::other:
        add({annotation.rect.left, annotation.rect.top});
        add({annotation.rect.right, annotation.rect.bottom});
        break;
    }
    return any ? box : Rect{};
}

bool isTextMarkup(Kind kind) noexcept {
    return kind == Kind::highlight || kind == Kind::underline || kind == Kind::strikeout || kind == Kind::squiggly;
}

bool isTextBox(const Annotation& a) noexcept { return a.kind == Kind::freeText && a.width > 0.0f; }

const char* shownKindName(const Annotation& a) noexcept { return isTextBox(a) ? "textbox" : kindName(a.kind); }

const char* kindName(Kind kind) noexcept {
    for (const auto& [value, name] : kNames) {
        if (value == kind) return name;
    }
    return "other";
}

bool kindFromName(const std::string& name, Kind& kind) noexcept {
    for (const auto& [value, text] : kNames) {
        if (name == text) {
            kind = value;
            return true;
        }
    }
    return false;
}

} // namespace atlas::annotations
