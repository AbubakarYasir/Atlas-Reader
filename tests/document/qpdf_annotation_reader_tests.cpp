// N6.2: reading a PDF's annotations through qpdf (ADR-0012), on fixture A020:
// every type, plain, cropped and rotated pages, and everything that must come
// back read-only because Atlas could not write its look again.

#include "app/document/DocumentCapabilityCheck.h"
#include "app/document/QpdfAnnotationReader.h"
#include "core/annotations/AnnotationEditor.h"

#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace atlas::annotations;
using atlas::app::PdfAnnotations;
using atlas::app::QpdfAnnotationReader;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
bool near(double a, double b) { return std::abs(a - b) < 1e-9; }
bool near(Point p, double x, double y) { return near(p.x, x) && near(p.y, y); }
bool near(const Rect& r, double left, double top, double right, double bottom) {
    return near(r.left, left) && near(r.top, top) && near(r.right, right) && near(r.bottom, bottom);
}

void checkDates() {
    const auto iso = [](const char* text) { return QpdfAnnotationReader::isoDate(QString::fromLatin1(text)); };
    require(iso("D:20261222093000+05'00'") == "2026-12-22T04:30:00Z", "Time zones are applied.");
    require(iso("D:20261222093000-0130") == "2026-12-22T11:00:00Z", "Zones without quotes are read.");
    require(iso("D:20261222093000Z") == "2026-12-22T09:30:00Z" && iso("20261222") == "2026-12-22T00:00:00Z",
            "Short dates are read.");
    require(iso("yesterday").empty() && iso("D:20261399").empty() && iso("").empty(), "Other text is not a date.");
}

const Annotation& byRef(const PdfAnnotations& pdf, const std::string& ref) {
    for (const auto& a : pdf.annotations) {
        if (a.pdfRef == ref + " 0 R") return a;
    }
    throw std::runtime_error("Annotation " + ref + " was not read.");
}

void checkFixture(const QString& qpdf) {
    const auto pdf = QpdfAnnotationReader::read(qpdf, QStringLiteral(ATLAS_FIXTURE_DIR "/A020_annotations.pdf"), {});
    require(pdf.ok && pdf.pageCount == 3, "The fixture is read.");
    require(pdf.fileId == "a020a020a020a020a020a020a020a020", "The file's permanent ID is read.");
    require(pdf.annotations.size() == 19, "Links, fields and pop-ups are left out: " + std::to_string(pdf.annotations.size()));

    const auto& highlight = byRef(pdf, "10");
    require(highlight.kind == Kind::highlight && highlight.editable && highlight.quads.size() == 2, "Highlight.");
    require(near(highlight.quads[0].topLeft, 0.1, 0.1) && near(highlight.quads[0].topRight, 0.6, 0.1)
                && near(highlight.quads[0].bottomLeft, 0.1, 0.125) && near(highlight.quads[0].bottomRight, 0.6, 0.125),
            "Quads keep their corners.");
    require(highlight.color == 0xFFCC00FFu && highlight.opacity == 0.5f && highlight.pdfName == "hl-1"
                && highlight.author == "Reader" && highlight.contents == "حاشیہ: ہر حدیث"
                && highlight.created == "2026-12-22T04:30:00Z" && highlight.modified == "2026-12-22T10:00:00Z",
            "Colour, opacity, name, author, text and dates.");
    const auto& strike = byRef(pdf, "11").quads.at(0);
    require(near(strike.topLeft, 0.1, 0.2) && near(strike.bottomRight, 0.6, 0.225) && near(strike.topRight, 0.6, 0.2),
            "Quads written going round the shape are read the same way.");
    const auto& ink = byRef(pdf, "12");
    require(ink.editable && ink.strokes.size() == 2 && ink.strokes[0].points.size() == 3 && ink.width == 2.5f
                && near(ink.strokes[0].points[1], 0.15, 0.25),
            "Ink.");
    const auto& note = byRef(pdf, "13");
    require(note.kind == Kind::note && note.editable && note.contents == "first thought", "Note.");
    const auto& text = byRef(pdf, "14");
    require(text.kind == Kind::freeText && text.editable && text.fontSize == 14.0f && text.color == 0x0000FFFFu, "Typed text.");
    const auto& arrow = byRef(pdf, "15");
    require(arrow.kind == Kind::arrow && arrow.editable && near(arrow.from, 0.1, 0.475) && near(arrow.to, 260.0 / 600, 0.425),
            "Arrow.");
    const auto& line = byRef(pdf, "16");
    require(line.kind == Kind::line && line.color == 0xFF0000FFu && line.width == 3.0f, "Line with a CMYK colour.");
    const auto& square = byRef(pdf, "17");
    require(square.kind == Kind::rectangle && square.editable && near(square.rect, 302.0 / 600, 0.2525, 418.0 / 600, 0.3225),
            "Rectangle, inside its margins.");

    for (const auto* ref : {"20", "22", "24", "25"}) {
        require(!byRef(pdf, ref).editable, std::string{"Must be read-only: "} + ref);
    }
    const auto& cloud = byRef(pdf, "19");
    require(cloud.editable && cloud.cloud == 1 && cloud.dash == std::vector<float>{3, 2}, "A dashed cloud.");
    const auto& answer = byRef(pdf, "21");
    require(answer.kind == Kind::note && answer.editable && answer.replyTo == "13 0 R", "An answer names what it answers.");
    const auto& filled = byRef(pdf, "18");
    require(filled.kind == Kind::ellipse && filled.editable && filled.fill == 0xFFFFFFFFu && filled.dash.empty(), "A filled ellipse.");
    require(byRef(pdf, "20").kind == Kind::other && byRef(pdf, "20").contents == "stamp", "Stamps are listed.");
    require(byRef(pdf, "22").kind == Kind::other, "A highlight without its area is only a place on the page.");
    require(byRef(pdf, "23").hidden && byRef(pdf, "23").kind == Kind::squiggly, "Hidden in the PDF is hidden in Atlas.");
    const auto& away = byRef(pdf, "24").rect;
    require(away.right <= 1.0 && away.left >= 0.0 && !away.empty(), "One outside the page is still on it in Atlas.");

    int inlineCount = 0;
    for (const auto& a : pdf.annotations) {
        if (!a.pdfRef.empty()) continue;
        ++inlineCount;
        require(a.pdfIndex == 16u && a.kind == Kind::underline && a.editable, "One without its own object keeps its place.");
    }
    require(inlineCount == 1, "Only the underline has no object.");
    require(near(byRef(pdf, "30").rect, 0.25, 0.5, 0.5, 0.75) && byRef(pdf, "30").page == 1, "The crop box is the page.");
    const auto& turned = byRef(pdf, "31").quads.at(0);
    require(near(turned.topLeft, 0.25, 0.25) && near(turned.topRight, 0.5, 0.25) && near(turned.bottomLeft, 0.25, 0.5),
            "On a turned page corners are named as the text reads.");

    // Everything that was read can be opened by the editor.
    StoredAnnotations stored{pdf.annotations, {}, "rev", 1};
    int id = 0;
    for (auto& a : stored.annotations) a.id = "id-" + std::to_string(id++);
    AnnotationEditor editor{"doc"};
    const auto loaded = editor.load(stored);
    require(loaded.ok, loaded.ok ? "" : "The editor refused " + loaded.rejected.front().id + ": " + loaded.rejected.front().reason);
}

// As Acrobat and Foxit write them: each next word answers the last, dates may be missing.
void checkReviewMarks() {
    const auto note = [](const char* answers, const char* model, const char* state, const char* by, const char* date) {
        QJsonObject dict{{"/Subtype", "/Text"}, {"/F", 30}, {"/IRT", answers}, {"/StateModel", model}, {"/State", state}, {"/T", by}, {"/Rect", QJsonArray{0, 0, 9, 9}}};
        if (*date != 0) dict.insert(QStringLiteral("/M"), QString::fromLatin1(date));
        return QJsonObject{{"value", dict}};
    };
    const QJsonObject comment{{"value", QJsonObject{{"/Subtype", "/Text"}, {"/Rect", QJsonArray{10, 10, 30, 30}}, {"/Contents", "u:x"}}}};
    const QJsonObject objects{
        {"obj:1 0 R", QJsonObject{{"value", QJsonObject{{"/MediaBox", QJsonArray{0, 0, 100, 100}},
                                                        {"/Annots", QJsonArray{"9 0 R", "2 0 R", "3 0 R", "4 0 R", "5 0 R", "6 0 R", "7 0 R", "8 0 R", "10 0 R"}}}}}},
        {"obj:2 0 R", comment}, {"obj:3 0 R", comment},
        {"obj:4 0 R", note("2 0 R", "u:Review", "u:Accepted", "u:Sara", "u:D:20261220100000Z")},
        {"obj:9 0 R", note("4 0 R", "u:Review", "u:Rejected", "u:Sara", "u:D:20261221100000Z")}, // later, though it stands first
        {"obj:5 0 R", note("2 0 R", "u:Marked", "u:Marked", "u:Omar", "")},
        {"obj:6 0 R", note("3 0 R", "/Review", "/Completed", "u:Omar", "")},
        {"obj:7 0 R", note("3 0 R", "u:Migration", "u:NotMigrated", "u:x", "")},
        {"obj:8 0 R", note("8 0 R", "u:Review", "u:Accepted", "u:itself", "")}, // answers itself: must end
        {"obj:10 0 R", note("77 0 R", "u:Review", "u:Accepted", "u:nobody", "")}};
    const auto pdf = QpdfAnnotationReader::parse(QJsonObject{{"pages", QJsonArray{QJsonObject{{"object", "1 0 R"}}}}, {"qpdf", QJsonArray{QJsonObject{}, objects}}});
    require(pdf.ok && pdf.annotations.size() == 2, "Only the two notes are comments.");
    const Review& first = byRef(pdf, "2").review;
    const Review& second = byRef(pdf, "3").review;
    require(first == Review{"rejected", "Sara", "2026-12-21T10:00:00Z", true, "Omar", ""}, "The last status, and the tick beside it.");
    require(second == Review{"completed", "Omar", "", false, "", ""}, "Without a date, and what programs keep for themselves is no status.");
}

// Insert Text and Replace Text the way Foxit writes them.
void checkReplacedWords() {
    const QJsonArray red{1, 0, 0};
    const QJsonObject strike{{"/Subtype", "/StrikeOut"}, {"/IT", "/StrikeOutTextEdit"}, {"/Subj", "u:Replace Text"}, {"/IRT", "3 0 R"}, {"/RT", "/Group"},
                             {"/Rect", QJsonArray{10, 70, 40, 80}}, {"/QuadPoints", QJsonArray{10, 80, 40, 80, 10, 70, 40, 70}}, {"/C", red}, {"/F", 4}};
    const QJsonObject caret{{"/Subtype", "/Caret"}, {"/IT", "/Replace"}, {"/Subj", "u:Replace Text"}, {"/Contents", "u:better"}, {"/C", red}, {"/F", 4},
                            {"/Rect", QJsonArray{38, 65, 43, 72}}, {"/RD", QJsonArray{1, 1, 1, 1}}};
    QJsonObject insert = caret;
    insert.insert(QStringLiteral("/IT"), QStringLiteral("/Insert Text"));
    const auto read = [&](const QJsonObject& words, const QJsonObject& mark, const QJsonObject& extra) {
        const QJsonObject objects{
            {"obj:1 0 R", QJsonObject{{"value", QJsonObject{{"/MediaBox", QJsonArray{0, 0, 100, 100}}, {"/Annots", QJsonArray{"2 0 R", "3 0 R", "4 0 R"}}}}}},
            {"obj:2 0 R", QJsonObject{{"value", words}}}, {"obj:3 0 R", QJsonObject{{"value", mark}}}, {"obj:4 0 R", QJsonObject{{"value", extra}}}};
        return QpdfAnnotationReader::parse(QJsonObject{{"pages", QJsonArray{QJsonObject{{"object", "1 0 R"}}}}, {"qpdf", QJsonArray{QJsonObject{}, objects}}});
    };
    const auto pdf = read(strike, caret, insert);
    require(pdf.ok && pdf.annotations.size() == 2 && pdf.struck.size() == 1, "The words and their mark are one comment, the other mark is one.");
    const Annotation& replace = byRef(pdf, "3");
    require(replace.kind == Kind::caret && replace.editable && replace.contents == "better" && replace.quads.size() == 1 && replace.group.empty()
                && near(replace.quads.front().topLeft, 0.1, 0.2) && std::string_view{shownKindName(replace)} == "replaceText", "Replace Text.");
    require(std::string_view{shownKindName(byRef(pdf, "4"))} == "insertText", "Insert Text.");
    // A strikeout with words of its own, or one somebody answered, stays a comment.
    QJsonObject speaks = strike;
    speaks.insert(QStringLiteral("/Contents"), QStringLiteral("u:why"));
    require(read(speaks, caret, insert).annotations.size() == 3, "Its words are not lost.");
    const QJsonObject answer{{"/Subtype", "/Text"}, {"/IRT", "2 0 R"}, {"/Contents", "u:yes"}, {"/Rect", QJsonArray{1, 1, 9, 9}}, {"/C", red}};
    const auto answered = read(strike, caret, answer);
    require(answered.annotations.size() == 3 && byRef(answered, "4").replyTo == "2 0 R", "Nor is the answer.");
    QJsonObject paragraph = insert;
    paragraph.insert(QStringLiteral("/Sy"), QStringLiteral("/P"));
    require(!byRef(read(strike, caret, paragraph), "4").editable, "A paragraph sign is only shown.");
}

// One page without a size, or one very long comment, does not hide the rest.
void checkOddPages() {
    const auto page = [](const QJsonValue& box, const char* note) {
        QJsonObject dict{{"/Annots", QJsonArray{note}}};
        if (!box.isUndefined()) dict.insert(QStringLiteral("/MediaBox"), box);
        return QJsonObject{{"value", dict}};
    };
    const auto note = [](const QString& words) {
        return QJsonObject{{"value", QJsonObject{{"/Subtype", "/Text"}, {"/Rect", QJsonArray{306, 396, 326, 416}}, {"/Contents", "u:" + words}}}};
    };
    const QJsonObject objects{{"obj:1 0 R", page(QJsonValue::Undefined, "4 0 R")}, {"obj:2 0 R", page(QJsonArray{0, 0, 0, 0}, "5 0 R")},
                              {"obj:3 0 R", page(QJsonArray{0, 0, 612, 792}, "6 0 R")},
                              {"obj:4 0 R", note("first")}, {"obj:5 0 R", note("second")}, {"obj:6 0 R", note(QString(70000, QChar(0x0639)))}};
    const QJsonArray pages{QJsonObject{{"object", "1 0 R"}}, QJsonObject{{"object", "2 0 R"}}, QJsonObject{{"object", "3 0 R"}}};
    const auto pdf = QpdfAnnotationReader::parse(QJsonObject{{"pages", pages}, {"qpdf", QJsonArray{QJsonObject{}, objects}}});
    require(pdf.ok && pdf.annotations.size() == 3, "Every page is read.");
    require(near(byRef(pdf, "4").rect.left, 0.5) && near(byRef(pdf, "5").rect.bottom, 0.5), "A page without a size is a Letter page.");
    const Annotation& book = byRef(pdf, "6");
    require(book.contents.size() <= AnnotationEditor::maxContentsBytes && book.contents.ends_with("\u0639\u2026") && !book.editable
                && book.kind == Kind::other,
            "The beginning of a very long comment is listed, and it cannot be changed.");
}

void checkOtherFiles(const QString& qpdf) {
    const auto file = [](const char* name) { return QStringLiteral(ATLAS_FIXTURE_DIR "/") + QString::fromLatin1(name); };
    const auto links = QpdfAnnotationReader::read(qpdf, file("A003_outlines_links.pdf"), {});
    require(links.ok && links.annotations.empty(), "Links are not comments.");
    require(QpdfAnnotationReader::read(qpdf, file("A017_signed_approval.pdf"), {}).annotations.empty(),
            "Signature fields are not comments.");
    const auto locked = QpdfAnnotationReader::read(qpdf, file("A008_password_rc4_40.pdf"), {});
    require(!locked.ok && locked.error == QStringLiteral("unreadable"), "Without its password a locked file is refused.");
    require(QpdfAnnotationReader::read(QStringLiteral("no-such-qpdf"), file("A001_simple_text.pdf"), {}).error
                == QStringLiteral("qpdfUnavailable"),
            "A missing qpdf is named.");
}

} // namespace

int main(int argc, char** argv) {
    QCoreApplication app{argc, argv};
    try {
        checkDates();
        checkReviewMarks();
        checkReplacedWords();
        checkOddPages();
        for (const auto* bad : {"", "{}", "[]", "{\"qpdf\":[{},{}]", "{\"qpdf\":[1]}"}) {
            require(!QpdfAnnotationReader::parse(bad).ok, "Damaged output is refused.");
        }
        const QString qpdf = atlas::app::QpdfInspector::locate();
        if (qpdf.isEmpty()) {
            std::cout << "qpdf not found; annotation reading tests skipped.\n";
            return 0;
        }
        checkFixture(qpdf);
        checkOtherFiles(qpdf);
    } catch (const std::exception& error) {
        std::cerr << "Annotation reader test failed: " << error.what() << '\n';
        return 1;
    }
    std::cout << "Annotation reader: types, geometry, dates and read-only cases passed.\n";
    return 0;
}
