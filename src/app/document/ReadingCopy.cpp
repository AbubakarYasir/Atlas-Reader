#include "app/document/ReadingCopy.h"

#include "app/document/QpdfJson.h"

#include <QJsonDocument>
#include <QFile>
#include <QTemporaryDir>

#include <algorithm>
#include <vector>

namespace atlas::app {
namespace {

bool isRightToLeft(char16_t c) {
    return (c >= 0x590 && c <= 0x8ff) || (c >= 0xfb1d && c <= 0xfdff) || (c >= 0xfe70 && c <= 0xfefc);
}

bool isSpace(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0'; }

// The parts of a section: <..> as one, [..] as one, anything else is left out.
std::vector<QByteArray> partsOf(QByteArrayView section) {
    std::vector<QByteArray> parts;
    for (qsizetype at = 0; at < section.size(); ++at) {
        const char close = section[at] == '<' ? '>' : section[at] == '[' ? ']' : '\0';
        if (close == '\0') continue;
        const qsizetype end = section.indexOf(close, at);
        if (end < 0) break;
        parts.push_back(section.sliced(at, end + 1 - at).toByteArray());
        at = end;
    }
    return parts;
}

QByteArray digitsOf(const QByteArray& part) {
    QByteArray digits;
    for (const char c : part) if (c != '<' && c != '>' && !isSpace(c)) digits += c;
    return digits;
}

// <..> with its letters turned round when they are read from the right.
QByteArray turned(const QByteArray& part, bool& changed) {
    const QByteArray digits = digitsOf(part);
    if (digits.size() < 8 || digits.size() % 4 != 0) return part;
    bool right = false;
    QByteArray out;
    for (qsizetype at = digits.size() - 4; at >= 0; at -= 4) {
        const QByteArray letter = digits.sliced(at, 4);
        right = right || isRightToLeft(static_cast<char16_t>(letter.toUShort(nullptr, 16)));
        out += letter;
    }
    if (!right || out == digits) return part;
    changed = true;
    return '<' + out + '>';
}

QByteArray turnedList(const QByteArray& list, bool& changed) {
    QByteArray out{"["};
    for (const QByteArray& part : partsOf(QByteArrayView{list}.sliced(1))) out += turned(part, changed);
    return out + ']';
}

// first, last and the letters of first: those of the next ones differ in the last letter only.
void addRange(const QByteArray& first, const QByteArray& last, const QByteArray& letters, QByteArrayList& rows, bool& changed) {
    const QByteArray digits = digitsOf(letters);
    const QByteArray from = digitsOf(first);
    bool turns = false;
    (void)turned(letters, turns);
    const uint low = from.toUInt(nullptr, 16);
    const uint high = digitsOf(last).toUInt(nullptr, 16);
    if (!turns || high < low || high - low > 0xff) { // a range goes through one byte
        rows << first + last + letters;
        return;
    }
    const uint end = digits.last(4).toUInt(nullptr, 16);
    for (uint code = low; code <= high; ++code) {
        const QByteArray sign = '<' + QByteArray::number(code, 16).rightJustified(from.size(), '0') + '>';
        const QByteArray own = '<' + digits.chopped(4) + QByteArray::number((end + code - low) & 0xffff, 16).rightJustified(4, '0') + '>';
        rows << sign + sign + turned(own, changed);
    }
}

} // namespace

QByteArray letterMapOn(QByteArrayView line) {
    constexpr QByteArrayView key{"\"/ToUnicode\": \""};
    const qsizetype at = line.indexOf(key);
    if (at < 0) return {};
    const QByteArrayView rest = line.sliced(at + key.size());
    const qsizetype end = rest.indexOf('"');
    return end > 0 && rest.first(end).endsWith(" R") ? rest.first(end).toByteArray() : QByteArray{};
}

QStringList letterMaps(const QString& qpdf, const QString& path, const QString& password) {
    QStringList maps;
    QByteArray rest;
    (void)qpdfjson::runQpdfForBytes(qpdf, {QStringLiteral("--json=2"), QStringLiteral("--json-key=qpdf")}, {path}, password, [&](const QByteArray& piece) {
        rest += piece;
        const qsizetype whole = rest.lastIndexOf('\n') + 1;
        for (qsizetype from = 0; from < whole;) {
            const qsizetype end = rest.indexOf('\n', from) + 1;
            if (const QByteArray map = letterMapOn(QByteArrayView{rest}.sliced(from, end - from)); !map.isEmpty()) maps << QString::fromLatin1(map);
            from = end;
        }
        rest.remove(0, whole);
    });
    maps.removeDuplicates();
    return maps;
}

QByteArray turnedMap(const QByteArray& map) {
    constexpr qsizetype mostInSection = 100; // as the format asks
    QByteArray out;
    bool changed = false;
    qsizetype done = 0;
    while (true) {
        const qsizetype chars = map.indexOf("beginbfchar", done);
        const qsizetype ranges = map.indexOf("beginbfrange", done);
        if (chars < 0 && ranges < 0) break;
        const bool range = chars < 0 || (ranges >= 0 && ranges < chars);
        const qsizetype start = range ? ranges : chars;
        const QByteArray name = range ? QByteArrayLiteral("bfrange") : QByteArrayLiteral("bfchar");
        const qsizetype body = start + 5 + name.size();
        const qsizetype end = map.indexOf("end" + name, body);
        if (end < 0) break;
        const auto parts = partsOf(QByteArrayView{map}.sliced(body, end - body));
        QByteArrayList rows;
        const std::size_t step = range ? 3 : 2;
        for (std::size_t i = 0; i + step <= parts.size(); i += step) {
            const QByteArray& letters = parts[i + step - 1];
            if (letters.startsWith('[')) rows << parts[i] + parts[i + 1] + turnedList(letters, changed);
            else if (range) addRange(parts[i], parts[i + 1], letters, rows, changed);
            else rows << parts[i] + turned(letters, changed);
        }
        // The number of rows stands before the word.
        qsizetype before = start;
        while (before > done && isSpace(map[before - 1])) --before;
        while (before > done && map[before - 1] >= '0' && map[before - 1] <= '9') --before;
        out += map.sliced(done, before - done);
        for (qsizetype i = 0; i < rows.size(); i += mostInSection) {
            const auto some = rows.mid(i, mostInSection);
            out += QByteArray::number(some.size()) + " begin" + name + '\n' + some.join('\n') + "\nend" + name + '\n';
        }
        done = end + 3 + name.size();
    }
    return changed ? out + map.sliced(done) : map;
}

QByteArray readingCopy(const QString& qpdf, const QString& path, const QString& password, const QStringList& maps) {
    constexpr qsizetype mostAtOnce = 1000; // on one command line
    QJsonObject changed;
    int lastObject = 0;
    for (qsizetype from = 0; from < maps.size(); from += mostAtOnce) {
        QStringList arguments{QStringLiteral("--json=2"), QStringLiteral("--json-key=qpdf"), QStringLiteral("--json-stream-data=inline"),
                              QStringLiteral("--decode-level=generalized")};
        for (const QString& map : maps.mid(from, mostAtOnce)) arguments << QStringLiteral("--json-object=") + map.chopped(2).replace(u' ', u',');
        const auto read = qpdfjson::runQpdf(qpdf, arguments, {path}, password);
        if (!read.readable()) return {};
        const QJsonArray parts = QJsonDocument::fromJson(read.output).object().value(QStringLiteral("qpdf")).toArray();
        lastObject = parts.at(0).toObject().value(QStringLiteral("maxobjectid")).toInt();
        const QJsonObject objects = parts.at(1).toObject();
        for (auto it = objects.begin(); it != objects.end(); ++it) {
            const QJsonObject stream = it.value().toObject().value(QStringLiteral("stream")).toObject();
            if (stream.isEmpty() || stream.value(QStringLiteral("dict")).toObject().contains(QStringLiteral("/Filter"))) continue; // could not be read
            const QByteArray map = QByteArray::fromBase64(stream.value(QStringLiteral("data")).toString().toLatin1());
            const QByteArray right = turnedMap(map);
            if (right == map) continue;
            changed.insert(it.key(), QJsonObject{{QStringLiteral("stream"), QJsonObject{{QStringLiteral("data"), QString::fromLatin1(right.toBase64())},
                                                                                        {QStringLiteral("dict"), QJsonObject{}}}}});
        }
    }
    if (changed.isEmpty()) return {};
    const QJsonObject header{{QStringLiteral("jsonversion"), 2}, {QStringLiteral("maxobjectid"), lastObject}};
    const QTemporaryDir folder;
    QFile update{folder.filePath(QStringLiteral("maps.json"))}; // nothing of the text is in it
    if (!folder.isValid() || !update.open(QIODevice::WriteOnly)) return {};
    update.write(QJsonDocument{QJsonObject{{QStringLiteral("qpdf"), QJsonArray{header, changed}}}}.toJson(QJsonDocument::Compact));
    update.close();
    auto copy = qpdfjson::runQpdfForBytes(qpdf, {QStringLiteral("--update-from-json=") + qpdfjson::pathForQpdf(update.fileName()), QStringLiteral("--stream-data=preserve")},
                                          {path, QStringLiteral("-")}, password);
    return copy.readable() ? std::move(copy.output) : QByteArray{};
}

} // namespace atlas::app
