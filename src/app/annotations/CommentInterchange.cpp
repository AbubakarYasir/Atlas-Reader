#include "app/annotations/CommentInterchange.h"

#include "app/document/QpdfAnnotationWriter.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QXmlStreamWriter>

#include <algorithm>

namespace atlas::app {
namespace {

using namespace annotations;

bool isAscii(const QString& text) {
    return std::ranges::all_of(text, [](QChar c) { return c.unicode() >= 0x20 && c.unicode() < 0x7F; });
}

// A text string: plain where it can be, else UTF-16 with its mark, in hex.
QByteArray pdfString(const QString& text) {
    if (isAscii(text)) {
        QByteArray out = "(";
        for (const char c : text.toLatin1()) {
            if (c == '(' || c == ')' || c == '\\') out += '\\';
            out += c;
        }
        return out + ')';
    }
    QByteArray bytes = QByteArray::fromHex("feff");
    for (const QChar c : text) {
        bytes += static_cast<char>(c.unicode() >> 8);
        bytes += static_cast<char>(c.unicode() & 0xFF);
    }
    return '<' + bytes.toHex() + '>';
}

QByteArray number(double value) {
    QByteArray out = QByteArray::number(value, 'f', 3);
    while (out.endsWith('0')) out.chop(1);
    if (out.endsWith('.')) out.chop(1);
    return out == "-0" ? QByteArrayLiteral("0") : out;
}

// "/Name" as a PDF writes it; qpdf gives a name that is not UTF-8 as "n:/..." with its escapes.
QByteArray pdfName(const QString& name) {
    if (name.startsWith(QStringLiteral("n:"))) return name.mid(2).toLatin1();
    QByteArray out;
    for (const char c : name.toUtf8()) {
        const bool plain = c > ' ' && c < 0x7F && !QByteArrayView{"()<>[]{}%#"}.contains(c) && (c != '/' || out.isEmpty());
        if (plain) out += c;
        else out += '#' + QByteArray{1, c}.toHex();
    }
    return out;
}

QByteArray pdfValue(const QJsonValue& value) {
    switch (value.type()) {
    case QJsonValue::Bool: return value.toBool() ? "true" : "false";
    case QJsonValue::Double: return number(value.toDouble());
    case QJsonValue::String: {
        const QString text = value.toString();
        if (text.startsWith(QStringLiteral("u:"))) return pdfString(text.mid(2));
        if (text.startsWith(QStringLiteral("b:"))) return '<' + QByteArray::fromHex(text.mid(2).toLatin1()).toHex() + '>';
        return text.startsWith(u'/') || text.startsWith(QStringLiteral("n:")) ? pdfName(text) : text.toLatin1(); // or a reference
    }
    case QJsonValue::Array: {
        QByteArray out = "[";
        for (const auto& item : value.toArray()) out += (out.size() > 1 ? " " : "") + pdfValue(item);
        return out + ']';
    }
    case QJsonValue::Object: {
        const QJsonObject dict = value.toObject();
        QByteArray out = "<<";
        for (auto entry = dict.begin(); entry != dict.end(); ++entry) out += pdfName(entry.key()) + ' ' + pdfValue(entry.value()) + ' ';
        return out + ">>";
    }
    default: return "null";
    }
}

// XML allows no other control characters.
QString xmlText(QString text) {
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(u'\r', u'\n');
    text.removeIf([](QChar c) { return c.unicode() < 0x20 && c != u'\n' && c != u'\t'; });
    return text;
}

QString list(const QJsonArray& numbers) {
    QStringList out;
    for (const auto& value : numbers) out << QString::fromLatin1(number(value.toDouble()));
    return out.join(u',');
}

// "#RRGGBB" from gray, RGB or CMYK parts; empty when there are none.
QString hexColor(const QJsonArray& parts) {
    QJsonArray rgb = parts;
    if (parts.size() == 1) rgb = {parts.at(0), parts.at(0), parts.at(0)};
    if (parts.size() == 4) {
        const double light = 1 - parts.at(3).toDouble();
        rgb = {(1 - parts.at(0).toDouble()) * light, (1 - parts.at(1).toDouble()) * light, (1 - parts.at(2).toDouble()) * light};
    }
    if (rgb.size() != 3) return {};
    QString out = QStringLiteral("#");
    for (const auto& part : rgb) out += QStringLiteral("%1").arg(qRound(part.toDouble() * 255), 2, 16, QLatin1Char('0'));
    return out.toUpper();
}

void writeBorder(const QJsonObject& dict, const auto& attribute) {
    const QJsonObject border = dict.value(QStringLiteral("/BS")).toObject();
    const QJsonArray old = dict.value(QStringLiteral("/Border")).toArray(); // [horizontal vertical width [dashes]]
    if (border.isEmpty() && old.size() < 3) return;
    attribute("width", QString::fromLatin1(number(border.isEmpty() ? old.at(2).toDouble(1) : border.value(QStringLiteral("/W")).toDouble(1))));
    const QString style = border.value(QStringLiteral("/S")).toString();
    const QJsonArray dashes = border.isEmpty() ? old.at(3).toArray() : border.value(QStringLiteral("/D")).toArray({3});
    const bool dashed = style == QStringLiteral("/D") || (border.isEmpty() && !dashes.isEmpty());
    if (dashed) attribute("dashes", list(dashes.size() == 1 ? QJsonArray{dashes.at(0), dashes.at(0)} : dashes));
    const QJsonObject effect = dict.value(QStringLiteral("/BE")).toObject();
    if (effect.value(QStringLiteral("/S")).toString() == QStringLiteral("/C")) { // there is one style only; the dashes tell the rest
        attribute("style", QStringLiteral("cloudy"));
        attribute("intensity", QString::fromLatin1(number(effect.value(QStringLiteral("/I")).toDouble(1))));
        return;
    }
    if (dashed) attribute("style", QStringLiteral("dash"));
    else if (style == QStringLiteral("/B")) attribute("style", QStringLiteral("bevelled"));
    else if (style == QStringLiteral("/I")) attribute("style", QStringLiteral("inset"));
    else if (style == QStringLiteral("/U")) attribute("style", QStringLiteral("underline"));
}

QString elementOf(Kind kind) {
    switch (kind) {
    case Kind::ink: return QStringLiteral("ink");
    case Kind::highlight: return QStringLiteral("highlight");
    case Kind::underline: return QStringLiteral("underline");
    case Kind::strikeout: return QStringLiteral("strikeout");
    case Kind::squiggly: return QStringLiteral("squiggly");
    case Kind::note: return QStringLiteral("text");
    case Kind::freeText: return QStringLiteral("freetext");
    case Kind::line:
    case Kind::arrow: return QStringLiteral("line");
    case Kind::rectangle: return QStringLiteral("square");
    case Kind::ellipse: return QStringLiteral("circle");
    case Kind::polygon: return QStringLiteral("polygon");
    case Kind::polyline: return QStringLiteral("polyline");
    case Kind::caret: return QStringLiteral("caret");
    case Kind::other: break;
    }
    return {};
}

} // namespace

QByteArray commentsToFdf(const std::vector<Annotation>& comments, const PdfAnnotations& pdf, const QString& fileName) {
    int next = 2; // 1 is the catalog
    const StandaloneAnnotations made = QpdfAnnotationWriter::standalone(comments, pdf, next);
    QJsonArray refs;
    for (const auto& [ref, annotation] : made.list) refs.append(ref);
    for (const QString& ref : made.reviews) refs.append(ref);
    const QJsonObject file{{QStringLiteral("/Type"), QStringLiteral("/Filespec")}, {QStringLiteral("/F"), QStringLiteral("u:") + fileName},
                     {QStringLiteral("/UF"), QStringLiteral("u:") + fileName}};
    const QJsonObject fdf{{QStringLiteral("/Annots"), refs},
                          {QStringLiteral("/F"), isAscii(fileName) ? QJsonValue{QStringLiteral("u:") + fileName} : QJsonValue{file}}};
    QByteArray out = "%FDF-1.2\n%\xE2\xE3\xCF\xD3\n1 0 obj\n" + pdfValue(QJsonObject{{QStringLiteral("/FDF"), fdf}}) + "\nendobj\n";
    for (int i = 2; i < next; ++i) {
        const QString ref = QStringLiteral("%1 0 R").arg(i);
        const QJsonObject object = made.objects.value(QStringLiteral("obj:") + ref).toObject();
        out += QByteArray::number(i) + " 0 obj\n";
        if (object.contains(QStringLiteral("stream"))) {
            const QJsonObject stream = object.value(QStringLiteral("stream")).toObject();
            const QByteArray data = QByteArray::fromBase64(stream.value(QStringLiteral("data")).toString().toLatin1());
            QJsonObject dict = stream.value(QStringLiteral("dict")).toObject();
            dict.insert(QStringLiteral("/Length"), data.size());
            out += pdfValue(dict) + "\nstream\n" + data + "\nendstream";
        } else {
            out += pdfValue(object.value(QStringLiteral("value")));
        }
        out += "\nendobj\n";
    }
    return out + "trailer\n<</Root 1 0 R>>\n%%EOF\n";
}

QByteArray commentsToXfdf(const std::vector<Annotation>& comments, const PdfAnnotations& pdf, const QString& fileName) {
    int next = 1;
    const StandaloneAnnotations made = QpdfAnnotationWriter::standalone(comments, pdf, next);
    QByteArray out;
    QXmlStreamWriter xml{&out};
    xml.setAutoFormatting(false); // the notes keep their own spaces
    xml.writeStartDocument();
    xml.writeStartElement(QStringLiteral("xfdf"));
    xml.writeDefaultNamespace(QStringLiteral("http://ns.adobe.com/xfdf/"));
    xml.writeAttribute(QStringLiteral("xml:space"), QStringLiteral("preserve"));
    xml.writeStartElement(QStringLiteral("annots"));
    for (const auto& [ref, a] : made.list) {
        const QJsonObject dict = made.objects.value(QStringLiteral("obj:") + ref).toObject().value(QStringLiteral("value")).toObject();
        const auto text = [&dict](const char* key) { return xmlText(dict.value(QLatin1String(key)).toString().mid(2)); };
        const auto attribute = [&xml](const char* name, const QString& value) {
            if (!value.isEmpty()) xml.writeAttribute(QLatin1String(name), value);
        };
        xml.writeStartElement(elementOf(a->kind));
        attribute("page", QString::number(a->page));
        attribute("rect", list(dict.value(QStringLiteral("/Rect")).toArray()));
        // For typed words this is the box behind them, so it is left out when there is none.
        attribute("color", hexColor(dict.value(QStringLiteral("/C")).toArray()));
        attribute("interior-color", hexColor(dict.value(QStringLiteral("/IC")).toArray()));
        attribute("opacity", QString::fromLatin1(number(dict.value(QStringLiteral("/CA")).toDouble(1))));
        attribute("flags", a->locked ? QStringLiteral("print,locked") : QStringLiteral("print"));
        attribute("name", text("/NM"));
        attribute("title", text("/T"));
        attribute("subject", text("/Subj"));
        attribute("creationdate", text("/CreationDate"));
        attribute("date", text("/M"));
        if (dict.contains(QStringLiteral("/IRT"))) {
            attribute("inreplyto", text("/IRT"));
            attribute("replyType", dict.value(QStringLiteral("/RT")).toString() == QStringLiteral("/Group") ? QStringLiteral("group") : QStringLiteral("reply"));
        }
        writeBorder(dict, attribute);
        if (a->kind == Kind::note) attribute("icon", dict.value(QStringLiteral("/Name")).toString(QStringLiteral("/Note")).mid(1));
        if (a->kind == Kind::caret) attribute("intent", dict.value(QStringLiteral("/IT")).toString().mid(1));
        if (isTextMarkup(a->kind)) attribute("coords", list(dict.value(QStringLiteral("/QuadPoints")).toArray()));
        if (a->kind == Kind::line || a->kind == Kind::arrow) {
            const QJsonArray ends = dict.value(QStringLiteral("/L")).toArray();
            attribute("start", list({ends.at(0), ends.at(1)}));
            attribute("end", list({ends.at(2), ends.at(3)}));
            if (a->kind == Kind::arrow) attribute("intent", QStringLiteral("LineArrow"));
        }
        if (a->kind == Kind::polygon && a->cloud > 0) attribute("intent", QStringLiteral("PolygonCloud"));
        if (hasEnds(a->kind)) {
            const QJsonArray ends = dict.value(QStringLiteral("/LE")).toArray();
            attribute("head", ends.at(0).toString().mid(1));
            attribute("tail", ends.at(1).toString().mid(1));
        }
        attribute("fringe", list(dict.value(QStringLiteral("/RD")).toArray()));
        attribute("atlasturned", list(dict.value(QStringLiteral("/AtlasTurned")).toArray())); // others pass over it
        if (a->kind == Kind::freeText) {
            const QJsonArray callout = dict.value(QStringLiteral("/CL")).toArray();
            attribute("callout", list(callout));
            attribute("head", callout.isEmpty() ? QString{} : dict.value(QStringLiteral("/LE")).toString().mid(1));
            if (!callout.isEmpty()) attribute("intent", QStringLiteral("FreeTextCallout"));
            else if (!isTextBox(*a)) attribute("intent", QStringLiteral("FreeTextTypewriter"));
            const int side = dict.value(QStringLiteral("/Q")).toInt();
            attribute("justification", side == 2 ? QStringLiteral("right") : side == 1 ? QStringLiteral("centered") : QStringLiteral("left"));
        }
        if (const QString words = text("/Contents"); !words.isEmpty()) xml.writeTextElement(QStringLiteral("contents"), words);
        if (a->kind == Kind::freeText) {
            xml.writeTextElement(QStringLiteral("defaultappearance"), text("/DA"));
            if (const QString style = text("/DS"); !style.isEmpty()) xml.writeTextElement(QStringLiteral("defaultstyle"), style);
        }
        const auto points = [](const QJsonArray& xy) {
            QStringList out;
            for (qsizetype i = 0; i + 1 < xy.size(); i += 2) out << list({xy.at(i), xy.at(i + 1)});
            return out.join(u';');
        };
        if (a->kind == Kind::polygon || a->kind == Kind::polyline)
            xml.writeTextElement(QStringLiteral("vertices"), points(dict.value(QStringLiteral("/Vertices")).toArray()));
        if (a->kind == Kind::ink) {
            xml.writeStartElement(QStringLiteral("inklist"));
            for (const auto& stroke : dict.value(QStringLiteral("/InkList")).toArray()) {
                xml.writeTextElement(QStringLiteral("gesture"), points(stroke.toArray()));
            }
            xml.writeEndElement();
        }
        xml.writeEndElement();
    }
    for (const QString& ref : made.reviews) {
        const QJsonObject dict = made.objects.value(QStringLiteral("obj:") + ref).toObject().value(QStringLiteral("value")).toObject();
        const auto text = [&dict](const char* key) { return xmlText(dict.value(QLatin1String(key)).toString().mid(2)); };
        xml.writeStartElement(QStringLiteral("text"));
        xml.writeAttribute(QStringLiteral("page"), QString::number(dict.value(QStringLiteral("/Page")).toInt()));
        xml.writeAttribute(QStringLiteral("rect"), list(dict.value(QStringLiteral("/Rect")).toArray()));
        xml.writeAttribute(QStringLiteral("flags"), QStringLiteral("hidden,print,nozoom,norotate"));
        for (const auto& [name, key] : {std::pair{"name", "/NM"}, std::pair{"title", "/T"}, std::pair{"creationdate", "/CreationDate"}, std::pair{"date", "/M"},
                                        std::pair{"inreplyto", "/IRT"}, std::pair{"statemodel", "/StateModel"}, std::pair{"state", "/State"}}) {
            if (const QString value = text(key); !value.isEmpty()) xml.writeAttribute(QLatin1String(name), value);
        }
        xml.writeTextElement(QStringLiteral("contents"), text("/Contents"));
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeEmptyElement(QStringLiteral("f"));
    xml.writeAttribute(QStringLiteral("href"), xmlText(fileName));
    xml.writeEndDocument();
    return out;
}

} // namespace atlas::app
