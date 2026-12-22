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
#include <cmath>
#include <optional>
#include <utility>

namespace atlas::app {
namespace {

using namespace annotations;
using qpdfjson::inherited;
using qpdfjson::isRef;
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
QString textString(const QJsonValue& value) {
    const QString raw = value.toString();
    if (raw.startsWith(QStringLiteral("u:"))) return raw.mid(2);
    if (raw.startsWith(QStringLiteral("b:"))) return QString::fromLatin1(QByteArray::fromHex(raw.mid(2).toLatin1()));
    return {};
}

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

struct TextStyle final {
    std::uint32_t color{0x000000FFu};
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
        // Another program's review mark ("Accepted by ..."): kept in the PDF, not a comment.
        if (dict.contains(QStringLiteral("/IRT")) && dict.contains(QStringLiteral("/StateModel"))) return std::nullopt;
        Annotation a;
        a.page = page_;
        a.order = index;
        a.state = StorageState::embedded;
        if (isRef(entry)) a.pdfRef = utf8(entry.toString());
        else a.pdfIndex = index;
        a.pdfName = utf8(textString(value(dict, "/NM")));
        a.contents = utf8(textString(value(dict, "/Contents")));
        a.author = utf8(textString(value(dict, "/T")));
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
        if (canFill(a.kind)) a.fill = colorFrom(numbers(value(dict, "/IC")).value_or(std::vector<double>{})).value_or(0);
        if (canDash(a.kind)) a.dash = dashes(dict).value_or(std::vector<float>{});
        // PDFium also makes no drawing for lines and typed words that come without one.
        if (a.kind == Kind::line || a.kind == Kind::arrow || a.kind == Kind::freeText) a.notDrawn = true;
        if (!value(dict, "/AP").toObject().isEmpty()) a.notDrawn = false;
        // Without a colour there is nothing for Atlas to draw; notes and text have defaults.
        if (!color && a.kind != Kind::note && a.kind != Kind::freeText) complete = false;
        // A reply, unless /RT says the two are one group.
        const QJsonValue answers = dict.value(QStringLiteral("/IRT"));
        const bool reply = a.kind == Kind::note && isRef(answers)
                           && value(dict, "/RT").toString(QStringLiteral("/R")) == QStringLiteral("/R");
        if (reply) a.replyTo = utf8(answers.toString());
        a.editable = complete && (reply || !dict.contains(QStringLiteral("/IRT"))) && !hasUnknownLook(dict)
                     && (flags & (flagReadOnly | flagLocked)) == 0;

        a.id = "check"; // validate() wants one; the caller gives the real ID
        const bool tooLong = a.contents.size() > AnnotationEditor::maxContentsBytes;
        if (tooLong) return std::nullopt; // cannot be kept whole, so it stays only in the PDF
        if (a.kind == Kind::other || !validate(a).empty()) {
            // Not a shape Atlas can hold: a read-only place on the page.
            a.kind = Kind::other;
            a.notDrawn = false; // Atlas has nothing to draw it with
            a.editable = false;
            a.replyTo.clear();
            a.strokes.clear();
            a.quads.clear();
            a.from = a.to = {};
            a.fill = 0;
            a.dash.clear();
            a.fontSize = 12.0f;
            a.rect = onPageRect(dict);
        }
        a.id.clear();
        return a;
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

    [[nodiscard]] bool hasUnknownLook(const QJsonObject& dict) const {
        const QJsonObject style = value(dict, "/BS").toObject();
        const QString border = style.value(QStringLiteral("/S")).toString(QStringLiteral("/S"));
        const QString subtype = dict.value(QStringLiteral("/Subtype")).toString();
        const bool shape = subtype == QStringLiteral("/Square") || subtype == QStringLiteral("/Circle");
        const auto dash = dashes(dict);
        if (border != QStringLiteral("/S") && border != QStringLiteral("/D")) return true; // bevelled, ...
        if (!dash || (!dash->empty() && !shape && subtype != QStringLiteral("/Line"))) return true;
        if (!value(dict, "/BE").toObject().value(QStringLiteral("/S")).toString().isEmpty()
            && value(dict, "/BE").toObject().value(QStringLiteral("/S")).toString() != QStringLiteral("/S")) {
            return true; // cloudy
        }
        if (!shape && !value(dict, "/IC").toArray().isEmpty()) return true;    // filled line ends
        if (dict.contains(QStringLiteral("/CL"))) return true;                 // callout line
        if (dict.contains(QStringLiteral("/OC"))) return true;                 // belongs to a layer
        const QString rich = textString(value(dict, "/RC"));
        static const QRegularExpression mixed{QStringLiteral("<(b|i|u|strong|em|a)[ >]"),
                                              QRegularExpression::CaseInsensitiveOption};
        return subtype == QStringLiteral("/FreeText")
               && (rich.count(QStringLiteral("<span")) > 1 || rich.contains(mixed));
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
        a.rect = rectOf(dict);
        if (subtype == QStringLiteral("/Text")) {
            a.kind = Kind::note;
            if (value(dict, "/C").toArray().isEmpty()) a.color = 0xFFFF00FFu;
            return true;
        }
        if (subtype == QStringLiteral("/Square") || subtype == QStringLiteral("/Circle")) {
            a.kind = subtype == QStringLiteral("/Square") ? Kind::rectangle : Kind::ellipse;
            // /RD insets the drawn shape from the rectangle.
            if (const auto inset = numbers(value(dict, "/RD")); inset && inset->size() == 4) {
                const auto r = numbers(value(dict, "/Rect")).value_or(std::vector<double>{});
                if (r.size() == 4) {
                    a.rect = frame_.fromPdf(PdfRect{std::min(r[0], r[2]) + (*inset)[0], std::min(r[1], r[3]) + (*inset)[1],
                                                    std::max(r[0], r[2]) - (*inset)[2], std::max(r[1], r[3]) - (*inset)[3]});
                }
            }
            return true;
        }
        if (subtype == QStringLiteral("/FreeText")) {
            a.kind = Kind::freeText;
            const auto style = textStyle(textString(value(dict, "/DA")));
            if (!style) return false;
            a.color = style->color;
            a.fontSize = style->size;
            // A coloured background is not something Atlas draws, and only the box of
            // Atlas's own text boxes is known to have the colour of the words.
            const bool framed = value(dict, "/BS").toObject().contains(QStringLiteral("/W")) && borderWidth(dict) > 0;
            if (!framed) a.width = 0;
            return value(dict, "/C").toArray().isEmpty() && (!framed || value(dict, "/AtlasTextBox").toBool());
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
        const QJsonArray ends = value(dict, "/LE").toArray();
        const QString none = QStringLiteral("/None");
        const QString first = ends.isEmpty() ? none : ends.at(0).toString(none);
        const QString last = ends.size() < 2 ? none : ends.at(1).toString(none);
        if (first == none && last == none) return true;
        const QString open = QStringLiteral("/OpenArrow");
        if (first == none && last == open) {
            a.kind = Kind::arrow;
            return true;
        }
        if (first == open && last == none) { // drawn from the head back
            a.kind = Kind::arrow;
            std::swap(a.from, a.to);
            return true;
        }
        return false;
    }

    const Objects& objects_;
    std::uint32_t page_;
    PageFrame frame_;
};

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
        auto box = numbers(inherited(objects, dict, QStringLiteral("/CropBox")));
        if (!box || box->size() != 4) box = numbers(inherited(objects, dict, QStringLiteral("/MediaBox")));
        PageFrame frame;
        if (box && box->size() == 4) {
            frame.box = {std::min((*box)[0], (*box)[2]), std::min((*box)[1], (*box)[3]),
                         std::max((*box)[0], (*box)[2]), std::max((*box)[1], (*box)[3])};
        }
        const bool usable = box && frame.box.x1 > frame.box.x0 && frame.box.y1 > frame.box.y0;
        frame.rotate = inherited(objects, dict, QStringLiteral("/Rotate")).toInt(0);
        out.frames.push_back(usable ? frame : PageFrame{});
        if (entries.isEmpty()) continue;
        if (!usable) {
            out.error = QStringLiteral("pageGeometry");
            out.annotations.clear();
            return out;
        }
        const PageReader reader{objects, page, frame};
        for (qsizetype i = 0; i < entries.size(); ++i) {
            if (auto annotation = reader.read(entries.at(i), static_cast<std::uint32_t>(i))) {
                if (const QJsonObject look = reader.unknownLook(entries.at(i)); !look.isEmpty() && !annotation->pdfRef.empty()) {
                    out.unknownLooks.emplace(annotation->pdfRef, look);
                }
                out.annotations.push_back(std::move(*annotation));
            }
        }
    }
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
