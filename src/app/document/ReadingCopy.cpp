#include "app/document/ReadingCopy.h"

#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/QpdfJson.h"
#include "app/document/QpdfOutlineWriter.h"

#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QPdfSelection>
#include <QTemporaryDir>

#include <algorithm>
#include <iterator>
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

QJsonObject streamOf(const QByteArray& data) {
    return {{QStringLiteral("stream"), QJsonObject{{QStringLiteral("data"), QString::fromLatin1(data.toBase64())}, {QStringLiteral("dict"), QJsonObject{}}}}};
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

// The maps that have to be turned, as qpdf objects.
QJsonObject turnedMaps(const QString& qpdf, const QString& path, const QString& password, const QStringList& maps, int& lastObject) {
    constexpr qsizetype mostAtOnce = 1000; // on one command line
    QJsonObject changed;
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
            if (right != map) changed.insert(it.key(), streamOf(right));
        }
    }
    return changed;
}

// The engine leaves out text without any width. Letters with an outline are as wide as the
// line of it, so every page begins by asking for a very thin one.
QByteArray withLoneSpaces(const QString& qpdf, const QString& path, const QString& password, QJsonObject changed) {
    const PdfSourceOutline source = QpdfOutlineWriter::read(qpdf, path, password);
    if (!source.ok) return {};
    const QString outline = QString::number(source.maxObjectId + 1) + QStringLiteral(" 0 R");
    changed.insert(QStringLiteral("obj:") + outline, streamOf("2 Tr 0.05 w\n"));
    for (const QString& ref : source.pageRefs) {
        QJsonObject page = source.objects.dict(ref);
        QJsonArray contents = QpdfOutlineWriter::pageContents(source, page);
        if (contents.isEmpty()) continue;
        contents.prepend(outline);
        page.insert(QStringLiteral("/Contents"), contents);
        changed.insert(QStringLiteral("obj:") + ref, QJsonObject{{QStringLiteral("value"), page}});
    }
    return QpdfOutlineWriter::updateDocument(source, changed);
}

QByteArray updated(const QString& qpdf, const QString& path, const QString& password, const QByteArray& update) {
    const QTemporaryDir folder;
    QFile file{folder.filePath(QStringLiteral("update.json"))}; // nothing of the text is in it
    if (update.isEmpty() || !folder.isValid() || !file.open(QIODevice::WriteOnly)) return {};
    file.write(update);
    file.close();
    auto copy = qpdfjson::runQpdfForBytes(qpdf, {QStringLiteral("--update-from-json=") + qpdfjson::pathForQpdf(file.fileName()), QStringLiteral("--stream-data=preserve")},
                                          {path, QStringLiteral("-")}, password);
    return copy.readable() ? std::move(copy.output) : QByteArray{};
}

struct Sample final {
    QString letters; // sorted
    int joined{};    // so long that they must be several
};

// Some pages from all over the book.
Sample sampleOf(QPdfDocument& document) {
    constexpr int pages = 24;
    constexpr int longest = 13; // letters of a word, without vowel signs
    Sample sample;
    const int count = document.pageCount();
    for (int i = 0; i < std::min(pages, count); ++i) {
        const QString text = document.getAllText(static_cast<int>(static_cast<qint64>(count) * i / std::min(pages, count))).text();
        int length = 0;
        for (const QChar c : text) {
            if (!c.isSpace()) sample.letters += c;
            const bool letter = c.isLetter() && isRightToLeft(c.unicode());
            length = letter ? length + 1 : c.isMark() ? length : 0;
            if (length == longest + 1) ++sample.joined;
        }
    }
    std::ranges::sort(sample.letters);
    return sample;
}

// In some badly made books the lone spaces stand for signs, or letters get lost. A few
// marks the engine had left out may come back. Both are sorted.
bool keepsLetters(const QString& before, const QString& after) {
    QString lost, found;
    std::ranges::set_difference(before, after, std::back_inserter(lost));
    std::ranges::set_difference(after, before, std::back_inserter(found));
    return std::ranges::none_of(lost, [](QChar c) { return c.isLetter(); }) && found.size() * 200 <= before.size();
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

std::unique_ptr<LoadedPdf> loadPdf(const QByteArray& bytes, const QString& password) {
    auto loaded = std::make_unique<LoadedPdf>();
    loaded->bytes.setData(bytes);
    loaded->bytes.open(QIODevice::ReadOnly);
    QPdfDocument& document = loaded->document;
    if (!password.isEmpty()) document.setPassword(password);
    document.load(&loaded->bytes);
    if (document.status() == QPdfDocument::Status::Loading) {
        QEventLoop loop;
        QObject::connect(&document, &QPdfDocument::statusChanged, &loop, [&loop](QPdfDocument::Status status) {
            if (status != QPdfDocument::Status::Loading) loop.quit();
        });
        if (document.status() == QPdfDocument::Status::Loading) loop.exec();
    }
    return document.status() == QPdfDocument::Status::Ready ? std::move(loaded) : nullptr;
}

std::unique_ptr<LoadedPdf> readingCopy(QPdfDocument& book, const QString& path, const QString& password, const QStringList& maps) {
    if (maps.isEmpty()) return {};
    const QString qpdf = QpdfInspector::locate();
    int lastObject = 0;
    const QJsonObject right = turnedMaps(qpdf, path, password, maps, lastObject);
    const auto load = [&](const QByteArray& update) {
        auto copy = loadPdf(updated(qpdf, path, password, update), password);
        return copy && copy->document.pageCount() == book.pageCount() ? std::move(copy) : nullptr;
    };
    // The maps change the order of the letters, not the letters, so the book itself can be compared.
    if (const Sample now = sampleOf(book); now.joined >= 2) {
        if (auto spaced = load(withLoneSpaces(qpdf, path, password, right))) {
            const Sample then = sampleOf(spaced->document);
            if (keepsLetters(now.letters, then.letters) && then.joined * 2 <= now.joined) return spaced;
        }
    }
    if (right.isEmpty()) return {};
    const QJsonObject header{{QStringLiteral("jsonversion"), 2}, {QStringLiteral("maxobjectid"), lastObject}};
    return load(QJsonDocument{QJsonObject{{QStringLiteral("qpdf"), QJsonArray{header, right}}}}.toJson(QJsonDocument::Compact));
}

} // namespace atlas::app
