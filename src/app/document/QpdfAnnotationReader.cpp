#include "app/document/QpdfAnnotationReader.h"

#include "app/document/QpdfJson.h"
#include "core/annotations/AnnotationEditor.h"
#include "core/annotations/PageGeometry.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTimeZone>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <unordered_set>
#include <utility>

namespace atlas::app {
namespace {

using namespace annotations;
using qpdfjson::inherited;
using qpdfjson::isRef;
using qpdfjson::textString;
using qpdfjson::Objects;

// Annotation flags (ISO 32000-1, table 165).
constexpr int flagHidden = 1 << 1;
constexpr int flagNoView = 1 << 5;
constexpr int flagReadOnly = 1 << 6;
constexpr int flagLocked = 1 << 7;

std::string utf8(const QString& text) {
    const QByteArray bytes = text.toUtf8();
    return {bytes.constData(), static_cast<std::size_t>(bytes.size())};
}

// qpdf writes text strings as "u:..." and other strings as "b:<hex>".
std::optional<std::vector<double>> numbers(const QJsonValue& value) {
    if (!value.isArray()) return std::nullopt;
    const QJsonArray array = value.toArray();
    std::vector<double> out;
    out.reserve(static_cast<std::size_t>(array.size()));
    for (const auto& item : array) {
        if (!item.isDouble() || !std::isfinite(item.toDouble())) return std::nullopt;
        out.push_back(item.toDouble());
    }
    return out;
}

std::uint32_t channel(double value) {
    return static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
}

// Gray, RGB or CMYK numbers as 0xRRGGBBFF; nothing for "no colour".
std::optional<std::uint32_t> colorFrom(const std::vector<double>& c) {
    double r = 0;
    double g = 0;
    double b = 0;
    if (c.size() == 1) r = g = b = c[0];
    else if (c.size() == 3) {
        r = c[0];
        g = c[1];
        b = c[2];
    } else if (c.size() == 4) {
        r = 1.0 - std::min(1.0, c[0] + c[3]);
        g = 1.0 - std::min(1.0, c[1] + c[3]);
        b = 1.0 - std::min(1.0, c[2] + c[3]);
    } else return std::nullopt;
    return channel(r) << 24 | channel(g) << 16 | channel(b) << 8 | 0xFFu;
}

LineEnd lineEnd(const QJsonValue& name) {
    const QString end = name.toString();
    if (end == QStringLiteral("/OpenArrow")) return LineEnd::openArrow;
    if (end == QStringLiteral("/ClosedArrow")) return LineEnd::closedArrow;
    if (end == QStringLiteral("/ROpenArrow")) return LineEnd::reverseOpenArrow;
    if (end == QStringLiteral("/RClosedArrow")) return LineEnd::reverseClosedArrow;
    if (end == QStringLiteral("/Butt")) return LineEnd::butt;
    if (end == QStringLiteral("/Circle")) return LineEnd::circle;
    if (end == QStringLiteral("/Square")) return LineEnd::square;
    if (end == QStringLiteral("/Diamond")) return LineEnd::diamond;
    if (end == QStringLiteral("/Slash")) return LineEnd::slash;
    return LineEnd::none; // the standard says so for a name it does not know
}

struct TextStyle final {
    std::uint32_t color{0x000000FFu};
    std::uint32_t frame{0};
    float size{12.0f};
};

// The default appearance string, e.g. "0 0 1 rg /Helv 12 Tf".
std::optional<TextStyle> textStyle(const QString& appearance) {
    TextStyle style;
    std::vector<double> operands;
    bool sized = false;
    static const QRegularExpression space{QStringLiteral("\\s+")};
    for (const QString& token : appearance.split(space, Qt::SkipEmptyParts)) {
        bool isNumber = false;
        const double number = token.toDouble(&isNumber);
        if (isNumber) {
            operands.push_back(number);
            continue;
        }
        if (token.startsWith(u'/')) continue;
        if (token == QStringLiteral("Tf") && !operands.empty()) {
            style.size = static_cast<float>(operands.back());
            sized = true;
        } else if (token == QStringLiteral("g") || token == QStringLiteral("rg") || token == QStringLiteral("k")) {
            if (const auto color = colorFrom(operands)) style.color = *color;
        } else if (token == QStringLiteral("G") || token == QStringLiteral("RG") || token == QStringLiteral("K")) {
            style.frame = colorFrom(operands).value_or(0);
        }
        operands.clear();
    }
    if (!sized || !(style.size >= 1.0f)) return std::nullopt; // size 0 means "fit the box"
    return style;
}

class PageReader final {
public:
    PageReader(const Objects& objects, std::uint32_t page, PageFrame frame)
        : objects_{objects}, page_{page}, frame_{frame} {}

    std::optional<Annotation> read(const QJsonValue& entry, std::uint32_t index) const {
        const QJsonObject dict = objects_.resolve(entry).toObject();
        const QString subtype = dict.value(QStringLiteral("/Subtype")).toString();
        if (subtype.isEmpty() || subtype == QStringLiteral("/Link") || subtype == QStringLiteral("/Widget")
            || subtype == QStringLiteral("/Popup")) {
            return std::nullopt;
        }
        if (isReviewMark(dict)) return std::nullopt; // no comment of its own
        Annotation a;
        a.page = page_;
        a.order = index;
        a.state = StorageState::embedded;
        if (isRef(entry)) a.pdfRef = utf8(entry.toString());
        else a.pdfIndex = index;
        a.pdfName = utf8(textString(value(dict, "/NM")));
        a.contents = utf8(textString(value(dict, "/Contents")));
        a.author = utf8(textString(value(dict, "/T")));
        a.subject = utf8(textString(value(dict, "/Subj")));
        a.created = QpdfAnnotationReader::isoDate(textString(value(dict, "/CreationDate")));
        a.modified = QpdfAnnotationReader::isoDate(textString(value(dict, "/M")));
        const int flags = value(dict, "/F").toInt(0);
        a.hiddenInPdf = (flags & (flagHidden | flagNoView)) != 0;
        a.hidden = a.hiddenInPdf;
        a.opacity = static_cast<float>(std::clamp(value(dict, "/CA").toDouble(1.0), 0.0, 1.0));
        a.width = static_cast<float>(std::clamp(borderWidth(dict), 0.0, 144.0));
        const auto color = colorFrom(numbers(value(dict, "/C")).value_or(std::vector<double>{}));
        a.color = color.value_or(0x000000FFu);

        bool complete = shape(dict, subtype, a);
        if (canFill(a.kind)) {
            const char* key = a.kind == Kind::freeText ? "/C" : "/IC"; // for typed words /C is the paper
            a.fill = colorFrom(numbers(value(dict, key)).value_or(std::vector<double>{})).value_or(0);
        }
        if (canCloud(a.kind)) a.cloud = cloud(dict);
        a.locked = (flags & flagLocked) != 0;
        if (canDash(a.kind)) a.dash = dashes(dict).value_or(std::vector<float>{});
        // PDFium also makes no drawing for lines and typed words that come without one.
        if (hasEnds(a.kind) || a.kind == Kind::polygon || a.kind == Kind::freeText || a.kind == Kind::caret) a.notDrawn = true;
        if (!value(dict, "/AP").toObject().isEmpty()) a.notDrawn = false;
        // Without a colour there is nothing for Atlas to draw; notes and text have defaults.
        if (!color && a.kind != Kind::note && a.kind != Kind::freeText) complete = false;
        // A reply, unless /RT says the two are one group.
        const QJsonValue answers = dict.value(QStringLiteral("/IRT"));
        const bool reply = a.kind == Kind::note && isRef(answers)
                           && value(dict, "/RT").toString(QStringLiteral("/R")) == QStringLiteral("/R");
        const bool grouped = isRef(answers) && value(dict, "/RT").toString() == QStringLiteral("/Group");
        if (reply) a.replyTo = utf8(answers.toString());
        if (grouped) a.group = utf8(answers.toString());
        a.editable = complete && (reply || grouped || !dict.contains(QStringLiteral("/IRT"))) && !hasUnknownLook(dict)
                     && (flags & flagReadOnly) == 0;

        a.id = "check"; // validate() wants one; the caller gives the real ID
        const bool tooLong = a.contents.size() > AnnotationEditor::maxContentsBytes;
        if (tooLong) { // its beginning is shown; the whole of it stays in the PDF, untouched
            constexpr std::string_view more = "\u2026";
            std::size_t end = AnnotationEditor::maxContentsBytes - more.size();
            while (end > 0 && (static_cast<unsigned char>(a.contents[end]) & 0xC0) == 0x80) --end;
            a.contents.resize(end);
            a.contents += more;
        }
        if (tooLong || a.kind == Kind::other || !validate(a).empty()) {
            // Not a shape Atlas can hold: a read-only place on the page.
            a.kind = Kind::other;
            a.notDrawn = false; // Atlas has nothing to draw it with
            a.editable = false;
            a.replyTo.clear();
            a.strokes.clear();
            a.quads.clear();
            a.from = a.to = {};
            a.fill = a.frame = 0;
            a.dash.clear();
            a.cloud = 0;
            a.fromEnd = a.toEnd = LineEnd::none;
            a.text = {};
            a.fontSize = 12.0f;
            a.rect = onPageRect(dict);
        }
        a.id.clear();
        return a;
    }

    // "Accepted" or a checkmark: a note nobody sees that answers the comment (ISO 32000-1, 12.5.6.3).
    [[nodiscard]] static bool isReviewMark(const QJsonObject& dict) {
        return dict.contains(QStringLiteral("/IRT")) && dict.contains(QStringLiteral("/StateModel"));
    }
    [[nodiscard]] std::optional<PdfReviewMark> reviewMark(const QJsonValue& entry) const {
        const QJsonObject dict = objects_.resolve(entry).toObject();
        const QJsonValue about = dict.value(QStringLiteral("/IRT"));
        if (!isReviewMark(dict) || !isRef(about)) return std::nullopt;
        const auto word = [&](const char* key) {
            const QJsonValue found = value(dict, key);
            const QString text = found.toString();
            return (text.startsWith(u'/') ? text.mid(1) : textString(found)).toLower();
        };
        const QString model = word("/StateModel");
        if (model != QStringLiteral("review") && model != QStringLiteral("marked")) return std::nullopt; // a program's own bookkeeping
        std::string date = QpdfAnnotationReader::isoDate(textString(value(dict, "/M")));
        if (date.empty()) date = QpdfAnnotationReader::isoDate(textString(value(dict, "/CreationDate")));
        return PdfReviewMark{isRef(entry) ? utf8(entry.toString()) : std::string{}, utf8(about.toString()), model == QStringLiteral("marked"),
                             utf8(word("/State")), utf8(textString(value(dict, "/T"))), std::move(date)};
    }

    // The keys of a look Atlas does not draw, with nothing left to look up; empty for any other.
    [[nodiscard]] QJsonObject unknownLook(const QJsonValue& entry) const {
        const QJsonObject dict = objects_.resolve(entry).toObject();
        QJsonObject look;
        if (!hasUnknownLook(dict)) return look;
        for (const char* key : unknownLookKeys) {
            if (const QJsonValue found = whole(value(dict, key)); !found.isNull() && !found.isUndefined()) look.insert(QLatin1String(key), found);
        }
        return look;
    }

private:
    [[nodiscard]] QJsonValue whole(const QJsonValue& given, int depth = 0) const {
        const QJsonValue found = objects_.resolve(given);
        if (depth > 3) return QJsonValue::Null;
        if (found.isArray()) {
            QJsonArray out;
            for (const auto& item : found.toArray()) out.append(whole(item, depth + 1));
            return out;
        }
        if (found.isObject()) {
            QJsonObject out;
            const QJsonObject from = found.toObject();
            for (auto item = from.begin(); item != from.end(); ++item) out.insert(item.key(), whole(item.value(), depth + 1));
            return out;
        }
        return found;
    }

    [[nodiscard]] QJsonValue value(const QJsonObject& dict, const char* key) const {
        return objects_.resolve(dict.value(QLatin1String(key)));
    }

    [[nodiscard]] Rect rectOf(const QJsonObject& dict) const {
        const auto r = numbers(value(dict, "/Rect"));
        if (!r || r->size() != 4) return {};
        return frame_.fromPdf(PdfRect{std::min((*r)[0], (*r)[2]), std::min((*r)[1], (*r)[3]),
                                      std::max((*r)[0], (*r)[2]), std::max((*r)[1], (*r)[3])});
    }

    // A place on the page for one Atlas only lists: never empty, never outside.
    [[nodiscard]] Rect onPageRect(const QJsonObject& dict) const {
        constexpr double least = 0.005;
        Rect r = rectOf(dict);
        const auto fit = [](double& low, double& high) {
            low = std::clamp(low, 0.0, 1.0 - least);
            high = std::clamp(high, low + least, 1.0);
        };
        fit(r.left, r.right);
        fit(r.top, r.bottom);
        return r;
    }

    [[nodiscard]] double borderWidth(const QJsonObject& dict) const {
        const QJsonObject style = value(dict, "/BS").toObject();
        if (style.contains(QStringLiteral("/W"))) return objects_.resolve(style.value(QStringLiteral("/W"))).toDouble(1.0);
        const auto border = value(dict, "/Border").toArray();
        return border.size() >= 3 ? border.at(2).toDouble(1.0) : 1.0;
    }

    // The lengths of a broken line, none for an unbroken one; nothing when Atlas
    // cannot draw it like that.
    [[nodiscard]] std::optional<std::vector<float>> dashes(const QJsonObject& dict) const {
        const QJsonObject style = value(dict, "/BS").toObject();
        const QJsonArray border = value(dict, "/Border").toArray();
        QJsonValue lengths;
        if (!style.isEmpty()) {
            if (style.value(QStringLiteral("/S")).toString() != QStringLiteral("/D")) return std::vector<float>{};
            if (!style.contains(QStringLiteral("/D"))) return std::vector<float>{3.0f}; // the standard's own
            lengths = objects_.resolve(style.value(QStringLiteral("/D")));
        } else if (border.size() > 3) lengths = objects_.resolve(border.at(3));
        else return std::vector<float>{};
        const auto read = numbers(lengths);
        if (!read) return std::nullopt;
        std::vector<float> dash;
        for (const double length : *read) dash.push_back(static_cast<float>(length));
        if (!validDash(dash)) return std::nullopt;
        return dash;
    }

    [[nodiscard]] float cloud(const QJsonObject& dict) const {
        const QJsonObject effect = value(dict, "/BE").toObject();
        if (objects_.resolve(effect.value(QStringLiteral("/S"))).toString() != QStringLiteral("/C")) return 0;
        const double size = objects_.resolve(effect.value(QStringLiteral("/I"))).toDouble(1.0);
        return static_cast<float>(size > 0 ? std::min(size, 4.0) : 1.0);
    }

    // One Atlas turned. Moved by another program it moves along; made another size there, its
    // own numbers no longer hold and it is what its /Rect says.
    void readTurn(const QJsonObject& dict, Annotation& a) const {
        const auto own = numbers(value(dict, "/AtlasTurned"));
        const auto r = numbers(value(dict, "/Rect")).value_or(std::vector<double>{});
        if (!own || own->size() != 9 || r.size() != 4) return;
        const auto& n = *own;
        const double dx = std::min(r[0], r[2]) - n[5];
        const double dy = std::min(r[1], r[3]) - n[6];
        constexpr double same = 0.05;
        if (!(n[0] > 0 && n[0] < 360) || std::abs(std::max(r[0], r[2]) - n[7] - dx) > same || std::abs(std::max(r[1], r[3]) - n[8] - dy) > same) return;
        a.rect = frame_.fromPdf(PdfRect{n[1] + dx, n[2] + dy, n[3] + dx, n[4] + dy});
        a.turn = static_cast<float>(n[0]);
        a.aspect = static_cast<float>(frame_.displayedWidth() / frame_.displayedHeight());
    }

    // The rectangle with /RD taken off: where the shape or the words are.
    [[nodiscard]] Rect innerRect(const QJsonObject& dict) const {
        const auto inset = numbers(value(dict, "/RD"));
        const auto r = numbers(value(dict, "/Rect")).value_or(std::vector<double>{});
        if (!inset || inset->size() != 4 || r.size() != 4) return rectOf(dict);
        return frame_.fromPdf(PdfRect{std::min(r[0], r[2]) + (*inset)[0], std::min(r[1], r[3]) + (*inset)[1],
                                      std::max(r[0], r[2]) - (*inset)[2], std::max(r[1], r[3]) - (*inset)[3]});
    }

    // The look of typed words: Atlas's own note of it, or what the default style says.
    [[nodiscard]] TextLook textLook(const QJsonObject& dict, const std::string& words) const {
        if (const QString own = textString(value(dict, "/AtlasTextLook")); !own.isEmpty()) {
            if (auto look = textLookFromText(utf8(own))) return *look;
        }
        TextLook look;
        const int side = value(dict, "/Q").toInt();
        const bool rightToLeft = QString::fromStdString(words).isRightToLeft();
        if (side == 1) look.align = TextAlign::center;
        else if (side == 2 && !rightToLeft) look.align = TextAlign::right;
        else if (side == 0 && rightToLeft) look.align = TextAlign::left;
        const QString style = textString(value(dict, "/DS")).toLower();
        look.bold = style.contains(QStringLiteral("bold"));
        look.italic = style.contains(QStringLiteral("italic"));
        look.underline = style.contains(QStringLiteral("underline"));
        look.strikeout = style.contains(QStringLiteral("line-through"));
        return look;
    }

    bool vertices(const QJsonObject& dict, Kind kind, Annotation& a) const {
        a.kind = kind;
        const auto xy = numbers(value(dict, "/Vertices"));
        if (!xy || xy->size() % 2 != 0) return false;
        Stroke corners;
        for (std::size_t i = 0; i + 1 < xy->size(); i += 2) corners.points.push_back(point((*xy)[i], (*xy)[i + 1]));
        // Some programs write the first corner again at the end.
        if (kind == Kind::polygon && corners.points.size() > 3 && corners.points.front() == corners.points.back()) corners.points.pop_back();
        a.strokes = {std::move(corners)};
        if (kind == Kind::polyline) ends(dict, a);
        return true;
    }

    void ends(const QJsonObject& dict, Annotation& a) const {
        const QJsonArray both = value(dict, "/LE").toArray();
        a.fromEnd = lineEnd(objects_.resolve(both.at(0)));
        a.toEnd = lineEnd(objects_.resolve(both.at(1)));
    }

    [[nodiscard]] bool hasUnknownLook(const QJsonObject& dict) const {
        const QJsonObject style = value(dict, "/BS").toObject();
        const QString border = style.value(QStringLiteral("/S")).toString(QStringLiteral("/S"));
        const QString subtype = dict.value(QStringLiteral("/Subtype")).toString();
        const bool shape = subtype == QStringLiteral("/Square") || subtype == QStringLiteral("/Circle") || subtype == QStringLiteral("/Polygon");
        const bool line = subtype == QStringLiteral("/Line") || subtype == QStringLiteral("/PolyLine");
        const bool typed = subtype == QStringLiteral("/FreeText");
        const auto dash = dashes(dict);
        if (border != QStringLiteral("/S") && border != QStringLiteral("/D")) return true; // bevelled, ...
        if (!dash || (!dash->empty() && !shape && !line && !typed)) return true;
        if (!shape && cloud(dict) > 0) return true;
        if (!shape && !line && !value(dict, "/IC").toArray().isEmpty()) return true;
        if (dict.contains(QStringLiteral("/CL")) && !value(dict, "/AtlasTextBox").toBool()) return true;
        if (dict.contains(QStringLiteral("/Measure")) || dict.contains(QStringLiteral("/Path"))) return true; // a measurement; a curved outline
        if (dict.contains(QStringLiteral("/OC"))) return true;                 // belongs to a layer
        if (value(dict, "/Sy").toString(QStringLiteral("/None")) != QStringLiteral("/None")) return true; // a paragraph sign
        const QString rich = textString(value(dict, "/RC"));
        static const QRegularExpression mixed{QStringLiteral("<(b|i|u|strong|em|a)[ >]"),
                                              QRegularExpression::CaseInsensitiveOption};
        return typed && (rich.count(QStringLiteral("<span")) > 1 || rich.contains(mixed));
    }

    [[nodiscard]] Point point(double x, double y) const { return frame_.fromPdf(PdfPoint{x, y}); }

    // Fills in the kind and geometry. False: part of it is missing or not modelled.
    bool shape(const QJsonObject& dict, const QString& subtype, Annotation& a) const {
        if (subtype == QStringLiteral("/Ink")) return ink(dict, a);
        if (subtype == QStringLiteral("/Highlight")) return markup(dict, Kind::highlight, a);
        if (subtype == QStringLiteral("/Underline")) return markup(dict, Kind::underline, a);
        if (subtype == QStringLiteral("/StrikeOut")) return markup(dict, Kind::strikeout, a);
        if (subtype == QStringLiteral("/Squiggly")) return markup(dict, Kind::squiggly, a);
        if (subtype == QStringLiteral("/Line")) return line(dict, a);
        if (subtype == QStringLiteral("/Polygon")) return vertices(dict, Kind::polygon, a);
        if (subtype == QStringLiteral("/PolyLine")) return vertices(dict, Kind::polyline, a);
        a.rect = rectOf(dict);
        if (subtype == QStringLiteral("/Text")) {
            a.kind = Kind::note;
            if (value(dict, "/C").toArray().isEmpty()) a.color = 0xFFFF00FFu;
            const std::string name = utf8(value(dict, "/Name").toString(QStringLiteral("/Note")).mid(1)); // the standard's own
            a.text.icon = !name.empty() && validIcon(name) ? name : "Note";
            return true;
        }
        if (subtype == QStringLiteral("/Caret")) {
            a.kind = Kind::caret;
            return true;
        }
        if (subtype == QStringLiteral("/Square") || subtype == QStringLiteral("/Circle")) {
            a.kind = subtype == QStringLiteral("/Square") ? Kind::rectangle : Kind::ellipse;
            a.rect = innerRect(dict);
            readTurn(dict, a);
            return true;
        }
        if (subtype == QStringLiteral("/FreeText")) {
            a.kind = Kind::freeText;
            const auto style = textStyle(textString(value(dict, "/DA")));
            if (!style) return false;
            a.color = style->color;
            a.fontSize = style->size;
            a.frame = style->frame;
            a.rect = innerRect(dict);
            readTurn(dict, a);
            a.text = textLook(dict, a.contents);
            if (const auto xy = numbers(value(dict, "/CL")); xy && (xy->size() == 4 || xy->size() == 6)) {
                Stroke pointer;
                for (std::size_t i = 0; i + 1 < xy->size(); i += 2) pointer.points.push_back(point((*xy)[i], (*xy)[i + 1]));
                a.strokes = {std::move(pointer)};
                const QJsonValue end = value(dict, "/LE");
                a.fromEnd = lineEnd(end.isArray() ? objects_.resolve(end.toArray().at(0)) : end);
            }
            // Only the box of Atlas's own text boxes is known to have the colour Atlas gives it.
            const bool framed = value(dict, "/BS").toObject().contains(QStringLiteral("/W")) && borderWidth(dict) > 0;
            if (!framed) a.width = 0;
            return !framed || value(dict, "/AtlasTextBox").toBool();
        }
        a.kind = Kind::other;
        return false;
    }

    bool ink(const QJsonObject& dict, Annotation& a) const {
        a.kind = Kind::ink;
        const QJsonArray touch = value(dict, "/AtlasPressure").toArray(); // written by Atlas, one list per stroke
        for (const auto& path : value(dict, "/InkList").toArray()) {
            const auto xy = numbers(objects_.resolve(path));
            if (!xy || xy->size() < 2 || xy->size() % 2 != 0) return false;
            Stroke stroke;
            stroke.points.reserve(xy->size() / 2);
            for (std::size_t i = 0; i + 1 < xy->size(); i += 2) stroke.points.push_back(point((*xy)[i], (*xy)[i + 1]));
            const auto pressure = numbers(touch.at(static_cast<qsizetype>(a.strokes.size())));
            // Another program may have changed the line since: then it no longer fits.
            if (pressure && pressure->size() == stroke.points.size()) {
                for (const double p : *pressure) stroke.pressure.push_back(static_cast<float>(std::clamp(p, 0.0, 1.0)));
            }
            a.strokes.push_back(std::move(stroke));
        }
        return !a.strokes.empty();
    }

    bool markup(const QJsonObject& dict, Kind kind, Annotation& a) const {
        a.kind = kind;
        const auto q = numbers(value(dict, "/QuadPoints"));
        if (!q || q->empty() || q->size() % 8 != 0) return false;
        for (std::size_t i = 0; i < q->size(); i += 8) {
            const auto corner = [&](std::size_t n) { return point((*q)[i + 2 * n], (*q)[i + 2 * n + 1]); };
            // Every program writes top left, top right, bottom left, bottom right.
            // The standard's own drawing goes round the shape instead: then the
            // first and second sides run in opposite directions.
            const double dx1 = (*q)[i + 2] - (*q)[i];
            const double dy1 = (*q)[i + 3] - (*q)[i + 1];
            const double dx2 = (*q)[i + 6] - (*q)[i + 4];
            const double dy2 = (*q)[i + 7] - (*q)[i + 5];
            if (dx1 * dx2 + dy1 * dy2 < 0) {
                a.quads.push_back({corner(3), corner(2), corner(1), corner(0)});
                a.notDrawn = true; // PDFium reads the corners in the usual order only and draws nothing
            } else a.quads.push_back({corner(0), corner(1), corner(3), corner(2)});
        }
        return true;
    }

    bool line(const QJsonObject& dict, Annotation& a) const {
        a.kind = Kind::line;
        const auto l = numbers(value(dict, "/L"));
        if (!l || l->size() != 4) return false;
        a.from = point((*l)[0], (*l)[1]);
        a.to = point((*l)[2], (*l)[3]);
        if (value(dict, "/LL").toDouble() != 0.0 || value(dict, "/Cap").toBool()) return false; // a dimension line
        ends(dict, a);
        nameLine(a);
        return true;
    }

    const Objects& objects_;
    std::uint32_t page_;
    PageFrame frame_;
};

// A later change of status answers the one before it: find the comment they are all about,
// and give each comment the last status and the last tick.
void settleReviews(PdfAnnotations& out) {
    std::unordered_map<std::string, std::string> answers;
    for (const PdfReviewMark& mark : out.reviewMarks) {
        if (!mark.ref.empty()) answers.emplace(mark.ref, mark.comment);
    }
    std::unordered_map<std::string, std::array<const PdfReviewMark*, 2>> last;
    for (PdfReviewMark& mark : out.reviewMarks) {
        std::vector<std::string*> way; // each step is walked once; a ring is about nothing
        for (auto next = answers.find(mark.comment); next != answers.end(); next = answers.find(mark.comment)) {
            way.push_back(&next->second);
            mark.comment = std::exchange(next->second, std::string{});
        }
        for (std::string* step : way) *step = mark.comment;
        const PdfReviewMark*& best = last[mark.comment][mark.tick ? 1 : 0];
        if (best == nullptr || mark.date >= best->date) best = &mark;
    }
    for (Annotation& a : out.annotations) {
        const auto found = last.find(a.pdfRef);
        if (a.pdfRef.empty() || found == last.end()) continue;
        if (const PdfReviewMark* status = found->second[0]) {
            a.review.status = std::ranges::find(reviewStatuses, status->state) == reviewStatuses.end() ? std::string{} : status->state;
            a.review.statusBy = status->by;
            a.review.statusAt = status->date;
        }
        if (const PdfReviewMark* tick = found->second[1]) {
            a.review.checked = tick->state == "marked";
            a.review.checkedBy = tick->by;
            a.review.checkedAt = tick->date;
        }
    }
}

// Other programs keep the words to be replaced as a strikeout that hangs on the mark for the new ones.
void joinReplaced(PdfAnnotations& out) {
    std::unordered_set<std::string> askedFor; // somebody speaks of it by itself
    for (const PdfReviewMark& mark : out.reviewMarks) askedFor.insert(mark.comment);
    std::map<std::pair<std::uint32_t, std::string>, Annotation*> carets;
    for (Annotation& a : out.annotations) {
        askedFor.insert(a.replyTo);
        askedFor.insert(a.group);
        if (a.kind == Kind::caret && a.editable && !a.pdfRef.empty()) carets.emplace(std::pair{a.page, a.pdfRef}, &a);
    }
    std::unordered_set<const Annotation*> joined;
    for (Annotation& a : out.annotations) {
        if (a.kind != Kind::strikeout || a.group.empty() || !a.editable || !a.contents.empty() || (!a.pdfRef.empty() && askedFor.contains(a.pdfRef))) continue;
        const auto caret = carets.find({a.page, a.group});
        if (caret == carets.end() || !caret->second->quads.empty() || caret->second->locked != a.locked || caret->second->hiddenInPdf != a.hiddenInPdf) continue;
        caret->second->quads = std::move(a.quads);
        out.struck.emplace(std::pair{a.page, static_cast<std::uint32_t>(caret->second->order)},
                           PdfAnnotations::Struck{static_cast<std::uint32_t>(a.order), a.color, a.opacity});
        joined.insert(&a);
    }
    if (joined.empty()) return;
    std::vector<Annotation> left;
    left.reserve(out.annotations.size() - joined.size());
    for (Annotation& a : out.annotations) if (!joined.contains(&a)) left.push_back(std::move(a));
    out.annotations = std::move(left);
}

// One of a group names another of it: find the first, which names nobody, and call them all after it.
void settleGroups(std::vector<Annotation>& annotations) {
    std::unordered_map<std::string, Annotation*> byRef;
    for (Annotation& a : annotations) if (!a.pdfRef.empty()) byRef.emplace(a.pdfRef, &a);
    for (Annotation& a : annotations) {
        std::string first = a.group;
        for (std::size_t step = 0; !first.empty(); ++step) {
            const auto found = byRef.find(first);
            // Nothing Atlas lists, a reply, on another page, or a ring: no group.
            if (found == byRef.end() || !found->second->replyTo.empty() || found->second->page != a.page || step > byRef.size()) first.clear();
            else if (found->second->group.empty() || found->second->group == first) break;
            else first = found->second->group;
        }
        a.group = first;
        if (!first.empty()) byRef.at(first)->group = first;
    }
}

} // namespace

std::string QpdfAnnotationReader::isoDate(const QString& pdfDate) {
    static const QRegularExpression pattern{QStringLiteral(
        "^(?:D:)?(\\d{4})(\\d{2})?(\\d{2})?(\\d{2})?(\\d{2})?(\\d{2})?(?:([Zz+-])(?:(\\d{2})'?(?:(\\d{2})'?)?)?)?")};
    const auto m = pattern.match(pdfDate.trimmed());
    if (!m.hasMatch()) return {};
    const auto part = [&m](int i, int missing) { return m.capturedLength(i) > 0 ? m.capturedView(i).toInt() : missing; };
    const QDate date{part(1, 0), part(2, 1), part(3, 1)};
    const QTime time{part(4, 0), part(5, 0), part(6, 0)};
    if (!date.isValid() || !time.isValid()) return {};
    int offset = part(8, 0) * 3600 + part(9, 0) * 60;
    if (m.captured(7) == QStringLiteral("-")) offset = -offset;
    const QDateTime utc = QDateTime{date, time, QTimeZone::UTC}.addSecs(-offset);
    return utf8(utc.toString(QStringLiteral("yyyy-MM-ddTHH:mm:ssZ")));
}

PdfAnnotations QpdfAnnotationReader::parse(const QByteArray& json) {
    return parse(QJsonDocument::fromJson(json).object()); // an unreadable one is empty
}

PdfAnnotations QpdfAnnotationReader::parse(const QJsonObject& root) {
    PdfAnnotations out;
    const QJsonArray qpdf = root.value(QStringLiteral("qpdf")).toArray();
    if (qpdf.size() < 2) {
        out.error = QStringLiteral("unreadable");
        return out;
    }
    const Objects objects{qpdf.at(1).toObject()};
    const QJsonObject trailer =
        objects.map.value(QStringLiteral("trailer")).toObject().value(QStringLiteral("value")).toObject();
    const QString id = objects.resolve(trailer.value(QStringLiteral("/ID"))).toArray().at(0).toString();
    if (id.startsWith(QStringLiteral("b:"))) out.fileId = utf8(id.mid(2).toLower());
    else if (id.startsWith(QStringLiteral("u:"))) out.fileId = utf8(QString::fromLatin1(id.mid(2).toUtf8().toHex()));

    const QJsonArray pages = root.value(QStringLiteral("pages")).toArray();
    out.pageCount = static_cast<std::uint32_t>(pages.size());
    for (std::uint32_t page = 0; page < out.pageCount; ++page) {
        const QString ref = pages.at(static_cast<qsizetype>(page)).toObject().value(QStringLiteral("object")).toString();
        const QJsonObject dict = objects.dict(ref);
        const QJsonArray entries = objects.resolve(dict.value(QStringLiteral("/Annots"))).toArray();
        const QJsonArray box = qpdfjson::pageBox(objects, dict);
        PageFrame frame;
        frame.box = {box.at(0).toDouble(), box.at(1).toDouble(), box.at(2).toDouble(), box.at(3).toDouble()};
        frame.rotate = inherited(objects, dict, QStringLiteral("/Rotate")).toInt(0);
        out.frames.push_back(frame);
        if (entries.isEmpty()) continue;
        const PageReader reader{objects, page, frame};
        for (qsizetype i = 0; i < entries.size(); ++i) {
            if (auto mark = reader.reviewMark(entries.at(i))) out.reviewMarks.push_back(std::move(*mark));
            if (auto annotation = reader.read(entries.at(i), static_cast<std::uint32_t>(i))) {
                if (const QJsonObject look = reader.unknownLook(entries.at(i)); !look.isEmpty() && !annotation->pdfRef.empty()) {
                    out.unknownLooks.emplace(annotation->pdfRef, look);
                }
                out.annotations.push_back(std::move(*annotation));
            }
        }
    }
    joinReplaced(out);
    settleReviews(out);
    settleGroups(out.annotations);
    out.ok = true;
    return out;
}

PdfAnnotations QpdfAnnotationReader::read(const QString& qpdf, const QString& path, const QString& password) {
    const auto run = qpdfjson::runQpdf(qpdf,
                                       {QStringLiteral("--json=2"), QStringLiteral("--json-key=pages"),
                                        QStringLiteral("--json-key=qpdf")},
                                       {path}, password);
    if (!run.readable()) {
        PdfAnnotations out;
        out.error = run.exitCode < 0 ? QStringLiteral("qpdfUnavailable") : QStringLiteral("unreadable");
        return out;
    }
    return parse(run.output);
}

} // namespace atlas::app
