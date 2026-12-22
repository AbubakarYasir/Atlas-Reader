#include "app/annotations/CommentExport.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

#include <algorithm>
#include <tuple>
#include <unordered_map>

namespace atlas::app {

using namespace annotations;

namespace {

QString qs(const std::string& text) { return QString::fromUtf8(text.data(), static_cast<qsizetype>(text.size())); }

QJsonArray numbers(std::initializer_list<double> values) {
    QJsonArray out;
    for (const double value : values) out.append(value);
    return out;
}
QJsonArray pointOf(const Point& p) { return numbers({p.x, p.y}); }

QString pageName(std::uint32_t page, const QStringList& labels) {
    const auto at = static_cast<qsizetype>(page);
    return at < labels.size() ? labels.at(at) : QString::number(at + 1);
}

// Text the reader wrote stays text: Markdown's own signs are escaped.
QString escaped(QString text) {
    static const QRegularExpression special{QStringLiteral("([\\\\`*_\\[\\]<>#|])")};
    return text.replace(special, QStringLiteral("\\\\1"));
}

QString quoted(const QString& text, const QString& indent) {
    QString out;
    for (const QString& line : text.split(u'\n')) out += indent + QStringLiteral("> ") + escaped(line) + u'\n';
    return out;
}

} // namespace

std::vector<Annotation> inReadingOrder(std::vector<Annotation> comments) {
    std::unordered_map<std::string, const Annotation*> byId;
    for (const Annotation& a : comments) byId.emplace(a.id, &a);
    struct Key final {
        std::uint32_t page;
        double top;
        std::int64_t order;
        bool reply;
        std::int64_t replyOrder;
    };
    std::vector<std::pair<Key, std::size_t>> keys;
    for (std::size_t i = 0; i < comments.size(); ++i) {
        const Annotation& a = comments[i];
        const auto parent = a.replyTo.empty() ? byId.end() : byId.find(a.replyTo);
        const Annotation& place = parent == byId.end() ? a : *parent->second;
        keys.push_back({{place.page, bounds(place).top, place.order, parent != byId.end(), a.order}, i});
    }
    std::ranges::stable_sort(keys, [](const auto& x, const auto& y) {
        const Key& a = x.first;
        const Key& b = y.first;
        return std::tie(a.page, a.top, a.order, a.reply, a.replyOrder) < std::tie(b.page, b.top, b.order, b.reply, b.replyOrder);
    });
    std::vector<Annotation> out;
    out.reserve(comments.size());
    for (const auto& [key, i] : keys) out.push_back(std::move(comments[i]));
    return out;
}

QByteArray commentsToJson(const std::vector<Annotation>& comments, const QHash<QString, QString>& marked,
                          const CommentExportInfo& info, const QString& appVersion, const QString& exportedUtc) {
    QJsonArray list;
    for (const Annotation& a : comments) {
        QJsonObject item{{QStringLiteral("id"), qs(a.id)},
                         {QStringLiteral("kind"), QString::fromLatin1(kindName(a.kind))},
                         {QStringLiteral("page"), static_cast<int>(a.page)}};
        const auto text = [&item](const char* key, const QString& value) {
            if (!value.isEmpty()) item.insert(QString::fromLatin1(key), value);
        };
        text("replyTo", qs(a.replyTo));
        text("contents", qs(a.contents));
        text("markedText", marked.value(qs(a.id)));
        text("author", qs(a.author));
        text("created", qs(a.created));
        text("modified", qs(a.modified));
        item.insert(QStringLiteral("color"), QStringLiteral("#%1").arg(a.color >> 8, 6, 16, QLatin1Char('0')));
        item.insert(QStringLiteral("opacity"), static_cast<double>(a.opacity));
        if (a.fill != 0) item.insert(QStringLiteral("fill"), QStringLiteral("#%1").arg(a.fill >> 8, 6, 16, QLatin1Char('0')));
        if (!a.dash.empty()) {
            QJsonArray dash;
            for (const float length : a.dash) dash.append(static_cast<double>(length));
            item.insert(QStringLiteral("dash"), dash);
        }
        if (a.cloud > 0) item.insert(QStringLiteral("cloud"), static_cast<double>(a.cloud));
        if (hasEnds(a.kind) || isCallout(a)) item.insert(QStringLiteral("fromEnd"), QString::fromLatin1(lineEndName(a.fromEnd)));
        if (hasEnds(a.kind)) item.insert(QStringLiteral("toEnd"), QString::fromLatin1(lineEndName(a.toEnd)));
        if (a.frame != 0) item.insert(QStringLiteral("frame"), QStringLiteral("#%1").arg(a.frame >> 8, 6, 16, QLatin1Char('0')));
        if (a.locked) item.insert(QStringLiteral("locked"), true);
        text("textLook", qs(textLookText(a.text)));
        switch (a.kind) {
        case Kind::polygon:
        case Kind::polyline: {
            QJsonArray points;
            for (const Point& p : a.strokes.front().points) points.append(pointOf(p));
            item.insert(QStringLiteral("points"), points);
            item.insert(QStringLiteral("width"), static_cast<double>(a.width));
            break;
        }
        case Kind::ink: {
            QJsonArray strokes;
            for (const Stroke& stroke : a.strokes) {
                QJsonArray points;
                for (const Point& p : stroke.points) points.append(pointOf(p));
                QJsonObject one{{QStringLiteral("points"), points}};
                if (!stroke.pressure.empty()) {
                    QJsonArray pressure;
                    for (const float value : stroke.pressure) pressure.append(static_cast<double>(value));
                    one.insert(QStringLiteral("pressure"), pressure);
                }
                strokes.append(one);
            }
            item.insert(QStringLiteral("strokes"), strokes);
            item.insert(QStringLiteral("width"), static_cast<double>(a.width));
            break;
        }
        case Kind::highlight:
        case Kind::underline:
        case Kind::strikeout:
        case Kind::squiggly: {
            QJsonArray quads;
            for (const Quad& q : a.quads)
                quads.append(QJsonArray{pointOf(q.topLeft), pointOf(q.topRight), pointOf(q.bottomRight), pointOf(q.bottomLeft)});
            item.insert(QStringLiteral("quads"), quads);
            break;
        }
        case Kind::line:
        case Kind::arrow:
            item.insert(QStringLiteral("from"), pointOf(a.from));
            item.insert(QStringLiteral("to"), pointOf(a.to));
            item.insert(QStringLiteral("width"), static_cast<double>(a.width));
            break;
        case Kind::rectangle:
        case Kind::ellipse:
            item.insert(QStringLiteral("width"), static_cast<double>(a.width));
            [[fallthrough]];
        case Kind::note:
        case Kind::freeText:
        case Kind::other:
            item.insert(QStringLiteral("rect"), numbers({a.rect.left, a.rect.top, a.rect.right, a.rect.bottom}));
            if (a.kind == Kind::freeText) item.insert(QStringLiteral("fontSize"), static_cast<double>(a.fontSize));
            if (isTextBox(a)) item.insert(QStringLiteral("width"), static_cast<double>(a.width));
            if (isCallout(a)) {
                QJsonArray pointer;
                for (const Point& p : a.strokes.front().points) pointer.append(pointOf(p));
                item.insert(QStringLiteral("pointer"), pointer);
            }
            break;
        }
        list.append(item);
    }
    const QJsonObject root{
        {QStringLiteral("format"), QString::fromLatin1(kCommentsFormat)},
        {QStringLiteral("schemaVersion"), QString::fromLatin1(kCommentsSchemaVersion)},
        {QStringLiteral("exporter"), QJsonObject{{QStringLiteral("name"), QStringLiteral("Atlas Reader")},
                                                 {QStringLiteral("version"), appVersion},
                                                 {QStringLiteral("exportedUtc"), exportedUtc}}},
        {QStringLiteral("document"), QJsonObject{{QStringLiteral("title"), info.title},
                                                 {QStringLiteral("fileName"), info.fileName},
                                                 {QStringLiteral("pageCount"), info.pageCount}}},
        {QStringLiteral("comments"), list}};
    return QJsonDocument{root}.toJson(QJsonDocument::Indented);
}

QByteArray commentsToMarkdown(const std::vector<Annotation>& comments, const QHash<QString, QString>& marked,
                              const CommentExportInfo& info) {
    QString out = QStringLiteral("# ") + escaped((info.title.isEmpty() ? info.fileName : info.title).simplified()) + u'\n';
    std::int64_t page = -1;
    for (const Annotation& a : comments) {
        if (static_cast<std::int64_t>(a.page) != page) {
            page = a.page;
            out += QStringLiteral("\n## ") + escaped(info.pageHeading.arg(pageName(a.page, info.pageLabels))) + QStringLiteral("\n\n");
        }
        const QString indent = a.replyTo.empty() ? QString{} : QStringLiteral("  ");
        const QString kind = QString::fromLatin1(shownKindName(a));
        QStringList head{QStringLiteral("**") + escaped(info.kindNames.value(kind, kind)) + QStringLiteral("**")};
        if (!a.author.empty()) head << escaped(qs(a.author).simplified());
        const QDateTime when = QDateTime::fromString(qs(a.modified.empty() ? a.created : a.modified), Qt::ISODate);
        if (when.isValid()) head << when.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm"));
        out += indent + QStringLiteral("- ") + head.join(QStringLiteral(", ")) + u'\n';
        const QString words = marked.value(qs(a.id)).trimmed();
        if (!words.isEmpty()) out += u'\n' + quoted(words, indent + QStringLiteral("  ")) + u'\n';
        const QString contents = qs(a.contents).trimmed();
        if (!contents.isEmpty()) {
            out += u'\n';
            for (const QString& line : contents.split(u'\n')) {
                out += line.trimmed().isEmpty() ? QStringLiteral("\n") : indent + QStringLiteral("  ") + escaped(line) + u'\n';
            }
            out += u'\n';
        }
    }
    return out.toUtf8();
}

QByteArray markedTextToText(const std::vector<Annotation>& comments, const QHash<QString, QString>& marked,
                            const CommentExportInfo& info) {
    QString out;
    std::int64_t page = -1;
    for (const Annotation& a : comments) {
        if (a.kind != Kind::highlight) continue;
        const QString words = marked.value(qs(a.id)).trimmed();
        if (words.isEmpty()) continue;
        if (static_cast<std::int64_t>(a.page) != page) {
            page = a.page;
            out += (out.isEmpty() ? QString{} : QStringLiteral("\n")) + info.pageHeading.arg(pageName(a.page, info.pageLabels))
                   + QStringLiteral("\n\n");
        }
        out += words + QStringLiteral("\n\n");
    }
    return out.isEmpty() ? QByteArray{} : QByteArray{"\xEF\xBB\xBF"} + out.trimmed().toUtf8() + '\n';
}

} // namespace atlas::app
