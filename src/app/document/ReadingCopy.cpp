#include "app/document/ReadingCopy.h"

#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/FontLetters.h"
#include "app/document/LetterMap.h"
#include "app/document/QpdfJson.h"
#include "app/document/VowelPlaces.h"

#include <QDeadlineTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QMap>
#include <QPdfSelection>
#include <QRegularExpression>
#include <QSet>
#include <QThread>

#include <algorithm>
#include <iterator>
#include <optional>
#include <vector>

namespace atlas::app {
namespace {

using lettermap::digitsOf;
using lettermap::partsOf;

bool isRightToLeft(char16_t c) {
    return (c >= 0x590 && c <= 0x8ff) || (c >= 0xfb1d && c <= 0xfdff) || (c >= 0xfe70 && c <= 0xfefc);
}

bool isSpace(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0'; }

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

// A stream to be written into the copy, by the number of its object.
struct Stream final {
    QByteArray data;
    QJsonObject dict; // as qpdf's JSON has it, without what tells how the data is packed
};
using Streams = QMap<int, Stream>;

// A value of qpdf's JSON as it is written in a PDF.
QByteArray written(const QJsonValue& value) {
    const auto name = [](const QString& text) {
        QByteArray out{"/"};
        for (const char c : text.sliced(1).toUtf8()) {
            const bool plain = c > ' ' && c < 0x7f && !QByteArrayView{"()<>[]{}/%#"}.contains(c);
            out += plain ? QByteArray(1, c) : '#' + QByteArray(1, c).toHex();
        }
        return out;
    };
    switch (value.type()) {
    case QJsonValue::Bool: return value.toBool() ? "true" : "false";
    case QJsonValue::Double: return QByteArray::number(value.toDouble(), 'f', QLocale::FloatingPointShortest);
    case QJsonValue::Array: {
        QByteArrayList parts;
        for (const QJsonValue& part : value.toArray()) parts << written(part);
        return '[' + parts.join(' ') + ']';
    }
    case QJsonValue::Object: {
        QByteArray out{"<<"};
        const QJsonObject object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it) out += (it.key().startsWith(u"n:") ? it.key().sliced(2).toUtf8() : name(it.key())) + ' ' + written(it.value()) + ' ';
        return out + ">>";
    }
    case QJsonValue::String: {
        const QString text = value.toString();
        if (text.startsWith(u'/')) return name(text);
        if (text.startsWith(u"n:")) return text.sliced(2).toUtf8();
        if (text.startsWith(u"b:")) return '<' + text.sliced(2).toLatin1() + '>';
        if (!text.startsWith(u"u:")) return text.toLatin1(); // "12 0 R"
        QByteArray out{"<feff"};
        for (const QChar c : text.sliced(2)) out += QByteArray::number(c.unicode(), 16).rightJustified(4, '0');
        return out + '>';
    }
    default: return "null";
    }
}

// first, last and the letters of first: those of the next ones differ in the last letter only.
void addRange(const QByteArray& first, const QByteArray& last, const QByteArray& letters, QByteArrayList& rows, bool& changed) {
    const QByteArray digits = digitsOf(letters);
    const QByteArray from = digitsOf(first);
    bool turns = false;
    (void)turned(letters, turns);
    const uint low = from.toUInt(nullptr, 16);
    const uint high = digitsOf(last).toUInt(nullptr, 16);
    constexpr qsizetype longest = 4 * 32; // digits; no real sign stands for so much
    if (!turns || high < low || high - low > 0xff || digits.size() > longest) { // a range goes through one byte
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

// All the maps of a book together. A PDF can be made to fill the memory with them.
constexpr qsizetype kMostOfMaps = 128 * 1024 * 1024;

int objectOf(QStringView name) { return name.sliced(4).chopped(4).toInt(); } // "obj:12 0 R"

// The data of some streams of the book, by the name of the object ("obj:12 0 R").
QHash<QString, QByteArray> streams(const QString& qpdf, const QString& path, const QString& password, const QStringList& refs, qsizetype mostAtOnce,
                                   int* lastObject = nullptr) {
    QHash<QString, QByteArray> found;
    std::vector<QStringList> waiting; // from the last to the first
    for (qsizetype from = 0; from < refs.size(); from += mostAtOnce) waiting.insert(waiting.begin(), refs.mid(from, mostAtOnce));
    constexpr qsizetype mostOutput = 256 * 1024 * 1024; // packed data can become a thousand times as large
    constexpr qsizetype mostOfAll = 256 * 1024 * 1024;
    qsizetype size = 0;
    int halvings = 12; // each reads the whole book again
    while (!waiting.empty() && size < mostOfAll) {
        const QStringList some = std::move(waiting.back());
        waiting.pop_back();
        QStringList arguments{QStringLiteral("--json=2"), QStringLiteral("--json-key=qpdf"), QStringLiteral("--json-stream-data=inline"),
                              QStringLiteral("--decode-level=generalized")};
        const qsizetype usual = arguments.size();
        for (const QString& ref : some)
            if (qpdfjson::isRef(ref)) arguments << QStringLiteral("--json-object=") + ref.chopped(2).replace(u' ', u',');
        if (arguments.size() == usual) continue; // qpdf would tell everything
        QByteArray output;
        bool tooMuch = false;
        const auto read = qpdfjson::runQpdfForBytes(qpdf, arguments, {path}, password, [&](const QByteArray& piece) {
            tooMuch = output.size() + piece.size() > mostOutput;
            if (!tooMuch) output += piece;
            return !tooMuch;
        });
        if (tooMuch) {
            if (some.size() < 2) continue;
            if (--halvings < 0) return found;
            waiting.push_back(some.mid(some.size() / 2));
            waiting.push_back(some.first(some.size() / 2));
            continue;
        }
        if (!read.readable()) return {};
        const QJsonArray parts = QJsonDocument::fromJson(qpdfjson::validUtf8(std::move(output))).object().value(QStringLiteral("qpdf")).toArray();
        if (lastObject) *lastObject = parts.at(0).toObject().value(QStringLiteral("maxobjectid")).toInt();
        const QJsonObject objects = parts.at(1).toObject();
        for (auto it = objects.begin(); it != objects.end(); ++it) {
            const QJsonObject stream = it.value().toObject().value(QStringLiteral("stream")).toObject();
            if (stream.isEmpty() || stream.value(QStringLiteral("dict")).toObject().contains(QStringLiteral("/Filter"))) continue; // could not be read
            size += found.insert(it.key(), QByteArray::fromBase64(stream.value(QStringLiteral("data")).toString().toLatin1()))->size();
        }
    }
    return found;
}

// The maps of a book as they are, and with the letters its fonts know.
struct Maps final {
    QHash<QString, QByteArray> own, gaps, all;
    int lastObject{};
};

Maps readMaps(const QString& qpdf, const QString& path, const QString& password, const BookFonts& fonts) {
    Maps maps;
    maps.own = streams(qpdf, path, password, fonts.maps, 1000, &maps.lastObject); // on one command line
    const QDeadlineTimer enough{60000}; // real books are done in a few seconds
    qsizetype size = 0;
    QHash<QString, QStringList> named; // by the file of the font
    for (auto it = maps.own.begin(); it != maps.own.end(); ++it) {
        const auto letters = lettermap::read(it.value());
        const auto any = [&](auto&& of) { return std::ranges::any_of(letters, [&](const QString& text) { return std::ranges::any_of(text, of); }); };
        // Arabic or Urdu, or a map that names nothing but spaces and signs without a meaning.
        const bool right = any([](QChar c) { return isRightToLeft(c.unicode()); }) ||
                           (!letters.isEmpty() && !any([](QChar c) { return !c.isSpace() && !c.isNull() && c.category() != QChar::Other_PrivateUse && c != QChar::ReplacementCharacter; }));
        if (const QString file = fonts.files.value(it.key().sliced(4)); right && !file.isEmpty()) named[QStringLiteral("obj:") + file] << it.key();
    }
    QStringList files;
    for (auto it = named.keyBegin(); it != named.keyEnd(); ++it) files << it->sliced(4);
    constexpr qsizetype someFiles = 200; // qpdf reads the whole book each time
    for (qsizetype from = 0; from < files.size(); from += someFiles) {
        const auto read = streams(qpdf, path, password, files.mid(from, someFiles), someFiles);
        for (auto it = read.begin(); it != read.end(); ++it) {
            if (enough.hasExpired() || size > kMostOfMaps || QThread::currentThread()->isInterruptionRequested()) return maps;
            const FontLetters font{it.value()};
            if (font.isEmpty()) continue;
            for (const QString& map : named.value(it.key())) {
                const QByteArray own = maps.own.value(map);
                if (const QByteArray some = mendedMap(own, font, Mend::gaps); some != own) {
                    size += some.size();
                    maps.gaps.insert(map, some);
                }
                if (const QByteArray every = mendedMap(own, font, Mend::all); every != own) {
                    size += every.size();
                    maps.all.insert(map, every);
                }
            }
        }
    }
    return maps;
}

// What has to be written into the copy: maps turned round, some of them mended before.
Streams changedMaps(const Maps& maps, const QHash<QString, QByteArray>& mended) {
    Streams changed;
    qsizetype size = 0;
    for (auto it = maps.own.begin(); it != maps.own.end(); ++it) {
        const QByteArray right = turnedMap(mended.value(it.key(), it.value()));
        if (right == it.value()) continue;
        if ((size += right.size()) > kMostOfMaps) return {};
        changed.insert(objectOf(it.key()), {right, {}});
    }
    return changed;
}

// The book with new streams written behind it, as a program does that adds to a PDF: no
// second run of qpdf over the whole book. Nothing when that cannot be done here: a locked
// book, or one whose end is not as it should be.
QByteArray withStreams(QByteArray book, const Streams& streams, int lastObject) {
    constexpr qsizetype end = 2048;
    constexpr int mostObjects = 4 * 1024 * 1024; // the engine knows no higher number
    const qsizetype mark = book.lastIndexOf("startxref");
    if (!book.startsWith("%PDF-") || mark < book.size() - end || mark < 0 || streams.isEmpty() || lastObject + 1LL >= mostObjects) return {};
    const QByteArray number = book.sliced(mark + 9, std::min<qsizetype>(40, book.size() - mark - 9)).simplified();
    const qsizetype table = number.first(std::max<qsizetype>(number.indexOf(' '), 0)).toLongLong();
    if (table <= 0 || table >= mark) return {};
    const bool plain = QByteArrayView{book}.sliced(table).startsWith("xref");
    const qsizetype start = plain ? book.indexOf("trailer", table) : table;
    const qsizetype stop = start < 0 ? -1 : book.indexOf(plain ? "startxref" : "stream", start);
    if (stop < 0 || stop - start > 64 * 1024) return {};
    const QByteArray trailer = book.sliced(start, stop - start);
    static const QRegularExpression root{QStringLiteral("/Root\\s+(\\d+\\s+\\d+\\s+R)")};
    const auto found = root.match(QString::fromLatin1(trailer));
    if (!found.hasMatch() || trailer.contains("/Encrypt") || (!plain && !trailer.contains("/XRef"))) return {};

    QByteArray out = std::move(book);
    out.reserve(out.size() + out.size() / 8);
    out += '\n';
    QMap<int, qsizetype> places;
    const auto write = [&](int object, const QByteArray& dictionary, const QByteArray& data) {
        out += QByteArray::number(object) + " 0 obj\n<<" + dictionary + "/Length " + QByteArray::number(data.size()) + ">>\nstream\n" + data + "\nendstream\nendobj\n";
    };
    for (auto it = streams.begin(); it != streams.end(); ++it) {
        places.insert(it.key(), out.size());
        QByteArray dictionary = it->dict.isEmpty() ? QByteArray{} : written(it->dict).sliced(2).chopped(2);
        constexpr qsizetype worthPacking = 1024;
        const bool packed = it->data.size() > worthPacking;
        if (packed) dictionary += "/Filter/FlateDecode";
        write(it.key(), dictionary, packed ? qCompress(it->data, 1).sliced(4) : it->data);
    }
    const QByteArray common = "/Root " + found.captured(1).toLatin1() + "/Prev " + QByteArray::number(table) + "/Size " + QByteArray::number(lastObject + 2);
    const qsizetype place = out.size();
    if (plain) {
        out += "xref\n";
        for (auto it = places.begin(); it != places.end(); ++it)
            out += QByteArray::number(it.key()) + " 1\n" + QByteArray::number(it.value()).rightJustified(10, '0') + " 00000 n \n";
        out += "trailer\n<<" + common + ">>\n";
    } else {
        QByteArray rows, index;
        places.insert(lastObject + 1, place);
        for (auto it = places.begin(); it != places.end(); ++it) {
            index += QByteArray::number(it.key()) + " 1 ";
            rows += '\1';
            for (int shift = 32; shift >= 0; shift -= 8) rows += static_cast<char>(it.value() >> shift & 0xff);
            rows += '\0';
        }
        write(lastObject + 1, "/Type/XRef/W[1 5 1]/Index[" + index + "]" + common, rows);
    }
    return out + "startxref\n" + QByteArray::number(place) + "\n%%EOF\n";
}

// The engine leaves out text without any width. Letters with an outline are as wide as the
// line of it, so the drawing of a page begins by asking for a very thin one.
constexpr QByteArrayView kThinOutline{"2 Tr 0.05 w\n"};

// A book that cannot be added to as it is, written anew by qpdf without its lock. It never
// leaves the memory. The objects get other numbers in it.
struct Anew final {
    QByteArray bytes;
    qsizetype size{}; // without what was written behind it
    QHash<int, int> numbers; // from those of the book
    int lastObject{};
};

Anew writtenAnew(const QString& qpdf, const QString& path, const QString& password, qsizetype sizeOfBook) {
    // The data of the book stays packed. What it says of its objects does not, and can be made to grow without end.
    const qsizetype most = 2 * sizeOfBook + 64 * 1024 * 1024;
    auto run = qpdfjson::runQpdfForBytes(qpdf, {QStringLiteral("--decrypt"), QStringLiteral("--qdf"), QStringLiteral("--object-streams=disable"), QStringLiteral("--preserve-unreferenced"),
                                                QStringLiteral("--stream-data=preserve"), QStringLiteral("--normalize-content=n")},
                                         {path, QStringLiteral("-")}, password, {}, most);
    const qsizetype mark = run.output.lastIndexOf("startxref\n");
    if (!run.readable() || mark < 0) return {};
    Anew anew;
    anew.bytes = std::move(run.output);
    anew.size = anew.bytes.size();
    const QByteArray& book = anew.bytes;
    // "xref", "0 <how many>" and then a row of twenty signs for each object
    const qsizetype table = book.sliced(mark + 10, std::min<qsizetype>(20, book.size() - mark - 10)).split('\n').first().toLongLong();
    if (table <= 0 || table >= mark || !QByteArrayView{book}.sliced(table).startsWith("xref\n0 ")) return {};
    const qsizetype rows = book.indexOf('\n', table + 7) + 1;
    const qsizetype count = rows > 0 ? book.sliced(table + 7, rows - table - 8).toLongLong() : 0;
    constexpr qsizetype row = 20;
    if (count < 2 || count > (mark - rows) / row) return {};
    // In this form qpdf writes before an object which number it had.
    constexpr QByteArrayView before{"\n%% Original object ID: "};
    for (qsizetype at = book.indexOf(before); at >= 0; at = book.indexOf(before, at + 1)) {
        if (QThread::currentThread()->isInterruptionRequested()) return {};
        const qsizetype from = at + before.size(), end = book.indexOf('\n', from);
        if (end < 0 || end - from > 24) continue;
        const QByteArrayList was = book.sliced(from, end - from).split(' ');
        const int now = book.sliced(end + 1, std::min<qsizetype>(12, book.size() - end - 1)).split(' ').first().toInt();
        // The same words can stand in the data of a book. The table knows where the object is.
        if (was.size() != 2 || now <= 0 || now >= count || book.sliced(rows + now * row, 10).toLongLong() != end + 1) continue;
        anew.numbers.insert(was[0].toInt(), now);
    }
    anew.lastObject = static_cast<int>(count) - 1;
    return anew;
}

// The same value with the numbers that its objects have there.
QJsonValue renumbered(const QJsonValue& value, const QHash<int, int>& numbers) {
    if (value.isArray()) {
        QJsonArray out;
        for (const QJsonValue& part : value.toArray()) out << renumbered(part, numbers);
        return out;
    }
    if (value.isObject()) {
        QJsonObject out = value.toObject();
        for (auto it = out.begin(); it != out.end(); ++it) it.value() = renumbered(it.value(), numbers);
        return out;
    }
    if (!qpdfjson::isRef(value)) return value;
    const int now = numbers.value(value.toString().section(u' ', 0, 0).toInt());
    return now > 0 ? QJsonValue{QStringLiteral("%1 0 R").arg(now)} : QJsonValue{};
}

Streams renumbered(const Streams& streams, const QHash<int, int>& numbers) {
    Streams out;
    for (auto it = streams.begin(); it != streams.end(); ++it) {
        const int now = numbers.value(it.key());
        if (now <= 0) continue; // the others are still worth it
        out.insert(now, {it->data, renumbered(it->dict, numbers).toObject()});
    }
    return out;
}

// The commonest words of Arabic, Urdu and Persian. A book read rightly is full of them.
bool isCommon(QStringView word) {
    static const QSet<QString> common = [] {
        const QString words = QStringLiteral(
            "في من على الله أن إلى ما لا قال عن هذا كان إن وقد أو عليه ولا التي الذي ذلك بن أبي به وهو له لم ثم كل بين هو فيه بعد قوله رسول وسلم كما وفي ومن غير "
            "فإن هذه حديث رواه محمد عبد ابن فيما مما لما فلا أما إنما الذين الناس أهل أنه أنها لأن حتى عند ذكر قالوا عليهم وقال وكان کے کی میں ہے اور سے کو کا نے کہ اس پر ہیں ہو تو بھی یہ جو نہیں کر ان ہوا تھا گیا وہ ہی در از که این است را با برای کیا جس بعد گئی تھی تھے لیے والے کرنے ہوتا انہوں اپنے");
        const QStringList list = words.split(u' ');
        return QSet<QString>{list.begin(), list.end()};
    }();
    return common.contains(word.toString());
}

// The streams of a page or of a form, one after the other.
struct Drawing final {
    QStringList streams;
    PageFonts fonts;
    bool form{};
    bool vowels{};
};

struct Drawings final {
    qpdfjson::Objects objects;
    std::vector<Drawing> all;
    QHash<QString, int> uses; // of each stream
};

Drawings drawingsOf(const BookFonts& fonts, const Maps& maps, const QHash<QString, QByteArray>& mended) {
    Drawings out;
    out.objects.map = QJsonDocument::fromJson('{' + (fonts.objects.endsWith(',') ? fonts.objects.chopped(1) : fonts.objects) + '}').object();
    const auto& objects = out.objects;
    const auto dictOf = [&](const QJsonValue& value) { return value.isString() ? objects.dict(value.toString()) : value.toObject(); };

    QHash<QString, std::shared_ptr<const PageFont>> known; // by the object of the map
    const auto fontOf = [&](const QJsonObject& font) -> std::shared_ptr<const PageFont> {
        const QString map = QStringLiteral("obj:") + font.value(QStringLiteral("/ToUnicode")).toString();
        const bool twoBytes = font.value(QStringLiteral("/Subtype")).toString() == QStringLiteral("/Type0");
        if (!maps.own.contains(map) || (twoBytes && font.value(QStringLiteral("/Encoding")).toString() != QStringLiteral("/Identity-H"))) return {};
        if (const auto found = known.constFind(map); found != known.cend()) return *found;
        auto made = std::make_shared<PageFont>();
        made->twoBytes = twoBytes;
        const auto letters = lettermap::read(mended.value(map, maps.own.value(map)));
        for (auto it = letters.begin(); it != letters.end(); ++it)
            if (const SignKind kind = kindOf(it.value()); kind != SignKind::letter) made->kinds.insert(it.key(), kind);
        known.insert(map, made);
        return made;
    };

    QSet<QString> forms;
    QHash<QString, QJsonValue> lent; // to a form that does not say what it uses: the fonts of the page
    struct Form final {
        QString ref;
        QJsonObject resources;
        bool borrowed{}; // it does not say what it uses, so it uses what the page does
    };
    std::vector<Form> waiting;
    constexpr qsizetype mostNames = 500'000; // of fonts, forms and streams: many pages can share one long list
    qsizetype names = 0;
    const auto add = [&](const QStringList& contents, const QJsonObject& resources, bool form, bool borrowed) {
        const QJsonObject listed = dictOf(resources.value(QStringLiteral("/Font")));
        // A borrowed list has been gone through where it belongs.
        const QJsonObject drawn = borrowed ? QJsonObject{} : dictOf(resources.value(QStringLiteral("/XObject")));
        if ((names += contents.size() + listed.size() + drawn.size()) > mostNames) return;
        Drawing drawing{contents, {}, form, false};
        for (auto it = listed.begin(); it != listed.end(); ++it)
            if (auto font = fontOf(dictOf(it.value()))) drawing.fonts.insert(plainName(it.key().startsWith(u"n:") ? it.key().sliced(2).toUtf8() : written(it.key())), std::move(font));
        drawing.vowels = std::ranges::any_of(drawing.fonts, [](const auto& font) { return std::ranges::any_of(font->kinds, [](SignKind kind) { return kind == SignKind::vowel; }); });
        for (const QString& ref : contents) ++out.uses[ref];
        if (QSet<QString>{contents.begin(), contents.end()}.size() < contents.size()) drawing.vowels = false; // something is drawn twice, so it has no one place
        if (!contents.isEmpty()) out.all.push_back(std::move(drawing));
        for (const QJsonValue& used : drawn) {
            if (!qpdfjson::isRef(used)) continue;
            const QString ref = used.toString();
            if (const auto fontsOf = lent.constFind(ref); fontsOf != lent.cend() && *fontsOf != resources.value(QStringLiteral("/Font"))) ++out.uses[ref]; // means something else here
            const QJsonObject dict = objects.dict(ref);
            if (dict.value(QStringLiteral("/Subtype")).toString() != QStringLiteral("/Form") || forms.contains(ref)) continue;
            forms.insert(ref);
            const QJsonObject own = dictOf(dict.value(QStringLiteral("/Resources")));
            if (own.isEmpty()) lent.insert(ref, resources.value(QStringLiteral("/Font")));
            waiting.push_back({ref, own.isEmpty() ? resources : own, own.isEmpty()});
        }
    };
    for (const QJsonValue& object : objects.map) {
        if (names > mostNames || QThread::currentThread()->isInterruptionRequested()) return {}; // what is shared is not known
        const QJsonObject page = object.toObject().value(QStringLiteral("value")).toObject();
        if (page.value(QStringLiteral("/Type")).toString() != QStringLiteral("/Page")) continue;
        const QJsonValue drawn = page.value(QStringLiteral("/Contents"));
        const QJsonArray listed = objects.resolve(drawn).toArray();
        QStringList contents;
        for (const QJsonValue& one : listed) contents << one.toString();
        if (!std::ranges::all_of(listed, qpdfjson::isRef)) contents.clear(); // only a reference may reach qpdf
        if (listed.isEmpty() && qpdfjson::isRef(drawn)) contents << drawn.toString();
        add(contents, dictOf(qpdfjson::inherited(objects, page, QStringLiteral("/Resources"))), false, false);
        while (!waiting.empty()) {
            const Form form = std::move(waiting.back());
            waiting.pop_back();
            add({form.ref}, form.resources, true, form.borrowed);
        }
    }
    return out;
}

// The drawings as the engine reads them rightly: the vowel signs that it tears from their
// letters beside them, or with nothing changed yet.
struct Placed final {
    Streams streams;
    QList<int> first; // where a drawing begins
};

Placed placed(const QString& qpdf, const QString& path, const QString& password, const Drawings& drawings, bool vowels) {
    const QDeadlineTimer enough{60000};
    constexpr qsizetype mostAtOnce = 500;             // on one command line
    constexpr qint64 packedAtOnce = 8 * 1024 * 1024;  // some six times that when unpacked
    constexpr qint64 usual = 32 * 1024;               // where the length is not told
    std::vector<const Drawing*> parts;
    for (const Drawing& drawing : drawings.all)
        if (drawing.vowels || !vowels) parts.push_back(&drawing);
    Placed out;
    qsizetype size = 0;
    for (std::size_t from = 0; from < parts.size();) {
        QStringList some;
        qint64 packed = 0;
        std::size_t to = from;
        for (; to < parts.size() && (to == from || (some.size() < mostAtOnce && packed < packedAtOnce)); ++to) {
            for (const QString& ref : parts[to]->streams) {
                some << ref;
                packed += static_cast<qint64>(drawings.objects.dict(ref).value(QStringLiteral("/Length")).toDouble(usual));
                if (!vowels) break;
            }
        }
        const auto read = streams(qpdf, path, password, some, mostAtOnce);
        for (; from < to; ++from) {
            if (QThread::currentThread()->isInterruptionRequested()) return {};
            if (enough.hasExpired() || size > kMostOfMaps) return out;
            const Drawing& part = *parts[from];
            QByteArrayList data;
            qsizetype together = 0;
            for (const QString& ref : part.streams) {
                if (const auto one = read.constFind(QStringLiteral("obj:") + ref); one != read.cend()) data << *one, together += one->size();
                if (!vowels) break;
            }
            if (data.isEmpty() || together > kLongestPage || (vowels && data.size() != part.streams.size())) continue;
            const QByteArrayList made = vowels ? withPlacedVowels(data, part.fonts) : data;
            bool shared = false; // with another page, where it may stand for something else
            for (qsizetype i = 0; i < made.size(); ++i) shared = shared || (made[i] != data[i] && drawings.uses.value(part.streams[i]) > 1);
            if (shared) continue;
            for (qsizetype i = 0; i < made.size(); ++i) {
                const int object = objectOf(QStringLiteral("obj:") + part.streams[i]);
                if ((i > 0 && made[i] == data[i]) || out.streams.contains(object)) continue;
                QJsonObject dict;
                if (part.form) {
                    dict = drawings.objects.dict(part.streams[i]);
                    for (const char* key : {"/Length", "/Filter", "/DecodeParms"}) dict.remove(QLatin1StringView{key});
                }
                if (i == 0) out.first << object;
                size += made[i].size();
                out.streams.insert(object, {made[i], dict});
            }
        }
    }
    return out;
}

Streams spaced(Placed placed) {
    for (const int object : std::as_const(placed.first)) placed.streams[object].data.prepend(kThinOutline);
    return std::move(placed.streams);
}

struct Sample final {
    QString letters; // sorted
    int vowels{}, torn{}; // vowel signs, and those without a letter before them
    int joined{};    // so long that they must be several
    qint64 inWords{}; // letters in Arabic and Urdu words
    qint64 inCommon{}; // of these, in common words of three letters or more: shorter ones come about by chance
    // A larger share of them, and none lost.
    [[nodiscard]] bool readsBetterThan(const Sample& other) const {
        return inCommon > 0 && inCommon >= other.inCommon && (other.inWords == 0 || inCommon * other.inWords > other.inCommon * inWords);
    }
};

// Some pages from all over the book.
Sample sampleOf(QPdfDocument& document) {
    constexpr int pages = 24;
    constexpr int longest = 13; // letters of a word, without vowel signs
    Sample sample;
    const int count = document.pageCount();
    for (int i = 0; i < std::min(pages, count); ++i) {
        const QString text = document.getAllText(static_cast<int>(static_cast<qint64>(count) * i / std::min(pages, count))).text();
        QString word;
        const auto end = [&] {
            if (word.isEmpty()) return;
            sample.inWords += word.size();
            if (word.size() > longest) ++sample.joined;
            if (word.size() > 2 && (isCommon(word) || isCommon(word.normalized(QString::NormalizationForm_KC)))) sample.inCommon += word.size();
            word.clear();
        };
        QChar before{u' '};
        for (const QChar c : text) {
            if (c >= QChar{0x064b} && c <= QChar{0x0652}) {
                ++sample.vowels;
                if (!before.isLetter() && !before.isMark()) ++sample.torn;
            }
            before = c;
            if (!c.isSpace()) sample.letters += c;
            if (c.isLetter() && isRightToLeft(c.unicode())) {
                if (c != QChar{0x0640}) word += c;
            } else if (!c.isMark()) {
                end();
            }
        }
        end();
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

// With the vowel signs put beside their letters. The engine takes two equal signs that lie
// close together for one, so a few may go, but hardly a letter. Torn text can also repeat
// letters that are drawn once; then more of the common words are whole without them.
bool readsWithPlacedVowels(const Sample& before, const Sample& after) {
    QString lost, found;
    std::ranges::set_difference(before.letters, after.letters, std::back_inserter(lost));
    std::ranges::set_difference(after.letters, before.letters, std::back_inserter(found));
    const auto letters = std::ranges::count_if(lost, [](QChar c) { return c.isLetter() && c != QChar{0x0640}; });
    const bool plainlyBetter = after.inCommon > 0 && after.inCommon * 100 >= before.inCommon * 103;
    return letters * (plainlyBetter ? 200 : 5000) <= before.letters.size() && lost.size() * 20 <= before.letters.size() && found.size() * 100 <= before.letters.size() &&
           after.inCommon >= before.inCommon &&
           (after.torn * 4 <= before.torn * 3 || (before.joined >= 2 && after.joined * 2 <= before.joined && after.torn * 20 <= before.torn * 21));
}

} // namespace

void FontFinder::finish() {
    constexpr qsizetype mostOfAll = 32 * 1024 * 1024;
    if (!text_.isEmpty() && !open_ && keeps_) {
        kept_ += text_;
        if (kept_.size() > mostOfAll) {
            kept_.clear();
            keeps_ = false;
        }
    }
    text_.clear();
    open_ = stream_ = row_ = tagged_ = parent_ = false;
    if (number_ != 0) {
        if (!now_.isEmpty()) objects_.insert(number_, now_);
        else if (list_ && listed_ == 1) lists_.insert(number_, only_);
    }
    now_ = {};
    number_ = listed_ = only_ = 0;
    list_ = below_ = false;
}

// Pages, fonts and forms. A book can have a hundred times as much in its tags and notes.
void FontFinder::keep(QByteArrayView line, QByteArrayView part) {
    constexpr qsizetype mostOfOne = 256 * 1024;
    constexpr qsizetype mostOfRow = 16 * 1024; // the streams of a page can be listed by themselves; the tags too, but these are long
    const qsizetype depth = line.indexOf('"');
    if (depth == 8) {
        stream_ = part.startsWith("\"stream\"");
        row_ = part.endsWith('[');
        if (!part.endsWith('{') && !part.endsWith('[')) open_ = false; // a number or a word
    } else if (depth == (stream_ ? 12 : 10)) {
        tagged_ = tagged_ || part.startsWith("\"/S\"");
        parent_ = parent_ || part.startsWith("\"/P\"");
        if ((tagged_ && parent_) || part.startsWith("\"/Type\": \"/Annot\"") || part.startsWith("\"/Type\": \"/StructElem\"") || part.startsWith("\"/Subtype\": \"/Image\"")) open_ = false;
    }
    if (!open_ || text_.size() > (row_ ? mostOfRow : mostOfOne)) {
        open_ = false;
        text_.clear();
        return;
    }
    text_ += part;
    if (line.startsWith("      }")) { // the end of the object
        open_ = false;
        if (!text_.endsWith(',')) text_ += ',';
    }
}

void FontFinder::line(QByteArrayView text) {
    // "12 0 R" at the end of the line
    const auto reference = [](QByteArrayView part) {
        const qsizetype start = part.lastIndexOf('"', part.lastIndexOf('"') - 1) + 1;
        const qsizetype end = part.indexOf('"', start);
        const QByteArrayView ref = start > 0 && end > start ? part.sliced(start, end - start) : QByteArrayView{};
        return ref.endsWith(" 0 R") ? ref : QByteArrayView{};
    };
    const auto numberOf = [&](QByteArrayView part) {
        const QByteArrayView ref = reference(part);
        return ref.isEmpty() ? 0 : ref.chopped(4).toInt();
    };
    constexpr QByteArrayView begins{"      \"obj:"};
    if (text.startsWith(begins)) {
        finish();
        number_ = text.sliced(begins.size()).first(std::max<qsizetype>(text.sliced(begins.size()).indexOf(' '), 0)).toInt();
        text_ = text.trimmed().toByteArray();
        open_ = keeps_;
        return;
    }
    if (number_ == 0) return;
    const QByteArrayView part = text.trimmed();
    if (open_) keep(text, part);
    if (part.startsWith("\"/")) {
        below_ = false;
        if (part.startsWith("\"/ToUnicode\"")) {
            now_.maps << reference(part).toByteArray();
        } else if (part.startsWith("\"/Subtype\"")) {
            if (!part.contains("\"/CIDFont")) ++now_.kinds;
        } else if (part.startsWith("\"/Encoding\"")) {
            now_.signsAreCodes = part.contains("\"/Identity-H\"");
        } else if (part.startsWith("\"/DescendantFonts\"")) {
            now_.below = numberOf(part);
            below_ = now_.below == 0;
        } else if (part.startsWith("\"/FontDescriptor\"")) {
            now_.descriptor = numberOf(part);
        } else if (part.startsWith("\"/FontFile2\"")) {
            now_.file = numberOf(part);
        } else if (part.startsWith("\"/CIDToGIDMap\"")) {
            now_.ownOrder = !part.contains("\"/Identity\"");
        }
    } else if (part.startsWith("\"value\": [")) {
        list_ = true;
    } else if (part.startsWith('"') && (below_ || list_)) {
        const int one = numberOf(part);
        if (below_ && one != 0) now_.below = one;
        if (list_ && ++listed_ == 1) only_ = one;
        below_ = false;
    }
}

BookFonts FontFinder::fonts() const {
    BookFonts fonts;
    auto objects = objects_;
    if (number_ != 0 && !now_.isEmpty()) objects.insert(number_, now_);
    for (const Object& font : std::as_const(objects)) {
        const Object below = objects.value(lists_.value(font.below, font.below));
        const int descriptor = font.descriptor != 0 ? font.descriptor : below.descriptor; // written inside the font itself
        const int file = objects.value(descriptor).file;
        const bool usable = font.kinds == 1 && font.maps.size() == 1 && font.signsAreCodes && !font.ownOrder && !below.ownOrder && file != 0;
        const QString name = usable ? QString::number(file) + QStringLiteral(" 0 R") : QString{};
        for (const QByteArray& one : font.maps) {
            if (one.isEmpty()) continue; // written there itself
            const QString map = QString::fromLatin1(one);
            if (const auto known = fonts.files.constFind(map); known == fonts.files.cend()) fonts.files.insert(map, name);
            else if (*known != name) fonts.files.insert(map, {}); // fonts that differ share it
        }
    }
    fonts.maps = fonts.files.keys();
    fonts.files.removeIf([](const auto& one) { return one.value().isEmpty(); });
    fonts.maps.sort();
    fonts.objects = keeps_ ? kept_ + (open_ ? QByteArray{} : text_) : QByteArray{};
    return fonts;
}

BookFonts bookFonts(const QString& qpdf, const QString& path, const QString& password) {
    FontFinder finder;
    QByteArray rest;
    (void)qpdfjson::runQpdfForBytes(qpdf, {QStringLiteral("--json=2"), QStringLiteral("--json-key=qpdf")}, {path}, password, [&](const QByteArray& piece) {
        rest += piece;
        const qsizetype whole = rest.lastIndexOf('\n') + 1;
        for (qsizetype from = 0; from < whole;) {
            const qsizetype end = rest.indexOf('\n', from) + 1;
            finder.line(QByteArrayView{rest}.sliced(from, end - from));
            from = end;
        }
        rest.remove(0, whole);
        return true;
    });
    return finder.fonts();
}

QByteArray turnedMap(const QByteArray& map) {
    constexpr qsizetype mostInSection = 100; // as the format asks
    constexpr qsizetype mostRows = 300'000;  // a font has 65,536 signs at most
    QByteArray out;
    bool changed = false;
    qsizetype done = 0, made = 0;
    lettermap::Sections sections{map};
    while (const auto section = sections.next()) {
        const QByteArray name = section->range ? QByteArrayLiteral("bfrange") : QByteArrayLiteral("bfchar");
        const auto parts = partsOf(QByteArrayView{map}.sliced(section->body, section->end - section->body));
        QByteArrayList rows;
        const std::size_t step = section->range ? 3 : 2;
        for (std::size_t i = 0; i + step <= parts.size(); i += step) {
            const QByteArray& letters = parts[i + step - 1];
            if (letters.startsWith('[')) rows << parts[i] + parts[i + 1] + turnedList(letters, changed);
            else if (section->range) addRange(parts[i], parts[i + 1], letters, rows, changed);
            else rows << parts[i] + turned(letters, changed);
            if (made + rows.size() > mostRows) return map;
        }
        made += rows.size();
        // The number of rows stands before the word.
        qsizetype before = section->start;
        while (before > done && isSpace(map[before - 1])) --before;
        while (before > done && map[before - 1] >= '0' && map[before - 1] <= '9') --before;
        out += map.sliced(done, before - done);
        for (qsizetype i = 0; i < rows.size(); i += mostInSection) {
            const auto some = rows.mid(i, mostInSection);
            out += QByteArray::number(some.size()) + " begin" + name + '\n' + some.join('\n') + "\nend" + name + '\n';
        }
        done = section->end + 3 + name.size();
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

static std::unique_ptr<LoadedPdf> made(QPdfDocument& book, const QByteArray& bytes, const QString& path, const QString& password, const BookFonts& fonts) {
    if (fonts.maps.isEmpty()) return {};
    const QString qpdf = QpdfInspector::locate();
    const Maps maps = readMaps(qpdf, path, password, fonts);
    if (maps.own.isEmpty()) return {};
    const auto load = [&](const QByteArray& copied) {
        auto copy = copied.isEmpty() ? nullptr : loadPdf(copied, password);
        return copy && copy->document.pageCount() == book.pageCount() ? std::move(copy) : nullptr;
    };
    std::optional<Anew> anew;
    const auto withMaps = [&](const Streams& changed) -> std::unique_ptr<LoadedPdf> {
        if (changed.isEmpty()) return {};
        if (auto copy = load(withStreams(bytes, changed, maps.lastObject))) return copy;
        if (!anew) anew = writtenAnew(qpdf, path, password, bytes.size());
        const Streams there = renumbered(changed, anew->numbers);
        if (there.isEmpty()) return {};
        // Written behind it in place, so that there is only one of it: the copy before this one is gone by now.
        anew->bytes.truncate(anew->size);
        anew->bytes = withStreams(std::move(anew->bytes), there, anew->lastObject);
        return load(anew->bytes);
    };
    auto right = changedMaps(maps, {});
    auto best = withMaps(right);
    Sample now = sampleOf(best ? best->document : book);
    const QHash<QString, QByteArray>* letters = nullptr;
    // The font in the file is not always the one the signs were drawn from, so the words decide.
    for (const auto* mended : {&maps.all, &maps.gaps}) {
        if (mended->isEmpty() || (mended == &maps.gaps && maps.gaps == maps.all)) continue;
        auto changed = changedMaps(maps, *mended);
        best.reset(); // never two copies of a large book at once
        best = withMaps(changed);
        if (Sample then = best ? sampleOf(best->document) : Sample{}; then.readsBetterThan(now)) {
            now = std::move(then);
            right = std::move(changed);
            letters = mended;
        } else {
            best.reset();
        }
    }
    const auto drawings = [&] { return drawingsOf(fonts, maps, letters ? *letters : QHash<QString, QByteArray>{}); };
    constexpr int fewTorn = 4;
    bool whole = false;
    if (now.torn >= fewTorn && now.torn * 50 > now.vowels) {
        Placed vowels = placed(qpdf, path, password, drawings(), true);
        if (!vowels.streams.isEmpty()) {
            vowels.streams.insert(right);
            best.reset();
            best = withMaps(vowels.streams);
            if (Sample then = best ? sampleOf(best->document) : Sample{}; best && readsWithPlacedVowels(now, then)) {
                now = std::move(then);
                right = std::move(vowels.streams);
                whole = true;
            } else {
                best.reset();
            }
        }
    }
    // Not after the vowel signs: that has seen to the spaces of its pages. The pages without such signs
    // would take as long again, and in 236 books they had 34 words to gain.
    if (now.joined >= 2 && !whole) {
        best.reset();
        Streams changed = spaced(placed(qpdf, path, password, drawings(), false));
        if (!changed.isEmpty()) {
            changed.insert(right);
            best = withMaps(changed);
            const Sample then = best ? sampleOf(best->document) : Sample{};
            if (best && keepsLetters(now.letters, then.letters) && then.joined * 2 <= now.joined && then.torn * 20 <= now.torn * 21 + 40) return best;
            best.reset();
        }
    }
    return best ? std::move(best) : withMaps(right);
}

std::unique_ptr<LoadedPdf> readingCopy(QPdfDocument& book, const QByteArray& bytes, const QString& path, const QString& password, const BookFonts& fonts) {
    try {
        return made(book, bytes, path, password, fonts);
    } catch (const std::bad_alloc&) {
        return {}; // the book itself can still be read
    }
}

} // namespace atlas::app
