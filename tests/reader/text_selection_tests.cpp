// Selecting text in the real page view with the mouse and the keyboard: the text
// cursor, words, lines, a box, the whole book, in English and in Arabic.

#include "../annotations/ReaderWindow.h"
#include "app/reader/DocumentTextWorker.h"

#include <QDeadlineTimer>
#include <QClipboard>
#include <QFile>
#include <QPdfDocument>
#include <QPdfSelection>

#include <algorithm>
#include <atomic>
#include <iostream>
#include <utility>

namespace {

using namespace atlas::testing;

constexpr double kWide = 595;
constexpr double kHigh = 842;

void writeLines(const QString& path) {
    QPdfWriter writer{path};
    writer.setPageSize(QPageSize{QPageSize::A4});
    writer.setPageMargins({});
    writer.setResolution(72);
    QPainter painter{&writer};
    QFont font{QStringLiteral("Arial")};
    font.setPixelSize(20);
    painter.setFont(font);
    painter.drawText(60, 100, QStringLiteral("One little fox"));
    painter.drawText(60, 140, QStringLiteral("Two brown dogs"));
    painter.drawText(60, 180, QStringLiteral("Three birds"));
    painter.drawText(60, 300, QStringLiteral("Apples"));
    painter.drawText(300, 300, QStringLiteral("Seven"));
    painter.drawText(60, 340, QStringLiteral("Pears"));
    painter.drawText(300, 340, QStringLiteral("Eight"));
    painter.drawText(QRect{60, 400, 475, 40}, Qt::AlignRight, QStringLiteral("قال الشيخ كلاما"));
    painter.drawText(60, 600, QStringLiteral("See www.example.org or a@example.org"));
    painter.drawText(60, 700, QStringLiteral("Cats, dogs, birds"));
    writer.newPage();
    painter.drawText(60, 100, QStringLiteral("Last page"));
}

// The second half of a line stands a little lower, so its text comes as a line of its own.
void writeBrokenLine(const QString& path) {
    QPdfWriter writer{path};
    writer.setPageSize(QPageSize{QPageSize::A4});
    writer.setPageMargins({});
    writer.setResolution(72);
    QPainter painter{&writer};
    QFont font{QStringLiteral("Arial")};
    font.setPixelSize(20);
    painter.setFont(font);
    painter.drawText(60, 100, QStringLiteral("Line above"));
    painter.drawText(60, 140, QStringLiteral("First half"));
    painter.drawText(152, 145, QStringLiteral("second half"));
    painter.drawText(400, 180, QStringLiteral("Column"));
    painter.drawText(60, 260, QStringLiteral("Far apart"));
    painter.drawText(290, 262, QStringLiteral("."));
    painter.drawText(152, 265, QStringLiteral("yet one line of words"));
    painter.drawText(60, 340, QStringLiteral("Grey pages, by day"));
    painter.drawText(60, 358, QStringLiteral("*"));
    painter.drawText(70, 353, QStringLiteral("Next to it, by night"));
    for (int row = 0; row < 12; ++row) painter.drawText(60, 420 + 30 * row, QStringLiteral("One more line")); // a full page has its lines read at once
    painter.drawText(60, 180, QStringLiteral("Line below"));
}

#ifdef NDEBUG
constexpr int kAnswer = 120; // the worker has found the place under a click
#else
constexpr int kAnswer = 600;
#endif

struct Text final : Reader {
    explicit Text(void (*write)(const QString&) = writeLines) : Reader{write} {
        waitFor([&] { return view->property("textReady").toBool(); }, "the text");
        view->setTool(View::SelectTool);
        view->forceActiveFocus();
    }
    [[nodiscard]] QPointF pt(double x, double y) const { return at(x / kWide, y / kHigh); }
    void click(QPointF p, Qt::KeyboardModifiers keys = {}) {
        mouse(QEvent::MouseButtonPress, p, keys);
        mouse(QEvent::MouseButtonRelease, p, keys);
        settle(kAnswer);
    }
    // As Windows sends them: every second press is a double click.
    void clicks(QPointF p, int count) {
        for (int i = 1; i <= count; ++i) {
            mouse(QEvent::MouseButtonPress, p);
            if (i % 2 == 0) mouse(QEvent::MouseButtonDblClick, p);
            mouse(QEvent::MouseButtonRelease, p);
        }
        settle(30 + kAnswer);
        for (QDeadlineTimer limit{5000}; count > 1 && words().empty() && !limit.hasExpired();) settle(20);
    }
    void press(int k, Qt::KeyboardModifiers keys = {}, int times = 1) {
        for (int i = 0; i < times; ++i) key(k, keys);
        settle(80 + kAnswer);
    }
    void hover(QPointF scene) {
        const QPointF p = view->mapFromScene(scene);
        QHoverEvent over{QEvent::HoverMove, p, p, p};
        QCoreApplication::sendEvent(view, &over);
    }
    [[nodiscard]] Qt::CursorShape pointer() const { return view->cursor().shape(); }
    [[nodiscard]] bool pointerIs(Qt::CursorShape shape) const {
        for (QDeadlineTimer limit{5000}; pointer() != shape && !limit.hasExpired();) settle(20);
        return pointer() == shape;
    }
    [[nodiscard]] std::string words() const { return view->selectedText().simplified().toStdString(); }
    void expectStart(const char* wanted, const std::string& what) const {
        for (QDeadlineTimer limit{5000}; !words().starts_with(wanted) && !limit.hasExpired();) settle(20);
        require(words().starts_with(wanted), what + " Got: \"" + words() + "\"");
    }
    // The words come from a worker, so a busy computer gets time.
    void expect(const char* wanted, const std::string& what) const {
        for (QDeadlineTimer limit{5000}; words() != wanted && !limit.hasExpired();) settle(20);
        require(words() == wanted, what + " Got: \"" + words() + "\"");
    }
};

void checkKeys() {
    Text t;
    t.click(t.pt(61, 94)); // before the O
    require(!t.view->hasSelection(), "A click selects nothing.");
    t.press(Qt::Key_Right, Qt::ShiftModifier, 3);
    t.expect("One", "Shift+Right takes letters, also when pressed quickly.");
    t.press(Qt::Key_Left, Qt::ShiftModifier);
    t.expect("On", "Shift+Left gives one back.");
    t.press(Qt::Key_Right, Qt::ShiftModifier | Qt::ControlModifier, 2);
    t.expect("One little", "Ctrl+Shift+Right goes by words.");
    t.press(Qt::Key_End, Qt::ShiftModifier);
    t.expect("One little fox", "Shift+End reaches the end of the line.");
    t.press(Qt::Key_Down, Qt::ShiftModifier);
    t.expectStart("One little fox Two brown", "Shift+Down takes the next line.");
    t.press(Qt::Key_Up, Qt::ShiftModifier);
    t.expect("One little fox", "And Shift+Up gives it back, at the same place.");
    t.press(Qt::Key_Home, Qt::ShiftModifier);
    require(!t.view->hasSelection(), "Shift+Home back to the start: nothing is left. Got: " + t.words());
    t.press(Qt::Key_End, Qt::ShiftModifier | Qt::ControlModifier);
    require(t.words().starts_with("One little fox") && t.words().ends_with("Last page"), "Ctrl+Shift+End takes the rest of the book: " + t.words());
    t.press(Qt::Key_Escape);
    require(!t.view->hasSelection(), "Esc lets go.");

    // Without the text cursor the plain arrows still move the page.
    const double before = t.view->contentY();
    t.press(Qt::Key_Down);
    require(t.view->contentY() > before, "A plain arrow scrolls.");
}

void checkTextCursor() {
    Text t;
    QString heard;
    QObject::connect(t.view, &View::caretPassed, t.view, [&](const QString& text) { heard = text; });
    t.view->setCaretMode(true);
    settle(200);
    const double before = t.view->contentY();
    t.press(Qt::Key_Down);
    for (QDeadlineTimer limit{5000}; heard.isEmpty() && !limit.hasExpired();) settle(20);
    require(heard == QStringLiteral("Two brown dogs"), "The line reached is spoken: " + heard.toStdString());
    require(t.view->contentY() == before && !t.view->hasSelection(), "The cursor moves, not the page.");
    t.press(Qt::Key_Right, Qt::ControlModifier);
    require(heard == QStringLiteral("brown"), "By word: " + heard.toStdString());
    t.press(Qt::Key_End, Qt::ShiftModifier);
    t.expect("brown dogs", "Shift selects from the cursor.");
    t.press(Qt::Key_Left);
    require(!t.view->hasSelection(), "An arrow alone lets the selection go.");
    t.press(Qt::Key_Right, Qt::ShiftModifier);
    t.expect("b", "And goes to its start.");
    t.press(Qt::Key_End, Qt::ControlModifier);
    require(t.view->contentY() > before, "Ctrl+End brings the end of the book into view.");
    t.view->setCaretMode(false);
    t.press(Qt::Key_Escape);
}

void checkClicks() {
    Text t;
    const QPointF brown = t.pt(125, 134);
    t.clicks(brown, 2);
    t.expect("brown", "Two clicks take the word.");
    settle(600);
    t.clicks(brown, 3);
    t.expect("Two brown dogs", "Three clicks take the line.");
    settle(600);
    t.clicks(brown, 4);
    require(t.words().starts_with("One little") && !t.words().contains("Last"), "Four clicks take the page: " + t.words());
    settle(600);
    t.click(t.pt(61, 94));
    t.click(t.pt(175, 134), Qt::ShiftModifier);
    t.expectStart("One little fox Two brown", "Shift+click selects up to there.");
    t.click(t.pt(125, 94), Qt::ShiftModifier);
    for (QDeadlineTimer limit{5000}; t.words().contains("Two") && !limit.hasExpired();) settle(20);
    require(t.words().starts_with("One l") && !t.words().contains("Two"), "A second one moves only that end: " + t.words());
    settle(600);

    // A double click held and dragged goes on by whole words, in both directions.
    const auto dragWord = [&](QPointF to) {
        for (const auto step : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease, QEvent::MouseButtonPress, QEvent::MouseButtonDblClick}) t.mouse(step, brown);
        for (int i = 1; i <= 6; ++i) t.mouse(QEvent::MouseMove, brown + (to - brown) * i / 6.0);
        t.mouse(QEvent::MouseButtonRelease, to);
        settle(700);
    };
    dragWord(t.pt(185, 134));
    t.expect("brown dogs", "Whole words forwards.");
    dragWord(t.pt(70, 134));
    t.expect("Two brown", "Whole words backwards.");
}

void checkBox() {
    Text t;
    t.drag({t.pt(290, 270), t.pt(400, 350)}, Qt::AltModifier);
    waitFor([&] { return !t.view->selectedText().isEmpty(); }, "the words of the box");
    require(t.view->selectedText() == QStringLiteral("Seven\nEight"), "Alt and drag take one column: " + t.view->selectedText().toStdString());
    t.drag({t.pt(50, 270), t.pt(400, 350)}, Qt::AltModifier);
    waitFor([&] { return !t.view->selectedText().isEmpty(); }, "the words of the box");
    require(t.view->selectedText() == QStringLiteral("Apples\tSeven\nPears\tEight"), "Two columns keep a tab between: " + t.view->selectedText().toStdString());
    t.view->copySelection();
    require(QGuiApplication::clipboard()->text() == QStringLiteral("Apples\tSeven\nPears\tEight"), "Copied so.");
    t.view->copySelection(true);
    require(QGuiApplication::clipboard()->text() == QStringLiteral("Apples\tSeven Pears\tEight"), "Or without the line breaks: " + QGuiApplication::clipboard()->text().toStdString());
}

// A quick hand: copied before the worker could answer.
void checkQuickCopy() {
    Text t;
    t.click(t.pt(61, 94));
    QGuiApplication::clipboard()->setText(QStringLiteral("before"));
    for (int i = 0; i < 3; ++i) t.key(Qt::Key_Right, Qt::ShiftModifier);
    require(t.view->selecting(), "The words are still on their way.");
    t.view->copySelection();
    waitFor([] { return QGuiApplication::clipboard()->text() == QStringLiteral("One"); }, "Copy takes all three letters");
    // Given up before they came: nothing is copied.
    for (int i = 0; i < 3; ++i) t.key(Qt::Key_Right, Qt::ShiftModifier);
    t.view->copySelection();
    t.view->clearSelection();
    settle(200);
    require(QGuiApplication::clipboard()->text() == QStringLiteral("One") && !t.view->selecting(), "Cleared words are not copied.");
}

void checkWholeBook() {
    Text t;
    int copied = 0;
    QObject::connect(t.view, &View::bookCopied, t.view, [&](int pages) { copied = pages; });
    t.press(Qt::Key_A, Qt::ControlModifier);
    require(t.view->hasSelection() && t.view->selectedText().isEmpty(), "Ctrl+A selects the book.");
    settle(200);
    require(!near(t.pixel(t.pt(68, 93)), Qt::white), "It shows on the page.");
    require(!near(t.pixel(t.pt(100, 98)), Qt::white), "Each line as one band, also between its words.");
    t.press(Qt::Key_C, Qt::ControlModifier);
    waitFor([&] { return copied > 0; }, "the copy");
    const QString text = QGuiApplication::clipboard()->text();
    require(copied == 2 && text.startsWith(QStringLiteral("One little fox")) && text.trimmed().endsWith(QStringLiteral("Last page")), "All pages are copied.");
    t.press(Qt::Key_Escape);
    require(!t.view->hasSelection(), "Esc lets go of the book.");
}

// An address in the text works as a link, unless that is turned off.
void checkAddresses() {
    Text t;
    const auto hoverAt = [&](double x, double y) {
        const QPointF p = t.view->mapFromScene(t.pt(x, y));
        QHoverEvent over{QEvent::HoverMove, p, p, p};
        QCoreApplication::sendEvent(t.view, &over);
        return t.view->property("hoveredLink").toMap();
    };
    waitFor([&] { return !hoverAt(140, 595).isEmpty(); }, "the links of the page");
    require(hoverAt(140, 595).value(QStringLiteral("target")).toString().contains(QStringLiteral("www.example.org")), "A web address.");
    require(hoverAt(330, 595).value(QStringLiteral("target")).toString() == QStringLiteral("mailto:a@example.org"), "An email address.");
    t.view->setProperty("webAddresses", false);
    require(hoverAt(140, 595).isEmpty() && hoverAt(330, 595).isEmpty(), "Turned off they are words.");
}

// SnapShot draws the page again: the picture is as sharp as asked, whatever the zoom.
void checkSnapshot() {
    Text t;
    int copied = 0;
    QObject::connect(t.view, &View::snapshotCopied, t.view, [&] { ++copied; });
    Annotation box;
    box.kind = Kind::rectangle;
    box.rect = {0.5, 0.5, 0.7, 0.6};
    box.color = 0xFF0000FFu;
    box.width = 4;
    box.fill = 0xFF0000FFu;
    t.notes->add(box);
    t.notes->clearSelection();
    t.view->setProperty("snapshotDpi", 300);
    t.view->setProperty("readingColors", 2);
    t.view->setTool(View::SnapshotTool);
    t.drag({t.pt(50, 80), t.pt(194, 152)}); // two inches by one
    waitFor([&] { return copied == 1; }, "the picture");
    QImage picture = QGuiApplication::clipboard()->image();
    require(std::abs(picture.width() - 600) <= 4 && std::abs(picture.height() - 300) <= 4, "300 dpi: " + std::to_string(picture.width()) + " x " + std::to_string(picture.height()));
    require(near(picture.pixelColor(5, 5), Qt::white), "On white, in night colours too.");
    const QPointF inside = t.pt(120, 112); // between two lines
    const QColor marked = t.pixel(inside);
    t.click(t.pt(400, 200));
    require(copied == 1 && t.pixel(inside) != marked, "What was taken stays marked until a click, which takes nothing else.");
    t.click(t.pt(400, 200));
    waitFor([&] { return copied == 2; }, "the page");
    picture = QGuiApplication::clipboard()->image();
    require(std::abs(picture.width() - 2480) <= 4 && std::abs(picture.height() - 3508) <= 4, "A click takes the page.");
    require(near(picture.pixelColor(picture.width() * 6 / 10, picture.height() * 55 / 100), Qt::red), "With the comments on it.");
}

void checkHand() {
    Text t;
    t.view->setTool(View::HandTool);
    t.view->setZoom(2.0);
    t.view->showPage(1);
    settle(200);
    t.measure();
    const double before = t.view->contentX() + t.view->contentY();
    t.drag({t.pt(190, 95), t.pt(62, 60)});
    require(t.view->contentX() + t.view->contentY() != before && t.words().empty(), "Without the choice the Hand pulls the page.");
    t.view->setProperty("handSelectsText", true);
    t.view->showPage(1);
    t.view->setContentX(0);
    settle(300);
    t.measure();
    const double still = t.view->contentX() + t.view->contentY();
    t.hover(t.pt(62, 95));
    require(t.pointerIs(Qt::OpenHandCursor), "The Hand stays a hand while it passes over words.");
    t.drag({t.pt(190, 95), t.pt(62, 60)});
    require(t.view->contentX() + t.view->contentY() != still && t.words().empty(), "A quick pull moves the page, also from words.");
    t.view->showPage(1);
    t.view->setContentX(0);
    settle(300);
    t.hover(t.pt(62, 95));
    require(t.pointerIs(Qt::IBeamCursor), "Resting on words it becomes a text pointer.");
    t.hover(t.pt(100, 95));
    require(t.pointerIs(Qt::IBeamCursor), "And stays one along them.");
    t.hover(t.pt(300, 220));
    require(t.pointerIs(Qt::OpenHandCursor), "Beside them it is a hand again.");
    t.hover(t.pt(62, 95));
    require(t.pointerIs(Qt::IBeamCursor), "Again over words.");
    t.drag({t.pt(62, 95), t.pt(190, 95)});
    t.expect("One little fox", "Begun on words it chooses them.");
    require(t.view->contentX() + t.view->contentY() == still, "And the page stays.");
    t.clicks(t.pt(110, 95), 2);
    t.expect("little", "A double click takes the word.");
    t.click(t.pt(300, 220));
    t.expect("", "A click beside the words lets go of them.");
    t.drag({t.pt(300, 240), t.pt(260, 200)});
    require(t.view->contentX() + t.view->contentY() != still && t.words().empty(), "Beside the words the Hand pulls the page.");
    t.finger(QEvent::MouseButtonPress, t.pt(150, 95));
    t.finger(QEvent::MouseMove, t.pt(150, 60));
    t.finger(QEvent::MouseMove, t.pt(150, 40));
    t.finger(QEvent::MouseButtonRelease, t.pt(150, 40));
    t.expect("", "A finger always moves the page.");
}

// Select Text is an arrow, and a text pointer only over words.
void checkSelectText() {
    Text t;
    settle(300);
    t.hover(t.pt(100, 95));
    require(t.pointerIs(Qt::IBeamCursor), "Over words.");
    t.hover(t.pt(100, 120));
    require(t.pointerIs(Qt::IBeamCursor), "Between two lines.");
    t.hover(t.pt(300, 220));
    require(t.pointerIs(Qt::ArrowCursor), "On empty paper.");
    t.click(t.pt(100, 95));
    t.press(Qt::Key_Right, Qt::ShiftModifier);
    require(t.words().size() == 1, "A click on words puts the text cursor there.");
    t.click(t.pt(450, 220));
    t.press(Qt::Key_Right, Qt::ShiftModifier);
    t.expect("O", "A click beside them puts it nowhere: the next key starts at the top of the page, not at the nearest words.");
    t.clicks(t.pt(450, 220), 2);
    t.expect("", "A double click beside them takes no word.");
    t.drag({t.pt(270, 260), t.pt(400, 360)});
    t.expect("Seven Eight", "A drag from empty paper draws a box.");
    t.view->setTool(View::HighlightTool);
    require(t.pointerIs(Qt::BitmapCursor), "A tool that marks words has a pointer of its own.");
}

// Replace Text and Insert Text, as an editor marks a proof.
void checkNewWords() {
    using atlas::annotations::Annotation;
    using atlas::annotations::Kind;
    Text t;
    settle(300);
    QString asked;
    QObject::connect(t.view, &View::noteRequested, [&](const QString& id) { asked = id; });
    const auto made = [&](std::size_t count, const char* what) -> Annotation {
        for (QDeadlineTimer limit{5000}; (asked.isEmpty() || t.notes->editor().all().size() < count) && !limit.hasExpired();) settle(20);
        require(!asked.isEmpty() && t.notes->editor().all().size() == count, what);
        return *t.notes->editor().find(std::exchange(asked, {}).toStdString());
    };
    t.pen(View::ReplaceTextTool, Qt::red, 1);
    require(t.pointerIs(Qt::BitmapCursor), "Its own pointer.");
    t.drag({t.pt(58, 95), t.pt(95, 95)});
    const Annotation replace = made(1, "Dragging over a word marks it, and its note opens.");
    require(replace.kind == Kind::caret && replace.quads.size() == 1 && replace.color == 0xFF0000FF, "One comment, in red, with one line under it whatever pieces the letters come in.");
    const double end = replace.quads.front().topRight.x;
    require(std::abs((replace.rect.left + replace.rect.right) / 2 - end) < 0.003 && replace.rect.bottom > replace.quads.front().bottomLeft.y, "The mark stands after the last letter.");
    require(t.view->property("tool").toInt() == View::HandTool, "Then the Hand is back.");
    const auto info = t.notes->selectionInfo();
    require(info.value(QStringLiteral("onWords")).toBool() && !info.value(QStringLiteral("markup")).toBool() && info.value(QStringLiteral("movable")).toInt() == 0,
            "Its words can be copied; it is not moved by hand.");
    const QVariantList ends = t.view->property("selectionGrips").toList();
    require(ends.size() == 2, "Replaced words have an end to drag on each side.");
    t.drag({t.view->mapToScene(ends[1].toPointF()), t.pt(135, 95)});
    const auto now = [&] { return *t.notes->editor().find(replace.id); };
    waitFor([&] { return now().quads.front().topRight.x > end + 0.01; }, "longer words");
    require(std::abs((now().rect.left + now().rect.right) / 2 - now().quads.front().topRight.x) < 0.003, "The mark for the new words goes with the end.");
    require(t.notes->undo() && now().quads.front().topRight.x == end && now().rect == replace.rect, "One step takes both back.");
    t.pen(View::InsertTextTool, QColor{0xEC, 0x5E, 0xC1}, 1);
    t.click(t.pt(96, 95)); // after "One"
    const Annotation insert = made(2, "A click puts the mark there.");
    require(insert.kind == Kind::caret && insert.quads.empty() && insert.color == 0xEC5EC1FF, "Without struck words.");
    require(std::abs((insert.rect.left + insert.rect.right) / 2 - end) < 0.02 && std::abs(insert.rect.top - replace.rect.top) < 0.004, "Between the letters, on the same line.");
    t.pen(View::InsertTextTool, QColor{0xEC, 0x5E, 0xC1}, 1);
    t.click(t.pt(107, 698)); // behind the comma
    require(made(3, "Behind a comma.").rect.height() > insert.rect.height() - 0.001, "The mark is as large there as anywhere.");
    t.pen(View::HighlightTool, Qt::yellow, 1);
    t.drag({t.pt(58, 695), t.pt(230, 695)});
    waitFor([&] { return t.notes->editor().all().size() == 4; }, "the highlight");
    require(t.notes->editor().find(t.notes->selected().front())->quads.size() == 1, "Commas do not break a line in pieces.");
    require(t.notes->undo() && t.notes->undo(), "Back to two.");
    asked.clear();
    t.pen(View::InsertTextTool, QColor{0xEC, 0x5E, 0xC1}, 1);
    t.click(t.pt(450, 220));
    const Annotation loose = made(3, "Beside the words it goes where the click was.");
    require(std::abs(loose.rect.left - 450 / kWide) < 0.02 && std::abs(loose.rect.top - 220 / kHigh) < 0.02, "There.");
    t.pen(View::InsertTextTool, QColor{0xEC, 0x5E, 0xC1}, 1);
    const QPointF first = t.at((insert.rect.left + insert.rect.right) / 2, (insert.rect.top + insert.rect.bottom) / 2);
    t.click(first);
    require(t.notes->editor().all().size() == 3, "A click on one chooses it.");
    // Right to left the last letter is on the left.
    t.pen(View::ReplaceTextTool, Qt::red, 1);
    t.clicks(t.pt(525, 415), 2);
    const Annotation arabic = made(4, "A double click marks the word.");
    require((arabic.rect.left + arabic.rect.right) / 2 < arabic.quads.front().topRight.x - 0.01, "In Arabic the mark stands at the left end.");
    require(t.notes->undo() && t.notes->editor().all().size() == 3, "One step back.");
}

void checkMarkedHits() {
    Text t;
    int told = 0;
    QObject::connect(t.view, &View::searchHitsMarked, [&](int count) { told = count; });
    const auto look = [&](const char* words) {
        t.view->find(QString::fromLatin1(words), 0);
        waitFor([&] { return !t.view->searching(); }, "the search");
    };
    look("o");
    const auto hits = static_cast<int>(t.view->searchHits().size());
    require(hits > 3, "Several results.");
    t.pen(View::HighlightTool, Qt::green, 1);
    t.view->markSearchHits({0, 2});
    require(t.view->markingHits() && t.notes->editor().all().empty(), "Their places are looked up first.");
    waitFor([&] { return told > 0; }, "the marks");
    require(told == hits - 2 && t.notes->editor().all().size() == static_cast<std::size_t>(told) && !t.view->markingHits(), "All but those left out.");
    for (const auto* mark : t.notes->editor().all())
        require(mark->kind == atlas::annotations::Kind::highlight && mark->color == 0x00FF00FF && mark->quads.size() == 1, "Each one over its letter, in the colour of the tool.");
    require(t.notes->undo() && t.notes->editor().all().empty(), "One step takes them all out.");
    // Another search ends it: nothing is marked that is no longer shown.
    told = 0;
    look("e");
    t.view->markSearchHits();
    look("Apples");
    settle(400);
    require(told == 0 && t.notes->editor().all().empty() && !t.view->markingHits(), "A new search leaves the old results alone.");
    require(!t.view->searchHitPlace().isEmpty(), "And shows its own.");
}

void checkArabic() {
    Text t;
    t.clicks(t.pt(525, 415), 3);
    // Arial draws both kinds of yeh alike at the start of a word, and the PDF says the Persian one.
    const QString line = t.view->selectedText().normalized(QString::NormalizationForm_KC).simplified().replace(QChar{0x06CC}, QChar{0x064A});
    require(line == QStringLiteral("قال الشيخ كلاما"), "The line: " + line.toStdString());
    settle(600);
    t.click(t.pt(534, 415)); // the right edge, where the line begins
    t.press(Qt::Key_Left, Qt::ShiftModifier, 3);
    const QString word = t.view->selectedText().normalized(QString::NormalizationForm_KC).simplified();
    require(word == QStringLiteral("قال"), "In Arabic the left arrow goes on: " + word.toStdString());
    t.press(Qt::Key_Right, Qt::ShiftModifier);
    require(t.view->selectedText().normalized(QString::NormalizationForm_KC).simplified() == QStringLiteral("قا"), "And the right arrow back.");
}

} // namespace

void checkBrokenLine() {
    Text t{writeBrokenLine};
    for (const double x : {80.0, 200.0}) {
        t.clicks(t.pt(x, 137), 3);
        t.expect("First half second half", "Three clicks take the line as it is seen, and no more.");
        t.press(Qt::Key_Escape);
    }
    for (const double x : {80.0, 200.0}) {
        t.clicks(t.pt(x, 257), 3);
        t.expectStart("Far apart", "A sign that is a piece of its own does not end the line.");
        require(t.words().ends_with("words"), "Up to its end: " + t.words());
        t.press(Qt::Key_Escape);
    }
    t.clicks(t.pt(120, 334), 3);
    t.expect("Grey pages, by day", "A star just under a line begins the next one.");
    t.press(Qt::Key_Escape);
    t.clicks(t.pt(120, 350), 3);
    t.expectStart("*", "And belongs to it.");
    require(t.words().ends_with("Next to it, by night"), "Up to its end: " + t.words());

    QTemporaryDir folder;
    const QString path = folder.filePath(QStringLiteral("lines.pdf"));
    writeBrokenLine(path);
    QFile file{path};
    require(file.open(QIODevice::ReadOnly), "The page.");
    atlas::app::DocumentTextWorker worker{std::make_shared<std::atomic<quint64>>(0)};
    QObject::connect(&worker, &atlas::app::DocumentTextWorker::pageLinesReady, [](quint64, int, const QVariantList& lines) {
        for (const QVariant& line : lines)
            require(line.toRectF().height() < 26, "Marks are one line high, not " + std::to_string(line.toRectF().height()));
    });
    worker.open(file.readAll(), {}, 1, path);
    worker.pageLines(1, 0);
    t.press(Qt::Key_Escape);
    t.click(t.pt(61, 94));
    t.press(Qt::Key_Down, Qt::ShiftModifier, 2);
    t.expect("Line above First half second half", "Two lines down is past both halves.");
}

// Not a test: whether three clicks take whole lines in the books named in a file, one on each line.
// What stands together at one height, by the places of the pieces alone, is the line it should be.
void tellAboutLines(const QString& list) {
    QFile names{list};
    require(names.open(QIODevice::ReadOnly), "The list.");
    for (const QByteArray& name : names.readAll().split('\n')) {
        const QString path = QString::fromUtf8(name).trimmed();
        QPdfDocument book;
        QFile file{path};
        if (path.isEmpty() || book.load(path) != QPdfDocument::Error::None || !file.open(QIODevice::ReadOnly)) continue;
        auto search = std::make_shared<std::atomic<quint64>>(0);
        atlas::app::DocumentTextWorker worker{search};
        worker.open(file.readAll(), {}, 1, path);
        QRectF taken;
        QObject::connect(&worker, &atlas::app::DocumentTextWorker::selected, [&](quint64, const QString&, const QVariantList& pages, const atlas::app::TextCaret&) {
            taken = {};
            for (const QVariant& on : pages) for (const QVariant& rect : on.toMap().value(QStringLiteral("rects")).toList()) taken |= rect.toRectF();
        });
        int lines = 0;
        int less = 0;
        int more = 0;
        QString where;
        for (int step = 1; step <= 4; ++step) {
            const int page = book.pageCount() * step / 5;
            const QString text = book.getAllText(page).text();
            std::vector<QRectF> pieces;
            std::vector<qreal> heights;
            for (qsizetype start = 0; start < text.size();) {
                qsizetype stop = text.indexOf(u'\n', start);
                if (stop < 0) stop = text.size();
                if (const QRectF box = book.getSelectionAtIndex(page, int(start), int(stop - start)).boundingRectangle(); !box.isEmpty()) {
                    pieces.push_back(box);
                    heights.push_back(box.height());
                }
                start = stop + 1;
            }
            if (pieces.empty()) continue;
            std::ranges::nth_element(heights, heights.begin() + heights.size() * 4 / 5); // many pieces can be mere signs
            const qreal usual = heights[heights.size() * 4 / 5];
            std::erase_if(pieces, [&](const QRectF& box) { return box.height() < usual * 0.6 || box.height() > usual * 1.6; });
            for (std::size_t at = 0; at < pieces.size(); at += 1 + pieces.size() / 12) {
                QRectF row = pieces[at];
                for (bool grown = true; grown;) {
                    grown = false;
                    for (const QRectF& box : pieces) {
                        if (std::min(box.bottom(), pieces[at].bottom()) - std::max(box.top(), pieces[at].top()) <= std::min(box.height(), pieces[at].height()) * 0.6) continue;
                        if (std::max(box.left(), row.left()) - std::min(box.right(), row.right()) >= usual || row.contains(box)) continue;
                        const QRectF wider = row | box;
                        grown = grown || wider != row;
                        row = wider;
                    }
                }
                taken = {};
                worker.select(1, page, pieces[at].center(), page, pieces[at].center(), atlas::reader::TextUnit::line);
                if (taken.isEmpty()) continue;
                ++lines;
                const bool part = taken.left() > row.left() + usual || taken.right() < row.right() - usual;
                const bool beyond = taken.left() < row.left() - usual || taken.right() > row.right() + usual || taken.height() > usual * 2.2;
                less += part ? 1 : 0;
                more += beyond ? 1 : 0;
                if ((part || beyond) && where.size() < 400) where += QStringLiteral(" p%1:%2%3[%4 %5 %6 %7 of %8 %9]").arg(page + 1).arg(int(pieces[at].center().y())).arg(part ? u'-' : u'+').arg(int(taken.left())).arg(int(taken.right())).arg(int(taken.top())).arg(int(taken.bottom())).arg(int(row.left())).arg(int(row.right()));
            }
        }
        std::cout << lines << '\t' << less << '\t' << more << '\t' << path.right(50).toStdString() << '\t' << where.toStdString() << std::endl;
    }
}

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QGuiApplication app{argc, argv};
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts/arial.ttf"));
    if (argc > 2 && qstrcmp(argv[1], "--books") == 0) {
        tellAboutLines(QString::fromLocal8Bit(argv[2]));
        return 0;
    }
    int failed = 0;
    const std::pair<const char*, void (*)()> checks[] = {{"keys", checkKeys}, {"text cursor", checkTextCursor}, {"clicks", checkClicks}, {"broken line", checkBrokenLine},
                                                         {"box", checkBox}, {"hand", checkHand}, {"select text", checkSelectText}, {"new words", checkNewWords}, {"marked hits", checkMarkedHits}, {"addresses", checkAddresses},   {"quick copy", checkQuickCopy}, {"whole book", checkWholeBook},   {"arabic", checkArabic}, {"snapshot", checkSnapshot}};
    for (const auto& [name, check] : checks) {
        try {
            check();
            std::cout << name << " passed" << std::endl;
        } catch (const std::exception& error) {
            std::cerr << "Text selection test failed (" << name << "): " << error.what() << '\n';
            ++failed;
        }
    }
    return failed == 0 ? 0 : 1;
}
