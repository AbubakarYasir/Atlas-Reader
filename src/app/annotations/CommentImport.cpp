#include "app/annotations/CommentImport.h"

#include "app/annotations/CommentExport.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/QpdfAnnotationReader.h"
#include "core/annotations/AnnotationEditor.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QXmlStreamReader>

#include <algorithm>
#include <cmath>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace atlas::app {
namespace {

using namespace annotations;

QString key(const char* name) { return QString::fromLatin1(name); }

// ------------------------------------------------------------------------- FDF

// What PDFDocEncoding has where Latin-1 has control characters (ISO 32000-1, D.2).
QString fromPdfDoc(const QByteArray& bytes) {
    static constexpr char16_t low[]{0x02D8, 0x02C7, 0x02C6, 0x02D9, 0x02DD, 0x02DB, 0x02DA, 0x02DC}; // 0x18-0x1F
    static constexpr char16_t high[]{0x2022, 0x2020, 0x2021, 0x2026, 0x2014, 0x2013, 0x0192, 0x2044, 0x2039, 0x203A, 0x2212,
                                     0x2030, 0x201E, 0x201C, 0x201D, 0x2018, 0x2019, 0x201A, 0x2122, 0xFB01, 0xFB02, 0x0141,
                                     0x0152, 0x0160, 0x0178, 0x017D, 0x0131, 0x0142, 0x0153, 0x0161, 0x017E, 0xFFFD, 0x20AC}; // 0x80-0xA0
    QString out;
    out.reserve(bytes.size());
    for (const char c : bytes) {
        const auto code = static_cast<unsigned char>(c);
        if (code >= 0x18 && code <= 0x1F) out += QChar{low[code - 0x18]};
        else if (code >= 0x80 && code <= 0xA0) out += QChar{high[code - 0x80]};
        else out += QChar{static_cast<char16_t>(code)};
    }
    return out;
}

QString textOf(const QByteArray& bytes) {
    if (bytes.startsWith("\xFE\xFF")) return QStringDecoder{QStringDecoder::Utf16BE}(bytes.sliced(2));
    if (bytes.startsWith("\xFF\xFE")) return QStringDecoder{QStringDecoder::Utf16LE}(bytes.sliced(2));
    if (bytes.startsWith("\xEF\xBB\xBF")) return QString::fromUtf8(bytes.sliced(3));
    return fromPdfDoc(bytes);
}

// PDF objects as qpdf writes them in JSON: names "/N", references "1 0 R", strings "u:...".
class ObjectParser final {
public:
    explicit ObjectParser(const QByteArray& bytes) : bytes_{bytes} {}

    // Every "n g obj" of the file, and the trailer.
    bool readFile(QJsonObject& objects, QJsonObject& trailer) {
        while (skipSpace()) {
            if (takeWord("trailer")) {
                const QJsonValue dict = value(0);
                if (!dict.isObject()) return false;
                trailer = dict.toObject();
                continue;
            }
            const auto start = at_;
            const auto number = integer();
            const auto generation = number && skipSpace() ? integer() : std::nullopt;
            if (!generation || !skipSpace() || !takeWord("obj")) {
                at_ = start;
                nextWord(); // "startxref", the table of places, or damage: look further on
                continue;
            }
            const QJsonValue held = value(0);
            if (broken_) return false;
            QJsonObject entry{{key("value"), held}};
            if (skipSpace() && takeWord("stream")) {
                const auto end = bytes_.indexOf("endstream", at_);
                if (end < 0) return false;
                at_ = end + 9;
                entry = {{key("stream"), QJsonObject{{key("dict"), held}}}};
            }
            if (skipSpace()) takeWord("endobj");
            objects.insert(QStringLiteral("obj:%1 %2 R").arg(*number).arg(*generation), entry);
        }
        return true;
    }

private:
    static bool isSpace(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0'; }
    static bool isBreak(char c) { return isSpace(c) || QByteArrayView{"()<>[]{}/%"}.contains(c); }

    [[nodiscard]] bool more() const { return at_ < bytes_.size(); }
    [[nodiscard]] char here(qsizetype ahead = 0) const { return at_ + ahead < bytes_.size() ? bytes_[at_ + ahead] : '\0'; }

    // Past spaces and remarks; false at the end.
    bool skipSpace() {
        while (more()) {
            if (isSpace(here())) ++at_;
            else if (here() == '%') while (more() && here() != '\n' && here() != '\r') ++at_;
            else return true;
        }
        return false;
    }
    bool takeWord(QByteArrayView word) {
        if (!QByteArrayView{bytes_}.sliced(at_).startsWith(word)) return false;
        const qsizetype after = at_ + word.size();
        if (after < bytes_.size() && !isBreak(bytes_[after])) return false;
        at_ = after;
        return true;
    }
    QByteArray nextWord() {
        const qsizetype from = at_;
        while (more() && !isBreak(here())) ++at_;
        if (at_ == from) ++at_;
        return bytes_.sliced(from, at_ - from);
    }
    std::optional<int> integer() {
        const qsizetype from = at_;
        while (here() >= '0' && here() <= '9' && at_ - from < 9) ++at_;
        if (at_ == from || (more() && !isBreak(here()))) return std::nullopt;
        return bytes_.sliced(from, at_ - from).toInt();
    }

    QJsonValue fail() {
        broken_ = true;
        at_ = bytes_.size();
        return {};
    }

    QJsonValue value(int depth) {
        if (depth > 60 || !skipSpace()) return fail();
        const char c = here();
        if (c == '/') return name();
        if (c == '(') return key("u:") + textOf(literal());
        if (c == '<' && here(1) == '<') {
            at_ += 2;
            QJsonObject dict;
            while (skipSpace() && here() == '/') {
                const QString entry = name();
                const QJsonValue held = value(depth + 1);
                if (broken_) return {};
                dict.insert(entry, held);
            }
            if (here() != '>' || here(1) != '>') return fail();
            at_ += 2;
            return dict;
        }
        if (c == '<') {
            const auto end = bytes_.indexOf('>', at_);
            if (end < 0) return fail();
            QByteArray hex = bytes_.sliced(at_ + 1, end - at_ - 1);
            hex.removeIf([](char digit) { return isSpace(digit); });
            if (hex.size() % 2 != 0) hex += '0';
            at_ = end + 1;
            return key("u:") + textOf(QByteArray::fromHex(hex));
        }
        if (c == '[') {
            ++at_;
            QJsonArray list;
            while (skipSpace() && here() != ']') {
                list.append(value(depth + 1));
                if (broken_) return {};
            }
            if (!more()) return fail();
            ++at_;
            return list;
        }
        const qsizetype from = at_;
        if (const auto number = integer(); number && skipSpace()) {
            if (const auto generation = integer(); generation && skipSpace() && takeWord("R")) return QStringLiteral("%1 %2 R").arg(*number).arg(*generation);
        }
        at_ = from;
        const QByteArray word = nextWord();
        if (word == "true") return true;
        if (word == "false") return false;
        if (word == "null") return QJsonValue::Null;
        bool ok = false;
        const double number = word.toDouble(&ok);
        return ok && std::isfinite(number) ? QJsonValue{number} : fail();
    }

    QString name() {
        QByteArray out = "/";
        ++at_;
        while (more() && !isBreak(here())) {
            if (here() == '#' && at_ + 2 < bytes_.size()) {
                bool ok = false;
                const int code = bytes_.sliced(at_ + 1, 2).toInt(&ok, 16);
                if (ok) {
                    out += static_cast<char>(code);
                    at_ += 3;
                    continue;
                }
            }
            out += here();
            ++at_;
        }
        return QString::fromUtf8(out);
    }

    QByteArray literal() {
        QByteArray out;
        int open = 1;
        for (++at_; more(); ++at_) {
            char c = here();
            if (c == '(') ++open;
            else if (c == ')' && --open == 0) {
                ++at_;
                return out;
            } else if (c == '\\') {
                ++at_;
                c = here();
                if (c >= '0' && c <= '7') {
                    int code = 0;
                    int digits = 0;
                    for (; digits < 3 && here() >= '0' && here() <= '7'; ++digits, ++at_) code = code * 8 + (here() - '0');
                    --at_;
                    out += static_cast<char>(code & 0xFF);
                    continue;
                }
                if (c == '\r' || c == '\n') { // the line goes on
                    if (c == '\r' && here(1) == '\n') ++at_;
                    continue;
                }
                static constexpr std::pair<char, char> known[]{{'n', '\n'}, {'r', '\r'}, {'t', '\t'}, {'b', '\b'}, {'f', '\f'}};
                const auto found = std::ranges::find(known, c, &std::pair<char, char>::first);
                if (found != std::end(known)) c = found->second;
            } else if (c == '\r') {
                if (here(1) == '\n') ++at_;
                c = '\n';
            }
            out += c;
        }
        broken_ = true;
        return out;
    }

    const QByteArray& bytes_;
    qsizetype at_{0};
    bool broken_{false};
};

// ------------------------------------------------------------------------ XFDF

QJsonArray numberList(const QString& text) {
    QJsonArray out;
    for (const QString& part : text.split(QRegularExpression{QStringLiteral("[,;\\s]+")}, Qt::SkipEmptyParts)) {
        bool ok = false;
        const double number = part.toDouble(&ok);
        if (!ok || !std::isfinite(number)) return {};
        out.append(number);
    }
    return out;
}

QJsonArray colorList(const QString& text) {
    const QByteArray hex = QByteArray::fromHex(text.mid(1).toLatin1());
    if (!text.startsWith(u'#') || hex.size() != 3) return {};
    QJsonArray out;
    for (const char part : hex) out.append(static_cast<unsigned char>(part) / 255.0);
    return out;
}

int flagsOf(const QString& text) {
    static const QStringList names{key("invisible"), key("hidden"), key("print"), key("nozoom"), key("norotate"),
                                   key("noview"), key("readonly"), key("locked")};
    int flags = 0;
    for (const QString& name : text.toLower().split(u',')) {
        if (const auto bit = names.indexOf(name.trimmed()); bit >= 0) flags |= 1 << bit;
    }
    return flags;
}

// The words of a rich text, a new line for each paragraph.
QString plainText(QXmlStreamReader& xml) {
    QString out;
    for (int depth = 1; depth > 0 && !xml.atEnd();) {
        xml.readNext();
        if (xml.isStartElement()) {
            ++depth;
            if ((xml.name() == QLatin1String("p") && !out.isEmpty()) || xml.name() == QLatin1String("br")) out += u'\n';
        } else if (xml.isEndElement()) --depth;
        else if (xml.isCharacters() && !(xml.isWhitespace() && out.isEmpty())) out += xml.text();
    }
    return out;
}

QJsonObject borderOf(const QXmlStreamAttributes& given, QJsonObject& dict) {
    const auto text = [&given](const char* name) { return given.value(QLatin1String(name)).toString(); };
    QJsonObject border;
    bool ok = false;
    if (const double width = text("width").toDouble(&ok); ok) border.insert(key("/W"), width);
    const QString style = text("style").toLower();
    QJsonArray dashes = numberList(text("dashes"));
    if (dashes.size() == 2 && dashes.at(0) == dashes.at(1)) dashes.removeLast();
    if (style == key("dash") || (style == key("cloudy") && !dashes.isEmpty())) {
        border.insert(key("/S"), key("/D"));
        if (!dashes.isEmpty()) border.insert(key("/D"), dashes);
    }
    if (style == key("cloudy")) {
        dict.insert(key("/BE"), QJsonObject{{key("/S"), key("/C")}, {key("/I"), text("intensity").isEmpty() ? 1.0 : text("intensity").toDouble()}});
    } else if (style == key("bevelled")) border.insert(key("/S"), key("/B"));
    else if (style == key("inset")) border.insert(key("/S"), key("/I"));
    else if (style == key("underline")) border.insert(key("/S"), key("/U"));
    return border;
}

// ------------------------------------------------------------------------ JSON

std::optional<Point> jsonPoint(const QJsonValue& value) {
    const QJsonArray xy = value.toArray();
    if (xy.size() != 2 || !xy.at(0).isDouble() || !xy.at(1).isDouble()) return std::nullopt;
    return Point{xy.at(0).toDouble(), xy.at(1).toDouble()};
}

std::optional<Stroke> jsonStroke(const QJsonValue& value) {
    Stroke stroke;
    for (const auto& item : value.toArray()) {
        const auto p = jsonPoint(item);
        if (!p) return std::nullopt;
        stroke.points.push_back(*p);
    }
    return stroke;
}

std::uint32_t jsonColor(const QJsonValue& value, std::uint32_t missing) {
    const QByteArray hex = value.toString().toLatin1();
    bool ok = false;
    const std::uint32_t rgb = hex.sliced(std::min<qsizetype>(1, hex.size())).toUInt(&ok, 16);
    return ok && hex.size() == 7 && hex.startsWith('#') ? rgb << 8 | 0xFFu : missing;
}

std::optional<Annotation> fromJson(const QJsonObject& item) {
    const auto text = [&item](const char* name) { return item.value(QLatin1String(name)).toString().toStdString(); };
    const auto number = [&item](const char* name, double missing) { return static_cast<float>(item.value(QLatin1String(name)).toDouble(missing)); };
    const auto time = [&text](const char* name) {
        const QDateTime at = QDateTime::fromString(QString::fromStdString(text(name)), Qt::ISODate); // from anywhere in the world
        return at.isValid() ? at.toUTC().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ssZ")).toStdString() : std::string{};
    };
    Annotation a;
    a.id = text("id");
    const int page = item.value(key("page")).toInt(-1);
    if (a.id.empty() || page < 0 || !kindFromName(text("kind"), a.kind) || a.kind == Kind::other) return std::nullopt;
    a.page = static_cast<std::uint32_t>(page);
    a.replyTo = text("replyTo");
    if (a.replyTo.empty()) a.group = text("group");
    a.contents = text("contents");
    a.author = text("author");
    a.subject = text("subject");
    a.review = {text("status"), text("statusBy"), time("statusAt"), item.value(key("checked")).toBool(), text("checkedBy"), time("checkedAt")};
    // One a later Atlas knows is no reason to lose the comment.
    if (std::ranges::find(annotations::reviewStatuses, a.review.status) == annotations::reviewStatuses.end()) a.review.status.clear();
    a.created = time("created");
    a.modified = time("modified");
    a.color = jsonColor(item.value(key("color")), a.color);
    a.fill = jsonColor(item.value(key("fill")), 0);
    a.frame = jsonColor(item.value(key("frame")), 0);
    a.opacity = number("opacity", 1.0);
    a.width = number("width", a.kind == Kind::freeText ? 0.0 : 1.0);
    a.fontSize = number("fontSize", 12.0);
    a.cloud = number("cloud", 0.0);
    a.turn = number("turn", 0.0);
    a.aspect = number("aspect", 1.0);
    a.locked = item.value(key("locked")).toBool();
    for (const auto& length : item.value(key("dash")).toArray()) a.dash.push_back(static_cast<float>(length.toDouble()));
    a.fromEnd = lineEndFromName(text("fromEnd")).value_or(LineEnd::none);
    a.toEnd = lineEndFromName(text("toEnd")).value_or(LineEnd::none);
    if (const std::string look = text("textLook"); !look.empty()) a.text = textLookFromText(look).value_or(TextLook{});
    if (const QJsonArray r = item.value(key("rect")).toArray(); r.size() == 4)
        a.rect = {r.at(0).toDouble(), r.at(1).toDouble(), r.at(2).toDouble(), r.at(3).toDouble()};
    for (const char* name : {"points", "pointer"}) {
        if (!item.contains(QLatin1String(name))) continue;
        auto stroke = jsonStroke(item.value(QLatin1String(name)));
        if (!stroke) return std::nullopt;
        a.strokes = {std::move(*stroke)};
    }
    for (const auto& given : item.value(key("strokes")).toArray()) {
        auto stroke = jsonStroke(given.toObject().value(key("points")));
        if (!stroke) return std::nullopt;
        for (const auto& pressure : given.toObject().value(key("pressure")).toArray()) stroke->pressure.push_back(static_cast<float>(pressure.toDouble()));
        a.strokes.push_back(std::move(*stroke));
    }
    for (const auto& given : item.value(key("quads")).toArray()) {
        const auto corners = jsonStroke(given);
        if (!corners || corners->points.size() != 4) return std::nullopt;
        a.quads.push_back({corners->points[0], corners->points[1], corners->points[2], corners->points[3]});
    }
    if (a.kind == Kind::line || a.kind == Kind::arrow) {
        const auto from = jsonPoint(item.value(key("from")));
        const auto to = jsonPoint(item.value(key("to")));
        if (!from || !to) return std::nullopt;
        a.from = *from;
        a.to = *to;
    }
    return a;
}

ImportedComments readJson(const QByteArray& bytes) {
    ImportedComments out;
    const QJsonObject root = QJsonDocument::fromJson(bytes).object();
    if (root.value(key("format")).toString() != QLatin1String(kCommentsFormat)
        || !root.value(key("schemaVersion")).toString().startsWith(QStringLiteral("1."))) {
        out.error = key("unreadable");
        return out;
    }
    for (const auto& item : root.value(key("comments")).toArray()) {
        if (auto a = fromJson(item.toObject())) out.comments.push_back(std::move(*a));
        else ++out.leftOut;
    }
    return out;
}

// ------------------------------------------------------------------------ all

// The annotations as if they stood in a PDF with these pages, read the way a PDF is.
ImportedComments readObjects(const QJsonObject& made, const std::vector<PageFrame>& frames) {
    ImportedComments out;
    if (made.isEmpty()) {
        out.error = key("unreadable");
        return out;
    }
    QJsonObject objects = made.value(key("objects")).toObject();
    std::vector<QJsonArray> pages(frames.size());
    QHash<QString, QString> refs; // by the name of the comment
    std::vector<std::pair<QString, QJsonObject>> list;
    constexpr int firstOwn = 1'000'000'000; // no file has so many objects
    int next = firstOwn;
    for (const auto& entry : made.value(key("annots")).toArray()) {
        const QJsonObject dict = entry.isString() ? objects.value(key("obj:") + entry.toString()).toObject().value(key("value")).toObject() : entry.toObject();
        const QString subtype = dict.value(key("/Subtype")).toString();
        if (subtype.isEmpty() || subtype == key("/Popup") || subtype == key("/Link") || subtype == key("/Widget")) continue;
        const QString ref = entry.isString() ? entry.toString() : QStringLiteral("%1 0 R").arg(next++);
        if (const QString name = dict.value(key("/NM")).toString(); !name.isEmpty()) refs.insert(name, ref);
        list.emplace_back(ref, dict);
    }
    int offered = 0;
    for (auto& [ref, dict] : list) {
        const bool review = dict.contains(key("/StateModel")); // belongs to a comment
        offered += review ? 0 : 1;
        const double page = dict.value(key("/Page")).toDouble(-1);
        if (page < 0 || page >= static_cast<double>(pages.size())) {
            out.offPage += review ? 0 : 1;
            continue;
        }
        // In these files a reply names its comment; in a PDF it points to it.
        if (const QString to = dict.value(key("/IRT")).toString(); to.startsWith(key("u:"))) {
            if (refs.contains(to)) dict.insert(key("/IRT"), refs.value(to));
            else dict.remove(key("/IRT"));
        }
        objects.insert(key("obj:") + ref, QJsonObject{{key("value"), dict}});
        pages[static_cast<std::size_t>(page)].append(ref);
    }
    QJsonArray pageList;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const PdfRect& box = frames[i].box;
        const QString ref = QStringLiteral("%1 0 R").arg(next++);
        objects.insert(key("obj:") + ref, QJsonObject{{key("value"), QJsonObject{{key("/MediaBox"), QJsonArray{box.x0, box.y0, box.x1, box.y1}},
                                                                                {key("/Rotate"), frames[i].rotate}, {key("/Annots"), pages[i]}}}});
        pageList.append(QJsonObject{{key("object"), ref}});
    }
    PdfAnnotations read = QpdfAnnotationReader::parse(QJsonObject{{key("pages"), pageList}, {key("qpdf"), QJsonArray{QJsonObject{}, objects}}});
    if (!read.ok) out.error = key("unreadable");
    for (Annotation& a : read.annotations) {
        if (a.kind == Kind::other || a.hiddenInPdf) continue;
        out.simplified += read.unknownLooks.contains(a.pdfRef) && !isCallout(a) ? 1 : 0;
        a.id = a.pdfRef;
        out.comments.push_back(std::move(a));
    }
    out.leftOut = offered - static_cast<int>(out.comments.size() + read.struck.size());
    return out;
}

ImportedComments readPdf(const QString& path, const QString& password) {
    ImportedComments out;
    PdfAnnotations read = QpdfAnnotationReader::read(QpdfInspector::locate(), path, password);
    if (!read.ok) {
        const bool locked = QpdfInspector::inspect(QpdfInspector::locate(), path, password).encryption != document::Encryption::none;
        out.error = key(locked ? "password" : "unreadable");
        return out;
    }
    for (std::size_t i = 0; i < read.annotations.size(); ++i) {
        Annotation& a = read.annotations[i];
        if (a.kind == Kind::other || a.hiddenInPdf) {
            ++out.leftOut;
            continue;
        }
        out.simplified += read.unknownLooks.contains(a.pdfRef) && !isCallout(a) ? 1 : 0;
        a.id = a.pdfRef.empty() ? "direct " + std::to_string(i) : a.pdfRef;
        out.comments.push_back(std::move(a));
    }
    return out;
}

} // namespace

QJsonObject fdfObjects(const QByteArray& bytes) {
    QJsonObject objects;
    QJsonObject trailer;
    if (!ObjectParser{bytes}.readFile(objects, trailer)) return {};
    const auto resolved = [&objects](const QJsonValue& value) {
        const QJsonValue held = value.isString() ? objects.value(key("obj:") + value.toString()).toObject().value(key("value")) : QJsonValue{};
        return held.isUndefined() || held.isNull() ? value : held;
    };
    const QJsonObject fdf = resolved(resolved(trailer.value(key("/Root"))).toObject().value(key("/FDF"))).toObject();
    if (fdf.isEmpty()) return {};
    const QJsonValue book = resolved(fdf.value(key("/F"))); // a name, or a file with a name for every alphabet
    const QJsonObject file = book.toObject();
    const QString name = file.isEmpty() ? book.toString() : resolved(file.contains(key("/UF")) ? file.value(key("/UF")) : file.value(key("/F"))).toString();
    return {{key("annots"), resolved(fdf.value(key("/Annots"))).toArray()}, {key("objects"), objects}, {key("book"), name.startsWith(QStringLiteral("u:")) ? name.sliced(2) : QString{}}};
}

QJsonObject xfdfObjects(const QByteArray& bytes) {
    static const QHash<QString, QString> subtypes{
        {key("text"), key("/Text")}, {key("highlight"), key("/Highlight")}, {key("underline"), key("/Underline")},
        {key("strikeout"), key("/StrikeOut")}, {key("squiggly"), key("/Squiggly")}, {key("ink"), key("/Ink")},
        {key("line"), key("/Line")}, {key("square"), key("/Square")}, {key("circle"), key("/Circle")},
        {key("polygon"), key("/Polygon")}, {key("polyline"), key("/PolyLine")}, {key("freetext"), key("/FreeText")},
        {key("caret"), key("/Caret")}, {key("stamp"), key("/Stamp")}, {key("fileattachment"), key("/FileAttachment")},
        {key("sound"), key("/Sound")}, {key("redact"), key("/Redact")}};
    QXmlStreamReader xml{bytes};
    if (!xml.readNextStartElement() || xml.name() != QLatin1String("xfdf")) return {};
    QJsonArray annots;
    QString book;
    while (xml.readNextStartElement()) {
        if (xml.name() == QLatin1String("f")) book = xml.attributes().value(QLatin1String("href")).toString();
        if (xml.name() != QLatin1String("annots")) {
            xml.skipCurrentElement();
            continue;
        }
        while (xml.readNextStartElement()) {
            const QString subtype = subtypes.value(xml.name().toString().toLower());
            if (subtype.isEmpty()) {
                xml.skipCurrentElement();
                continue;
            }
            const QXmlStreamAttributes given = xml.attributes();
            const auto text = [&given](const char* name) { return given.value(QLatin1String(name)).toString(); };
            QJsonObject dict{{key("/Subtype"), subtype}, {key("/Rect"), numberList(text("rect"))}};
            bool ok = false;
            if (const int page = text("page").toInt(&ok); ok) dict.insert(key("/Page"), page);
            const auto words = [&](const char* name, const char* to) {
                if (const QString value = text(name); !value.isEmpty()) dict.insert(QLatin1String(to), key("u:") + value);
            };
            const auto numbers = [&](const char* name, const char* to) {
                if (const QJsonArray value = numberList(text(name)); !value.isEmpty()) dict.insert(QLatin1String(to), value);
            };
            words("name", "/NM");
            words("title", "/T");
            words("subject", "/Subj");
            words("statemodel", "/StateModel");
            words("state", "/State");
            words("date", "/M");
            words("creationdate", "/CreationDate");
            words("inreplyto", "/IRT");
            if (text("replyType") == key("group")) dict.insert(key("/RT"), key("/Group"));
            if (const QString icon = text("icon"); !icon.isEmpty()) dict.insert(key("/Name"), u'/' + icon);
            numbers("coords", "/QuadPoints");
            numbers("fringe", "/RD");
            numbers("atlasturned", "/AtlasTurned");
            numbers("callout", "/CL");
            if (const QJsonArray color = colorList(text("color")); !color.isEmpty()) dict.insert(key("/C"), color);
            if (const QJsonArray color = colorList(text("interior-color")); !color.isEmpty()) dict.insert(key("/IC"), color);
            if (const double opacity = text("opacity").toDouble(&ok); ok) dict.insert(key("/CA"), opacity);
            dict.insert(key("/F"), flagsOf(text("flags")));
            if (const QJsonObject border = borderOf(given, dict); !border.isEmpty()) dict.insert(key("/BS"), border);
            if (subtype == key("/Line")) dict.insert(key("/L"), numberList(text("start") + u',' + text("end")));
            const auto end = [&text](const char* name) { return u'/' + (text(name).isEmpty() ? key("None") : text(name)); };
            if (subtype == key("/Line") || subtype == key("/PolyLine")) dict.insert(key("/LE"), QJsonArray{end("head"), end("tail")});
            if (subtype == key("/FreeText")) {
                if (dict.contains(key("/CL"))) dict.insert(key("/LE"), end("head"));
                const QString side = text("justification").toLower();
                dict.insert(key("/Q"), side == key("right") ? 2 : side == key("centered") ? 1 : 0);
            }
            if (!text("leaderLength").isEmpty()) dict.insert(key("/LL"), text("leaderLength").toDouble());
            QString rich;
            while (xml.readNextStartElement()) {
                const auto part = xml.name();
                if (part == QLatin1String("contents")) dict.insert(key("/Contents"), key("u:") + xml.readElementText(QXmlStreamReader::IncludeChildElements));
                else if (part == QLatin1String("contents-richtext")) rich = plainText(xml);
                else if (part == QLatin1String("defaultappearance")) dict.insert(key("/DA"), key("u:") + xml.readElementText());
                else if (part == QLatin1String("defaultstyle")) dict.insert(key("/DS"), key("u:") + xml.readElementText());
                else if (part == QLatin1String("vertices")) dict.insert(key("/Vertices"), numberList(xml.readElementText()));
                else if (part == QLatin1String("inklist")) {
                    QJsonArray strokes;
                    while (xml.readNextStartElement()) strokes.append(numberList(xml.readElementText()));
                    dict.insert(key("/InkList"), strokes);
                } else xml.skipCurrentElement();
            }
            if (!dict.contains(key("/Contents")) && !rich.isEmpty()) dict.insert(key("/Contents"), key("u:") + rich);
            annots.append(dict);
        }
    }
    if (xml.hasError()) return {};
    return {{key("annots"), annots}, {key("objects"), QJsonObject{}}, {key("book"), book}};
}

QString bookOfComments(const QByteArray& bytes) {
    const QByteArrayView start = QByteArrayView{bytes}.first(std::min<qsizetype>(bytes.size(), 1024));
    const QString named = start.contains("%FDF-")               ? fdfObjects(bytes).value(key("book")).toString()
                          : start.trimmed().startsWith('{') ? QJsonDocument::fromJson(bytes).object().value(key("document")).toObject().value(key("fileName")).toString()
                                                            : xfdfObjects(bytes).value(key("book")).toString();
    return named.sliced(1 + std::max({named.lastIndexOf(u'/'), named.lastIndexOf(u'\\'), named.lastIndexOf(u':')}));
}

ImportedComments readCommentFile(const QByteArray& bytes, const QString& path, const QString& password, const std::vector<PageFrame>& frames) {
    QByteArrayView start = QByteArrayView{bytes}.first(std::min<qsizetype>(bytes.size(), 1024));
    if (start.startsWith("\xEF\xBB\xBF")) start = start.sliced(3);
    ImportedComments out = start.contains("%PDF-")        ? readPdf(path, password)
                           : start.contains("%FDF-")      ? readObjects(fdfObjects(bytes), frames)
                           : start.trimmed().startsWith('{') ? readJson(bytes)
                                                          : readObjects(xfdfObjects(bytes), frames);
    if (!out.error.isEmpty()) return out;
    const auto total = std::ssize(out.comments) + out.leftOut;
    out.offPage += static_cast<int>(std::erase_if(out.comments, [&frames](const Annotation& a) { return a.page >= frames.size(); }));
    // Two with one name cannot be told apart, and a reply to nothing is a note of its own.
    std::unordered_set<std::string> ids;
    std::erase_if(out.comments, [&ids](const Annotation& a) { return !validate(a).empty() || !ids.insert(a.id).second; });
    for (Annotation& a : out.comments) {
        if (!a.replyTo.empty() && !ids.contains(a.replyTo)) a.replyTo.clear();
    }
    out.leftOut = static_cast<int>(total - std::ssize(out.comments));
    if (total == 0) out.error = key("nothing");
    else if (out.comments.empty()) out.error = key(out.offPage > 0 ? "pages" : "nothing");
    return out;
}

} // namespace atlas::app
