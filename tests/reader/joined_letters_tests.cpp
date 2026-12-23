// Signs that stand for several letters, such as لا. The engine turns their letters round,
// so words with them were not found, and copied wrongly.

#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/ReadingCopy.h"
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

#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

using namespace atlas::app;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

QByteArray stream(const QByteArray& data) { return "<< /Length " + QByteArray::number(data.size()) + " >>\nstream\n" + data + "\nendstream"; }

// A: لأ, B: لا, C: لب, both from a range; H: ffi. Drawn from left to right, as the letters lie on the page.
QByteArray book(const QByteArray& firstPage = "BT /F 20 Tf 50 200 Td (eBf abcAd) Tj 0 -60 Td (H) Tj ET") {
    const QByteArray letters = "/CIDInit /ProcSet findresource begin 12 dict begin begincmap /CMapName /T def /CMapType 2 def\n"
                               "1 begincodespacerange <00> <FF> endcodespacerange\n"
                               "9 beginbfchar <41> <06440623> <61> <0649> <62> <062B> <63> <0646> <64> <0627> <65> <0641> <66> <062E> <20> <0020> <48> <006600660069> endbfchar\n"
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

QString copied(const QString& path, const QString& password, const QStringList& maps) {
    QFile file{path};
    require(file.open(QIODevice::ReadOnly), "The file.");
    const auto itself = loadPdf(file.readAll(), password);
    require(itself != nullptr, "The book opens.");
    const auto copy = readingCopy(itself->document, path, password, maps);
    return copy ? firstPage(copy->document) : QString{};
}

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
    require(letterMapOn("            \"/ToUnicode\": \"12 0 R\",\n") == "12 0 R" && letterMapOn("\"/ToUnicode\": \"/Identity-H\"").isEmpty(), "The map a font names.");
}

void checkCopy() {
    QTemporaryDir folder;
    const QDir root{folder.path()};
    const QString path = root.filePath(QStringLiteral("كتاب.pdf"));
    QFile file{path};
    require(file.open(QIODevice::WriteOnly) && file.write(book()) > 0, "The book.");
    file.close();
    const QString qpdf = QpdfInspector::locate();
    require(letterMaps(qpdf, path, {}) == QStringList{QStringLiteral("6 0 R")}, "Its one map.");
    require(firstPage(loadPdf(book(), {})->document) != kWords, "The engine alone reads it wrongly; if not, the copy is no longer needed.");
    const QString read = copied(path, {}, {QStringLiteral("6 0 R")});
    require(read == kWords, "The copy reads: " + read.toStdString());
    require(copied(path, {}, {}).isEmpty() && copied(path, {}, {QStringLiteral("7 0 R")}).isEmpty(), "Nothing to turn, no copy.");

    const QString locked = root.filePath(QStringLiteral("locked.pdf"));
    const QString password = QStringLiteral("test-only");
    require(QProcess::execute(qpdf, {QStringLiteral("--encrypt"), password, password, QStringLiteral("256"), QStringLiteral("--"), path, locked}) == 0, "A protected one.");
    const QString opened = copied(locked, password, letterMaps(qpdf, locked, password));
    require(opened == kWords, "The protected book: " + opened.toStdString());
    require(letterMaps(qpdf, locked, {}).isEmpty() && loadPdf(book().first(40), {}) == nullptr, "Not without its password, and nothing from half a file.");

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
    const QString read = copied(path, {}, {QStringLiteral("6 0 R")});
    require(count(read) == 8, "Eight words: " + read.toStdString());
}

// Not a test: what the copy does for the books named in a file, one on each line.
void tellAbout(const QString& list) {
    QFile names{list};
    require(names.open(QIODevice::ReadOnly), "The list.");
    for (const QByteArray& name : names.readAll().split('\n')) {
        const QString path = QString::fromUtf8(name).trimmed();
        QFile file{path};
        if (path.isEmpty() || !file.open(QIODevice::ReadOnly)) continue;
        const auto itself = loadPdf(file.readAll(), {});
        if (!itself) continue;
        QElapsedTimer timer;
        timer.start();
        const QStringList maps = letterMaps(QpdfInspector::locate(), path, {});
        const qint64 listed = timer.restart();
        const auto copy = readingCopy(itself->document, path, {}, maps);
        const qint64 made = timer.elapsed();
        qsizetype words[2]{}, letters[2]{};
        for (const int which : {0, 1}) {
            QPdfDocument& document = which == 1 && copy ? copy->document : itself->document;
            for (int page = 0; page < std::min(60, document.pageCount()); ++page) {
                const QStringList all = document.getAllText(page).text().split(QRegularExpression{QStringLiteral("\\s+")}, Qt::SkipEmptyParts);
                words[which] += all.size();
                letters[which] += all.join(QString{}).size();
            }
        }
        std::cout << (copy ? "copy" : "itself") << '\t' << words[0] << '\t' << words[1] << '\t' << letters[0] << '\t' << letters[1] << '\t' << listed << '\t' << made << '\t'
                  << path.right(60).toStdString() << std::endl;
    }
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
        checkMaps();
        checkCopy();
        checkLoneSpaces();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Joined letters passed.\n";
    return 0;
}
