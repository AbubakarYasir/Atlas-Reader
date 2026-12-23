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
#include <QFile>
#include <QGuiApplication>
#include <QPdfDocument>
#include <QPdfSelection>
#include <QProcess>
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
QByteArray book() {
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
        stream("BT /F 20 Tf 50 200 Td (eBf abcAd) Tj 0 -60 Td (H) Tj ET"),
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

QString firstPage(QByteArray pdf, const QString& password = {}) {
    QBuffer bytes{&pdf};
    bytes.open(QIODevice::ReadOnly);
    QPdfDocument document;
    if (!password.isEmpty()) document.setPassword(password);
    document.load(&bytes);
    require(document.status() == QPdfDocument::Status::Ready && document.pageCount() == 2, "The copy is a book of two pages: " + std::to_string(pdf.size()) + " bytes, " + std::to_string(document.pageCount()));
    return document.getAllText(0).text().simplified();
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
    require(firstPage(book()) != kWords, "The engine alone reads it wrongly; if not, the copy is no longer needed.");
    const QString read = firstPage(readingCopy(qpdf, path, {}, {QStringLiteral("6 0 R")}));
    require(read == kWords, "The copy reads: " + read.toStdString());
    require(readingCopy(qpdf, path, {}, {}).isEmpty() && readingCopy(qpdf, path, {}, {QStringLiteral("7 0 R")}).isEmpty(), "Nothing to turn, no copy.");

    const QString locked = root.filePath(QStringLiteral("locked.pdf"));
    const QString password = QStringLiteral("test-only");
    require(QProcess::execute(qpdf, {QStringLiteral("--encrypt"), password, password, QStringLiteral("256"), QStringLiteral("--"), path, locked}) == 0, "A protected one.");
    const QString opened = firstPage(readingCopy(qpdf, locked, password, letterMaps(qpdf, locked, password)), password);
    require(opened == kWords, "The protected book: " + opened.toStdString());
    require(readingCopy(qpdf, locked, {}, {QStringLiteral("6 0 R")}).isEmpty(), "Not without its password.");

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

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app{argc, argv};
    try {
        checkMaps();
        checkCopy();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Joined letters passed.\n";
    return 0;
}
