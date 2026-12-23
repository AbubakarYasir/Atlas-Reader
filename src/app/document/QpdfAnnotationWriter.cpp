#include "app/document/QpdfAnnotationWriter.h"

#include "app/annotations/AnnotationAppearance.h"
#include "app/annotations/AnnotationPainter.h"
#include "core/annotations/AnnotationReconcile.h"
#include "core/annotations/PageGeometry.h"

#include <QHash>
#include <QJsonArray>
#include <QSet>
#include <QTransform>
#include <QUuid>

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace atlas::app {
namespace {

using namespace annotations;
using qpdfjson::inherited;
using qpdfjson::isRef;

QString qs(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }
QJsonValue pdfText(const std::string& text) { return QStringLiteral("u:") + qs(text); }
double rounded(double value) { return std::round(value * 1000.0) / 1000.0; }
QString refOf(int number) { return QStringLiteral("%1 0 R").arg(number); }
void putObject(QJsonObject& objects, const QString& ref, const QJsonObject& dict) {
    objects.insert(QStringLiteral("obj:") + ref, QJsonObject{{QStringLiteral("value"), dict}});
}
void putStream(QJsonObject& objects, const QString& ref, const QJsonObject& dict, const QByteArray& content) {
    objects.insert(QStringLiteral("obj:") + ref,
                   QJsonObject{{QStringLiteral("stream"), QJsonObject{{QStringLiteral("dict"), dict},
                                                                      {QStringLiteral("data"), QString::fromLatin1(content.toBase64())}}}});
}

PageFrame frameOf(const PdfSourceOutline& source, std::uint32_t page) {
    const auto& p = source.pages.at(static_cast<qsizetype>(page));
    return {{p.left, p.bottom, p.right, p.top}, p.rotate};
}
QJsonObject pageDict(const PdfSourceOutline& source, std::uint32_t page) {
    return source.objects.dict(source.pageRefs.at(static_cast<qsizetype>(page)));
}
QJsonArray annotsOf(const PdfSourceOutline& source, std::uint32_t page) {
    return source.objects.resolve(pageDict(source, page).value(QStringLiteral("/Annots"))).toArray();
}

using Place = std::pair<std::uint32_t, std::uint32_t>; // page, place in /Annots
std::map<Place, const Annotation*> byPlace(const PdfAnnotations& reading) {
    std::map<Place, const Annotation*> places;
    for (const Annotation& a : reading.annotations) places.emplace(Place{a.page, static_cast<std::uint32_t>(a.order)}, &a);
    return places;
}

QJsonArray point(const PageFrame& frame, std::initializer_list<Point> points) {
    QJsonArray out;
    for (const Point& p : points) {
        const PdfPoint at = frame.toPdf(p);
        out.append(rounded(at.x));
        out.append(rounded(at.y));
    }
    return out;
}
QJsonArray rectArray(const PdfRect& r) { return {rounded(r.x0), rounded(r.y0), rounded(r.x1), rounded(r.y1)}; }

QJsonArray colorArray(std::uint32_t rgba) {
    return {rounded((rgba >> 24 & 0xFFu) / 255.0), rounded((rgba >> 16 & 0xFFu) / 255.0), rounded((rgba >> 8 & 0xFFu) / 255.0)};
}

// "2026-12-22T04:30:00Z" as "D:20261222043000Z"; empty when there is no date.
QString pdfDate(const std::string& iso) {
    QString digits;
    for (const QChar c : qs(iso).left(19)) {
        if (c.isDigit()) digits += c;
    }
    return digits.size() == 14 ? QStringLiteral("u:D:") + digits + QStringLiteral("Z") : QString{};
}

QString subtypeOf(Kind kind) {
    switch (kind) {
    case Kind::ink: return QStringLiteral("/Ink");
    case Kind::highlight: return QStringLiteral("/Highlight");
    case Kind::underline: return QStringLiteral("/Underline");
    case Kind::strikeout: return QStringLiteral("/StrikeOut");
    case Kind::squiggly: return QStringLiteral("/Squiggly");
    case Kind::note: return QStringLiteral("/Text");
    case Kind::freeText: return QStringLiteral("/FreeText");
    case Kind::line:
    case Kind::arrow: return QStringLiteral("/Line");
    case Kind::rectangle: return QStringLiteral("/Square");
    case Kind::ellipse: return QStringLiteral("/Circle");
    case Kind::polygon: return QStringLiteral("/Polygon");
    case Kind::polyline: return QStringLiteral("/PolyLine");
    case Kind::caret: return QStringLiteral("/Caret");
    case Kind::other: break;
    }
    return {};
}

QString lineEnd(LineEnd end) {
    switch (end) {
    case LineEnd::openArrow: return QStringLiteral("/OpenArrow");
    case LineEnd::closedArrow: return QStringLiteral("/ClosedArrow");
    case LineEnd::reverseOpenArrow: return QStringLiteral("/ROpenArrow");
    case LineEnd::reverseClosedArrow: return QStringLiteral("/RClosedArrow");
    case LineEnd::butt: return QStringLiteral("/Butt");
    case LineEnd::circle: return QStringLiteral("/Circle");
    case LineEnd::square: return QStringLiteral("/Square");
    case LineEnd::diamond: return QStringLiteral("/Diamond");
    case LineEnd::slash: return QStringLiteral("/Slash");
    case LineEnd::none: break;
    }
    return QStringLiteral("/None");
}

QJsonObject borderOf(const Annotation& a) {
    QJsonObject border{{QStringLiteral("/W"), rounded(a.width)}, {QStringLiteral("/S"), QStringLiteral("/S")}};
    if (a.dash.empty()) return border;
    QJsonArray lengths;
    for (const float length : a.dash) lengths.append(rounded(length));
    border.insert(QStringLiteral("/S"), QStringLiteral("/D"));
    border.insert(QStringLiteral("/D"), lengths);
    return border;
}

// The words' look as other programs read it.
QString defaultStyle(const Annotation& a, int side) {
    const auto& look = a.text;
    const QString hex = QStringLiteral("#%1").arg(a.color >> 8, 6, 16, QLatin1Char('0'));
    QString out = QStringLiteral("font-family:'%1';font-size:%2pt;color:%3;text-align:%4")
                      .arg(look.family.empty() ? QStringLiteral("Segoe UI") : qs(look.family).remove(u'\''))
                      .arg(rounded(a.fontSize)).arg(hex, look.align == TextAlign::justify ? QStringLiteral("justify") : side == 2 ? QStringLiteral("right") : side == 1 ? QStringLiteral("center") : QStringLiteral("left"));
    if (look.bold) out += QStringLiteral(";font-weight:bold");
    if (look.italic) out += QStringLiteral(";font-style:italic");
    if (look.spacing != 1.0f) out += QStringLiteral(";line-height:%1").arg(rounded(look.spacing));
    if (look.flow != TextFlow::natural) out += look.flow == TextFlow::rightToLeft ? QStringLiteral(";direction:rtl") : QStringLiteral(";direction:ltr");
    if (look.underline || look.strikeout) {
        out += QStringLiteral(";text-decoration:");
        if (look.underline) out += QStringLiteral("underline");
        if (look.strikeout) out += look.underline ? QStringLiteral(" line-through") : QStringLiteral("line-through");
    }
    return out;
}

// Everything that says where the annotation is and how it looks.
void setLook(QJsonObject& dict, const Annotation& a, const PageFrame& frame) {
    dict.insert(QStringLiteral("/CA"), rounded(a.opacity));
    if (a.kind == Kind::freeText) {
        // For programs that write the text again: the colour and size, in a font every one has.
        const QJsonArray c = colorArray(a.color);
        QString drawn = QStringLiteral("u:");
        if (a.frame != 0) {
            const QJsonArray line = colorArray(a.frame);
            drawn += QStringLiteral("%1 %2 %3 RG ").arg(line.at(0).toDouble()).arg(line.at(1).toDouble()).arg(line.at(2).toDouble());
        }
        dict.insert(QStringLiteral("/DA"), drawn + QStringLiteral("%1 %2 %3 rg /Helv %4 Tf")
                                               .arg(c.at(0).toDouble()).arg(c.at(1).toDouble()).arg(c.at(2).toDouble())
                                               .arg(rounded(a.fontSize)));
        const bool rightToLeft = readsRightToLeft(a.text, qs(a.contents));
        // It has no word for lines drawn out to both edges: there, where the script begins.
        const Qt::Alignment along = alignmentOf(a.text.align == TextAlign::justify ? TextAlign::natural : a.text.align, rightToLeft);
        const int side = along == Qt::AlignRight ? 2 : along == Qt::AlignHCenter ? 1 : 0;
        dict.insert(QStringLiteral("/Q"), side);
        dict.insert(QStringLiteral("/BS"), borderOf(a));
        if (a.fill != 0) dict.insert(QStringLiteral("/C"), colorArray(a.fill)); // for typed words /C is the paper
        else dict.remove(QStringLiteral("/C"));
        // Other programs pass over this; it tells Atlas that the box is its own.
        if (isTextBox(a)) dict.insert(QStringLiteral("/AtlasTextBox"), true);
        else dict.remove(QStringLiteral("/AtlasTextBox"));
        for (const auto* key : {"/RC", "/DS", "/RD", "/Border", "/CL", "/LE", "/AtlasTextLook"}) dict.remove(QLatin1String(key));
        if (a.text != TextLook{}) {
            dict.insert(QStringLiteral("/DS"), QStringLiteral("u:") + defaultStyle(a, side));
            dict.insert(QStringLiteral("/AtlasTextLook"), pdfText(textLookText(a.text)));
        }
        const QString use = isCallout(a) ? QStringLiteral("/FreeTextCallout") : isTextBox(a) ? QString{} : QStringLiteral("/FreeTextTypewriter");
        if (use.isEmpty()) dict.remove(QStringLiteral("/IT"));
        else dict.insert(QStringLiteral("/IT"), use);
        if (isCallout(a)) {
            QJsonArray pointer;
            for (const Point& p : a.strokes.front().points) {
                for (const auto& value : point(frame, {p})) pointer.append(value);
            }
            dict.insert(QStringLiteral("/CL"), pointer);
            dict.insert(QStringLiteral("/LE"), lineEnd(a.fromEnd));
        }
        return;
    }
    dict.insert(QStringLiteral("/C"), colorArray(a.color));
    if (a.kind == Kind::note) {
        if (!a.text.icon.empty()) dict.insert(QStringLiteral("/Name"), u'/' + qs(a.text.icon));
        return;
    }
    if (a.kind == Kind::caret) {
        dict.insert(QStringLiteral("/IT"), a.quads.empty() ? QStringLiteral("/Insert Text") : QStringLiteral("/Replace"));
        const PdfRect box = frame.toPdf(a.rect);
        const double inside = rounded(std::min(std::abs(box.x1 - box.x0), std::abs(box.y1 - box.y0)) / 5);
        dict.insert(QStringLiteral("/RD"), QJsonArray{inside, inside, inside, inside});
        return;
    }
    if (isTextMarkup(a.kind)) {
        dict.insert(QStringLiteral("/Subtype"), subtypeOf(a.kind)); // a highlight can become an underline
        QJsonArray quads;
        for (const Quad& q : a.quads) { // the order every program writes and expects
            for (const auto& value : point(frame, {q.topLeft, q.topRight, q.bottomLeft, q.bottomRight})) quads.append(value);
        }
        dict.insert(QStringLiteral("/QuadPoints"), quads);
        return;
    }
    dict.insert(QStringLiteral("/BS"), borderOf(a));
    if (a.cloud > 0) dict.insert(QStringLiteral("/BE"), QJsonObject{{QStringLiteral("/S"), QStringLiteral("/C")}, {QStringLiteral("/I"), rounded(a.cloud)}});
    else dict.remove(QStringLiteral("/BE"));
    if (a.fill != 0) dict.insert(QStringLiteral("/IC"), colorArray(a.fill));
    else if (canFill(a.kind)) dict.remove(QStringLiteral("/IC"));
    dict.remove(QStringLiteral("/Border"));
    dict.remove(QStringLiteral("/RD"));
    if (a.kind == Kind::ink) {
        QJsonArray strokes;
        QJsonArray pressures;
        bool pressed = false;
        for (const Stroke& stroke : a.strokes) {
            QJsonArray xy;
            for (const Point& p : stroke.points) {
                for (const auto& value : point(frame, {p})) xy.append(value);
            }
            strokes.append(xy);
            QJsonArray pressure;
            for (const float value : stroke.pressure) pressure.append(rounded(value));
            pressed = pressed || !pressure.isEmpty();
            pressures.append(pressure);
        }
        dict.insert(QStringLiteral("/InkList"), strokes);
        // Other programs pass over this; Atlas needs it to keep the pen's touch when
        // the drawing is changed later.
        if (pressed) dict.insert(QStringLiteral("/AtlasPressure"), pressures);
        else dict.remove(QStringLiteral("/AtlasPressure"));
    } else if (a.kind == Kind::line || a.kind == Kind::arrow) {
        dict.insert(QStringLiteral("/L"), point(frame, {a.from, a.to}));
        dict.insert(QStringLiteral("/LE"), QJsonArray{lineEnd(a.fromEnd), lineEnd(a.toEnd)});
        if (a.kind == Kind::arrow) dict.insert(QStringLiteral("/IT"), QStringLiteral("/LineArrow"));
        else dict.remove(QStringLiteral("/IT"));
    } else if (a.kind == Kind::polygon || a.kind == Kind::polyline) {
        QJsonArray corners;
        for (const Point& p : a.strokes.front().points) {
            for (const auto& value : point(frame, {p})) corners.append(value);
        }
        dict.insert(QStringLiteral("/Vertices"), corners);
        if (a.kind == Kind::polyline) dict.insert(QStringLiteral("/LE"), QJsonArray{lineEnd(a.fromEnd), lineEnd(a.toEnd)});
        else if (a.cloud > 0) dict.insert(QStringLiteral("/IT"), QStringLiteral("/PolygonCloud"));
        else dict.remove(QStringLiteral("/IT"));
    }
}

QJsonObject appearance(QJsonObject& objects, const AnnotationAppearance& look, int& next) {
    QJsonObject state{{QStringLiteral("/Type"), QStringLiteral("/ExtGState")},
                      {QStringLiteral("/CA"), rounded(look.opacity)}, {QStringLiteral("/ca"), rounded(look.opacity)}};
    if (look.multiply) state.insert(QStringLiteral("/BM"), QStringLiteral("/Multiply"));
    const QJsonObject form{
        {QStringLiteral("/Type"), QStringLiteral("/XObject")},
        {QStringLiteral("/Subtype"), QStringLiteral("/Form")},
        {QStringLiteral("/BBox"), rectArray(look.box)},
        {QStringLiteral("/Resources"), QJsonObject{{QStringLiteral("/ExtGState"), QJsonObject{{QStringLiteral("/Look"), state}}}}}};
    const QString ref = refOf(next++);
    putStream(objects, ref, form, look.content.isEmpty() ? QByteArray{} : "/Look gs\n" + look.content);
    return {{QStringLiteral("/N"), ref}};
}

void setLock(QJsonObject& dict, const Annotation& a) {
    const QString modified = pdfDate(a.modified);
    if (!modified.isEmpty()) dict.insert(QStringLiteral("/M"), modified);
    constexpr int lockedFlag = 1 << 7;
    const int flags = dict.value(QStringLiteral("/F")).toInt();
    if (((flags & lockedFlag) != 0) != a.locked) dict.insert(QStringLiteral("/F"), flags ^ lockedFlag);
}

void setWords(QJsonObject& dict, const Annotation& a) {
    const auto put = [&dict](const char* key, const QJsonValue& value, bool any) {
        if (any) dict.insert(QLatin1String(key), value);
        else dict.remove(QLatin1String(key));
    };
    put("/Contents", pdfText(a.contents), !a.contents.empty());
    put("/T", pdfText(a.author), !a.author.empty());
    put("/Subj", pdfText(a.subject), !a.subject.empty());
    setLock(dict, a);
}

QJsonObject newAnnotation(const Annotation& a) {
    QJsonObject dict{{QStringLiteral("/Type"), QStringLiteral("/Annot")}, {QStringLiteral("/Subtype"), subtypeOf(a.kind)},
                     {QStringLiteral("/F"), 4}}; // printed with the page
    if (const QString created = pdfDate(a.created); !created.isEmpty()) dict.insert(QStringLiteral("/CreationDate"), created);
    if (a.kind == Kind::note) dict.insert(QStringLiteral("/Name"), QStringLiteral("/Comment"));
    return dict;
}

// A PDF has the words to be replaced as a strikeout that hangs on the mark for the new ones.
Annotation struckWords(const Annotation& caret) {
    Annotation words = caret;
    words.kind = Kind::strikeout;
    words.rect = {};
    words.contents.clear();
    words.subject.clear();
    words.group.clear();
    words.review = {};
    return words;
}
Annotation markOnly(Annotation caret) {
    if (caret.kind == Kind::caret) caret.quads.clear();
    return caret;
}

// Its place, its look, and the drawing of it.
void draw(QJsonObject& dict, QJsonObject& objects, const Annotation& a, const PageFrame& frame, int& next) {
    setLook(dict, a, frame);
    const AnnotationAppearance look = a.kind == Kind::caret ? appearanceOf(markOnly(a), frame) : appearanceOf(a, frame);
    dict.insert(QStringLiteral("/Rect"), rectArray(look.box));
    if (a.kind == Kind::freeText || a.kind == Kind::rectangle || a.kind == Kind::ellipse) {
        // How far the shape or the words lie inside what is drawn: a cloud's bumps, a callout's pointer.
        const PdfRect inner = frame.toPdf(a.rect);
        if (a.turn == 0.0f && (a.cloud > 0 || isCallout(a))) {
            dict.insert(QStringLiteral("/RD"), QJsonArray{rounded(inner.x0 - look.box.x0), rounded(inner.y0 - look.box.y0),
                                                          rounded(look.box.x1 - inner.x1), rounded(look.box.y1 - inner.y1)});
        } else dict.remove(QStringLiteral("/RD"));
        // No key of the standard turns these. Other programs show the drawing; Atlas reads here the
        // degrees, the upright box and the /Rect that belongs to them.
        if (a.turn == 0.0f) dict.remove(QStringLiteral("/AtlasTurned"));
        else dict.insert(QStringLiteral("/AtlasTurned"), QJsonArray{rounded(a.turn), rounded(inner.x0), rounded(inner.y0), rounded(inner.x1), rounded(inner.y1),
                                                                    rounded(look.box.x0), rounded(look.box.y0), rounded(look.box.x1), rounded(look.box.y1)});
    }
    dict.insert(QStringLiteral("/AP"), appearance(objects, look, next));
    dict.remove(QStringLiteral("/AS"));
}

// Only the words are different, so the drawing the PDF has may stay.
bool sameDrawing(const Annotation& now, const Annotation& before) {
    Annotation words = now;
    words.contents = before.contents;
    words.author = before.author;
    words.subject = before.subject;
    words.locked = before.locked;
    words.review = before.review;
    if (now.kind == Kind::note) words.rect = before.rect; // moved: the same picture, elsewhere
    return (now.kind != Kind::freeText || now.contents == before.contents) && sameLook(words, before);
}

// On how many pages an annotation is listed, by its reference.
std::unordered_map<std::string, int> usesOf(const PdfAnnotations& reading) {
    std::unordered_map<std::string, int> uses;
    for (const Annotation& a : reading.annotations) {
        if (!a.pdfRef.empty()) ++uses[a.pdfRef];
    }
    return uses;
}

// The hidden note other programs read a status or a checkmark from.
QJsonObject reviewNote(const Annotation& a, bool tick, const QJsonValue& answers, const std::string& at) {
    const QString date = pdfDate(at);
    const Review& review = a.review;
    QString state = tick ? QString::fromLatin1(review.checked ? "Marked" : "Unmarked") : review.status.empty() ? QStringLiteral("None") : qs(review.status);
    state[0] = state[0].toUpper();
    const std::string& by = tick ? review.checkedBy : review.statusBy;
    constexpr int hiddenPrintedUnscaled = 2 | 4 | 8 | 16;
    QJsonObject dict{{QStringLiteral("/Type"), QStringLiteral("/Annot")}, {QStringLiteral("/Subtype"), QStringLiteral("/Text")},
                     {QStringLiteral("/F"), hiddenPrintedUnscaled}, {QStringLiteral("/IRT"), answers},
                     {QStringLiteral("/StateModel"), tick ? QStringLiteral("u:Marked") : QStringLiteral("u:Review")},
                     {QStringLiteral("/State"), QStringLiteral("u:") + state},
                     {QStringLiteral("/Contents"), QStringLiteral("u:") + (by.empty() ? state : state + QStringLiteral(" set by ") + qs(by))},
                     {QStringLiteral("/NM"), QStringLiteral("u:") + QUuid::createUuid().toString(QUuid::Id128)}};
    if (!by.empty()) dict.insert(QStringLiteral("/T"), pdfText(by));
    if (!date.isEmpty()) {
        dict.insert(QStringLiteral("/M"), date);
        dict.insert(QStringLiteral("/CreationDate"), date);
    }
    return dict;
}

} // namespace

AnnotationSavePlan QpdfAnnotationWriter::plan(const PdfSourceOutline& source, const PdfAnnotations& reading, const SaveSnapshot& work) {
    AnnotationSavePlan plan;
    const auto listed = byPlace(reading);
    std::map<std::pair<std::string, std::uint32_t>, Place> places; // by object reference and page: two pages can list one object
    for (const Annotation& a : reading.annotations) {
        if (!a.pdfRef.empty()) places.emplace(std::pair{a.pdfRef, a.page}, Place{a.page, static_cast<std::uint32_t>(a.order)});
    }
    // Where the PDF has it, or nothing when the PDF is not the one Atlas knows.
    const auto placeOf = [&](const Annotation& a) -> std::optional<Place> {
        Place place{a.page, a.pdfIndex.value_or(0)};
        if (!a.pdfRef.empty()) {
            const auto found = places.find({a.pdfRef, a.page});
            if (found == places.end()) return std::nullopt;
            place = found->second;
        }
        const auto there = listed.find(place);
        if (there == listed.end() || !sameFamily(there->second->kind, a.kind)) return std::nullopt;
        return place;
    };

    std::map<Place, const Annotation*> changed;
    std::map<std::uint32_t, QSet<int>> removed;
    std::map<std::uint32_t, std::vector<const Annotation*>> added;
    const auto touch = [&](std::uint32_t page) { plan.pages.try_emplace(page); };
    for (const Annotation& a : work.overrides) {
        const auto place = placeOf(a);
        if (!place) { plan.refusal = QStringLiteral("annotationMismatch"); return plan; }
        changed.emplace(*place, &a);
        touch(a.page);
    }
    for (const Annotation& a : work.deletions) {
        const auto place = placeOf(a);
        if (!place) { plan.refusal = QStringLiteral("annotationMismatch"); return plan; }
        removed[place->first].insert(static_cast<int>(place->second));
        touch(a.page);
    }
    for (const Annotation& a : work.creations) {
        if (a.page >= static_cast<std::uint32_t>(source.pageRefs.size())) { plan.refusal = QStringLiteral("annotationMismatch"); return plan; }
        added[a.page].push_back(&a);
        touch(a.page);
    }
    plan.added = static_cast<int>(work.creations.size());
    plan.changed = static_cast<int>(work.overrides.size());
    plan.removed = static_cast<int>(work.deletions.size());

    auto uses = usesOf(reading);
    // Whether every page that lists this object gives it up in this save.
    std::unordered_map<std::string, int> given;
    for (const Annotation& a : work.deletions) {
        if (!a.pdfRef.empty()) ++given[a.pdfRef];
    }
    const auto lastOf = [&](const std::string& ref) { return given[ref] >= uses[ref]; };
    // What was said of one that goes from its last page can stand on a page it left earlier.
    const auto leftElsewhere = [&](const PdfReviewMark& mark) { return !mark.comment.empty() && given.contains(mark.comment) && lastOf(mark.comment); };
    if (std::ranges::any_of(reading.reviewMarks, leftElsewhere)) {
        for (std::uint32_t page = 0; page < source.pageRefs.size(); ++page) {
            const QJsonArray annots = annotsOf(source, page);
            for (int i = 0; i < annots.size(); ++i) {
                const std::string answers = source.objects.resolve(annots.at(i)).toObject().value(QStringLiteral("/IRT")).toString().toStdString();
                if (answers.empty() || listed.contains({page, static_cast<std::uint32_t>(i)}) || !given.contains(answers) || !lastOf(answers)) continue;
                removed[page].insert(i);
                touch(page);
            }
        }
    }
    for (auto& [page, entries] : plan.pages) {
        const QJsonArray annots = annotsOf(source, page);
        QSet<int>& gone = removed[page];
        QHash<int, int> strikeOf; // by the place of the mark for the new words
        for (auto at = reading.struck.lower_bound({page, 0}); at != reading.struck.end() && at->first.first == page; ++at) {
            strikeOf.insert(static_cast<int>(at->first.second), static_cast<int>(at->second.place));
            if (gone.contains(static_cast<int>(at->first.second))) gone.insert(static_cast<int>(at->second.place));
        }
        // What hangs on a deleted one and Atlas does not list goes too: its pop-up
        // window and other programs' review marks on it.
        for (bool more = !gone.isEmpty(); more;) {
            more = false;
            QSet<QString> refs;
            QSet<QString> kept; // another page still shows it, with what was said of it here
            for (const int i : std::as_const(gone)) {
                const QJsonValue entry = annots.at(i);
                if (!isRef(entry)) continue;
                const QString ref = entry.toString();
                refs.insert(ref);
                if (!lastOf(ref.toStdString())) kept.insert(ref);
            }
            for (int i = 0; i < annots.size(); ++i) {
                if (gone.contains(i) || listed.contains({page, static_cast<std::uint32_t>(i)})) continue;
                const QJsonObject dict = source.objects.resolve(annots.at(i)).toObject();
                const QString answers = dict.value(QStringLiteral("/IRT")).toString();
                if ((refs.contains(answers) && !kept.contains(answers))
                    || (dict.value(QStringLiteral("/Subtype")).toString() == QStringLiteral("/Popup")
                        && refs.contains(dict.value(QStringLiteral("/Parent")).toString()))) {
                    gone.insert(i);
                    more = true;
                }
            }
        }
        QHash<int, const Annotation*> struck; // strikeouts that change with their mark
        std::vector<const Annotation*> unstruck; // marks whose strikeout the PDF no longer has
        for (auto change = changed.lower_bound({page, 0}); change != changed.end() && change->first.first == page; ++change) {
            const int strike = strikeOf.value(static_cast<int>(change->first.second), -1);
            if (strike >= 0) struck.insert(strike, change->second);
            else if (change->second->kind == Kind::caret && !change->second->quads.empty()) unstruck.push_back(change->second);
        }
        for (int i = 0; i < annots.size(); ++i) {
            if (gone.contains(i)) continue;
            const auto change = changed.find({page, static_cast<std::uint32_t>(i)});
            entries.push_back({static_cast<std::uint32_t>(i), change == changed.end() ? nullptr : change->second, nullptr, false, struck.value(i)});
        }
        for (const Annotation* a : unstruck) entries.push_back({std::nullopt, nullptr, nullptr, false, a});
        for (const Annotation* a : added[page]) {
            entries.push_back({std::nullopt, a});
            if (a->kind == Kind::caret && !a->quads.empty()) entries.push_back({std::nullopt, nullptr, nullptr, false, a});
        }
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].atlas != nullptr) plan.places.emplace(entries[i].atlas->id, std::pair{page, i});
        }
        for (std::size_t i = 0, count = entries.size(); i < count; ++i) {
            const PlannedAnnotation entry = entries[i];
            if (entry.atlas == nullptr) continue;
            // One that other pages list too gets an object of its own, which nobody has spoken of yet.
            const Review was = entry.before && uses[entry.atlas->pdfRef] <= 1 ? listed.at({page, *entry.before})->review : Review{};
            // The same word from somebody else is a word of its own.
            const Review& is = entry.atlas->review;
            if (is.status != was.status || (!is.status.empty() && is.statusBy != was.statusBy)) entries.push_back({std::nullopt, nullptr, entry.atlas, false});
            if (is.checked != was.checked || (is.checked && is.checkedBy != was.checkedBy)) entries.push_back({std::nullopt, nullptr, entry.atlas, true});
        }
    }
    for (const Annotation& a : work.answered) {
        const auto place = placeOf(a);
        const auto page = plan.pages.find(a.page);
        if (!place || page == plan.pages.end()) { plan.refusal = QStringLiteral("annotationMismatch"); return plan; }
        for (std::size_t i = 0; i < page->second.size(); ++i) {
            if (page->second[i].before == place->second) plan.places.emplace(a.id, std::pair{a.page, i});
        }
    }
    for (const auto* list : {&work.creations, &work.overrides}) {
        for (const Annotation& a : *list) {
            const bool lost = (list == &work.creations && !a.replyTo.empty() && !plan.places.contains(a.replyTo)) || (!a.group.empty() && !plan.places.contains(a.group));
            if (lost) plan.refusal = QStringLiteral("annotationMismatch");
        }
    }
    return plan;
}

QJsonObject QpdfAnnotationWriter::objects(const PdfSourceOutline& source, const PdfAnnotations& reading,
                                          const AnnotationSavePlan& plan, int& next) {
    QJsonObject out;
    const auto listed = byPlace(reading);
    auto uses = usesOf(reading);
    const auto onOtherPages = [&uses](const PlannedAnnotation& entry) {
        const Annotation* about = entry.atlas != nullptr ? entry.atlas : entry.struck;
        return entry.before && about != nullptr && uses[about->pdfRef] > 1;
    };
    // Every reference first: a reply can come before the one it answers.
    std::map<std::uint32_t, QStringList> refs;
    for (const auto& [page, entries] : plan.pages) {
        const QJsonArray annots = annotsOf(source, page);
        QStringList& list = refs[page];
        for (const PlannedAnnotation& entry : entries) {
            QString ref;
            // Changing one that another page lists too must not change it there.
            if (entry.before && !onOtherPages(entry) && isRef(annots.at(*entry.before))) ref = annots.at(*entry.before).toString();
            else ref = refOf(next++);
            list << ref;
        }
    }
    const auto setGroup = [&](QJsonObject& dict, const Annotation& a) {
        if (!a.group.empty() && a.group != a.id) {
            const auto& [page, place] = plan.places.at(a.group);
            dict.insert(QStringLiteral("/IRT"), refs[page].at(static_cast<qsizetype>(place)));
            dict.insert(QStringLiteral("/RT"), QStringLiteral("/Group"));
        } else if (source.objects.resolve(dict.value(QStringLiteral("/RT"))).toString() == QStringLiteral("/Group")) {
            dict.remove(QStringLiteral("/IRT"));
            dict.remove(QStringLiteral("/RT"));
        }
    };
    for (const auto& [page, entries] : plan.pages) {
        const PageFrame frame = frameOf(source, page);
        const QJsonArray annots = annotsOf(source, page);
        QJsonArray written;
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const PlannedAnnotation& entry = entries[i];
            const QString ref = refs[page].at(static_cast<qsizetype>(i));
            written.append(ref);
            if (entry.reviewed != nullptr) {
                const Annotation& a = *entry.reviewed;
                const auto& [parentPage, parentPlace] = plan.places.at(a.id);
                // One person's next word answers the last, and is never older than what is there.
                QJsonValue answers = refs[parentPage].at(static_cast<qsizetype>(parentPlace));
                std::string date = entry.tick ? a.review.checkedAt : a.review.statusAt;
                for (const PdfReviewMark& mark : reading.reviewMarks) {
                    if (a.pdfRef.empty() || uses[a.pdfRef] > 1 || mark.comment != a.pdfRef || mark.tick != entry.tick) continue;
                    date = std::max(date, mark.date);
                    if (!mark.ref.empty() && mark.by == (entry.tick ? a.review.checkedBy : a.review.statusBy)) answers = qs(mark.ref);
                }
                QJsonObject note = reviewNote(a, entry.tick, answers, date);
                note.insert(QStringLiteral("/P"), source.pageRefs.at(static_cast<qsizetype>(page)));
                note.insert(QStringLiteral("/Rect"), rectArray(frame.toPdf(bounds(a))));
                putObject(out, ref, note);
                continue;
            }
            QJsonObject dict = entry.before ? source.objects.resolve(annots.at(*entry.before)).toObject() : QJsonObject{};
            if (entry.struck != nullptr) {
                const Annotation words = struckWords(*entry.struck);
                const auto& [caretPage, caretPlace] = plan.places.at(words.id);
                const std::optional<std::uint32_t> was = entries[caretPlace].before;
                const auto before = was ? listed.find({page, *was}) : listed.end();
                const bool drawn = entry.before && before != listed.end() && dict.contains(QStringLiteral("/AP")) && sameDrawing(*entry.struck, *before->second);
                if (!entry.before) {
                    dict = newAnnotation(words);
                    dict.insert(QStringLiteral("/NM"), pdfText(words.id + "-words"));
                    dict.insert(QStringLiteral("/IT"), QStringLiteral("/StrikeOutTextEdit"));
                }
                const QJsonValue subject = dict.value(QStringLiteral("/Subj")); // the other program's name for it
                setWords(dict, words);
                if (!subject.isUndefined()) dict.insert(QStringLiteral("/Subj"), subject);
                dict.insert(QStringLiteral("/P"), source.pageRefs.at(static_cast<qsizetype>(page)));
                dict.insert(QStringLiteral("/IRT"), refs[caretPage].at(static_cast<qsizetype>(caretPlace)));
                dict.insert(QStringLiteral("/RT"), QStringLiteral("/Group"));
                if (!drawn) draw(dict, out, words, frame, next);
                putObject(out, ref, dict);
                continue;
            }
            if (entry.atlas == nullptr) {
                if (!isRef(annots.at(*entry.before))) putObject(out, ref, dict);
                continue;
            }
            if (onOtherPages(entry) && dict.contains(QStringLiteral("/P")))
                dict.insert(QStringLiteral("/P"), source.pageRefs.at(static_cast<qsizetype>(page)));
            const Annotation& a = *entry.atlas;
            if (entry.before && !a.editable) { // its look is not Atlas's to write
                setLock(dict, a);
                setGroup(dict, a);
                putObject(out, ref, dict);
                continue;
            }
            const auto before = entry.before ? listed.find({page, *entry.before}) : listed.end();
            const bool keepDrawing = before != listed.end() && dict.contains(QStringLiteral("/AP")) && sameDrawing(a, *before->second);
            if (!entry.before) {
                dict = newAnnotation(a);
                dict.insert(QStringLiteral("/P"), source.pageRefs.at(static_cast<qsizetype>(page)));
                if (!a.replyTo.empty()) {
                    const auto& [parentPage, parentPlace] = plan.places.at(a.replyTo);
                    dict.insert(QStringLiteral("/IRT"), refs[parentPage].at(static_cast<qsizetype>(parentPlace)));
                    dict.insert(QStringLiteral("/RT"), QStringLiteral("/R"));
                }
            }
            // The name Atlas finds it by again, unless it has one other programs know.
            if (a.pdfName.empty()) dict.insert(QStringLiteral("/NM"), pdfText(a.id));
            setWords(dict, a);
            setGroup(dict, a);
            if (dict.contains(QStringLiteral("/RC")) && before != listed.end() && before->second->contents != a.contents)
                dict.remove(QStringLiteral("/RC")); // the old words, formatted
            if (keepDrawing) {
                if (a.kind == Kind::note) dict.insert(QStringLiteral("/Rect"), rectArray(frame.toPdf(a.rect)));
            } else {
                draw(dict, out, a, frame, next);
            }
            putObject(out, ref, dict);
        }
        QJsonObject dict = pageDict(source, page);
        if (written.isEmpty()) dict.remove(QStringLiteral("/Annots"));
        else dict.insert(QStringLiteral("/Annots"), written);
        putObject(out, source.pageRefs.at(static_cast<qsizetype>(page)), dict);
    }
    return out;
}

StandaloneAnnotations QpdfAnnotationWriter::standalone(const std::vector<Annotation>& list, const PdfAnnotations& pdf, int& next) {
    StandaloneAnnotations out;
    const auto nameOf = [](const Annotation& a) { return pdfText(a.pdfName.empty() ? a.id : a.pdfName); };
    std::unordered_map<std::string, QJsonValue> names;
    for (const Annotation& a : list) {
        if (a.kind != Kind::other) names.emplace(a.id, nameOf(a));
    }
    for (const Annotation& a : list) {
        if (a.kind == Kind::other || a.page >= pdf.frames.size()) continue;
        QJsonObject dict = newAnnotation(a);
        dict.insert(QStringLiteral("/Page"), static_cast<int>(a.page));
        dict.insert(QStringLiteral("/NM"), nameOf(a));
        if (const auto parent = names.find(a.replyTo); !a.replyTo.empty() && parent != names.end()) {
            dict.insert(QStringLiteral("/IRT"), parent->second);
            dict.insert(QStringLiteral("/RT"), QStringLiteral("/R"));
        }
        if (const auto first = names.find(a.group); a.group != a.id && first != names.end()) {
            dict.insert(QStringLiteral("/IRT"), first->second);
            dict.insert(QStringLiteral("/RT"), QStringLiteral("/Group"));
        }
        setWords(dict, a);
        const QString ref = refOf(next++);
        draw(dict, out.objects, a, pdf.frames[a.page], next);
        if (const auto look = pdf.unknownLooks.find(a.pdfRef); !a.editable && !a.pdfRef.empty() && look != pdf.unknownLooks.end()) {
            // Atlas's own drawing would show it plain. Without one, the other program draws it from these.
            for (const char* key : unknownLookKeys) dict.remove(QLatin1String(key));
            for (auto key = look->second.begin(); key != look->second.end(); ++key) dict.insert(key.key(), key.value());
            dict.remove(QStringLiteral("/AP"));
        }
        putObject(out.objects, ref, dict);
        out.list.emplace_back(ref, &a);
        if (a.kind == Kind::caret && !a.quads.empty()) {
            const Annotation& words = out.struck.emplace_back(struckWords(a));
            QJsonObject strike = newAnnotation(words);
            strike.insert(QStringLiteral("/Page"), static_cast<int>(a.page));
            strike.insert(QStringLiteral("/NM"), pdfText((a.pdfName.empty() ? a.id : a.pdfName) + "-words"));
            strike.insert(QStringLiteral("/IT"), QStringLiteral("/StrikeOutTextEdit"));
            strike.insert(QStringLiteral("/IRT"), dict.value(QStringLiteral("/NM")));
            strike.insert(QStringLiteral("/RT"), QStringLiteral("/Group"));
            setWords(strike, words);
            const QString strikeRef = refOf(next++);
            draw(strike, out.objects, words, pdf.frames[a.page], next);
            putObject(out.objects, strikeRef, strike);
            out.list.emplace_back(strikeRef, &words);
        }
        for (const bool tick : {false, true}) {
            if (tick ? !a.review.checked : a.review.status.empty()) continue;
            QJsonObject note = reviewNote(a, tick, dict.value(QStringLiteral("/NM")), tick ? a.review.checkedAt : a.review.statusAt);
            note.insert(QStringLiteral("/Page"), static_cast<int>(a.page));
            note.insert(QStringLiteral("/Rect"), dict.value(QStringLiteral("/Rect")));
            const QString noteRef = refOf(next++);
            putObject(out.objects, noteRef, note);
            out.reviews << noteRef;
        }
    }
    return out;
}

AnnotsMask QpdfAnnotationWriter::maskBefore(const AnnotationSavePlan& plan) {
    AnnotsMask mask;
    for (const auto& [page, entries] : plan.pages) {
        auto& list = mask.pages[static_cast<int>(page)];
        for (const PlannedAnnotation& entry : entries) list.push_back({entry.before ? static_cast<int>(*entry.before) : -1, entry.stays()});
    }
    return mask;
}

AnnotsMask QpdfAnnotationWriter::maskAfter(const AnnotationSavePlan& plan) {
    AnnotsMask mask;
    for (const auto& [page, entries] : plan.pages) {
        auto& list = mask.pages[static_cast<int>(page)];
        for (const PlannedAnnotation& entry : entries) list.push_back({static_cast<int>(list.size()), entry.stays()});
    }
    return mask;
}

QString QpdfAnnotationWriter::annotationsDiffer(const AnnotationSavePlan& plan, const PdfAnnotations& before, const PdfAnnotations& after) {
    if (!after.ok || after.pageCount != before.pageCount) return QStringLiteral("unreadable");
    const auto was = byPlace(before);
    const auto is = byPlace(after);
    std::unordered_map<std::string, Place> byRef;
    for (const auto& [place, a] : is) {
        if (!a->pdfRef.empty()) byRef.emplace(a->pdfRef, place);
    }
    std::size_t expected = 0;
    const auto check = [&](Place place, const Annotation* old, const Annotation* wanted) -> QString {
        const auto found = is.find(place);
        if (old == nullptr && wanted == nullptr) return found == is.end() ? QString{} : QStringLiteral("unexpected");
        ++expected;
        if (found == is.end()) return QStringLiteral("missing");
        const Annotation& now = *found->second;
        if (!sameLook(wanted != nullptr ? *wanted : *old, now)) return QStringLiteral("differentLook");
        const auto& review = (wanted != nullptr ? wanted : old)->review;
        if ((!review.status.empty() && review.statusBy != now.review.statusBy) || (review.checked && review.checkedBy != now.review.checkedBy))
            return QStringLiteral("reviewer");
        if (now.hiddenInPdf != (old != nullptr && old->hiddenInPdf)) return QStringLiteral("visibility");
        if (wanted != nullptr && wanted->editable && !now.editable) return QStringLiteral("notEditable");
        if (wanted != nullptr && !wanted->replyTo.empty() && old == nullptr) {
            const auto parent = byRef.find(now.replyTo);
            const auto& [page, index] = plan.places.at(wanted->replyTo);
            if (parent == byRef.end() || parent->second != Place{page, static_cast<std::uint32_t>(index)}) return QStringLiteral("reply");
        }
        if (wanted != nullptr) {
            const auto first = byRef.find(now.group);
            const bool alone = wanted->group.empty();
            if (alone != now.group.empty()) return QStringLiteral("group");
            if (!alone) {
                const auto& [page, index] = plan.places.at(wanted->group);
                if (first == byRef.end() || first->second != Place{page, static_cast<std::uint32_t>(index)}) return QStringLiteral("group");
            }
        }
        return {};
    };
    const auto oldAt = [&](Place place) {
        const auto found = was.find(place);
        return found == was.end() ? nullptr : found->second;
    };
    for (const auto& [page, entries] : plan.pages) {
        for (std::uint32_t i = 0; i < entries.size(); ++i) {
            const Annotation* old = entries[i].before ? oldAt({page, *entries[i].before}) : nullptr;
            if (const QString wrong = check({page, i}, old, entries[i].atlas); !wrong.isEmpty()) return wrong;
            if (entries[i].struck == nullptr) continue;
            // The words that are replaced: in the mark's colour, or in their own when only its note changed.
            const Annotation& mark = *entries[i].struck;
            const auto now = after.struck.find({page, static_cast<std::uint32_t>(plan.places.at(mark.id).second)});
            if (now == after.struck.end() || now->second.place != i) return QStringLiteral("struckWords");
            Annotation words = struckWords(mark);
            Annotation seen = words;
            seen.color = now->second.color;
            seen.opacity = now->second.opacity;
            const auto place = entries[plan.places.at(mark.id).second].before;
            if (const Annotation* known = place ? oldAt({page, *place}) : nullptr; known != nullptr && entries[i].before && sameDrawing(mark, *known)) {
                const auto struckBefore = before.struck.find({page, *place});
                if (struckBefore == before.struck.end()) return QStringLiteral("struckWords");
                words.color = struckBefore->second.color;
                words.opacity = struckBefore->second.opacity;
            }
            if (!sameLook(words, seen)) return QStringLiteral("struckWords");
        }
    }
    for (const auto& [place, a] : was) {
        if (plan.pages.contains(place.first)) continue;
        if (const QString wrong = check(place, a, nullptr); !wrong.isEmpty()) return wrong;
    }
    return expected == is.size() ? QString{} : QStringLiteral("unexpected");
}

QpdfAnnotationWriter::Flattened QpdfAnnotationWriter::flatten(const PdfSourceOutline& source, const PdfAnnotations& reading, int& next) {
    static const QSet<QString> comments{
        QStringLiteral("/Text"), QStringLiteral("/FreeText"), QStringLiteral("/Line"), QStringLiteral("/Square"),
        QStringLiteral("/Circle"), QStringLiteral("/Polygon"), QStringLiteral("/PolyLine"), QStringLiteral("/Highlight"),
        QStringLiteral("/Underline"), QStringLiteral("/Squiggly"), QStringLiteral("/StrikeOut"), QStringLiteral("/Stamp"),
        QStringLiteral("/Caret"), QStringLiteral("/Ink")};
    const auto& objects = source.objects;
    const auto listed = byPlace(reading);
    const auto numbers = [&objects](const QJsonValue& value, qsizetype count) {
        std::vector<double> out;
        for (const auto& item : objects.resolve(value).toArray()) out.push_back(objects.resolve(item).toDouble());
        if (static_cast<qsizetype>(out.size()) != count) out.clear();
        return out;
    };
    Flattened result;
    int drawn = 0;
    for (std::uint32_t page = 0; page < static_cast<std::uint32_t>(source.pageRefs.size()); ++page) {
        QJsonObject dict = pageDict(source, page);
        const QJsonArray annots = annotsOf(source, page);
        if (annots.isEmpty()) continue;
        const PageFrame frame = frameOf(source, page);
        QJsonObject resources = inherited(objects, dict, QStringLiteral("/Resources")).toObject();
        QJsonObject pictures = objects.resolve(resources.value(QStringLiteral("/XObject"))).toObject();
        QByteArray drawing;
        QSet<QString> gone;
        QSet<int> out;
        QHash<int, std::uint32_t> caretOf; // by the place of the strikeout that belongs to it
        for (auto at = reading.struck.lower_bound({page, 0}); at != reading.struck.end() && at->first.first == page; ++at)
            caretOf.insert(static_cast<int>(at->second.place), at->first.second);
        for (int i = 0; i < annots.size(); ++i) {
            const QJsonObject annot = objects.resolve(annots.at(i)).toObject();
            if (!comments.contains(annot.value(QStringLiteral("/Subtype")).toString())) continue;
            const bool struck = caretOf.contains(i);
            const auto known = listed.find({page, struck ? caretOf.value(i) : static_cast<std::uint32_t>(i)});
            QJsonValue look = objects.resolve(annot.value(QStringLiteral("/AP"))).toObject().value(QStringLiteral("/N"));
            // A button-like look has one drawing per state.
            if (const QJsonObject wrapper = objects.map.value(QStringLiteral("obj:") + look.toString()).toObject();
                !wrapper.contains(QStringLiteral("stream"))) {
                look = objects.resolve(look).toObject().value(annot.value(QStringLiteral("/AS")).toString());
            }
            constexpr int hiddenOrNoView = 2 | 32;
            const bool hidden = known != listed.end() ? known->second->hiddenInPdf : (annot.value(QStringLiteral("/F")).toInt() & hiddenOrNoView) != 0;
            const bool onlyListed = annot.contains(QStringLiteral("/IRT"));
            QString picture;
            QTransform place;
            if (hidden) {
                // Nothing to draw: it does not show.
            } else if (isRef(look)) {
                const QJsonObject form = objects.dict(look.toString());
                const auto box = numbers(form.value(QStringLiteral("/BBox")), 4);
                const auto rect = numbers(annot.value(QStringLiteral("/Rect")), 4);
                const auto m = numbers(form.value(QStringLiteral("/Matrix")), 6);
                if (box.empty() || rect.empty()) continue;
                const QTransform matrix = m.empty() ? QTransform{} : QTransform{m[0], m[1], m[2], m[3], m[4], m[5]};
                const QRectF from = matrix.mapRect(QRectF{QPointF{box[0], box[1]}, QPointF{box[2], box[3]}}.normalized());
                const QRectF to = QRectF{QPointF{rect[0], rect[1]}, QPointF{rect[2], rect[3]}}.normalized();
                if (from.width() > 0 && from.height() > 0) {
                    place = QTransform::fromTranslate(-from.left(), -from.top())
                            * QTransform::fromScale(to.width() / from.width(), to.height() / from.height())
                            * QTransform::fromTranslate(to.left(), to.top());
                    picture = look.toString();
                }
            } else if (known != listed.end() && known->second->editable) {
                const QJsonObject made = appearance(result.objects, appearanceOf(struck ? struckWords(*known->second) : markOnly(*known->second), frame), next);
                picture = made.value(QStringLiteral("/N")).toString();
            } else if (!onlyListed) {
                continue; // no look to draw: it stays a comment
            }
            if (!picture.isEmpty()) {
                const QString name = QpdfOutlineWriter::flattenedName() + QString::number(++drawn);
                pictures.insert(name, picture);
                drawing += "q ";
                for (const double v : {place.m11(), place.m12(), place.m21(), place.m22(), place.dx(), place.dy()})
                    drawing += QByteArray::number(v, 'f', 5) + ' ';
                drawing += "cm " + name.toLatin1() + " Do Q\n";
            }
            if (!struck && !annot.contains(QStringLiteral("/StateModel"))) ++result.count;
            out.insert(i);
            if (isRef(annots.at(i))) gone.insert(annots.at(i).toString());
        }
        for (int i = 0; i < annots.size(); ++i) {
            const QJsonObject annot = objects.resolve(annots.at(i)).toObject();
            if (annot.value(QStringLiteral("/Subtype")).toString() == QStringLiteral("/Popup")
                && gone.contains(annot.value(QStringLiteral("/Parent")).toString())) {
                out.insert(i);
            }
        }
        if (out.isEmpty()) continue;
        QJsonArray left;
        auto& before = result.before.pages[static_cast<int>(page)];
        auto& after = result.after.pages[static_cast<int>(page)];
        for (int i = 0; i < annots.size(); ++i) {
            if (out.contains(i)) continue;
            before.push_back({i, true});
            after.push_back({static_cast<int>(left.size()), true});
            left.append(annots.at(i));
        }
        if (left.isEmpty()) dict.remove(QStringLiteral("/Annots"));
        else dict.insert(QStringLiteral("/Annots"), left);
        // Between a saved and a restored state, whatever the page itself does.
        QJsonArray contents = QpdfOutlineWriter::pageContents(source, dict);
        const QString open = refOf(next++);
        const QString close = refOf(next++);
        putStream(result.objects, open, {}, "q\n");
        putStream(result.objects, close, {}, "\nQ\n" + drawing);
        contents.prepend(open);
        contents.append(close);
        dict.insert(QStringLiteral("/Contents"), contents);
        resources.insert(QStringLiteral("/XObject"), pictures);
        dict.insert(QStringLiteral("/Resources"), resources);
        putObject(result.objects, source.pageRefs.at(static_cast<qsizetype>(page)), dict);
        result.before.drawnInto.insert(static_cast<int>(page), false);
        result.after.drawnInto.insert(static_cast<int>(page), true);
    }
    return result;
}

} // namespace atlas::app
