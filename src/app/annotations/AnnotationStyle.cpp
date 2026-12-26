#include "app/annotations/AnnotationStyle.h"

#include <algorithm>
#include <cmath>

namespace atlas::app {

using namespace annotations;

namespace {

std::string utf8(const QVariant& text) {
    const QByteArray bytes = text.toString().toUtf8();
    return {bytes.constData(), static_cast<std::size_t>(bytes.size())};
}

QString alignName(TextAlign align) {
    switch (align) {
    case TextAlign::left: return QStringLiteral("left");
    case TextAlign::center: return QStringLiteral("center");
    case TextAlign::right: return QStringLiteral("right");
    case TextAlign::justify: return QStringLiteral("justify");
    case TextAlign::natural: break;
    }
    return {};
}

QString flowName(TextFlow flow) {
    return flow == TextFlow::leftToRight ? QStringLiteral("ltr") : flow == TextFlow::rightToLeft ? QStringLiteral("rtl") : QString{};
}

// A colour that is there: see-through means none.
std::optional<std::uint32_t> colorOrNone(const QVariantMap& from, const QString& key) {
    const auto color = from.value(key).value<QColor>();
    return color.isValid() ? std::optional{rgbaFromColor(color)} : std::nullopt;
}

// Foxit's own colours for each tool, so files made in both look alike. A marker
// is see-through by nature: at full opacity it would hide the words.
struct FirstLook final {
    const char* tool;
    Kind kind;
    std::uint32_t color;
    float width;
    float opacity;
    float fontSize;
};
constexpr std::uint32_t red = 0xFF0000FF;
constexpr std::uint32_t yellow = 0xFFED00FF;
constexpr std::uint32_t green = 0x33CC00FF;
constexpr FirstLook firstLooks[] = {
    {"pencil", Kind::ink, red, 1.5f, 1, 0},          {"marker", Kind::ink, yellow, 12, 0.6f, 0},
    {"highlight", Kind::highlight, yellow, 1, 1, 0}, {"underline", Kind::underline, green, 1, 1, 0},
    {"strikeout", Kind::strikeout, red, 1, 1, 0},    {"squiggly", Kind::squiggly, green, 1, 1, 0},
    {"areaHighlight", Kind::highlight, yellow, 1, 1, 0},
    {"replaceText", Kind::caret, red, 1, 1, 0},      {"insertText", Kind::caret, 0xEC5EC1FF, 1, 1, 0},
    {"line", Kind::line, red, 1.5f, 1, 0},           {"arrow", Kind::arrow, red, 1.5f, 1, 0},
    {"rectangle", Kind::rectangle, red, 1.5f, 1, 0}, {"ellipse", Kind::ellipse, red, 1.5f, 1, 0},
    {"polygon", Kind::polygon, red, 1.5f, 1, 0},     {"polyline", Kind::polyline, red, 1.5f, 1, 0},
    {"arc", Kind::ink, red, 1.5f, 1, 0},
    {"cloud", Kind::polygon, red, 1.5f, 1, 0},       {"note", Kind::note, yellow, 1, 1, 0},
    {"typewriter", Kind::freeText, 0x0000FFFF, 0, 1, 9},
    {"textbox", Kind::freeText, 0x000000FF, 1, 1, 12},
    {"callout", Kind::freeText, 0x000000FF, 1, 1, 12},
};

} // namespace

std::optional<Annotation> firstLookOf(const QString& tool) {
    const auto* found = std::ranges::find_if(firstLooks, [&tool](const FirstLook& one) { return tool == QLatin1String(one.tool); });
    if (found == std::end(firstLooks)) return std::nullopt;
    Annotation a;
    a.id = found->tool;
    a.kind = found->kind;
    a.color = found->color;
    a.width = found->width;
    a.opacity = found->opacity;
    a.fontSize = found->fontSize;
    if (tool == QStringLiteral("arrow")) a.toEnd = LineEnd::openArrow;
    if (tool == QStringLiteral("cloud")) a.cloud = 1;
    if (tool == QStringLiteral("note")) a.text.icon = "Note";
    if (tool == QStringLiteral("callout")) {
        a.strokes = {Stroke{{{0, 0}, {0, 0}}, {}}};
        a.fromEnd = LineEnd::openArrow;
    }
    return a;
}

QColor colorFromRgba(std::uint32_t rgba) {
    if (rgba == 0) return Qt::transparent;
    return QColor{static_cast<int>(rgba >> 24 & 0xFFu), static_cast<int>(rgba >> 16 & 0xFFu), static_cast<int>(rgba >> 8 & 0xFFu)};
}

std::uint32_t rgbaFromColor(const QColor& color) {
    if (color.alpha() == 0) return 0;
    return static_cast<std::uint32_t>(color.red()) << 24 | static_cast<std::uint32_t>(color.green()) << 16
           | static_cast<std::uint32_t>(color.blue()) << 8 | 0xFFu;
}

QVariantMap styleOf(const Annotation& a) {
    QVariantMap style{{QStringLiteral("color"), colorFromRgba(a.color)},
                      {QStringLiteral("opacity"), static_cast<double>(a.opacity)},
                      {QStringLiteral("width"), static_cast<double>(a.width)},
                      {QStringLiteral("fontSize"), static_cast<double>(a.fontSize)}};
    if (canFill(a.kind)) style.insert(QStringLiteral("fill"), colorFromRgba(a.fill));
    if (canDash(a.kind) && (a.kind != Kind::freeText || isTextBox(a)))
        style.insert(QStringLiteral("dash"), QString::fromStdString(dashText(a.dash)));
    if (canCloud(a.kind)) style.insert(QStringLiteral("cloud"), static_cast<double>(a.cloud));
    if (hasEnds(a.kind) || isCallout(a)) style.insert(QStringLiteral("fromEnd"), QString::fromLatin1(lineEndName(a.fromEnd)));
    if (hasEnds(a.kind)) style.insert(QStringLiteral("toEnd"), QString::fromLatin1(lineEndName(a.toEnd)));
    if (a.kind == Kind::note) style.insert(QStringLiteral("icon"), a.text.icon.empty() ? QStringLiteral("Note") : QString::fromStdString(a.text.icon));
    if (a.kind == Kind::freeText) {
        if (isTextBox(a)) style.insert(QStringLiteral("frame"), colorFromRgba(a.frame));
        style.insert(QStringLiteral("family"), QString::fromStdString(a.text.family));
        style.insert(QStringLiteral("bold"), a.text.bold);
        style.insert(QStringLiteral("italic"), a.text.italic);
        style.insert(QStringLiteral("underline"), a.text.underline);
        style.insert(QStringLiteral("strikeout"), a.text.strikeout);
        style.insert(QStringLiteral("align"), alignName(a.text.align));
        style.insert(QStringLiteral("direction"), flowName(a.text.flow));
        style.insert(QStringLiteral("spacing"), std::round(a.text.spacing * 100.0) / 100.0);
    }
    return style;
}

TextLook textLookFrom(TextLook look, const QVariantMap& changes) {
    const auto flag = [&changes](const char* key, bool& value) {
        if (const QVariant found = changes.value(QLatin1String(key)); found.isValid()) value = found.toBool();
    };
    flag("bold", look.bold);
    flag("italic", look.italic);
    flag("underline", look.underline);
    flag("strikeout", look.strikeout);
    if (changes.contains(QStringLiteral("family"))) look.family = utf8(changes.value(QStringLiteral("family")).toString().left(60));
    if (changes.contains(QStringLiteral("align"))) {
        const QString name = changes.value(QStringLiteral("align")).toString();
        for (const TextAlign align : {TextAlign::natural, TextAlign::left, TextAlign::center, TextAlign::right, TextAlign::justify}) {
            if (alignName(align) == name) look.align = align;
        }
    }
    if (changes.contains(QStringLiteral("direction"))) {
        const QString name = changes.value(QStringLiteral("direction")).toString();
        for (const TextFlow flow : {TextFlow::natural, TextFlow::leftToRight, TextFlow::rightToLeft}) if (flowName(flow) == name) look.flow = flow;
    }
    if (const float spacing = changes.value(QStringLiteral("spacing")).toFloat(); validSpacing(spacing)) look.spacing = spacing;
    return look;
}

Style styleFrom(const QVariantMap& changes) {
    Style style;
    if (const auto color = colorOrNone(changes, QStringLiteral("color")); color && *color != 0) style.color = color;
    if (changes.contains(QStringLiteral("opacity"))) style.opacity = changes.value(QStringLiteral("opacity")).toFloat();
    if (changes.contains(QStringLiteral("width"))) style.width = changes.value(QStringLiteral("width")).toFloat();
    style.fill = colorOrNone(changes, QStringLiteral("fill"));
    style.frame = colorOrNone(changes, QStringLiteral("frame"));
    if (changes.contains(QStringLiteral("dash"))) style.dash = dashFromText(utf8(changes.value(QStringLiteral("dash"))));
    if (changes.contains(QStringLiteral("cloud"))) style.cloud = changes.value(QStringLiteral("cloud")).toFloat();
    if (changes.contains(QStringLiteral("fromEnd"))) style.fromEnd = lineEndFromName(utf8(changes.value(QStringLiteral("fromEnd"))));
    if (const std::string icon = utf8(changes.value(QStringLiteral("icon"))); !icon.empty() && validIcon(icon)) style.icon = icon;
    if (changes.contains(QStringLiteral("toEnd"))) style.toEnd = lineEndFromName(utf8(changes.value(QStringLiteral("toEnd"))));
    return style;
}

void applyStyle(Annotation& a, const QVariantMap& style) {
    const Style wanted = styleFrom(style);
    if (wanted.color) a.color = *wanted.color;
    if (wanted.opacity) a.opacity = *wanted.opacity;
    if (wanted.width) a.width = *wanted.width;
    if (wanted.fill && canFill(a.kind)) a.fill = *wanted.fill;
    if (wanted.dash && canDash(a.kind)) a.dash = *wanted.dash;
    if (wanted.cloud && canCloud(a.kind)) a.cloud = std::clamp(*wanted.cloud, 0.0f, 4.0f);
    if (hasEnds(a.kind) || isCallout(a)) a.fromEnd = wanted.fromEnd.value_or(a.fromEnd);
    if (hasEnds(a.kind)) a.toEnd = wanted.toEnd.value_or(a.toEnd);
    nameLine(a);
    if (wanted.icon && a.kind == Kind::note) a.text.icon = *wanted.icon;
    if (a.kind != Kind::freeText) return;
    if (wanted.frame) a.frame = *wanted.frame;
    a.text = textLookFrom(a.text, style);
}

} // namespace atlas::app
