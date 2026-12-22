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

QString hexColor(const Annotation& a) { return QStringLiteral("#%1").arg(a.color >> 8, 6, 16, QLatin1Char('0')); }

QString dateText(const Annotation& a) {
    const QDateTime when = QDateTime::fromString(qs(a.modified.empty() ? a.created : a.modified), Qt::ISODate);
    return when.isValid() ? when.toLocalTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")) : QString{};
}

QString statusText(const Annotation& a, const CommentExportInfo& info) {
    if (a.review.status.empty()) return {};
    const QString status = info.names.value(QStringLiteral("status.") + qs(a.review.status), qs(a.review.status));
    const QString by = qs(a.review.statusBy).simplified();
    return by.isEmpty() ? status : QStringLiteral("%1 (%2)").arg(status, by);
}

QString kindText(const Annotation& a, const CommentExportInfo& info) {
    const QString kind = QString::fromLatin1(shownKindName(a));
    return a.replyTo.empty() ? info.names.value(kind, kind) : info.names.value(QStringLiteral("reply"), info.names.value(kind, kind));
}

} // namespace

QString CommentExportInfo::pageName(std::uint32_t page) const {
    const auto at = static_cast<qsizetype>(page);
    return at < pageLabels.size() ? pageLabels.at(at) : QString::number(at + 1);
}

QString CommentExportInfo::chapterOf(std::uint32_t page) const {
    const auto after = std::ranges::upper_bound(chapters, static_cast<int>(page), {}, &std::pair<int, QString>::first);
    return after == chapters.begin() ? QString{} : std::prev(after)->second;
}

QStringList CommentExportInfo::about(const Annotation& comment) const {
    QStringList out{kindText(comment, *this), names.value(QStringLiteral("named.") + hexColor(comment)), qs(comment.author).simplified(),
                    dateText(comment), statusText(comment, *this), comment.review.checked ? word("checked") : QString{}};
    out.removeAll(QString{});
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
        text("subject", qs(a.subject));
        text("status", qs(a.review.status));
        text("statusBy", qs(a.review.statusBy));
        text("statusAt", qs(a.review.statusAt));
        if (a.review.checked) item.insert(QStringLiteral("checked"), true);
        text("checkedBy", qs(a.review.checkedBy));
        text("checkedAt", qs(a.review.checkedAt));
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
        if (a.turn != 0.0f) {
            item.insert(QStringLiteral("turn"), static_cast<double>(a.turn));
            item.insert(QStringLiteral("aspect"), static_cast<double>(a.aspect));
        }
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
    QString chapter;
    for (const Annotation& a : comments) {
        if (const QString now = info.chapterOf(a.page); now != chapter) {
            chapter = now;
            if (!chapter.isEmpty()) out += QStringLiteral("\n## ") + escaped(chapter.simplified()) + u'\n';
            page = -1;
        }
        if (static_cast<std::int64_t>(a.page) != page) {
            page = a.page;
            out += QString::fromLatin1(chapter.isEmpty() ? "\n## " : "\n### ") + escaped(info.pageHeading.arg(info.pageName(a.page))) + QStringLiteral("\n\n");
        }
        const QString indent = a.replyTo.empty() ? QString{} : QStringLiteral("  ");
        QStringList head = info.about(a);
        for (QString& part : head) part = escaped(part);
        head.front() = QStringLiteral("**") + head.front() + QStringLiteral("**");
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

QByteArray commentsToCsv(const std::vector<Annotation>& comments, const QHash<QString, QString>& marked, const CommentExportInfo& info) {
    const auto cell = [](QString text) {
        // A comment from a stranger must not run as a formula.
        if (!text.isEmpty() && QStringLiteral("=+-@\t\r").contains(text.front())) text.prepend(u'\'');
        return u'"' + text.replace(u'"', QStringLiteral("\"\"")) + u'"';
    };
    QStringList head;
    for (const char* key : {"csv.page", "csv.chapter", "csv.type", "csv.color", "csv.author", "csv.date", "csv.status", "csv.check", "csv.words", "csv.comment"})
        head << cell(info.word(key));
    QString out = head.join(u',') + QStringLiteral("\r\n");
    for (const Annotation& a : comments) {
        const QString color = hexColor(a);
        const QStringList row{info.pageName(a.page), info.chapterOf(a.page), kindText(a, info), info.names.value(QStringLiteral("color.") + color, color),
                              qs(a.author), dateText(a), statusText(a, info), a.review.checked ? info.word("checked") : QString{},
                              marked.value(qs(a.id)).trimmed(), qs(a.contents).trimmed()};
        QStringList cells;
        for (const QString& text : row) cells << cell(text);
        out += cells.join(u',') + QStringLiteral("\r\n");
    }
    return QByteArray{"\xEF\xBB\xBF"} + out.toUtf8();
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
            out += (out.isEmpty() ? QString{} : QStringLiteral("\n")) + info.pageHeading.arg(info.pageName(a.page))
                   + QStringLiteral("\n\n");
        }
        out += words + QStringLiteral("\n\n");
    }
    return out.isEmpty() ? QByteArray{} : QByteArray{"\xEF\xBB\xBF"} + out.trimmed().toUtf8() + '\n';
}

} // namespace atlas::app
