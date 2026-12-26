#include "core/annotations/Annotation.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iterator>
#include <limits>
#include <numbers>
#include <system_error>
#include <utility>

namespace atlas::annotations {
namespace {

constexpr std::array<std::pair<Kind, const char*>, 15> kNames{{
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
    {Kind::polygon, "polygon"},
    {Kind::polyline, "polyline"},
    {Kind::caret, "caret"},
    {Kind::other, "other"},
}};


constexpr std::array<std::pair<LineEnd, const char*>, 10> endNames{{
    {LineEnd::none, "none"},
    {LineEnd::openArrow, "openArrow"},
    {LineEnd::closedArrow, "closedArrow"},
    {LineEnd::reverseOpenArrow, "reverseOpenArrow"},
    {LineEnd::reverseClosedArrow, "reverseClosedArrow"},
    {LineEnd::butt, "butt"},
    {LineEnd::circle, "circle"},
    {LineEnd::square, "square"},
    {LineEnd::diamond, "diamond"},
    {LineEnd::slash, "slash"},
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
    case Kind::polygon:
    case Kind::polyline:
        for (const Stroke& stroke : annotation.strokes) {
            for (const Point& p : stroke.points) add(p);
        }
        break;
    case Kind::highlight:
    case Kind::underline:
    case Kind::strikeout:
    case Kind::squiggly:
    case Kind::caret:
        for (const Quad& quad : annotation.quads) {
            for (const Point& corner : {quad.topLeft, quad.topRight, quad.bottomRight, quad.bottomLeft}) add(corner);
        }
        if (annotation.kind != Kind::caret) break;
        add({annotation.rect.left, annotation.rect.top});
        add({annotation.rect.right, annotation.rect.bottom});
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
        if (annotation.turn != 0.0f) {
            const Rect& r = annotation.rect;
            for (const Point& corner : {Point{r.left, r.top}, Point{r.right, r.top}, Point{r.right, r.bottom}, Point{r.left, r.bottom}})
                add(turned(corner, middleOf(r), annotation.turn, annotation.aspect));
            break;
        }
        add({annotation.rect.left, annotation.rect.top});
        add({annotation.rect.right, annotation.rect.bottom});
        for (const Stroke& stroke : annotation.strokes) { // a callout's pointer
            for (const Point& p : stroke.points) add(p);
        }
        break;
    }
    return any ? box : Rect{};
}

bool isTextMarkup(Kind kind) noexcept {
    return kind == Kind::highlight || kind == Kind::underline || kind == Kind::strikeout || kind == Kind::squiggly;
}

bool followsWords(Kind kind) noexcept { return isTextMarkup(kind) || kind == Kind::caret; }

bool sameFamily(Kind a, Kind b) noexcept {
    const auto line = [](Kind kind) { return kind == Kind::line || kind == Kind::arrow; };
    return a == b || (isTextMarkup(a) && isTextMarkup(b)) || (line(a) && line(b));
}

bool canCloud(Kind kind) noexcept { return kind == Kind::rectangle || kind == Kind::ellipse || kind == Kind::polygon; }

bool canFill(Kind kind) noexcept { return canCloud(kind) || hasEnds(kind) || kind == Kind::freeText; }

bool canDash(Kind kind) noexcept { return canFill(kind); }

bool hasEnds(Kind kind) noexcept { return kind == Kind::line || kind == Kind::arrow || kind == Kind::polyline; }

const char* lineEndName(LineEnd end) noexcept {
    for (const auto& [value, name] : endNames) {
        if (value == end) return name;
    }
    return "none";
}

std::optional<LineEnd> lineEndFromName(std::string_view name) noexcept {
    for (const auto& [value, text] : endNames) {
        if (name == text) return value;
    }
    return std::nullopt;
}

void nameLine(Annotation& a) noexcept {
    if (a.kind != Kind::line && a.kind != Kind::arrow) return;
    a.kind = a.fromEnd == LineEnd::none && a.toEnd == LineEnd::none ? Kind::line : Kind::arrow;
}

bool validSpacing(float spacing) noexcept { return std::isfinite(spacing) && spacing >= 0.5f && spacing <= 5.0f; }

bool validIcon(std::string_view name) noexcept {
    return name.size() <= 40 && std::ranges::all_of(name, [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); });
}

std::string textLookText(const TextLook& look) {
    std::string out;
    const auto add = [&out](std::string_view word) {
        if (!out.empty()) out += ' ';
        out += word;
    };
    if (look.bold) add("bold");
    if (look.italic) add("italic");
    if (look.underline) add("underline");
    if (look.strikeout) add("strikeout");
    if (look.align == TextAlign::left) add("align=left");
    if (look.align == TextAlign::center) add("align=center");
    if (look.align == TextAlign::right) add("align=right");
    if (look.align == TextAlign::justify) add("align=justify");
    if (look.flow == TextFlow::leftToRight) add("direction=ltr");
    if (look.flow == TextFlow::rightToLeft) add("direction=rtl");
    if (look.spacing != 1.0f) {
        char text[32];
        add("spacing=" + std::string{text, std::to_chars(std::begin(text), std::end(text), look.spacing).ptr});
    }
    if (!look.icon.empty()) add("icon=" + look.icon);
    if (!look.family.empty()) add("font=" + look.family); // last: a name has spaces
    return out;
}

std::optional<TextLook> textLookFromText(std::string_view text) {
    TextLook look;
    while (!text.empty()) {
        if (text.starts_with("font=")) {
            look.family = text.substr(5);
            return look.family.empty() || look.family.size() > 100 ? std::nullopt : std::optional{look};
        }
        const std::string_view word = text.substr(0, text.find(' '));
        if (word == "bold") look.bold = true;
        else if (word == "italic") look.italic = true;
        else if (word == "underline") look.underline = true;
        else if (word == "strikeout") look.strikeout = true;
        else if (word == "align=left") look.align = TextAlign::left;
        else if (word == "align=center") look.align = TextAlign::center;
        else if (word == "align=right") look.align = TextAlign::right;
        else if (word == "align=justify") look.align = TextAlign::justify;
        else if (word == "direction=ltr") look.flow = TextFlow::leftToRight;
        else if (word == "direction=rtl") look.flow = TextFlow::rightToLeft;
        else if (word.starts_with("spacing=")) {
            const auto [end, error] = std::from_chars(word.data() + 8, word.data() + word.size(), look.spacing);
            if (error != std::errc{} || end != word.data() + word.size() || !validSpacing(look.spacing)) return std::nullopt;
        } else if (word.starts_with("icon=")) look.icon = word.substr(5);
        else return std::nullopt;
        text.remove_prefix(std::min(text.size(), word.size() + 1));
    }
    return look;
}

bool validDash(const std::vector<float>& dash) noexcept {
    return dash.size() <= 16 && std::ranges::all_of(dash, [](float v) { return std::isfinite(v) && v >= 0.01f && v <= 1000.0f; });
}

std::string dashText(const std::vector<float>& dash) {
    std::string out;
    for (const float length : dash) {
        char text[32];
        const auto end = std::to_chars(std::begin(text), std::end(text), length);
        if (!out.empty()) out += ' ';
        out.append(text, end.ptr);
    }
    return out;
}

std::optional<std::vector<float>> dashFromText(std::string_view text) {
    std::vector<float> dash;
    while (!text.empty()) {
        float length = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), length);
        if (error != std::errc{}) return std::nullopt;
        dash.push_back(length);
        text.remove_prefix(static_cast<std::size_t>(end - text.data()));
        if (text.empty()) break;
        if (text.front() != ' ' || text.size() == 1) return std::nullopt;
        text.remove_prefix(1);
    }
    if (!validDash(dash)) return std::nullopt;
    return dash;
}

bool isTextBox(const Annotation& a) noexcept { return a.kind == Kind::freeText && a.width > 0.0f; }

bool isCallout(const Annotation& a) noexcept { return a.kind == Kind::freeText && !a.strokes.empty(); }

Point pointerStart(const Rect& box, Point tip) noexcept {
    const Point middle{(box.left + box.right) / 2, (box.top + box.bottom) / 2};
    // How far out the tip is, counted in box sizes, so a wide box is left by its side as readily as a tall one.
    const double across = std::max(box.left - tip.x, tip.x - box.right) / std::max(box.width(), 1e-9);
    const double down = std::max(box.top - tip.y, tip.y - box.bottom) / std::max(box.height(), 1e-9);
    if (across > 0 && across >= down) return {tip.x < box.left ? box.left : box.right, middle.y};
    return {middle.x, tip.y < middle.y ? box.top : box.bottom};
}

Rect frameOf(const Annotation& a) { return isCallout(a) || a.turn != 0.0f ? a.rect : bounds(a); }

bool canTurn(const Annotation& a) noexcept {
    return a.kind == Kind::ink || hasEnds(a.kind) || canCloud(a.kind) || (a.kind == Kind::freeText && !isCallout(a));
}

Point middleOf(const Rect& r) noexcept { return {(r.left + r.right) / 2, (r.top + r.bottom) / 2}; }

Point turned(Point p, Point middle, double degrees, double aspect) noexcept {
    const double angle = degrees * std::numbers::pi / 180.0;
    const double x = (p.x - middle.x) * aspect; // both now in heights of the page
    const double y = p.y - middle.y;
    return {middle.x + (x * std::cos(angle) - y * std::sin(angle)) / aspect, middle.y + x * std::sin(angle) + y * std::cos(angle)};
}

Rect turnedWithin(const Rect& from, const Rect& to, double degrees, double aspect) noexcept {
    const Point was = middleOf(to);
    const Point is = turned(was, middleOf(from), degrees, aspect);
    return {to.left + is.x - was.x, to.top + is.y - was.y, to.right + is.x - was.x, to.bottom + is.y - was.y};
}

bool isArc(const Annotation& a) noexcept { return a.kind == Kind::ink && a.subject == arcSubject; }

Stroke arcBetween(Point from, Point to) {
    constexpr int parts = 24; // smooth at any zoom, as drawn lines are rounded between their points
    Stroke stroke;
    for (int i = 0; i <= parts; ++i) {
        const double angle = std::numbers::pi / 2 * i / parts;
        stroke.points.push_back({from.x + (to.x - from.x) * std::sin(angle), to.y + (from.y - to.y) * std::cos(angle)});
    }
    return stroke;
}

Rect caretOnLine(double x, double lineTop, double lineBottom, double pageWidth, double pageHeight) noexcept {
    const double tall = std::clamp(lineBottom - lineTop, 4.0, 72.0);
    const double width = std::min(0.54 * tall, pageWidth);
    const double height = std::min(0.81 * tall, pageHeight);
    const double left = std::clamp(x - width / 2, 0.0, pageWidth - width);
    const double top = std::clamp(lineBottom - 0.386 * tall, 0.0, pageHeight - height); // the tip under the letters
    return {left / pageWidth, top / pageHeight, std::min(1.0, (left + width) / pageWidth), std::min(1.0, (top + height) / pageHeight)};
}

const char* shownKindName(const Annotation& a) noexcept {
    if (isArc(a)) return "arc";
    if (isCallout(a)) return "callout";
    if (a.kind == Kind::caret) return a.quads.empty() ? "insertText" : "replaceText";
    if (a.kind == Kind::polygon && a.cloud > 0) return "cloud";
    return isTextBox(a) ? "textbox" : kindName(a.kind);
}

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
