// Signs that stand for several letters, such as لا. The engine turns their letters round,
// so words with them were not found, and copied wrongly.

#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/FontLetters.h"
#include "app/document/LetterMap.h"
#include "app/document/ReadingCopy.h"
#include "app/document/VowelPlaces.h"
#include "app/reader/BooksSearch.h"
#include "app/reader/DocumentTextWorker.h"
#include "app/reader/ReaderController.h"

#include <QBuffer>
#include <QDeadlineTimer>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QPdfDocument>
#include <QPdfSelection>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

using namespace atlas::app;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

QByteArray stream(const QByteArray& data) { return "<< /Length " + QByteArray::number(data.size()) + " >>\nstream\n" + data + "\nendstream"; }

QByteArray pdf(const std::vector<QByteArray>& objects);

// A: لأ, B: لا, C: لب, both from a range; H: ffi. Drawn from left to right, as the letters lie on the page.
QByteArray book(const QByteArray& firstPage = "BT /F 20 Tf 50 200 Td (eBf abcAd) Tj 0 -60 Td (H) Tj ET") {
    const QByteArray letters = "/CIDInit /ProcSet findresource begin 12 dict begin begincmap /CMapName /T def /CMapType 2 def\n"
                               "1 begincodespacerange <00> <FF> endcodespacerange\n"
                               "10 beginbfchar <67> <0650> <41> <06440623> <61> <0649> <62> <062B> <63> <0646> <64> <0627> <65> <0641> <66> <062E> <20> <0020> <48> <006600660069> endbfchar\n"
                               "1 beginbfrange <42> <43> <06440627> endbfrange\n"
                               "endcmap CMapName currentdict /CMap defineresource pop end end";
    const std::vector<QByteArray> objects{
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Count 2 /Kids [3 0 R 4 0 R] /MediaBox [0 0 400 300] /Resources << /Font << /F 5 0 R >> >> >>",
        "<< /Type /Page /Parent 2 0 R /Contents 7 0 R >>",
        "<< /Type /Page /Parent 2 0 R /Contents 8 0 R >>",
        "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /ToUnicode 6 0 R >>",
        stream(letters),
        stream(firstPage),
        // The engine meets the second word of the first line after the second line.
        stream("BT /F 20 Tf 1 0 0 1 200 200 Tm (abc) Tj 1 0 0 1 200 150 Tm (abc) Tj 1 0 0 1 157 200 Tm (abc) Tj ET"),
    };
    return pdf(objects);
}

QByteArray pdf(const std::vector<QByteArray>& objects) {
    QByteArray out = "%PDF-1.7\n";
    QByteArray table = "0000000000 65535 f \n";
    for (std::size_t i = 0; i < objects.size(); ++i) {
        table += QByteArray::number(out.size()).rightJustified(10, '0') + " 00000 n \n";
        out += QByteArray::number(static_cast<qulonglong>(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const QByteArray count = QByteArray::number(static_cast<qulonglong>(objects.size() + 1));
    const QByteArray place = QByteArray::number(out.size());
    return out + "xref\n0 " + count + "\n" + table + "trailer\n<< /Root 1 0 R /Size " + count + " >>\nstartxref\n" + place + "\n%%EOF\n";
}

QString firstPage(QPdfDocument& document) { return document.getAllText(0).text().simplified(); }

QString copied(const QString& path, const QString& password, const BookFonts& fonts) {
    QFile file{path};
    require(file.open(QIODevice::ReadOnly), "The file.");
    const QByteArray bytes = file.readAll();
    file.close();
    const auto itself = loadPdf(bytes, password);
    require(itself != nullptr, "The book opens.");
    const auto copy = readingCopy(itself->document, bytes, path, password, fonts);
    return copy ? firstPage(copy->document) : QString{};
}

#ifdef __SANITIZE_ADDRESS__
constexpr qint64 kLongest = 100'000; // the address checker makes all of it several times slower
#else
constexpr qint64 kLongest = 20'000;
#endif

const QString kWords = QStringLiteral("الأنثى خلاف ffi");

void checkMaps() {
    const auto same = [](const QByteArray& map) { return turnedMap(map) == map; };
    require(same("1 beginbfchar <01> <0644> endbfchar"), "One letter stays.");
    require(same("1 beginbfchar <01> <006600660069> endbfchar 1 beginbfrange <02> <09> <0061> endbfrange"), "Latin letters stay.");
    require(same("no map at all") && same("1 beginbfchar <01> <06440627>") && same(""), "What is not a map stays.");
    require(turnedMap("x 2 beginbfchar <01> <0644 0627> <02> <0041> endbfchar y").simplified() == "x 2 beginbfchar <01><06270644> <02><0041> endbfchar y", "Two letters.");
    require(turnedMap("1 beginbfrange <0a> <0B> [<06440627> <0041>] endbfrange").simplified() == "1 beginbfrange <0a><0B>[<06270644><0041>] endbfrange", "A list.");
    require(turnedMap("1 beginbfrange <09> <0B> <06440627> endbfrange").simplified() == "3 beginbfrange <09><09><06270644> <0a><0a><06280644> <0b><0b><06290644> endbfrange",
            "In a range the last letter goes on, so every sign gets its own.");
    require(turnedMap("1 beginbfrange <00> <FF> <06440600> endbfrange").count(" beginbfrange") == 3, "No more than a hundred at once.");
}

void checkCopy() {
    QTemporaryDir folder;
    const QDir root{folder.path()};
    const QString path = root.filePath(QStringLiteral("كتاب.pdf"));
    QFile file{path};
    require(file.open(QIODevice::WriteOnly) && file.write(book()) > 0, "The book.");
    file.close();
    const QString qpdf = QpdfInspector::locate();
    require(bookFonts(qpdf, path, {}).maps == QStringList{QStringLiteral("6 0 R")}, "Its one map.");
    require(firstPage(loadPdf(book(), {})->document) != kWords, "The engine alone reads it wrongly; if not, the copy is no longer needed.");
    const QString read = copied(path, {}, {{QStringLiteral("6 0 R")}, {}});
    require(read == kWords, "The copy reads: " + read.toStdString());
    require(copied(path, {}, {}).isEmpty() && copied(path, {}, {{QStringLiteral("7 0 R")}, {}}).isEmpty(), "Nothing to turn, no copy.");

    const QString locked = root.filePath(QStringLiteral("locked.pdf"));
    const QString password = QStringLiteral("test-only");
    require(QProcess::execute(qpdf, {QStringLiteral("--encrypt"), password, password, QStringLiteral("256"), QStringLiteral("--"), path, locked}) == 0, "A protected one.");
    const QString opened = copied(locked, password, bookFonts(qpdf, locked, password));
    require(opened == kWords, "The protected book: " + opened.toStdString());
    // As most programs write them today, and with a map that no page uses any more, left from an earlier version.
    QByteArray left = book();
    const QByteArray unused = "9 0 obj\n" + stream("1 beginbfchar <41> <06440627> endbfchar") + "\nendobj\n10 0 obj\n<< /Type /Font /Subtype /Type1 /BaseFont /Courier /ToUnicode 9 0 R >>\nendobj\n";
    left.insert(left.lastIndexOf("xref\n0 "), unused);
    const QTemporaryDir other;
    const QDir spare{other.path()};
    const QString older = spare.filePath(QStringLiteral("older.pdf")), kept = spare.filePath(QStringLiteral("kept.pdf"));
    QFile lefts{older};
    require(lefts.open(QIODevice::WriteOnly) && lefts.write(left) > 0, "An older one.");
    lefts.close();
    require(QProcess::execute(qpdf, {QStringLiteral("--preserve-unreferenced"), older, kept}) != 2, "With a right list of its objects.");
    for (const QString& from : {path, kept}) {
        const QString packed = spare.filePath(QStringLiteral("packed.pdf"));
        require(QProcess::execute(qpdf, {QStringLiteral("--object-streams=generate"), QStringLiteral("--preserve-unreferenced"), QStringLiteral("--encrypt"), password, password, QStringLiteral("256"), QStringLiteral("--"), from, packed}) == 0, "A packed one.");
        const BookFonts found = bookFonts(qpdf, packed, password);
        require(found.maps.size() == (from == path ? 1 : 2), "Its maps.");
        const QString words = copied(packed, password, found);
        require(words == kWords, "A protected book with packed objects: " + words.toStdString());
    }
    require(bookFonts(qpdf, locked, {}).maps.isEmpty() && loadPdf(book().first(40), {}) == nullptr, "Not without its password, and nothing from half a file.");

    // Other ways to write the end of a file, and fonts written inside the page tree.
    const QTemporaryDir apart;
    const QDir aside{apart.path()};
    for (const char* way : {"--object-streams=generate", "--linearize", "--newline-before-endstream"}) {
        const QString another = aside.filePath(QStringLiteral("other.pdf"));
        require(QProcess::execute(qpdf, {QString::fromLatin1(way), QStringLiteral("--"), path, another}) == 0, way);
        const QString same = copied(another, {}, bookFonts(qpdf, another, {}));
        require(same == kWords, std::string{way} + ": " + same.toStdString());
    }
    QByteArray within = book();
    within.replace("/F 5 0 R", "/F << /Type /Font /Subtype /Type1 /BaseFont /Helvetica /ToUnicode 6 0 R >> /G << /Type /Font /Subtype /Type0 /Encoding /Identity-H /ToUnicode 7 0 R >>");
    const QString inside = aside.filePath(QStringLiteral("inside.pdf"));
    QFile second{inside};
    require(second.open(QIODevice::WriteOnly) && second.write(within) > 0, "Fonts inside the page tree.");
    second.close();
    const BookFonts both = bookFonts(qpdf, inside, {});
    require(both.maps == QStringList{QStringLiteral("6 0 R"), QStringLiteral("7 0 R")} && both.files.isEmpty(), "Both maps, and no font file for either.");

    auto latest = std::make_shared<std::atomic<quint64>>(1);
    DocumentTextWorker worker{latest};
    QString all;
    QVariantList hits, lines;
    bool finished = false;
    QObject::connect(&worker, &DocumentTextWorker::textCollected, [&](quint64, const QString& text) { all = text; finished = true; });
    QObject::connect(&worker, &DocumentTextWorker::searchBatch, [&](quint64, const QVariantList& found, int, int, bool done) { hits += found; finished = done; });
    QObject::connect(&worker, &DocumentTextWorker::pageLinesReady, [&](quint64, int, const QVariantList& rects) { lines = rects; });
    const auto wait = [&](const char* what) {
        for (QDeadlineTimer limit{20000}; !finished;) {
            require(!limit.hasExpired(), std::string{"Timed out: "} + what);
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        }
        finished = false;
    };
    worker.open(book(), {}, 1, path);
    worker.collectText(1);
    wait("the text");
    require(all.simplified().startsWith(kWords), "Copied: " + all.toStdString());
    worker.search(1, QStringLiteral("الأنثى"), {}, 0);
    wait("the search");
    require(hits.size() == 1 && hits.first().toMap().value(QStringLiteral("page")).toInt() == 0, "Found in the open book.");
    worker.pageLines(1, 1);
    require(lines.size() == 2, "Two lines, the first without a gap between its words: " + std::to_string(lines.size()));

    ReaderController controller{std::filesystem::path{root.filePath(QStringLiteral("profile")).toStdU16String()}};
    BooksSearch search{&controller, std::filesystem::path{root.filePath(QStringLiteral("library.sqlite3")).toStdU16String()}};
    search.searchFolders(QStringLiteral("خلاف"), 0, {folder.path()});
    for (QDeadlineTimer limit{20000}; search.running();) {
        require(!limit.hasExpired(), "Timed out: the search over the folder");
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
    require(search.found() == 1 && search.data(search.index(1), Qt::UserRole).toMap().value(QStringLiteral("match")).toString() == QStringLiteral("خلاف"), "Found in a folder.");
    require(file.open(QIODevice::ReadOnly) && file.readAll() == book(), "The book itself is as it was.");
}

// Words with a narrow space between them that is drawn by itself.
void checkLoneSpaces() {
    const QByteArray word = "(abcabc) Tj [( ) 200] TJ ";
    const QByteArray line = word + word + word + "(abcabc) Tj ";
    QTemporaryDir folder;
    const QString path = QDir{folder.path()}.filePath(QStringLiteral("spaces.pdf"));
    QFile file{path};
    require(file.open(QIODevice::WriteOnly) && file.write(book("BT /F 20 Tf 50 200 Td " + line + "0 -60 Td " + line + "ET")) > 0, "The book.");
    file.close();
    const auto count = [](const QString& text) { return text.split(u' ', Qt::SkipEmptyParts).size(); };
    const auto itself = loadPdf(book("BT /F 20 Tf 50 200 Td " + line + "0 -60 Td " + line + "ET"), {});
    require(count(firstPage(itself->document)) == 2, "The engine alone runs the words into one; if not, this is no longer needed.");
    const QString read = copied(path, {}, bookFonts(QpdfInspector::locate(), path, {}));
    require(count(read) == 8, "Eight words: " + read.toStdString());
}

QByteArray u16(int value) { return QByteArray{}.append(static_cast<char>(value >> 8 & 0xff)).append(static_cast<char>(value & 0xff)); }
QByteArray u32(qsizetype value) { return u16(static_cast<int>(value >> 16)) + u16(static_cast<int>(value & 0xffff)); }

QByteArray fontOf(const std::vector<std::pair<QByteArray, QByteArray>>& tables) {
    QByteArray out = u32(0x10000) + u16(static_cast<int>(tables.size())) + QByteArray(6, '\0');
    QByteArray data;
    for (const auto& [name, table] : tables) {
        out += name + u32(0) + u32(12 + 16 * static_cast<qsizetype>(tables.size()) + data.size()) + u32(table.size());
        data += table;
    }
    return out + data;
}

// A font file with what is read of one. Signs: 1 a space, 2 kasra, 3 the stroke, 4 meem, 5 noon, 6 feh, 7 yeh, 8 lam,
// 9 alef, 10 the shape of meem at the beginning of a word, 11 لا, 12 لا after a rule of rules, 13 nobody knows.
QByteArray fontFile() {
    const std::vector<std::pair<int, int>> letters{{0x20, 1}, {0x627, 9}, {0x641, 6}, {0x640, 3}, {0x644, 8}, {0x645, 4}, {0x646, 5}, {0x64a, 7}, {0x650, 2}, {0xe001, 13}};
    auto sorted = letters;
    std::ranges::sort(sorted);
    const int half = 2 * (static_cast<int>(sorted.size()) + 1);
    QByteArray last, first, step, list;
    for (const auto& [letter, sign] : sorted) { last += u16(letter); first += u16(letter); step += u16(sign - letter); list += u16(0); }
    const QByteArray rows = u16(half) + u16(0) + u16(0) + u16(0) + last + u16(0xffff) + u16(0) + first + u16(0xffff) + step + u16(1) + list + u16(0);
    const QByteArray cmap = u16(0) + u16(1) + u16(3) + u16(1) + u32(12) + u16(4) + u16(static_cast<int>(rows.size()) + 6) + u16(0) + rows;
    const auto cover = [](int sign) { return u16(1) + u16(1) + u16(sign); };
    const QByteArray shape = u16(1) + u16(0) + u16(1) + u16(8) + u16(2) + u16(8) + u16(1) + u16(10) + cover(4);
    const auto joined = [&](int sign) { return u16(1) + u16(8) + u16(1) + u16(14) + cover(8) + u16(1) + u16(4) + u16(sign) + u16(2) + u16(9); };
    const QByteArray two = u16(4) + u16(0) + u16(1) + u16(8) + joined(11);
    const QByteArray far = u16(7) + u16(0) + u16(1) + u16(8) + u16(1) + u16(4) + u32(8) + joined(12);
    const QByteArray rules = u16(3) + u16(8) + u16(8 + static_cast<int>(shape.size())) + u16(8 + static_cast<int>(shape.size() + two.size())) + shape + two + far;
    QByteArray places;
    for (int sign = 0; sign <= 14; ++sign) places += u16(sign < 3 ? 0 : 10 * sign); // the first two have no drawing
    return fontOf({{"GSUB", u32(0x10000) + u16(0) + u16(0) + u16(10) + rules}, {"cmap", cmap},
                   {"head", QByteArray(54, '\0')}, {"loca", places}, {"maxp", u32(0x10000) + u16(14)}});
}

// Files made to keep a reader busy or to fill the memory.
void checkTraps() {
    QElapsedTimer timer;
    timer.start();
    const QByteArray maxp = u32(0x10000) + u16(0xffff);
    const auto table = [](const QByteArray& rows) { return u16(0) + u16(1) + u16(3) + u16(10) + u32(12) + u16(12) + u16(0) + u32(16 + rows.size()) + u32(0) + u32(rows.size() / 12) + rows; };
    const auto rules = [](const QByteArray& lookups) { return u32(0x10000) + u16(0) + u16(0) + u16(10) + lookups; };
    // Each sign is the one before it, twice: letters that double sixty times.
    const QByteArray meem = table(u32(0x645) + u32(0x645) + u32(1));
    QByteArray list = u16(60), all;
    for (int i = 0; i < 60; ++i) {
        const QByteArray one = u16(4) + u16(0) + u16(1) + u16(8) + u16(1) + u16(8) + u16(1) + u16(14) + u16(1) + u16(1) + u16(i + 1) + u16(1) + u16(4) + u16(i + 2) + u16(2) + u16(i + 1);
        list += u16(2 + 2 * 60 + static_cast<int>(all.size()));
        all += one;
    }
    const FontLetters doubling{fontOf({{"GSUB", rules(list + all)}, {"cmap", meem}, {"maxp", maxp}})};
    require(doubling.letters(2) == QStringList{QStringLiteral("مم")} && doubling.letters(6).value(0).size() == 32 && doubling.letters(40).isEmpty(), "Letters that double.");
    // Every letter there is on one sign, and lists of signs that hold nothing.
    QByteArray rows;
    for (int i = 0; i < 200'000; ++i) rows += u32(0x20 + i % 0x5000) + u32(0x20 + i % 0x5000) + u32(1);
    require(FontLetters{fontOf({{"cmap", table(rows)}, {"maxp", maxp}})}.letters(1).size() <= 8, "One sign for all letters.");
    QByteArray nothing;
    for (int i = 0; i < 10'000; ++i) nothing += u16(9) + u16(1) + u16(0);
    const QByteArray empty = u16(1) + u16(6) + u16(0) + u16(2) + u16(10'000) + nothing;
    QByteArray many = u16(1) + u16(4) + u16(1) + u16(0) + u16(30'000);
    for (int i = 0; i < 30'000; ++i) many += u16(60'006);
    static_cast<void>(FontLetters{fontOf({{"GSUB", rules(many + empty)}, {"cmap", meem}, {"maxp", maxp}})});

    const QByteArray half(4 * 4000, '6');
    require(lettermap::read("1 beginbfrange <0000> <FFFF> <" + half + "> endbfrange").isEmpty(), "Long letters for every sign.");
    QByteArray wide = "100 beginbfrange ";
    for (int i = 0; i < 20'000; ++i) wide += "<0000> <FFFF> <0644> ";
    require(lettermap::read(wide + "endbfrange").isEmpty(), "All signs again and again.");
    QByteArray sections;
    for (int i = 0; i < 90'000; ++i) sections += "1 beginbfrange <01> <02> <06440627> endbfrange ";
    require(lettermap::read(sections).size() == 2 && !turnedMap(sections).isEmpty(), "Many sections.");
    QByteArray turns = "1 beginbfrange ";
    for (int i = 0; i < 100'000; ++i) turns += "<00> <FF> <06440627> ";
    turns += "endbfrange";
    require(turnedMap(turns) == turns, "A map that would grow without end stays as it is.");
    require(timer.elapsed() < kLongest, "They took " + std::to_string(timer.elapsed()) + " ms.");
    std::cout << "Traps: " << timer.elapsed() << " ms\n";
}

// Books made with Word name wrong letters or none.
void checkMending() {
    const FontLetters font{fontFile()};
    const auto is = [&](int sign, const char16_t* text) { return font.letters(sign) == QStringList{QString::fromUtf16(text)}; };
    require(is(2, u"\u0650") && is(3, u"\u0640") && is(4, u"\u0645") && is(9, u"\u0627"), "The font's own table.");
    require(is(10, u"\u0645") && is(11, u"\u0644\u0627") && is(12, u"\u0644\u0627"), "A shape, two letters in one sign, and a rule that is far away.");
    require(font.letters(1).isEmpty() && font.letters(13).isEmpty() && !font.drawn(1) && font.drawn(2) && !font.drawn(14) && !font.drawn(-1), "A space, no letter, no sign.");
    for (const qsizetype cut : {0, 5, 40, 90, 130, 200, 300}) static_cast<void>(FontLetters{fontFile().first(cut)});
    QByteArray broken = fontFile();
    for (qsizetype at = 12; at < broken.size(); at += 3) {
        QByteArray one = broken;
        one[at] = '\xff';
        static_cast<void>(FontLetters{one});
    }

    const QByteArray map = "2 beginbfchar <0001> <0020> <0002> <0020> endbfchar 1 beginbfrange <0003> <0004> <0644> endbfrange 2 beginbfchar <0008> <0645> <000d> <0020> endbfchar";
    const auto some = lettermap::read(mendedMap(map, font, Mend::gaps));
    require(some.value(1) == u" " && some.value(2) == u"\u0650" && some.value(3) == u"\u0640" && some.value(4) == u"\u0645" && some.value(8) == u"\u0645" && some.value(13) == u" ",
            "The missing letter and the stroke, nothing else.");
    require(lettermap::read(mendedMap(map, font, Mend::all)).value(8) == u"\u0644", "The font knows better.");
    const QByteArray good = "1 beginbfchar <0008> <0644> endbfchar";
    require(mendedMap(good, font, Mend::all) == good && mendedMap(map, FontLetters{{}}, Mend::all) == map, "Nothing to mend.");

    // "min fima" four times: kasra is a space in the map, and the stroke a lam.
    const QByteArray line = "<000900040007000300060001000500020004> Tj ";
    const QByteArray signs = "/CIDInit /ProcSet findresource begin 12 dict begin begincmap /CMapName /T def /CMapType 2 def\n1 begincodespacerange <0000> <FFFF> endcodespacerange\n"
                             "8 beginbfchar <0009> <0627> <0001> <0020> <0002> <0020> <0003> <0644> <0004> <0645> <0005> <0646> <0006> <0641> <0007> <064A> endbfchar\nendcmap end end";
    const QByteArray page = "BT /F 20 Tf 50 250 Td " + line + "0 -50 Td " + line + "0 -50 Td " + line + "0 -50 Td " + line + "ET";
    const std::vector<QByteArray> objects{
        "<< /Type /Catalog /Pages 2 0 R >>",
        "<< /Type /Pages /Count 1 /Kids [3 0 R] /MediaBox [0 0 400 300] /Resources << /Font << /F 4 0 R >> >> >>",
        "<< /Type /Page /Parent 2 0 R /Contents 9 0 R >>",
        "<< /Type /Font /Subtype /Type0 /BaseFont /A+B /Encoding /Identity-H /DescendantFonts 5 0 R /ToUnicode 8 0 R >>",
        "[6 0 R]",
        "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /A+B /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /DW 500 "
        "/W [1 [300] 2 [0]] /CIDToGIDMap /Identity /FontDescriptor 7 0 R >>",
        "<< /Type /FontDescriptor /FontName /A+B /Flags 4 /FontBBox [0 0 1000 1000] /ItalicAngle 0 /Ascent 800 /Descent -200 /CapHeight 700 /StemV 80 /FontFile2 10 0 R >>",
        stream(signs),
        stream(page),
        stream(fontFile()),
    };
    QTemporaryDir folder;
    const QString path = QDir{folder.path()}.filePath(QStringLiteral("word.pdf"));
    QFile file{path};
    require(file.open(QIODevice::WriteOnly) && file.write(pdf(objects)) > 0, "The book.");
    file.close();
    const BookFonts fonts = bookFonts(QpdfInspector::locate(), path, {});
    require(fonts.maps == QStringList{QStringLiteral("8 0 R")} && fonts.files.value(QStringLiteral("8 0 R")) == QStringLiteral("10 0 R"), "The map and its font file.");
    const auto itself = loadPdf(pdf(objects), {});
    require(!firstPage(itself->document).contains(QStringLiteral("مِن")), "The engine alone reads it wrongly.");
    const QString read = copied(path, {}, fonts);
    require(read.count(QStringLiteral("مِن فـيما")) == 4, "The words are whole: " + read.toStdString());
}

// What a page draws: the text, where it begins, its size, and whether it is outlined.
struct Put final { QByteArray text; double x{}, y{}, size{}; bool outlined{}; };

std::vector<Put> putBy(const QByteArray& page) {
    std::vector<Put> all;
    Put now;
    QByteArrayList parts;
    for (const QByteArray& part : page.simplified().split(' ')) {
        const auto value = [&](qsizetype back) { return parts.value(parts.size() - back).toDouble(); };
        if (part == "BT") now.x = now.y = 0;
        else if (part == "Td" || part == "TD") now.x += value(2), now.y += value(1);
        else if (part == "Tm") now.x = value(2), now.y = value(1);
        else if (part == "Tf") now.size = value(1);
        else if (part == "Tr") now.outlined = value(1) == 2;
        else if (part == "Tj") now.text = parts.value(parts.size() - 1), all.push_back(now);
        parts << part;
    }
    return all;
}

// Vowel signs that Word draws by themselves, above or below the line.
void checkVowelSigns() {
    require(kindOf(QStringLiteral("\u0650")) == SignKind::vowel && kindOf(QStringLiteral("\u0651\u064e")) == SignKind::vowel && kindOf(QStringLiteral("\ufe76")) == SignKind::vowel, "Signs.");
    require(kindOf(QStringLiteral("\u0645\u0650")) == SignKind::letter && kindOf(QStringLiteral("\u060c")) == SignKind::point && kindOf(QStringLiteral(" ")) == SignKind::space && kindOf({}) == SignKind::space,
            "A letter, a comma, a space.");

    auto font = std::make_shared<PageFont>();
    font->kinds = {{'g', SignKind::vowel}, {',', SignKind::point}, {'_', SignKind::space}};
    const PageFonts fonts{{"/F", font}};
    const auto placed = [&](const QByteArray& page) { return withPlacedVowels({page}, fonts).value(0); };
    const auto is = [](const Put& put, const char* text, double x, double y) { return put.text == text && std::abs(put.x - x) < 0.001 && std::abs(put.y - y) < 0.001; };

    // Behind its letter, before it, and with the place given anew each time.
    for (const QByteArray& page : {QByteArray{"BT /F 20 Tf 100 200 Td (a) Tj 1 -6 Td (g) Tj -11 6 Td (b) Tj 1 -6 Td (g) Tj ET"},
                                   QByteArray{"BT /F 20 Tf 1 0 0 1 100 200 Tm (a) Tj 1 0 0 1 101 194 Tm (g) Tj 1 0 0 1 90 200 Tm (b) Tj 1 0 0 1 91 194 Tm (g) Tj ET"}}) {
        const auto put = putBy(placed(page));
        require(put.size() == 4 && is(put[0], "(a)", 100, 200) && is(put[1], "(g)", 99.8, 200) && is(put[2], "(b)", 90, 200) && is(put[3], "(g)", 89.8, 200), "Signs behind: " + placed(page).toStdString());
        require(put[1].size == 4 && put[2].size == 20, "Small, and only the sign.");
    }
    const auto before = putBy(placed("BT /F 20 Tf 101 194 Td (g) Tj -1 6 Td (a) Tj -9 -6 Td (g) Tj -1 6 Td (b) Tj ET"));
    require(before.size() == 4 && is(before[0], "(g)", 99.8, 200) && is(before[1], "(a)", 100, 200) && is(before[2], "(g)", 89.8, 200) && is(before[3], "(b)", 90, 200), "Signs before.");
    const auto comma = putBy(placed("BT /F 20 Tf 100 200 Td (a) Tj 1 -6 Td (g) Tj -6 6 Td (,) Tj ET"));
    require(comma.size() == 3 && is(comma[1], "(g)", 94.8, 200) && is(comma[2], "(,)", 95, 200), "The sign is read before the comma.");

    // A space between words, one under a letter, and one pressed together in a line from left to right.
    const auto spaces = putBy(placed("BT /F 20 Tf 100 200 Td (a) Tj -5 0 Td (_) Tj -10 0 Td (b) Tj -10 0 Td (_) Tj 0 0 Td (c) Tj ET"));
    require(spaces.size() == 5 && spaces[1].outlined && !spaces[2].outlined && !spaces[3].outlined && !spaces[4].outlined, "Only the space between the words.");
    const auto pressed = putBy(placed("BT /F 20 Tf 100 200 Td (a) Tj 10 0 Td (_) Tj 0 0 Td (b) Tj ET"));
    require(pressed.size() == 3 && pressed[1].outlined && !pressed[2].outlined, "The pressed space.");
    require(placed("BT /F 20 Tf 3 Tr 100 200 Td (a) Tj -5 0 Td (_) Tj ET").contains("(_) Tj 3 Tr"), "Hidden text stays hidden.");

    // Each stream gets its own changes.
    const QByteArrayList apart = withPlacedVowels({"BT /F 20 Tf 100 200 Td (a) Tj", "1 -6 Td (g) Tj -11 6 Td (b) Tj ET", "0 0 m"}, fonts);
    require(apart.size() == 3 && apart[0] == "BT /F 20 Tf 100 200 Td (a) Tj" && apart[2] == "0 0 m" && is(putBy(apart.join(' ')).at(2), "(b)", 90, 200), "Three streams.");
    // The same name written in two ways, and a code with a digit too few.
    require(plainName("/F#31#c3") == plainName("/F1#C3") && plainName("/a#") == "/a#" && plainName("/a#4") == "/a#4" && plainName("/a#zz") == "/a#zz", "Names.");
    require(is(putBy(placed("BT /#46 20 Tf 100 200 Td <61> Tj 1 -6 Td <67> Tj ET")).at(1), "<67>", 99.8, 200) && !placed("BT /F 20 Tf 100 200 Td <61> Tj 5 0 Td <5f5> Tj ET").contains("Tr"), "/#46 is /F, and <5f5> is a space and a P.");
    // Not beside any letter, no place of its own, or a page that is not understood.
    for (const QByteArray& page : {QByteArray{"BT /F 20 Tf 100 200 Td (a) Tj 0 -90 Td (g) Tj ET"}, QByteArray{"BT /F 20 Tf 100 200 Td (a) Tj (g) Tj ET"}, QByteArray{"BT /F 20 Tf 100 200 Td (ag) Tj ET"},
                                   QByteArray{"BT /F 20 Tf 100 200 Td (a) Tj q 1 -6 Td (g) Tj Q ET"}, QByteArray{"BI /W 1 ID x EI BT /F 20 Tf 100 200 Td (a) Tj 1 -6 Td (g) Tj ET"}, QByteArray{"BT /F 20 Tf 1e300 200 Td (a) Tj 1 -6 Td (g) Tj ET"}, QByteArray{}})
        require(placed(page).isEmpty(), "Left alone: " + page.toStdString());

    // Pages made to do harm.
    QElapsedTimer timer;
    timer.start();
    const QByteArray good = "BT /F 20 Tf 100 200 Td (a) Tj 1 -6 Td (g) Tj ";
    for (const QByteArray& bad : {good + QByteArray{200'000, 'q'}, good + QByteArray{"q "}.repeated(200'000), good + QByteArray{"1 "}.repeated(400'000), good + QByteArray{400'000, '('},
                                  good + QByteArray{"<"}.repeated(400'000), good + QByteArray{400'000, '\\'}, good + "0 0 Td (,) Tj "}) static_cast<void>(placed(bad));
    const QByteArray more = good + "-1 6 Td (,) Tj 0 0 Td (_) Tj ";
    require(!placed(more.repeated(20'000)).isEmpty() && placed(more.repeated(60'000)).isEmpty() && placed(good + QByteArray{"()'"}.repeated(12'000'000)).isEmpty(), "A very long page, and ones too long to be real.");
    for (qsizetype cut = 0; cut < good.size(); ++cut) static_cast<void>(placed(good.first(cut)));
    require(timer.elapsed() < kLongest, "They took " + std::to_string(timer.elapsed()) + " ms.");

    // In a book, on the page itself and inside a form.
    QByteArray words;
    for (int line = 0; line < 5; ++line) {
        for (int word = 0; word < 3; ++word) {
            const QByteArray at = QByteArray::number(300 - word * 80) + ' ' + QByteArray::number(250 - line * 40);
            words += "BT /F 20 Tf " + at + " Td (c) Tj 3 -9 Td (g) Tj -14 9 Td (b) Tj -11 0 Td (a) Tj ET ";
        }
    }
    QByteArray formed = book("/X Do");
    formed.replace("/Resources <<", "/Resources << /XObject << /X 9 0 R >>");
    formed.replace("xref\n0 9", "9 0 obj\n<< /Type /XObject /Subtype /Form /BBox [0 0 400 300] /Resources << /Font << /F 5 0 R >> >> /Length " + QByteArray::number(words.size()) + " >>\nstream\n" + words +
                                  "\nendstream\nendobj\nxref\n0 9");
    const QString word = QStringLiteral("\u0646\u0650\u062b\u0649");
    QTemporaryDir folder;

    // Text in the place of a page's drawing. qpdf took its lines for arguments, and wrote an empty PDF over the book.
    for (const QByteArray& instead : {QByteArray{"[(\\\\\\\\?\\\\\n--empty  ) 7 0 R]"}, QByteArray{"[null 7 0 R]"}, QByteArray{"[(7 0 R) 7 0 R]"}}) {
        const QString path = folder.filePath(QStringLiteral("harm.pdf"));
        QByteArray harm = book(words);
        harm.replace("/Contents 7 0 R", "/Contents " + instead);
        QFile file{path};
        require(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(harm) > 0, "The book.");
        file.close();
        QElapsedTimer spent;
        spent.start();
        const BookFonts its = bookFonts(QpdfInspector::locate(), path, {});
        static_cast<void>(copied(path, {}, its));
        require(spent.elapsed() < kLongest, "It took " + std::to_string(spent.elapsed()) + " ms.");
        require(file.open(QIODevice::ReadOnly) && file.readAll() == harm, "The book was written over: " + instead.toStdString());
        file.close();
    }
    // One page draws the same four megabytes thirty thousand times. The other pages are read as usual.
    // It is not among those looked at for a sample: there the engine itself would need all of it.
    {
        QByteArray many = book(words);
        QByteArray again, pages, kids;
        for (int i = 0; i < 30'000; ++i) again += "8 0 R ";
        for (int i = 20; i < 66; ++i) {
            pages += QByteArray::number(i) + " 0 obj\n<< /Type /Page /Parent 2 0 R >>\nendobj\n";
            kids += ' ' + QByteArray::number(i) + " 0 R";
        }
        many.replace("/Contents 8 0 R", "/Contents [" + again + "]");
        many.replace("/Count 2 /Kids [3 0 R 4 0 R]", "/Count 48 /Kids [3 0 R 4 0 R" + kids + "]");
        many.insert(many.lastIndexOf("xref\n0 "), pages);
        const QByteArray old = "BT /F 20 Tf 1 0 0 1 200 200 Tm (abc) Tj 1 0 0 1 200 150 Tm (abc) Tj 1 0 0 1 157 200 Tm (abc) Tj ET";
        require(many.contains(old), "The second page.");
        many.replace("/Length " + QByteArray::number(old.size()), "/Length " + QByteArray::number(old.size() + 4 * 1024 * 1024));
        many.replace(old, old + QByteArray(4 * 1024 * 1024, ' '));
        const QString raw = folder.filePath(QStringLiteral("raw.pdf")), path = folder.filePath(QStringLiteral("many.pdf"));
        QFile file{raw};
        require(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(many) > 0, "The book.");
        file.close();
        require(QProcess::execute(QpdfInspector::locate(), {raw, path}) != 2 && QFileInfo{path}.size() < 1024 * 1024, "It is a small file.");
        QFile packed{path};
        require(packed.open(QIODevice::ReadOnly), "The file.");
        const QByteArray bytes = packed.readAll();
        const auto itself = loadPdf(bytes, {});
        require(itself && itself->document.pageCount() == 48, "It opens.");
        const auto copy = readingCopy(itself->document, bytes, path, {}, bookFonts(QpdfInspector::locate(), path, {}));
        require(copy && firstPage(copy->document).count(word) == 15, "The first page is read.");
    }
    // Some programs put a thousand empty forms on a page, which all use what the page lists.
    QByteArray crowded = formed, names, empties;
    constexpr int many = 1200;
    for (int i = 0; i < many; ++i) {
        const QByteArray number = QByteArray::number(20 + i);
        names += "/Y" + number + ' ' + number + " 0 R ";
        empties += number + " 0 obj\n<< /Type /XObject /Subtype /Form /BBox [0 0 1 1] /Resources << >> /Length 0 >>\nstream\n\nendstream\nendobj\n";
    }
    crowded.replace("/X 9 0 R", "/X 9 0 R " + names);
    crowded.replace("9 0 obj\n", empties + "9 0 obj\n");
    for (const QByteArray& one : {book(words), formed, crowded}) {
        const QString raw = folder.filePath(QStringLiteral("raw.pdf")), path = folder.filePath(QStringLiteral("signs.pdf"));
        QFile file{raw};
        require(file.open(QIODevice::WriteOnly) && file.write(one) > 0, "The book.");
        file.close();
        require(QProcess::execute(QpdfInspector::locate(), {raw, path}) != 2, "With a right list of its objects.");
        const auto itself = loadPdf(one, {});
        require(itself && firstPage(itself->document).count(word) < 15, "The engine alone tears them; if not, this is no longer needed.");
        const QString read = copied(path, {}, bookFonts(QpdfInspector::locate(), path, {}));
        require(read.count(word) == 15, "Fifteen whole words: " + read.toStdString());

        // No word of it passes through a file, for a locked book as little as for this one.
        const QByteArray usual = qgetenv("TMP");
        qputenv("TMP", QFile::encodeName(folder.filePath(QStringLiteral("no such folder"))));
        const QString without = copied(path, {}, bookFonts(QpdfInspector::locate(), path, {}));
        require(without == read, "The same without a temporary folder: " + without.toStdString());
        const QString locked = folder.filePath(QStringLiteral("locked.pdf"));
        const QString password = QStringLiteral("test-only");
        require(QProcess::execute(QpdfInspector::locate(), {QStringLiteral("--encrypt"), password, password, QStringLiteral("256"), QStringLiteral("--"), path, locked}) == 0, "A protected one.");
        const QString opened = copied(locked, password, bookFonts(QpdfInspector::locate(), locked, password));
        qputenv("TMP", usual);
        require(opened == read, "A locked book reads the same, and without a temporary folder: " + opened.toStdString());
    }
}

// Not a test: what the copy does for the books named in a file, one on each line.
void tellAbout(const QString& list) {
    QFile names{list};
    require(names.open(QIODevice::ReadOnly), "The list.");
    for (const QByteArray& name : names.readAll().split('\n')) {
        const QString path = QString::fromUtf8(name).trimmed();
        QFile file{path};
        if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) continue;
        const QByteArray bytes = file.readAll();
        file.close();
        const auto itself = loadPdf(bytes, {});
        if (!itself) continue;
        QElapsedTimer timer;
        timer.start();
        const BookFonts fonts = bookFonts(QpdfInspector::locate(), path, {});
        const qint64 listed = timer.restart();
        const auto copy = readingCopy(itself->document, bytes, path, {}, fonts);
        const qint64 made = timer.elapsed();
        qsizetype words[2]{}, letters[2]{}, known[2]{};
        qsizetype marks = 0, torn = 0, behind = 0; // vowel signs, those that have lost their letter, and those behind a point or a comma
        static const QStringList common = QStringLiteral("في من على الله أن إلى ما لا قال عن هذا کے کی میں ہے اور سے کو کا نے کہ").split(u' ');
        for (const int which : {0, 1}) {
            QPdfDocument& document = which == 1 && copy ? copy->document : itself->document;
            for (int page = 0; page < std::min(60, document.pageCount()); ++page) {
                const QString text = document.getAllText(page).text();
                for (qsizetype at = 0; which == 1 && at < text.size(); ++at) {
                    if (text[at] < u'\u064b' || text[at] > u'\u0652') continue;
                    ++marks;
                    if (at == 0 || !(text[at - 1].isLetter() || text[at - 1].isMark())) ++torn;
                    if (at > 1 && text[at - 1].isPunct() && text[at - 2].isLetter()) ++behind;
                }
                const QStringList all = text.split(QRegularExpression{QStringLiteral("\\s+")}, Qt::SkipEmptyParts);
                words[which] += all.size();
                known[which] += std::ranges::count_if(all, [](QString word) {
                    word.removeIf([](QChar c) { return c.isMark() || c == u'\u0640'; });
                    return common.contains(word);
                });
                letters[which] += all.join(QString{}).size();
            }
        }
        std::cout << (copy ? "copy" : "itself") << '\t' << words[0] << '\t' << words[1] << '\t' << letters[0] << '\t' << letters[1] << '\t' << known[0] << '\t' << known[1] << '\t' << listed << '\t' << made << '\t' << marks << '\t' << torn << '\t' << behind << '\t'
                  << path.right(60).toStdString() << std::endl;
    }
}

// Not a test: the text of one page as the copy gives it.
void tellPage(const QString& path, int page) {
    QFile file{path};
    require(file.open(QIODevice::ReadOnly), "The file.");
    const QByteArray bytes = file.readAll();
    file.close();
    const auto itself = loadPdf(bytes, {});
    require(itself != nullptr, "It opens.");
    const auto copy = readingCopy(itself->document, bytes, path, {}, bookFonts(QpdfInspector::locate(), path, {}));
    std::cout << (copy ? "copy\n" : "itself\n") << (copy ? copy->document : itself->document).getAllText(page).text().toStdString() << std::endl;
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app{argc, argv};
    try {
        if (argc > 2 && qstrcmp(argv[1], "--books") == 0) {
            tellAbout(QString::fromLocal8Bit(argv[2]));
            return 0;
        }
        if (argc > 3 && qstrcmp(argv[1], "--page") == 0) {
            tellPage(QString::fromLocal8Bit(argv[2]), QByteArray{argv[3]}.toInt());
            return 0;
        }
        checkMaps();
        checkCopy();
        checkLoneSpaces();
        checkMending();
        checkVowelSigns();
        checkTraps();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Joined letters passed.\n";
    return 0;
}
