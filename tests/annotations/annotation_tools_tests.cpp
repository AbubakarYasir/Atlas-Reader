// N6.3: the drawing tools in the real page view, driven with the mouse and the
// keyboard and checked on the pixels of the window.

#include "ReaderWindow.h"
#include "app/annotations/WindowColors.h"

#include <QDeadlineTimer>
#include <QClipboard>
#include <QFontDatabase>

#include <iostream>
#include <utility>

namespace {

using namespace atlas::testing;

void checkPen() {
    Reader r{writeBook};
    r.view->setProperty("joinStrokesMs", 60000);
    r.pen(View::PencilTool, Qt::blue, 6);

    // The line shows while the button is still down.
    r.mouse(QEvent::MouseButtonPress, r.at(0.2, 0.5));
    for (int i = 1; i <= 20; ++i) r.mouse(QEvent::MouseMove, r.at(0.2 + 0.02 * i, 0.5));
    require(r.notes->count() == 0 && r.view->drawing(), "Nothing is added before the pen lifts.");
    require(r.shows(r.at(0.4, 0.5), Qt::blue), "The line follows the pen: " + hex(r.pixel(r.at(0.4, 0.5))));
    r.mouse(QEvent::MouseButtonRelease, r.at(0.6, 0.5));
    require(r.notes->count() == 1 && !r.view->drawing(), "Lifting the pen keeps the drawing.");
    require(r.shows(r.at(0.4, 0.5), Qt::blue), "It stays on the page.");
    require(r.view->tool() == View::PencilTool, "The pencil stays in hand.");

    // Drawn soon after, the next stroke belongs to the same drawing.
    r.drag({r.at(0.4, 0.4), r.at(0.4, 0.6)});
    require(r.notes->count() == 1 && r.notes->editor().all().front()->strokes.size() == 2, "Quick strokes join.");
    require(r.shows(r.at(0.4, 0.42), Qt::blue), "The second stroke shows.");
    require(r.notes->undo() && r.notes->editor().all().front()->strokes.size() == 1, "Undo takes one stroke.");
    require(r.shows(r.at(0.4, 0.42), Qt::white), "And clears it from the page.");

    // Escape gives up the stroke in progress, then puts the pencil away.
    r.mouse(QEvent::MouseButtonPress, r.at(0.2, 0.8));
    r.mouse(QEvent::MouseMove, r.at(0.6, 0.8));
    r.key(Qt::Key_Escape);
    r.mouse(QEvent::MouseButtonRelease, r.at(0.6, 0.8));
    require(r.notes->count() == 1 && r.shows(r.at(0.4, 0.8), Qt::white), "Escape drops the stroke.");
    r.key(Qt::Key_Escape);
    require(r.view->tool() == View::HandTool, "Escape again leaves the tool.");

    // Part of the line is rubbed out.
    r.view->setTool(View::EraserTool);
    r.view->setEraserSize(20);
    r.drag({r.at(0.4, 0.45), r.at(0.4, 0.55)});
    require(r.shows(r.at(0.4, 0.5), Qt::white), "Erased where the eraser passed.");
    require(r.shows(r.at(0.25, 0.5), Qt::blue) && r.shows(r.at(0.55, 0.5), Qt::blue), "Both ends are left.");
    require(r.notes->undo() && r.shows(r.at(0.4, 0.5), Qt::blue), "One undo brings it back.");
}

void checkStylus() {
    Reader r{writeBook};
    r.view->setProperty("joinStrokesMs", 0);
    r.pen(View::PencilTool, Qt::blue, 8);
    const auto draw = [&](double y, QPointingDevice::PointerType end = QPointingDevice::PointerType::Pen) {
        r.stylus(QEvent::TabletPress, r.at(0.2, y), 0.1, end);
        for (int i = 1; i <= 20; ++i) r.stylus(QEvent::TabletMove, r.at(0.2 + 0.02 * i, y), 0.1 + 0.04 * i, end);
        r.stylus(QEvent::TabletRelease, r.at(0.6, y), 0, end);
    };
    draw(0.5);
    require(r.notes->count() == 1, "The pen draws.");
    const Stroke line = r.notes->editor().all().front()->strokes.front();
    require(line.pressure.size() == line.points.size() && line.pressure.front() < line.pressure.back(), "Pressing harder is kept.");

    // Its other end rubs out, whatever tool is in hand, and the tool stays.
    draw(0.5, QPointingDevice::PointerType::Eraser);
    require(r.notes->count() == 0 && r.view->tool() == View::PencilTool, "The eraser end erases.");
    require(r.notes->undo() && r.notes->count() == 1, "One undo.");

    // A resting hand does nothing; a while after, a finger moves the page and never draws.
    draw(0.6);
    const auto swipe = [&] {
        r.finger(QEvent::MouseButtonPress, r.at(0.5, 0.8));
        for (int i = 1; i <= 8; ++i) r.finger(QEvent::MouseMove, r.at(0.5, 0.8 - 0.03 * i));
        r.finger(QEvent::MouseButtonRelease, r.at(0.5, 0.56));
    };
    const double before = r.view->contentY();
    swipe();
    require(r.notes->count() == 2 && r.view->contentY() == before, "A resting hand is left out.");
    settle(1100);
    swipe();
    require(r.notes->count() == 2 && r.view->contentY() > before, "A finger moves the page.");

    // The button on its side: the menu at first, or the tool chosen for it while it is held.
    r.view->setProperty("contentY", 0.0);
    r.measure();
    settle(1100);
    int menus = 0;
    QObject::connect(r.view, &View::contextMenuRequested, r.view, [&] { ++menus; });
    const auto held = [&](double y) {
        r.stylus(QEvent::TabletPress, r.at(0.15, y), 0.5, QPointingDevice::PointerType::Pen, Qt::RightButton);
        for (int i = 1; i <= 20; ++i) r.stylus(QEvent::TabletMove, r.at(0.15 + 0.025 * i, y), 0.5, QPointingDevice::PointerType::Pen, Qt::RightButton);
        r.stylus(QEvent::TabletRelease, r.at(0.65, y), 0, QPointingDevice::PointerType::Pen, Qt::RightButton);
    };
    held(0.2);
    require(menus == 1 && r.notes->count() == 2, "The side button opens the menu.");
    r.view->setProperty("penButton", 1);
    held(0.5);
    require(menus == 1 && r.notes->count() == 1 && r.view->tool() == View::PencilTool, "Held, it erases, and the pencil stays.");
    require(r.notes->undo(), "One undo brings it back.");
    draw(0.75);
    require(r.notes->count() == 3, "Let go, the pen draws again.");

    r.view->setProperty("penPressure", false);
    r.measure();
    draw(0.3);
    require(r.notes->editor().all().back()->strokes.front().pressure.empty(), "Pressure can be switched off.");
}

// Handwriting stays quick: a drawing takes only so many strokes, then a new one begins.
void checkLongWriting() {
    Reader r{writeBook};
    r.view->setProperty("joinStrokesMs", 60000);
    r.pen(View::PencilTool, Qt::blue, 2);
    for (int i = 0; i < 120; ++i) {
        const double x = 0.1 + 0.006 * i;
        r.mouse(QEvent::MouseButtonPress, r.at(x, 0.5));
        r.mouse(QEvent::MouseMove, r.at(x + 0.004, 0.52));
        r.mouse(QEvent::MouseButtonRelease, r.at(x + 0.004, 0.52));
    }
    std::size_t strokes = 0;
    for (const auto* a : r.notes->editor().all()) {
        strokes += a->strokes.size();
        require(a->strokes.size() <= 50, "No drawing grows without end.");
    }
    require(strokes == 120 && r.notes->count() == 3, "Every stroke is there: " + std::to_string(strokes));
}

void checkMarkerAndColors() {
    Reader r{writeBook};
    r.pen(View::MarkerTool, QColor{255, 224, 0}, 20, 0.5);
    r.drag({r.at(0.2, 0.5), r.at(0.8, 0.5)});
    require(r.shows(r.at(0.5, 0.5), QColor{255, 240, 128}), "Marker: " + hex(r.pixel(r.at(0.5, 0.5))));
    r.view->setReadingColors(3); // night
    settle(500);
    const QColor night = r.pixel(r.at(0.5, 0.5));
    require(night.lightness() < 140, "Night colours reach the marker: " + hex(night));
}

// Held still, the pencil makes a rough shape tidy; lifted at once, it leaves it as drawn.
void checkTidying() {
    Reader r{writeBook};
    r.view->setProperty("tidyShapes", true);
    r.view->setProperty("joinStrokesMs", 2000);
    r.pen(View::PencilTool, Qt::blue, 2);
    const std::vector<QPointF> rough{r.at(0.2, 0.3), r.at(0.6, 0.305), r.at(0.603, 0.5), r.at(0.198, 0.495), r.at(0.202, 0.302)};
    const auto draw = [&](int hold) {
        r.mouse(QEvent::MouseButtonPress, rough.front());
        for (std::size_t i = 1; i < rough.size(); ++i) {
            for (int step = 1; step <= 20; ++step) r.mouse(QEvent::MouseMove, rough[i - 1] + (rough[i] - rough[i - 1]) * step / 20.0);
        }
        settle(hold);
        r.mouse(QEvent::MouseMove, rough.back() + QPointF{30, 30}); // after it is tidy the hand may slip
        r.mouse(QEvent::MouseButtonRelease, rough.back());
    };
    draw(800);
    require(r.notes->count() == 1 && r.notes->editor().all().front()->kind == Kind::rectangle, "A rectangle.");
    const Rect box = r.notes->editor().all().front()->rect;
    require(std::abs(box.left - 0.2) < 0.01 && std::abs(box.right - 0.6) < 0.01 && std::abs(box.bottom - 0.5) < 0.01, "Where it was drawn.");
    require(r.view->tool() == View::PencilTool && r.notes->undo() && r.notes->count() == 0, "The pencil stays, and it is one step.");
    draw(0);
    require(r.notes->count() == 1 && r.notes->editor().all().front()->kind == Kind::ink, "Lifted at once it stays as drawn.");
    require(r.notes->undo(), "Taken back.");
    // Where the pen lifts is not one more corner.
    const std::vector<QPointF> three{r.at(0.4, 0.3), r.at(0.6, 0.5), r.at(0.2, 0.48), r.at(0.4, 0.302)};
    r.mouse(QEvent::MouseButtonPress, three.front());
    for (std::size_t i = 1; i < three.size(); ++i) {
        for (int step = 1; step <= 20; ++step) r.mouse(QEvent::MouseMove, three[i - 1] + (three[i] - three[i - 1]) * step / 20.0);
    }
    settle(800);
    r.mouse(QEvent::MouseButtonRelease, three.back() + QPointF{25, 25});
    const Annotation& triangle = *r.notes->editor().all().front();
    require(r.notes->count() == 1 && triangle.kind == Kind::polygon && triangle.strokes.front().points.size() == 3, "Three corners.");
}

// The round handle above the selection turns it.
void checkTurning() {
    Reader r{writeBook};
    r.pen(View::RectangleTool, Qt::red, 4);
    r.drag({r.at(0.3, 0.4), r.at(0.6, 0.5)});
    const auto shape = [&]() -> const Annotation& { return *r.notes->editor().find(r.notes->selected().front()); };
    const auto middle = [&] { return r.view->selectionFrame().center() + r.view->position(); };
    const auto handle = [&] { return QPointF{middle().x(), r.view->selectionFrame().top() - 22 + r.view->position().y()}; };
    require(r.view->property("selectionTurnable").toBool(), "A shape can be turned.");
    const QPointF centre = middle();
    const QPointF from = handle();
    const double far = centre.y() - from.y();
    const auto round = [&](double degrees) {
        const double angle = degrees * 3.14159265358979 / 180;
        return centre + QPointF{std::sin(angle) * far, -std::cos(angle) * far};
    };
    r.drag({from, round(20), round(38)}, Qt::ShiftModifier);
    require(std::abs(shape().turn - 45) < 0.01, "With Shift in steps of 15 degrees: " + std::to_string(shape().turn));
    require(std::abs(r.view->selectionFrame().center().x() + r.view->position().x() - centre.x()) < 1, "Round its own middle.");
    require(r.shows(r.at(0.3, 0.45), Qt::white), "Nothing is left where it stood.");
    // The handle has gone round with it; near straight it is straight.
    r.drag({round(45), round(80), round(89)});
    require(shape().turn == 0.0f && shape().rect.height() * 842 > shape().rect.width() * 595 * 2, "On its side.");
    require(r.notes->undo() && std::abs(shape().turn - 45) < 0.01 && r.notes->undo() && shape().turn == 0.0f, "Each turn is a step.");
    require(r.view->turnSelection(90) && r.notes->undo(), "From the menu too.");
    // By numbers, in points on the page.
    require(r.view->sizeSelection(100, 50) && std::abs(r.view->selectionSize().width() - 100) < 0.01 && std::abs(shape().rect.left - 0.3) < 0.001, "As large as was typed.");
    require(r.view->sizeSelection(5000, 50) && shape().rect.left == 0 && shape().rect.right == 1, "Never larger than the page.");
    require(r.notes->undo() && r.notes->undo(), "Each is a step.");
}

void checkSelecting() {
    Reader r{writeBook};
    r.pen(View::RectangleTool, Qt::red, 4);
    r.drag({r.at(0.2, 0.3), r.at(0.4, 0.4)});
    require(r.notes->count() == 1 && r.notes->selection().size() == 1, "The new shape is selected.");
    require(r.view->tool() == View::HandTool, "And the Hand comes back.");
    const std::string id = r.notes->selected().front();
    const auto rect = [&] { return r.notes->editor().find(id)->rect; };

    // One click chooses a whole group, and it moves together.
    r.pen(View::RectangleTool, Qt::red, 4);
    r.drag({r.at(0.5, 0.6), r.at(0.7, 0.7)});
    const std::string second = r.notes->selected().front();
    r.notes->select({id, second});
    require(!r.view->selectionLead().isEmpty() && r.notes->groupSelected() && r.view->selectionLead().isEmpty(), "Grouped, they are one.");
    r.notes->clearSelection();
    r.drag({r.at(0.55, 0.6), r.at(0.55, 0.65)});
    require(r.notes->selected().size() == 2 && std::abs(rect().top - 0.35) < 0.01, "Dragged by one of them.");
    r.notes->toggleChosen(QString::fromStdString(id));
    require(r.notes->selected().empty(), "And left out together.");
    for (int i = 0; i < 3; ++i) require(r.notes->undo(), "Back to one shape.");
    r.notes->select({id});

    // Move it by its edge, away from the handles.
    r.drag({r.at(0.25, 0.3), r.at(0.45, 0.5)});
    require(std::abs(rect().left - 0.4) < 0.01 && std::abs(rect().top - 0.5) < 0.01, "Moved with the mouse.");
    require(r.shows(r.at(0.4, 0.55), Qt::red, 60) && r.shows(r.at(0.2, 0.35), Qt::white), "On the page too.");
    require(r.notes->undo() && std::abs(rect().left - 0.2) < 0.01 && r.notes->redo(), "A drag is one step.");

    // Resize by the corner handle, then change one's mind.
    const QRectF frame = r.view->selectionFrame();
    const QPointF corner = frame.bottomRight() + r.view->position();
    r.drag({corner, corner + QPointF{60, 60}});
    require(rect().right > 0.65 && std::abs(rect().left - 0.4) < 0.01, "Resized by its corner.");
    const Rect before = rect();
    r.mouse(QEvent::MouseButtonPress, r.at(rect().left + rect().width() / 4, rect().top));
    r.mouse(QEvent::MouseMove, r.at(0.1, 0.2));
    r.mouse(QEvent::MouseMove, r.at(0.1, 0.1));
    r.key(Qt::Key_Escape);
    r.mouse(QEvent::MouseButtonRelease, r.at(0.1, 0.1));
    require(rect() == before && !r.notes->canRedo(), "Escape puts it back, with nothing to redo.");

    // Keys.
    r.key(Qt::Key_Right, Qt::ShiftModifier);
    require(std::abs((rect().left - before.left) * 595 - 10) < 0.5, "Shift and an arrow move it 10 points.");
    r.key(Qt::Key_C, Qt::ControlModifier);
    r.key(Qt::Key_V, Qt::ControlModifier);
    require(r.notes->count() == 2 && r.notes->selected().front() != id, "Copied and pasted.");
    r.key(Qt::Key_Delete);
    require(r.notes->count() == 1 && r.notes->selection().isEmpty(), "Deleted.");

    // A frame takes only what lies inside it completely.
    r.view->setTool(View::SelectAnnotationTool);
    r.drag({r.at(0.05, 0.05), r.at(0.5, 0.55)});
    require(r.notes->selection().isEmpty(), "Half inside is not selected.");
    r.drag({r.at(0.05, 0.2), r.at(0.95, 0.95)});
    require(r.notes->selection().size() == 1, "Inside the frame.");
    r.notes->clearSelection();
    r.view->setTool(View::LassoTool);
    r.drag({r.at(0.1, 0.2), r.at(0.95, 0.2), r.at(0.95, 0.95), r.at(0.1, 0.95), r.at(0.1, 0.2)});
    require(r.notes->selection().size() == 1, "Inside the lasso.");
    require(!r.view->drawing() && r.notes->count() == 1, "The lasso itself leaves nothing.");

    // Even sides with Shift.
    r.notes->clearSelection();
    r.pen(View::EllipseTool, Qt::darkGreen, 2);
    r.drag({r.at(0.1, 0.7), r.at(0.3, 0.72)}, Qt::ShiftModifier);
    const Rect circle = r.notes->editor().find(r.notes->selected().front())->rect;
    require(std::abs(circle.width() * r.size.width() - circle.height() * r.size.height()) < 1, "Shift draws a circle.");

    // An arc is a drawn line with a name, which every program shows. It leaves level and arrives upright.
    r.notes->clearSelection();
    r.pen(View::ArcTool, Qt::red, 2);
    r.drag({r.at(0.5, 0.8), r.at(0.7, 0.72)}, Qt::ShiftModifier);
    const Annotation arc = *r.notes->editor().find(r.notes->selected().front());
    require(arc.kind == Kind::ink && arc.subject == "Arc" && r.notes->selectionInfo().value(QStringLiteral("kind")).toString() == QStringLiteral("arc"), "It is called an arc.");
    const auto& points = arc.strokes.front().points;
    const auto across = [&](std::size_t i) { return std::abs(points[i].x - points.front().x) * r.size.width(); };
    const auto down = [&](std::size_t i) { return std::abs(points[i].y - points.back().y) * r.size.height(); };
    require(std::abs(across(points.size() - 1) - down(0)) < 1, "Shift makes it a quarter of a circle.");
    for (std::size_t i = 0; i < points.size(); ++i)
        require(std::abs(std::hypot(across(i), down(i)) - down(0)) < 1, "Every point is as far from the middle.");
}

void checkText() {
    Reader r{writeBook};
    r.pen(View::HighlightTool, QColor{255, 224, 0}, 1, 0.5);
    waitFor([&] { return r.view->property("textReady").toBool(); }, "the text");
    r.drag({r.at(0.12, 0.095), r.at(0.6, 0.095)});
    waitFor([&] { return r.notes->count() == 1; }, "the highlight");
    require(r.notes->editor().all().front()->kind == Kind::highlight && r.notes->selection().size() == 1, "Marked and selected.");
    require(r.view->selectedText().isEmpty() && r.view->tool() == View::HandTool, "The text selection is gone.");
    r.view->setProperty("inkColor", QColor{Qt::black});
    // The arrows move the page, not the words' mark. A double click takes the whole word.
    const Quad marked = r.notes->editor().all().front()->quads.front();
    const double at = r.view->contentY();
    r.key(Qt::Key_Down);
    require(r.notes->editor().all().front()->quads.front() == marked && r.view->contentY() > at, "Over a highlight the arrows scroll.");
    r.view->setProperty("contentY", at);
    r.key(Qt::Key_Escape);
    require(r.notes->selection().isEmpty(), "Esc lets go of it.");
    r.view->setTool(View::SelectTool);
    r.notes->select({r.notes->editor().all().front()->id});
    r.drag({r.at(0.5, 0.3)});
    require(r.notes->selection().isEmpty(), "So does a click beside it while words are chosen.");
    for (const auto step : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease, QEvent::MouseButtonPress, QEvent::MouseButtonDblClick, QEvent::MouseButtonRelease}) r.mouse(step, r.at(0.18, 0.095));
    waitFor([&] { return !r.view->selectedText().isEmpty(); }, "a word");
    require(r.view->selectedText() == QStringLiteral("Reading"), "A double click takes the word: " + r.view->selectedText().toStdString());
    r.key(Qt::Key_Escape);
    require(r.view->selectedText().isEmpty(), "Esc lets go of the words.");
    r.view->setTool(View::HandTool);
    const QString typed = r.view->addText(0, 0.9, 0.5, QStringLiteral("ایک نوٹ"), 14);
    const Rect box = r.notes->editor().find(typed.toStdString())->rect;
    require(box.right <= 0.905 && box.left > 0.6, "Urdu is typed towards the left.");
    // A text box: drawn, or an ordinary size where it was clicked. Nothing is stored before the words.
    int boxPage = -1;
    QRectF drawn;
    QObject::connect(r.view, &View::textboxRequested, [&](int page, const QRectF& where) { boxPage = page; drawn = where; });
    const int before = r.notes->count();
    r.pen(View::TextboxTool, Qt::black, 2);
    r.drag({r.at(0.2, 0.6), r.at(0.5, 0.65)});
    require(boxPage == 0 && std::abs(drawn.width() - 0.3) < 0.02 && r.notes->count() == before, "The drawn box asks for its words.");
    const QString boxed = r.view->addTextbox(0, drawn, QStringLiteral("one two three four five six seven eight nine ten eleven twelve"), 24);
    const Annotation* framed = r.notes->editor().find(boxed.toStdString());
    require(framed != nullptr && isTextBox(*framed) && framed->width == 2.0F, "The box keeps the tool's line.");
    require(std::abs(framed->rect.width() - drawn.width()) < 0.001 && framed->rect.height() > drawn.height() + 0.02,
            "Long words make the box taller, never wider.");
    require(r.notes->info(boxed).value(QStringLiteral("kind")).toString() == QStringLiteral("textbox"), "Shown as a text box.");
    const double tall = framed->rect.height();
    require(r.view->retype(boxed, QStringLiteral("short")) && r.notes->editor().find(boxed.toStdString())->rect.height() == tall,
            "Fewer words leave the box as it is.");
    require(!isTextBox(*r.notes->editor().find(typed.toStdString())), "The typewriter draws no box.");
    r.view->setProperty("inkOpacity", 0.5);
    const QString faint = r.view->addTextbox(0, drawn, QStringLiteral("faint"), 12);
    require(r.notes->info(faint).value(QStringLiteral("opacity")).toDouble() == 0.5, "Typed words can be seen through.");
    r.view->setProperty("inkOpacity", 1.0);
    require(r.notes->undo(), "Gone again.");
    require(r.view->addTextbox(0, drawn, QStringLiteral("  "), 12).isEmpty(), "Empty words leave nothing.");

    // What was copied last is what Ctrl+V gives: comments, or another program's words.
    r.notes->select({typed.toStdString()});
    require(r.notes->copySelected() && AnnotationDocument::canPaste(), "A copied comment can be pasted.");
    require(QGuiApplication::clipboard()->text() == QStringLiteral("ایک نوٹ"), "Other programs get its words.");
    QGuiApplication::clipboard()->setText(QStringLiteral("from elsewhere"));
    require(!AnnotationDocument::canPaste() && AnnotationDocument::pasteText() == QStringLiteral("from elsewhere"), "Newer words win.");
    const QPointF here = r.at(0.3, 0.4) - r.view->position();
    const QVariantMap spot = r.view->pasteSpot(here.x(), here.y());
    require(spot.value(QStringLiteral("page")).toInt() == 0 && std::abs(spot.value(QStringLiteral("fx")).toDouble() - 0.3) < 0.01
                && std::abs(spot.value(QStringLiteral("fy")).toDouble() - 0.4) < 0.01, "Pasted where the pointer is: " + std::to_string(spot.value(QStringLiteral("fx")).toDouble()) + " " + std::to_string(spot.value(QStringLiteral("fy")).toDouble()));
    QString asked;
    QObject::connect(r.view, &View::noteRequested, [&](const QString& id) { asked = id; });
    require(!r.notes->selection().isEmpty(), "Something is selected before the next tool is picked.");
    r.view->setTool(View::NoteTool);
    r.drag({r.at(0.5, 0.7)}); // the first click already places the note
    require(!asked.isEmpty() && r.notes->editor().find(asked.toStdString())->kind == Kind::note, "A note opens for writing.");
}

void checkCorners() {
    Reader r{writeBook};
    const auto last = [&] { return r.notes->editor().find(r.notes->selected().front()); };
    r.view->setProperty("keepTool", true);
    r.pen(View::PolygonTool, Qt::red, 4);
    r.drag({r.at(0.2, 0.3)});
    r.drag({r.at(0.5, 0.3)});
    require(r.notes->count() == 0 && r.view->drawing(), "Nothing is added between the clicks.");
    require(r.shows(r.at(0.35, 0.3), Qt::red, 60), "The first side shows at once.");
    r.drag({r.at(0.5, 0.5)});
    r.drag({r.at(0.9, 0.9)});
    require(r.view->undoCorner(), "A corner clicked by mistake is taken back.");
    r.drag({r.at(0.202, 0.302)}); // on the first corner
    require(r.notes->count() == 1 && last()->kind == Kind::polygon && last()->strokes[0].points.size() == 3 && !r.view->drawing(),
            "A click on the first corner closes the shape.");
    require(r.shows(r.at(0.35, 0.4), Qt::red, 60), "The last side is drawn too.");
    require(r.view->tool() == View::PolygonTool && !r.view->undoCorner(), "The tool stays, with nothing begun.");

    // Enter finishes, Escape drops, and a cloud has bumps from the start.
    r.notes->clearSelection();
    r.view->setTool(View::CloudTool);
    for (const auto& p : {r.at(0.2, 0.6), r.at(0.5, 0.6), r.at(0.5, 0.8), r.at(0.2, 0.8)}) r.drag({p});
    r.key(Qt::Key_Return);
    require(r.notes->count() == 2 && last()->cloud > 0 && last()->strokes[0].points.size() == 4, "Enter closes a cloud.");
    r.notes->clearSelection();
    r.view->setTool(View::PolylineTool);
    r.drag({r.at(0.6, 0.6)});
    r.drag({r.at(0.9, 0.6)});
    r.key(Qt::Key_Escape);
    require(r.notes->count() == 2 && !r.view->drawing(), "Escape drops the shape.");
    require(r.view->property("cornersDropped").toBool() && r.view->bringBackCorners() && r.view->drawing(), "Undo brings its corners back.");
    require(!r.view->bringBackCorners() && r.view->cornersMakeShape(), "Once, with both corners.");
    int menus = 0;
    QObject::connect(r.view, &View::cornersMenuRequested, r.view, [&] { ++menus; });
    r.mouse(QEvent::MouseButtonPress, r.at(0.7, 0.7), {}, Qt::RightButton);
    r.mouse(QEvent::MouseButtonRelease, r.at(0.7, 0.7), {}, Qt::RightButton);
    require(menus == 1 && r.view->drawing(), "A right click asks what to do with it.");
    r.view->endCorners(false);
    require(r.notes->count() == 2 && !r.view->drawing(), "Cancel gives it up.");
    r.drag({r.at(0.6, 0.6)});
    r.drag({r.at(0.9, 0.6)});
    r.drag({r.at(0.9, 0.8)});
    // As Windows sends it: the second press comes with the double click.
    r.mouse(QEvent::MouseButtonPress, r.at(0.9, 0.8));
    r.mouse(QEvent::MouseButtonDblClick, r.at(0.9, 0.8));
    r.mouse(QEvent::MouseButtonRelease, r.at(0.9, 0.8));
    require(r.notes->count() == 3 && last()->kind == Kind::polyline && last()->strokes[0].points.size() == 3, "A double click ends a polyline.");
    require(!r.view->drawing(), "And begins no other.");
}

void checkGrips() {
    Reader r{writeBook};
    const auto window = [&](const QVariant& grip) { return grip.toPointF() + r.view->position(); };
    r.view->setProperty("keepTool", false);
    r.pen(View::LineTool, Qt::red, 3);
    r.drag({r.at(0.2, 0.5), r.at(0.6, 0.5)});
    const std::string line = r.notes->selected().front();
    require(r.view->selectionGrips().size() == 2 && !r.view->selectionResizable(), "A line is changed by its ends.");
    r.drag({window(r.view->selectionGrips()[1]), r.at(0.7, 0.7)});
    const Annotation* changed = r.notes->editor().find(line);
    require(std::abs(changed->to.x - 0.7) < 0.01 && std::abs(changed->to.y - 0.7) < 0.01 && std::abs(changed->from.x - 0.2) < 0.01, "One end follows the mouse.");
    require(r.notes->undo() && std::abs(r.notes->editor().find(line)->to.y - 0.5) < 0.01, "One step.");
    r.drag({r.at(0.4, 0.5), r.at(0.4, 0.6)});
    require(std::abs(r.notes->editor().find(line)->from.y - 0.6) < 0.01, "By its middle the whole line moves.");

    // A callout: from what it points at to its words.
    r.notes->clearSelection();
    int page = -1;
    QRectF box;
    QPointF tip;
    QObject::connect(r.view, &View::calloutRequested, r.view, [&](int on, const QRectF& where, const QPointF& at) { page = on; box = where; tip = at; });
    r.pen(View::CalloutTool, Qt::black, 1);
    r.drag({r.at(0.2, 0.8), r.at(0.5, 0.75)});
    require(page == 0 && std::abs(tip.x() - 0.2) < 0.01 && box.left() > 0.45 && r.notes->count() == 1, "It asks for its words first.");
    const std::string callout = r.view->addCallout(page, box, tip, QStringLiteral("یہ دیکھیں"), 14).toStdString();
    require(!callout.empty() && isCallout(*r.notes->editor().find(callout)) && r.view->selectionGrips().size() == 1, "On the page, with a grip at its tip.");
    const Rect before = r.notes->editor().find(callout)->rect;
    r.drag({window(r.view->selectionGrips()[0]), r.at(0.3, 0.95)});
    require(std::abs(r.notes->editor().find(callout)->strokes[0].points[0].y - 0.95) < 0.01 && r.notes->editor().find(callout)->rect == before,
            "The tip moves, the box stays.");
    require(r.view->styleText({{QStringLiteral("bold"), true}, {QStringLiteral("fontSize"), 30}}), "Its words get another look.");
    require(r.notes->editor().find(callout)->text.bold && r.notes->editor().find(callout)->rect.height() > before.height(), "And the box fits them.");

    // Shift: straight, in steps of 15 degrees.
    r.notes->clearSelection();
    r.pen(View::MarkerTool, QColor{255, 224, 0}, 10, 0.5);
    r.drag({r.at(0.2, 0.3), r.at(0.8, 0.31)}, Qt::ShiftModifier);
    const Annotation* marker = r.notes->editor().all().back();
    require(marker->kind == Kind::ink && marker->strokes[0].points.size() == 2
                && std::abs(marker->strokes[0].points[0].y - marker->strokes[0].points[1].y) < 0.0001,
            "The highlighter draws a level line.");
}

// With a tool on, a click on a comment of its own kind chooses it; a drag still draws.
void checkClickWithTool() {
    Reader r{writeBook};
    r.view->setProperty("keepTool", true);
    r.pen(View::RectangleTool, Qt::red, 4);
    r.drag({r.at(0.2, 0.3), r.at(0.6, 0.5)});
    const std::string first = r.notes->selected().front();
    r.notes->clearSelection();
    r.hover(r.at(0.3, 0.3));
    require(r.view->cursor().shape() == Qt::ArrowCursor, "An arrow over one of the same kind.");
    r.hover(r.at(0.3, 0.7));
    require(r.view->cursor().shape() == Qt::CrossCursor, "A cross where it draws.");
    r.drag({r.at(0.3, 0.3)});
    require(r.notes->count() == 1 && r.notes->selected() == std::vector{first} && r.view->tool() == View::RectangleTool, "Chosen, with the tool still on.");
    r.drag({r.at(0.3, 0.3), r.at(0.3, 0.4)});
    require(r.notes->count() == 1 && std::abs(r.notes->editor().find(first)->rect.top - 0.4) < 0.01, "Then it can be moved.");
    r.notes->clearSelection();
    r.drag({r.at(0.3, 0.4), r.at(0.5, 0.8)});
    require(r.notes->count() == 2 && r.notes->selected().front() != first, "Not chosen, a drag from its edge draws the next one.");
    r.notes->clearSelection();
    r.view->setTool(View::EllipseTool);
    r.drag({r.at(0.25, 0.4)});
    require(r.notes->selection().isEmpty() && r.notes->count() == 2, "Another kind is left alone.");

    // The pencil draws on drawings, unless the reader wants to choose them.
    r.pen(View::PencilTool, Qt::blue, 6);
    r.drag({r.at(0.1, 0.9), r.at(0.4, 0.9)});
    r.drag({r.at(0.2, 0.9)});
    require(r.notes->selection().isEmpty(), "A dot, as always.");
    const int drawings = r.notes->count();
    r.view->setProperty("inkChooses", true);
    r.drag({r.at(0.3, 0.9)});
    require(r.notes->selection().size() == 1 && r.notes->count() == drawings, "With the setting on, the drawing is chosen.");

    // The Note tool stays too.
    r.view->setTool(View::NoteTool);
    r.drag({r.at(0.8, 0.2)});
    require(r.view->tool() == View::NoteTool && r.notes->editor().find(r.notes->selected().front())->kind == Kind::note, "Keep Tool Selected holds for notes.");

    // The eraser says why nothing happens.
    QString why;
    QObject::connect(r.notes.get(), &AnnotationDocument::refused, r.view, [&](const QString& reason) { why = reason; });
    r.view->setTool(View::EraserTool);
    r.drag({r.at(0.25, 0.38), r.at(0.25, 0.42)});
    require(why == QStringLiteral("eraserInkOnly"), "Over a rectangle: " + why.toStdString());
}

// One comment, then the Hand again, as in Foxit; with Keep Tool Selected, one after another.
void checkStayingTool() {
    Reader r{writeBook};
    waitFor([&] { return r.view->property("textReady").toBool(); }, "the text");
    r.view->setProperty("keepTool", false);
    for (const int tool : {View::RectangleTool, View::EllipseTool, View::ArrowTool, View::LineTool}) {
        const int before = r.notes->count();
        r.pen(tool, Qt::red, 2);
        r.drag({r.at(0.2, 0.3), r.at(0.4, 0.4)});
        require(r.notes->count() == before + 1 && r.view->tool() == View::HandTool, "One, then the Hand: tool " + std::to_string(tool));
        r.notes->clearSelection();
    }
    r.view->setProperty("keepTool", true);
    r.pen(View::RectangleTool, Qt::red, 2);
    const int before = r.notes->count();
    r.drag({r.at(0.2, 0.5), r.at(0.4, 0.55)});
    r.drag({r.at(0.5, 0.5), r.at(0.7, 0.55)});
    r.drag({r.at(0.2, 0.6), r.at(0.4, 0.65)});
    require(r.notes->count() == before + 3 && r.view->tool() == View::RectangleTool, "Three in a row with the tool kept.");

    // Replace Text over two pages: struck on both, and the new words belong to the end.
    r.view->setProperty("keepTool", false);
    r.view->setZoom(0.5);
    settle(300);
    r.measure();
    const int shapes = r.notes->count();
    r.pen(View::ReplaceTextTool, Qt::red, 1);
    r.drag({r.at(0.45, 0.095), r.at(0.2, 1.115)});
    waitFor([&] { return r.notes->count() > shapes; }, "the struck words");
    const auto made = [&](std::size_t page, Kind kind) {
        for (const Annotation* a : r.notes->editor().onPage(page)) {
            if (a->kind == kind && !a->quads.empty()) return true;
        }
        return false;
    };
    require(made(0, Kind::strikeout) && made(1, Kind::caret) && r.view->tool() == View::HandTool, "Struck on both, the mark on the last.");
    require(r.notes->undo() && r.notes->count() == shapes, "One Undo takes them.");

    // The menu key and Shift+F10 open the menu of what is chosen, or of the page.
    std::vector<QPointF> asked;
    QObject::connect(r.view, &View::contextMenuRequested, r.view, [&](qreal x, qreal y) { asked.emplace_back(x, y); });
    r.key(Qt::Key_Menu);
    r.key(Qt::Key_F10, Qt::ShiftModifier);
    require(asked.size() == 2, "Both keys open the page's menu.");
    const QRectF all{0, 0, r.view->width(), r.view->height()};
    require(all.contains(asked[0]) && all.contains(asked[1]), "The menu opens inside the page area.");
}

// Space held down is the Hand while another tool is on.
void checkSpace() {
    Reader r{writeBook};
    r.view->setZoom(2);
    r.pen(View::RectangleTool, Qt::red, 4);
    r.view->forceActiveFocus();
    const double top = r.view->contentY();
    r.key(Qt::Key_Space);
    r.drag({{300, 600}, {300, 400}});
    require(r.notes->count() == 0 && std::abs(r.view->contentY() - top - 200) < 2, "The page is pulled, nothing is drawn.");
    const auto release = [&] {
        QKeyEvent up{QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier};
        QCoreApplication::sendEvent(&r.window, &up);
    };
    release();
    require(std::abs(r.view->contentY() - top - 200) < 2 && r.view->tool() == View::RectangleTool, "Let go, the tool is back.");
    r.key(Qt::Key_Space);
    release();
    require(r.view->contentY() > top + 300, "Pressed alone it scrolls.");
}

// Two pages in view: a frame over both, and the arrow keys for what it took.
void checkOverTwoPages() {
    Reader r{writeBook};
    r.view->setZoom(0.5);
    settle(300);
    r.measure();
    r.view->setProperty("keepTool", true);
    r.pen(View::RectangleTool, Qt::red, 2);
    r.drag({r.at(0.2, 0.8), r.at(0.4, 0.9)});
    r.drag({r.at(0.5, 1.1), r.at(0.7, 1.2)});
    require(r.notes->editor().onPage(0).size() == 1 && r.notes->editor().onPage(1).size() == 1, "One on each page.");
    r.view->setTool(View::SelectAnnotationTool);
    r.drag({r.at(0.1, 0.7), r.at(0.9, 1.3)});
    require(r.notes->selection().size() == 2, "The frame goes on over the next page.");
    const double left = r.notes->editor().onPage(1).front()->rect.left;
    r.key(Qt::Key_Right, Qt::ShiftModifier);
    require(std::abs((r.notes->editor().onPage(1).front()->rect.left - left) * 595 - 10) < 0.5
                && std::abs((r.notes->editor().onPage(0).front()->rect.left - 0.2) * 595 - 10) < 2, "The arrows move both.");
    require(r.notes->undo() && r.notes->editor().onPage(1).front()->rect.left == left, "One step.");
}

// Tab goes through comments as it goes through links.
void checkTabThroughComments() {
    Reader r{writeBook};
    r.view->setProperty("keepTool", false);
    r.pen(View::RectangleTool, Qt::red, 2);
    r.drag({r.at(0.2, 0.6), r.at(0.4, 0.7)});
    const QString low = r.notes->selection().front();
    r.pen(View::RectangleTool, Qt::red, 2);
    r.drag({r.at(0.2, 0.3), r.at(0.4, 0.4)});
    const QString high = r.notes->selection().front();
    r.notes->clearSelection();
    r.view->forceActiveFocus();
    r.key(Qt::Key_Tab);
    require(r.notes->selection() == QStringList{high} && r.view->property("focusedAnnotation").toString() == high, "The upper one first.");
    r.key(Qt::Key_Tab);
    require(r.notes->selection() == QStringList{low}, "Then the lower one.");
    r.key(Qt::Key_Backtab, Qt::ShiftModifier);
    require(r.notes->selection() == QStringList{high}, "Shift+Tab goes back.");
    QString asked;
    QObject::connect(r.view, &View::noteRequested, r.view, [&](const QString& id) { asked = id; });
    r.key(Qt::Key_Return);
    require(asked == high, "Enter opens its note.");
    r.key(Qt::Key_Escape);
    require(r.notes->selection().isEmpty() && r.view->property("focusedAnnotation").toString().isEmpty(), "Esc lets go.");
}

// A mark or a shape with words has a small sign, and a click on it opens the note.
void checkNoteSigns() {
    Reader r{writeBook};
    r.view->setProperty("keepTool", false);
    r.pen(View::RectangleTool, Qt::red, 2);
    r.drag({r.at(0.2, 0.3), r.at(0.4, 0.4)});
    const QString id = r.notes->selection().front();
    r.notes->clearSelection();
    const auto dark = [&] {
        settle(50);
        const QImage image = r.window.grabWindow();
        int count = 0;
        for (int y = -8; y <= 8; ++y) {
            for (int x = -8; x <= 8; ++x) count += near(image.pixelColor((r.at(0.4, 0.3) + QPointF(x, y)).toPoint()), QColor{0x33, 0x33, 0x33}, 6) ? 1 : 0;
        }
        return count;
    };
    require(dark() == 0, "No words, no sign.");
    r.notes->setContents(id, QStringLiteral("why?"));
    require(dark() > 30, "Words bring the sign: " + std::to_string(dark()));
    QString asked;
    QObject::connect(r.view, &View::noteRequested, r.view, [&](const QString& note) { asked = note; });
    r.drag({r.at(0.4, 0.3)});
    require(asked == id, "A click on it opens the note.");
    r.notes->clearSelection();
    r.view->setProperty("noteSigns", false);
    require(dark() == 0, "It can be hidden.");
}

// A finger covers what it touches: its reach is wider, but something small can still be moved.
void checkFingerReach() {
    Reader r{writeBook};
    r.view->setProperty("keepTool", false);
    r.pen(View::RectangleTool, Qt::red, 4);
    r.drag({r.at(0.3, 0.3), r.at(0.6, 0.6)});
    const auto rect = [&] { return r.notes->editor().find(r.notes->selected().front())->rect; };
    const QPointF beside = r.at(0.6, 0.6) + QPointF{18, 18};
    r.finger(QEvent::MouseButtonPress, beside);
    for (int step = 1; step <= 8; ++step) r.finger(QEvent::MouseMove, beside + QPointF{5.0 * step, 5.0 * step});
    r.finger(QEvent::MouseButtonRelease, beside + QPointF{40, 40});
    require(rect().right > 0.62 && std::abs(rect().left - 0.3) < 0.01, "The corner is caught from beside it.");
}

// The wrong words were marked: the ends of the mark are dragged, its note is kept.
void checkOtherWords() {
    Reader r{writeBook};
    waitFor([&] { return r.view->property("textReady").toBool(); }, "the text");
    r.view->setProperty("keepTool", false);
    r.pen(View::HighlightTool, QColor{255, 224, 0}, 1, 0.5);
    r.drag({r.at(0.12, 0.095), r.at(0.3, 0.095)});
    waitFor([&] { return r.notes->count() == 1; }, "a mark");
    const std::string id = r.notes->editor().all().front()->id;
    require(r.notes->setContents(QString::fromStdString(id), QStringLiteral("my note")), "Its note.");
    r.view->selectAnnotation(QString::fromStdString(id), false);
    const double width = bounds(*r.notes->editor().find(id)).width();
    const auto grip = [&](int which) { return r.view->selectionGrips()[which].toPointF() + r.view->position(); };
    require(r.view->selectionGrips().size() == 2 && r.view->selectionOutlines().size() == 1, "A grip at each end, and a line round its words.");
    r.drag({grip(1), r.at(0.6, 0.095)});
    waitFor([&] { return bounds(*r.notes->editor().find(id)).width() > width * 1.5; }, "the longer mark");
    const Annotation* longer = r.notes->editor().find(id);
    require(r.notes->count() == 1 && longer->contents == "my note" && longer->kind == Kind::highlight, "The same mark, with its note.");
    require(r.view->selectedText().isEmpty() && r.notes->selection().size() == 1, "The mark stays chosen, no words are.");
    const double left = bounds(*longer).left;
    r.drag({grip(0), r.at(0.4, 0.095)});
    waitFor([&] { return bounds(*r.notes->editor().find(id)).left > left + 0.1; }, "the later beginning");
    require(r.notes->undo() && std::abs(bounds(*r.notes->editor().find(id)).left - left) < 0.001, "One step each.");
}

// Where the page is too large for one picture, a new comment is as sharp as one that was there.
void checkVeryLarge() {
    Reader r{writeBook};
    Annotation line;
    line.kind = Kind::ellipse;
    line.color = 0xC80000FF;
    line.rect = {0.1, 0.1, 0.2, 0.2};
    r.notes->add(line);
    r.view->setZoom(12);
    r.view->centreOn(1, 0.5, 0.5);
    settle(1200);
    line.rect = {0.48, 0.48, 0.52, 0.52};
    r.notes->add(line);
    r.notes->clearSelection();
    settle(900);
    const QImage first = r.window.grabWindow();
    r.view->setZoom(3);
    settle(400);
    r.view->setZoom(12);
    r.view->centreOn(1, 0.5, 0.5);
    settle(900);
    const QImage again = r.window.grabWindow();
    qsizetype red = 0, other = 0;
    for (int y = 40; y < first.height(); ++y) {
        for (int x = 0; x < first.width(); ++x) {
            red += first.pixelColor(x, y).green() < 100;
            other += !near(first.pixelColor(x, y), again.pixelColor(x, y));
        }
    }
    require(red > 200 && other == 0, "A new comment must be drawn as sharply as a kept one, pixels that differ: " + std::to_string(other) + " of " + std::to_string(red));
}

void checkTurnedAndZoomed() {
    Reader r{writeBook};
    r.view->rotateView(1);
    settle(300);
    r.measure(); // the frame is now the turned page
    r.pen(View::PencilTool, Qt::blue, 8);
    r.drag({r.at(0.2, 0.25), r.at(0.8, 0.25)}); // across the window: down the page
    const Annotation* line = r.notes->editor().all().front();
    require(std::abs(line->strokes[0].points.front().x - 0.25) < 0.02 && line->strokes[0].points.front().y > 0.75
                && line->strokes[0].points.back().y < 0.25,
            "Stored on the page as it is, not as it was turned.");
    require(r.shows(r.at(0.5, 0.25), Qt::blue), "Seen where it was drawn.");
    r.view->rotateView(-1);
    settle(600);
    r.notes->clearSelection();
    r.measure();
    require(r.shows(r.at(0.25, 0.5), Qt::blue), "And in its place when turned back.");
}

// Words picked from one page to the next are one selection. Marked, they are a mark on each page and one Undo.
void checkAcrossPages() {
    Reader r{writeBook};
    waitFor([&] { return r.view->property("textReady").toBool(); }, "the text");
    r.view->setZoom(0.5);
    settle(300);
    r.measure();
    const QPointF from = r.at(0.45, 0.095);
    const QPointF to = r.at(0.2, 1.115);
    r.view->setTool(View::SelectTool);
    r.drag({from, to});
    waitFor([&] { return r.view->selectedText().contains(u'\n'); }, "words on both pages");
    const QString words = r.view->selectedText();
    require(words.startsWith(QStringLiteral("wi")) || words.contains(QStringLiteral("a pen\nS")), "From here to there: " + words.toStdString());
    r.drag({to, from});
    settle(200);
    for (QDeadlineTimer limit{5000}; r.view->selectedText() != words && !limit.hasExpired();) settle(50);
    require(r.view->selectedText() == words, "Upwards the same words: " + r.view->selectedText().toStdString());
    r.view->setTool(View::UnderlineTool);
    r.drag({from, to});
    waitFor([&] { return r.notes->count() == 2; }, "a mark on each page");
    require(r.notes->editor().onPage(0).size() == 1 && r.notes->editor().onPage(1).size() == 1, "One on each.");
    require(r.notes->selection().size() == 2, "Both are chosen, so a colour or a note goes to them.");
    require(r.notes->undo() && r.notes->count() == 0, "One Undo takes both.");

    // By a setting the marked words are in the note of the mark, each page its own.
    r.view->setProperty("wordsInNote", true);
    r.view->setTool(View::HighlightTool);
    r.drag({from, to});
    waitFor([&] { return r.notes->count() == 2; }, "a mark on each page again");
    const QString first = QString::fromStdString(r.notes->editor().onPage(0).front()->contents);
    const QString second = QString::fromStdString(r.notes->editor().onPage(1).front()->contents);
    require(!first.isEmpty() && !second.isEmpty() && (first + u' ' + second) == words.simplified(), "The words of each page: " + first.toStdString() + " | " + second.toStdString());

    // A mark made while comments are hidden would vanish at once: all are shown again.
    require(r.notes->undo(), "Start again.");
    int shown = 0;
    QString made;
    QObject::connect(r.notes.get(), &AnnotationDocument::shownForNew, r.view, [&] { ++shown; });
    QObject::connect(r.view, &View::commentMade, r.view, [&](const QString& id) { made = id; });
    r.notes->setShowAll(false);
    r.view->setTool(View::HighlightTool);
    r.drag({from, to});
    waitFor([&] { return r.notes->count() == 2; }, "a mark while comments are hidden");
    require(r.notes->showAll() && shown == 1, "Comments show again, and the reader is told once.");
    require(!made.isEmpty() && r.notes->selection().contains(made), "The new mark is named, for its note.");

    // Enter opens the note of the one chosen comment.
    QString asked;
    QObject::connect(r.view, &View::noteRequested, r.view, [&](const QString& id) { asked = id; });
    r.notes->select({made.toStdString()});
    r.key(Qt::Key_Return);
    require(asked == made, "Enter opens its note.");

    // A double click says so, for it closes the note again.
    bool again = false;
    QObject::connect(r.view, &View::noteRequested, r.view, [&](const QString&, bool twice) { again = twice; });
    r.view->setTool(View::HandTool);
    const Annotation* mark = r.notes->editor().find(made.toStdString());
    const Quad& line = mark->quads.front();
    const QPointF on = r.at((line.topLeft.x + line.bottomRight.x) / 2, mark->page * 1.02 + (line.topLeft.y + line.bottomRight.y) / 2);
    for (const auto step : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease, QEvent::MouseButtonPress, QEvent::MouseButtonDblClick, QEvent::MouseButtonRelease}) r.mouse(step, on);
    require(again, "A double click on a mark closes an open note.");

    // A colour can be taken from the page.
    WindowColors colors;
    const QPointF spot = r.at(0.5, 0.5).toPoint();
    const QColor paper = r.pixel(spot);
    require(colors.take(&r.window) && near(colors.at(spot.x(), spot.y()), paper, 4) && paper.lightness() > 200 && colors.at(-1, 5).alpha() == 0,
            "The colour at that place, and none outside the window.");
}

// The small picture of a page is made with what Atlas draws there.
void checkPagePictures() {
    Reader r{writeBook};
    require(r.view->pagePicture(0) == 0, "Nothing of Atlas's on the page yet.");
    int told = 0;
    QObject::connect(r.view, &View::pagePictureChanged, r.view, [&](int page) { told += page == 0 ? 1 : 0; });
    r.pen(View::PencilTool, Qt::blue, 8);
    r.drag({r.at(0.2, 0.5), r.at(0.4, 0.5), r.at(0.6, 0.5)});
    const quint64 drawn = r.view->pagePicture(0);
    require(drawn != 0 && told > 0 && r.view->pagePicture(0) == drawn, "A drawing gives the page a new picture, once.");
    require(r.notes->undo() && r.view->pagePicture(0) == 0, "Taken back, the PDF's own will do.");
}

// Tab goes through the links in view and then leaves the page; Enter follows. Two fingers zoom.
void checkLinksAndPinch() {
    Reader r{[](const QString& path) {
        require(QFile::copy(QStringLiteral(ATLAS_FIXTURE_DIR "/A003_outlines_links.pdf"), path), "Copying the fixture.");
    }};
    const auto page = [&] { return r.view->focusedLink().value(QStringLiteral("page"), -1).toInt(); };
    const auto address = [&] { return r.view->focusedLink().value(QStringLiteral("target")).toString(); };
    waitFor([&] { r.view->forceActiveFocus(); r.key(Qt::Key_Tab); return !r.view->focusedLink().isEmpty(); }, "a link");
    require(page() == 2, "First the upper link.");
    require(r.view->property("focusedLinkPlace").toRectF().width() > 10, "The tip knows where the link is.");
    r.key(Qt::Key_Tab);
    require(address().startsWith(QStringLiteral("https://example.com")), "Then the web link.");
    r.key(Qt::Key_Backtab, Qt::ShiftModifier);
    require(page() == 2, "Shift+Tab goes back.");
    r.key(Qt::Key_Tab);
    r.key(Qt::Key_Tab);
    require(r.view->focusedLink().isEmpty(), "After the last link Tab leaves the page.");
    r.view->forceActiveFocus();
    r.key(Qt::Key_Tab);
    r.key(Qt::Key_Return);
    require(r.view->property("currentPage").toInt() == 3, "Enter goes to page 3.");
    QString asked;
    QObject::connect(r.view, &View::linkRequested, r.view, [&](const QVariantMap& action) { asked = action.value(QStringLiteral("target")).toString(); });
    r.view->setProperty("contentY", 0.0);
    r.key(Qt::Key_Escape);
    r.key(Qt::Key_Tab);
    r.key(Qt::Key_Tab);
    r.key(Qt::Key_Return);
    require(asked.startsWith(QStringLiteral("https://example.com")), "A web link is asked about first.");

    r.view->setZoom(1);
    const QPointF middle{300, 300};
    const double top = r.view->contentY();
    r.view->pinch(1.5, middle.x(), middle.y(), 0, 0);
    require(std::abs(r.view->zoom() - 1.5) < 1e-6, "Fingers apart zoom in.");
    const double after = r.view->contentY();
    require(after > top, "Around the point between them.");
    r.view->pinch(1, middle.x(), middle.y(), 0, -40);
    require(std::abs(r.view->contentY() - after - 40) < 1, "Both together move the page.");
}

void checkPdfAnnotations() {
    if (QpdfInspector::locate().isEmpty()) {
        std::cout << "qpdf not found; the PDF part was skipped.\n";
        return;
    }
    Reader r{[](const QString& path) {
        require(QFile::copy(QStringLiteral(ATLAS_FIXTURE_DIR "/A020_annotations.pdf"), path), "Copying the fixture.");
    }};
    const Annotation* highlight = nullptr;
    for (const Annotation* a : r.notes->editor().onPage(0)) {
        if (a->pdfName == "hl-1") highlight = a;
    }
    require(highlight != nullptr, "The fixture's highlight.");
    const Quad& line = highlight->quads.front(); // it may run over several lines
    const Rect box{line.topLeft.x, line.topLeft.y, line.bottomRight.x, line.bottomRight.y};
    const QPointF from = r.at((box.left + box.right) / 2, (box.top + box.bottom) / 2);
    for (QDeadlineTimer limit{5000}; near(r.pixel(from), Qt::white, 4) && !limit.hasExpired();) settle(50);
    require(!near(r.pixel(from), Qt::white, 4), "The PDF engine draws it.");
    r.drag({from, from + QPointF{0, 0.45 * r.size.height()}});
    settle(600);
    require(!r.notes->canUndo(), "A mark on words stays on its words.");
    r.view->setProperty("contentY", 0.0);
    r.notes->select({highlight->id});
    r.key(Qt::Key_Delete);
    settle(600);
    r.measure();
    for (QDeadlineTimer limit{5000}; !near(r.pixel(from), Qt::white, 4) && !limit.hasExpired();) settle(50);
    require(r.shows(from, Qt::white, 4), "Deleted, it leaves the page: " + hex(r.pixel(from)));
    require(r.notes->undo(), "Undo.");
    settle(600);
    require(!near(r.pixel(from), Qt::white, 4), "Back as the PDF has it.");
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QGuiApplication app{argc, argv};
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts/arial.ttf"));
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts/segoeui.ttf"));
    int failed = 0;
    const std::pair<const char*, void (*)()> checks[] = {
        {"pen", checkPen},   {"marker", checkMarkerAndColors}, {"selecting", checkSelecting}, {"turning", checkTurning}, {"tidying", checkTidying},
        {"text", checkText}, {"corners", checkCorners}, {"grips", checkGrips}, {"clicks", checkClickWithTool}, {"staying", checkStayingTool}, {"space", checkSpace}, {"pages", checkOverTwoPages}, {"tab", checkTabThroughComments}, {"signs", checkNoteSigns}, {"finger", checkFingerReach}, {"words", checkOtherWords}, {"across", checkAcrossPages}, {"links", checkLinksAndPinch}, {"pictures", checkPagePictures}, {"turned", checkTurnedAndZoomed}, {"large", checkVeryLarge}, {"pdf", checkPdfAnnotations},
        {"stylus", checkStylus}, {"writing", checkLongWriting}};
    for (const auto& [name, check] : checks) {
        try {
            check();
            std::cout << name << " passed" << std::endl;
        } catch (const std::exception& error) {
            std::cerr << "Annotation tools test failed (" << name << "): " << error.what() << '\n';
            ++failed;
        }
    }
    return failed == 0 ? 0 : 1;
}
