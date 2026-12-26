// Moving over the pages with the mouse and the keys: the wheel, the side buttons,
// AutoScroll, zoom steps, and the box in the Pages panel.

#include "../annotations/ReaderWindow.h"

#include <QFontDatabase>
#include <QStyleHints>
#include <QWheelEvent>

#include <iostream>

namespace {

using namespace atlas::testing;

void writePages(const QString& path) {
    QPdfWriter writer{path};
    writer.setPageSize(QPageSize{QPageSize::A4});
    writer.setResolution(72);
    QPainter painter{&writer};
    for (int i = 0; i < 12; ++i) {
        if (i > 0) writer.newPage();
        painter.drawText(60, 100, QStringLiteral("Page %1").arg(i + 1));
    }
}

struct Pages final : Reader {
    Pages() : Reader{writePages} { view->forceActiveFocus(); }
    void wheel(QPoint angle, Qt::KeyboardModifiers keys = {}) {
        const QPointF p{450, 500};
        QWheelEvent event{p, window.mapToGlobal(p), {}, angle, Qt::NoButton, keys, Qt::NoScrollPhase, false};
        QCoreApplication::sendEvent(&window, &event);
    }
    void press(Qt::MouseButton button, QPointF p = {450, 500}, Qt::KeyboardModifiers keys = {}) {
        mouse(QEvent::MouseButtonPress, p, keys, button);
        mouse(QEvent::MouseButtonRelease, p, keys, button);
    }
    void type(int key, const QString& text = {}) {
        QKeyEvent event{QEvent::KeyPress, key, Qt::NoModifier, text};
        QCoreApplication::sendEvent(&window, &event);
    }
    void hover(QPointF p) {
        QMouseEvent event{QEvent::MouseMove, p, window.mapToGlobal(p), Qt::NoButton, Qt::NoButton, {}};
        QCoreApplication::sendEvent(&window, &event);
    }
    // How far the page goes by itself in a moment.
    double goes(int ms = 300) {
        const double from = view->contentY();
        settle(ms);
        return view->contentY() - from;
    }
};

bool same(double a, double b, double by = 1e-6) { return std::abs(a - b) <= by; }

void checkZoomSteps(Pages& t) {
    t.view->setZoom(1.0);
    t.view->zoomStep(1);
    require(same(t.view->zoom(), 1.25), "From 100 to 125%.");
    t.view->zoomStep(1);
    require(same(t.view->zoom(), 1.5), "Then the listed 150%, not 156%.");
    t.view->setZoom(1.1);
    t.view->zoomStep(-1);
    require(same(t.view->zoom(), 1.0), "From between two levels to the next one down.");
    t.view->setZoom(0.0833);
    t.view->zoomStep(-1);
    require(t.view->zoom() < 0.0833 + 1e-6, "No further than the smallest.");
    t.view->setZoom(1.0);
    t.view->setTool(View::MarqueeTool);
    t.press(Qt::LeftButton);
    require(same(t.view->zoom(), 1.25), "A click with Marquee zooms in one step.");
    t.press(Qt::LeftButton, {450, 500}, Qt::ControlModifier);
    require(same(t.view->zoom(), 1.0), "With Ctrl out again.");
    t.view->setTool(View::HandTool);
}

void checkWheel(Pages& t) {
    t.view->setZoom(3.0);
    t.view->goToPage(3);
    auto* hints = QGuiApplication::styleHints();
    const int lines = hints->wheelScrollLines();
    const double y = t.view->contentY();
    t.wheel({0, -120});
    require(same(t.view->contentY() - y, lines * 28.0, 0.6), "A notch goes the lines Windows is set to.");
    const double across = t.view->contentX();
    const double down = t.view->contentY();
    t.wheel({0, -120}, Qt::ShiftModifier);
    require(t.view->contentX() > across + 10 && same(t.view->contentY(), down), "With Shift it goes sideways.");
}

void checkSideButtons(Pages& t) {
    t.view->setFitMode(View::FitMode::Page);
    t.view->goToPage(2);
    t.view->goToPage(9);
    t.press(Qt::BackButton);
    require(t.view->currentPage() == 2, "The Back button goes to the view before.");
    t.press(Qt::ForwardButton);
    require(t.view->currentPage() == 9, "The Forward button returns.");
}

void checkAutoScroll(Pages& t) {
    t.view->setPageDisplay(1);
    t.view->setZoom(1.5);
    t.view->goToPage(5);
    t.press(Qt::MiddleButton);
    require(t.view->autoScrolling() && t.view->autoScrollSteered() && same(t.goes(), 0), "The middle button starts it, and the pointer steers.");
    t.hover({450, 500}); // it comes over the page
    t.hover({450, 560});
    const double near = t.goes();
    t.hover({450, 760});
    const double far = t.goes();
    require(near > 2 && far > near * 2, "Further away is faster: " + std::to_string(near) + ", " + std::to_string(far));
    t.hover({450, 300});
    require(t.goes() < -10, "Above the place it goes back.");
    t.press(Qt::MiddleButton);
    require(!t.view->autoScrolling(), "The middle button ends it.");
    t.press(Qt::MiddleButton);
    t.type(Qt::Key_6, QStringLiteral("6"));
    require(!t.view->autoScrollSteered() && t.view->autoScrollStep() == 6 && t.goes() > 5, "A key for the speed takes over, and the speed can be told.");
    t.type(Qt::Key_0, QStringLiteral("0"));
    const double slow = t.goes();
    t.type(Qt::Key_6, QStringLiteral("٦"));
    const double fast = t.goes();
    require(slow > 0 && fast > slow * 3, "0 is slow and 6 fast, on an Arabic keyboard too.");
    t.type(Qt::Key_Minus, QStringLiteral("-"));
    require(t.goes() < -10, "Minus turns it round.");
    t.type(Qt::Key_Space, QStringLiteral(" "));
    require(t.view->autoScrollPaused() && same(t.goes(150), 0), "Space holds it.");
    const int page = t.view->currentPage();
    t.type(Qt::Key_Right);
    require(t.view->currentPage() == page + 1 && t.view->autoScrolling(), "The arrows turn the page and it stays on.");
    t.type(Qt::Key_Space, QStringLiteral(" "));
    require(!t.view->autoScrollPaused() && t.goes() < -10, "Space lets it go on.");
    t.press(Qt::LeftButton);
    require(!t.view->autoScrolling() && same(t.goes(100), 0), "Any click stops it.");
    t.view->toggleAutoScroll();
    require(t.goes() > 5, "The next time it goes forward.");
    t.type(Qt::Key_Escape);
    require(!t.view->autoScrolling(), "Esc stops it.");
}

void checkScrollLock(Pages& t) {
    t.view->setZoom(3.0);
    t.view->goToPage(3);
    t.view->setContentX(100);
    const auto place = [&] { return QPointF{t.view->contentX(), t.view->contentY()}; };
    const QPointF start = place();
    t.view->setProperty("lockSideways", true);
    t.wheel({0, -120}, Qt::ShiftModifier);
    t.drag({{450, 500}, {380, 440}});
    require(same(place().x(), start.x()) && place().y() > start.y() + 30, "Locked sideways, it still goes up and down.");
    t.view->setProperty("lockUpDown", true);
    const QPointF held = place();
    t.wheel({0, -120});
    t.drag({{450, 500}, {380, 440}});
    t.type(Qt::Key_Down);
    settle(100);
    require(place() == held, "Locked both ways, the page stands.");
    t.view->goToPage(5);
    require(t.view->currentPage() == 5, "A page asked for is still shown.");
    t.view->setProperty("lockUpDown", false);
    t.view->setProperty("lockSideways", false);
}

// A jump to a place on a page makes that page the current one, although the page
// asked for before is still partly in view.
void checkJumpBeside(Pages& t) {
    t.view->setZoom(1.0);
    t.view->goToPage(1);
    t.view->centreOn(2, 0.5, 0.1);
    require(t.view->partInView(1).height() > 0 && t.view->currentPage() == 2, "The page of the place is the current one.");
    t.view->goToPage(1);
    waitFor([&] { return t.view->property("textReady").toBool(); }, "the text");
    t.view->find(QStringLiteral("Page 2"), 0);
    waitFor([&] { return !t.view->property("searching").toBool() && !t.view->searchHits().isEmpty(); }, "the word");
    waitFor([&] { return t.view->currentPage() == 2; }, "the page of the word");
    t.view->clearSearch();
}

void checkOpening(Pages& t) {
    t.view->openAt({{QStringLiteral("page"), 6}, {QStringLiteral("fx"), 0.0}, {QStringLiteral("fy"), 0.0}, {QStringLiteral("hasTop"), false}, {QStringLiteral("zoom"), 1.5}});
    require(t.view->currentPage() == 7 && same(t.view->zoom(), 1.5) && !t.view->canGoBack(), "The book opens at its page and zoom, with nothing to go back to.");
}

void checkPartInView(Pages& t) {
    t.view->setFitMode(View::FitMode::Page);
    t.view->goToPage(4);
    const QRectF all = t.view->partInView(4);
    require(all.width() > 0.99 && all.height() > 0.95, "Fit Page shows it all.");
    require(t.view->partInView(9).isEmpty() && t.view->partInView(0).isEmpty() && t.view->partInView(99).isEmpty(), "None of a page that is not in view.");
    for (int turns = 0; turns < 2; ++turns) {
        t.view->setZoom(4.0);
        t.view->centreOn(4, 0.6, 0.4);
        const QRectF part = t.view->partInView(4);
        require(same(part.center().x(), 0.6, 0.01) && same(part.center().y(), 0.4, 0.01) && part.width() < 0.5, "The view goes where the box is put, turned or not.");
        t.view->rotateView(1);
    }
    t.view->rotateView(-2);
    t.view->setPageDisplay(0);
    t.view->centreOn(7, 0.5, 0.5);
    require(t.view->currentPage() == 7 && t.view->partInView(4).isEmpty() && !t.view->partInView(7).isEmpty(), "Page by page too.");
}

} // namespace

int main(int argc, char** argv) {
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QGuiApplication app{argc, argv};
    QFontDatabase::addApplicationFont(qEnvironmentVariable("WINDIR") + QStringLiteral("/Fonts/arial.ttf"));
    int failed = 0;
    const std::pair<const char*, void (*)(Pages&)> checks[] = {{"zoom steps", checkZoomSteps}, {"wheel", checkWheel}, {"side buttons", checkSideButtons},
                                                               {"AutoScroll", checkAutoScroll}, {"part in view", checkPartInView}, {"scroll lock", checkScrollLock}, {"jump beside", checkJumpBeside}, {"opening", checkOpening}};
    for (const auto& [name, check] : checks) {
        try {
            Pages pages;
            check(pages);
            std::cout << name << " passed" << std::endl;
        } catch (const std::exception& error) {
            std::cerr << "FAIL: " << name << ": " << error.what() << '\n';
            ++failed;
        }
    }
    return failed == 0 ? 0 : 1;
}
