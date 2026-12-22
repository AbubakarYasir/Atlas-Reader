// What the links and bookmarks of a PDF do, read from the PDF itself, in a book made here.

#include "app/reader/DocumentTextWorker.h"
#include "app/reader/OutlineObjects.h"
#include "app/reader/PdfLinks.h"

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QPdfDocument>
#include <QTemporaryDir>

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

QByteArray pdfOf(const std::vector<QByteArray>& objects) {
    QByteArray out = "%PDF-1.7\n";
    std::vector<qsizetype> places;
    for (std::size_t i = 0; i < objects.size(); ++i) {
        places.push_back(out.size());
        out += QByteArray::number(static_cast<qulonglong>(i + 1)) + " 0 obj\n" + objects[i] + "\nendobj\n";
    }
    const qsizetype table = out.size();
    out += "xref\n0 " + QByteArray::number(static_cast<qulonglong>(objects.size() + 1)) + "\n0000000000 65535 f \n";
    for (const qsizetype place : places) out += QByteArray::number(place).rightJustified(10, '0') + " 00000 n \n";
    out += "trailer\n<< /Root 1 0 R /Size " + QByteArray::number(static_cast<qulonglong>(objects.size() + 1)) + " >>\nstartxref\n" +
           QByteArray::number(table) + "\n%%EOF\n";
    return out;
}

// Four pages of 200 by 300; the third is turned, the fourth is cropped.
QByteArray book() {
    const auto link = [](const QByteArray& rest) { return "<< /Type /Annot /Subtype /Link /Rect [10 250 110 270] " + rest + " >>"; };
    return pdfOf({
        "<< /Type /Catalog /Pages 2 0 R /Outlines 8 0 R /Names << /Dests 10 0 R >> /Dests << /Old [6 0 R /XYZ 10 250 null] >> /OpenAction 25 0 R >>",
        "<< /Type /Pages /Count 4 /Kids [3 0 R 4 0 R 5 0 R 6 0 R] /MediaBox [0 0 200 300] >>",
        "<< /Type /Page /Parent 2 0 R /Annots 7 0 R >>",
        "<< /Type /Page /Parent 2 0 R >>",
        "<< /Type /Page /Parent 2 0 R /Rotate 90 >>",
        "<< /Type /Page /Parent 2 0 R /CropBox [0 100 200 300] >>",
        "[13 0 R 14 0 R 15 0 R 16 0 R 17 0 R 18 0 R 19 0 R 20 0 R 21 0 R 22 0 R 23 0 R 24 0 R]",
        "<< /Type /Outlines /First 9 0 R /Last 9 0 R /Count 1 >>",
        "<< /Title (Chapter) /Parent 8 0 R /Count 1 /Dest [4 0 R /FitBH 150] >>",
        "<< /Kids [11 0 R] >>",
        "<< /Limits [(note) (note)] /Names [(note) 12 0 R] >>",
        "<< /D [4 0 R /XYZ 20 60 0] >>",
        link("/Dest [4 0 R /FitH 150]"),
        link("/A << /S /GoTo /D [4 0 R /XYZ null 240 1.5] >>"),
        "<< /Type /Annot /Subtype /Link /Rect [10 100 190 140] /Dest (note) "
        "/QuadPoints [100 140 190 140 100 122 190 122 10 118 60 118 10 100 60 100] >>",
        link("/A << /S /Named /N /NextPage >>"),
        link("/A << /S /GoToR /F (other.pdf) /D [2 /Fit] >>"),
        link("/A << /S /URI /URI (https://example.org/a) >>"),
        link("/F 2 /Dest [4 0 R /Fit]"),
        link("/A << /S /JavaScript /JS (app.alert\\(1\\)) >>"),
        link("/Dest /Old"),
        link("/Dest [4 0 R /FitR 20 30 120 180]"),
        link("/Dest [5 0 R /XYZ 40 250 0]"),
        link("/Dest [99 0 R /Fit]"),
        "<< /S /GoTo /D [5 0 R /Fit] >>",
    });
}

bool near4(double a, double b) { return std::abs(a - b) < 1e-4; }

void checkLinks() {
    atlas::app::DocumentTextWorker worker{std::make_shared<std::atomic<quint64>>(0)};
    QVariantList links;
    QVariantList outline;
    QVariantMap opening;
    QObject::connect(&worker, &atlas::app::DocumentTextWorker::pageLinks, [&](quint64, int, const QVariantList& value) { links = value; });
    QObject::connect(&worker, &atlas::app::DocumentTextWorker::info, [&](quint64, const QVariantList& value, const QStringList&, bool, const QVariantMap& place) { outline = value; opening = place; });
    worker.open(book(), {}, 1);
    worker.links(0);
    require(links.size() == 10, "Ten links: not the hidden one, nor the one to a page that is not there. Got " + std::to_string(links.size()));
    const auto at = [&](int i) { return links.at(i).toMap(); };
    const auto text = [&](int i, const char* key) { return at(i).value(QLatin1String(key)).toString().toStdString(); };
    const auto number = [&](int i, const char* key) { return at(i).value(QLatin1String(key)).toDouble(); };

    require(number(0, "page") == 1 && text(0, "fit") == "width" && near4(number(0, "fy"), 0.5) && at(0).value(QStringLiteral("hasTop")).toBool(),
            "A target with a height only keeps its height.");
    require(near4(number(1, "zoom"), 1.5) && near4(number(1, "fy"), 0.2) && near4(number(1, "fx"), 0), "The zoom asked for, and the height without the side.");
    const QVariantList pieces = at(2).value(QStringLiteral("rects")).toList();
    require(pieces.size() == 2 && pieces.at(0).toRectF() == QRectF{100, 160, 90, 18} && pieces.at(1).toRectF() == QRectF{10, 182, 50, 18},
            "A link over two lines has both.");
    require(number(2, "page") == 1 && near4(number(2, "fx"), 0.1) && near4(number(2, "fy"), 0.8) && number(2, "zoom") == 0, "A named place, in a tree of names.");
    require(text(3, "kind") == "named" && text(3, "target") == "NextPage", "A command.");
    require(text(4, "kind") == "file" && text(4, "target") == "other.pdf" && number(4, "page") == 2, "Another PDF at its page.");
    require(text(5, "kind") == "uri" && text(5, "target") == "https://example.org/a", "A web address.");
    require(text(6, "kind") == "other", "A script is known for what it is.");
    require(number(7, "page") == 3 && near4(number(7, "fy"), 0.25), "The old list of names, on a cropped page.");
    require(at(8).value(QStringLiteral("box")).toRectF().center().y() > 0.6 && text(8, "fit") == "box", "One part of a page.");
    require(number(9, "page") == 2 && near4(number(9, "fx"), 250.0 / 300) && near4(number(9, "fy"), 0.2), "A turned page: " + std::to_string(number(9, "fx")) + " " + std::to_string(number(9, "fy")));

    require(outline.size() == 1, "One bookmark.");
    require(opening.value(QStringLiteral("page")).toInt() == 2 && opening.value(QStringLiteral("fit")).toString() == QStringLiteral("page"), "Where the book asks to be opened.");
    const auto chapter = outline.first().toMap();
    require(chapter.value(QStringLiteral("page")).toInt() == 1 && chapter.value(QStringLiteral("hasPoint")).toBool() && near4(chapter.value(QStringLiteral("fy")).toDouble(), 0.5),
            "A bookmark that gives a height only stands at that height.");
    require(chapter.value(QStringLiteral("action")).toMap().value(QStringLiteral("fit")).toString() == QStringLiteral("visible"), "And fits what is printed.");
    require(chapter.value(QStringLiteral("open")).toBool(), "It is shown with what is under it.");

    // Damage: whatever is cut off, reading ends and nothing falls over.
    const QByteArray whole = book();
    for (qsizetype cut = 40; cut < whole.size(); cut += 397) {
        worker.open(whole.first(cut), {}, 2);
        worker.links(0);
    }
}

void checkFollowing() {
    QTemporaryDir dir;
    QFile other{dir.filePath(QStringLiteral("other.pdf"))};
    require(other.open(QIODevice::WriteOnly) && other.write("x") == 1, "another file");
    other.close();
    const QString here = dir.filePath(QStringLiteral("book.pdf"));
    const auto kindOf = [&](const char* kind, const char* target) {
        return atlas::app::checkedAction({{QStringLiteral("kind"), QLatin1String(kind)}, {QStringLiteral("target"), QLatin1String(target)}}, here)
            .value(QStringLiteral("kind")).toString().toStdString();
    };
    require(kindOf("file", "other.pdf") == "pdf" && kindOf("file", "gone.pdf") == "missing" && kindOf("file", "run.exe") == "blocked", "Files.");
    require(kindOf("file", "//server/share/a.pdf") == "blocked" && kindOf("uri", "file:///c:/a.pdf") == "blocked", "Never a server or a file address.");
    require(kindOf("named", "GoBack") == "named" && kindOf("named", "SaveAs") == "blocked" && kindOf("other", "") == "blocked", "Commands.");
    require(atlas::app::checkedAction({}, here).isEmpty(), "Nothing does nothing.");
    require(atlas::app::checkedAction({{QStringLiteral("page"), 1}, {QStringLiteral("fx"), 0.0}}, here).value(QStringLiteral("kind")).toString() == QStringLiteral("place"), "A page.");
}

// A tagged book has a long list of its structure for every page. Together they were
// more than Atlas reads, and the book had no bookmarks. A long list of pages still counts.
void checkLongLists() {
    const auto list = [](int number, int items) {
        QByteArray out = "      \"obj:" + QByteArray::number(number) + " 0 R\": {\n        \"value\": [\n";
        for (int i = 0; i < items; ++i) out += "          \"" + QByteArray::number(100000 + i) + " 0 R\"" + (i + 1 < items ? ",\n" : "\n");
        return out + "        ]\n      },\n";
    };
    atlas::app::OutlineObjects objects;
    objects.add("{\n  \"qpdf\": [\n    {\n");
    objects.add("      \"obj:1 0 R\": {\n        \"value\": {\n          \"/Kids\": \"3 0 R\",\n          \"/Type\": \"/Pages\"\n        }\n      },\n");
    objects.add(list(2, 20));
    const QByteArray pages = list(3, 20000);
    objects.add(pages.first(1000)); // as it comes, in pieces
    objects.add(pages.sliced(1000));
    const QByteArray structure = list(4, 20000);
    for (int i = 0; i < 400; ++i) objects.add(QByteArray{structure}.replace(0, 14, "      \"obj:" + QByteArray::number(1000 + i).first(3)));
    require(objects.size() < 100 * 1024 * 1024, "The lists of the structure do not fill the memory.");
    const QJsonObject kept = objects.objects();
    require(kept.value(QStringLiteral("obj:3 0 R")).toObject().value(QStringLiteral("value")).toArray().size() == 20000, "The list of pages is there.");
    require(kept.contains(QStringLiteral("obj:1 0 R")) && kept.contains(QStringLiteral("obj:2 0 R")) && kept.size() == 3, "What no page names is not.");
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QGuiApplication app{argc, argv};
    try {
        checkLongLists();
        checkLinks();
        checkFollowing();
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    std::cout << "PDF links passed.\n";
    return 0;
}
