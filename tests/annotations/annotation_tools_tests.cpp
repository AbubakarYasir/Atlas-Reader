// N6.3: the drawing tools in the real page view, driven with the mouse and the
// keyboard and checked on the pixels of the window.

#include "app/annotations/AnnotationDocument.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/index/SqliteLibraryIndex.h"
#include "app/reader/ReaderController.h"
#include "app/reader/ReaderViewport.h"

#include <QDeadlineTimer>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QUrl>

#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace atlas::annotations;
using namespace atlas::app;
using View = ReaderViewport;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void waitFor(const std::function<bool()>& done, const char* what) {
    QDeadlineTimer limit{20000};
    while (!done()) {
        require(!limit.hasExpired(), std::string{"Timed out: "} + what);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
}

void settle(int ms) {
    QDeadlineTimer limit{ms};
    while (!limit.hasExpired()) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

std::filesystem::path fsPath(const QString& path) { return std::filesystem::path{path.toStdU16String()}; }

bool near(QColor a, QColor b, int by = 12) {
    return std::abs(a.red() - b.red()) <= by && std::abs(a.green() - b.green()) <= by && std::abs(a.blue() - b.blue()) <= by;
}
std::string hex(QColor c) { return c.name().toStdString(); }

// One open book in a window, with everything the app gives it.
struct Reader final {
    QTemporaryDir folder;
    std::unique_ptr<ReaderController> controller;
    std::unique_ptr<AnnotationService> service;
    std::unique_ptr<AnnotationDocument> notes;
    QQuickWindow window;
    View* view{};
    QPointF origin; // of page 1 in the window
    QSizeF size;    // of page 1 in the window

    explicit Reader(const std::function<void(const QString&)>& write) {
        const QString pdf = folder.filePath(QStringLiteral("book.pdf"));
        write(pdf);
        const auto profile = fsPath(folder.filePath(QStringLiteral("library.sqlite3")));
        atlas::index::SqliteLibraryIndex{profile}.registerOpenedFile("book", fsPath(pdf));
        controller = std::make_unique<ReaderController>(fsPath(folder.filePath(QStringLiteral("profile"))));
        controller->openLocalFile(QUrl::fromLocalFile(pdf));
        waitFor([&] {
            return controller->data(controller->index(0), ReaderController::StatusRole).toString() == QStringLiteral("ready");
        }, "opening the book");
        service = std::make_unique<AnnotationService>(profile);
        notes = std::make_unique<AnnotationDocument>();
        notes->setService(service.get());

        window.resize(900, 1000);
        view = new View{window.contentItem()};
        view->setPosition({0, 40});
        view->setSize({900, 960});
        view->setController(controller.get());
        view->setSessionId(controller->data(controller->index(0), ReaderController::SessionIdRole).toULongLong());
        view->setAnnotations(notes.get());
        view->setActive(true);
        window.show();
        waitFor([&] { return view->pageCount() > 0 && !view->loading(); }, "the pages");
        view->setFitMode(View::FitMode::Page);
        notes->attach(pdf, QStringLiteral("book"));
        waitFor([&] { return notes->status() != QStringLiteral("loading"); }, "the annotations");
        require(notes->editable(), "The book can be annotated: " + notes->status().toStdString());
        measure();
        settle(400); // the page's first image
    }
    ~Reader() { delete view; }

    void measure() {
        Annotation whole;
        whole.kind = Kind::rectangle;
        whole.rect = {0, 0, 1, 1};
        const std::string id = notes->add(whole);
        notes->select({id});
        const QRectF frame = view->selectionFrame().adjusted(4, 4, -4, -4);
        origin = frame.topLeft() + view->position();
        size = frame.size();
        require(notes->undo(), "Measuring.");
        notes->clearSelection();
    }
    [[nodiscard]] QPointF at(double x, double y) const { return origin + QPointF{x * size.width(), y * size.height()}; }

    void mouse(QEvent::Type type, QPointF p, Qt::KeyboardModifiers keys = {}, Qt::MouseButton button = Qt::LeftButton) {
        const auto buttons = type == QEvent::MouseButtonRelease ? Qt::MouseButtons{} : Qt::MouseButtons{button};
        QMouseEvent event{type, p, window.mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : button, buttons, keys};
        QCoreApplication::sendEvent(&window, &event);
    }
    void drag(const std::vector<QPointF>& path, Qt::KeyboardModifiers keys = {}) {
        mouse(QEvent::MouseButtonPress, path.front(), keys);
        for (std::size_t i = 1; i < path.size(); ++i) {
            for (int step = 1; step <= 8; ++step) mouse(QEvent::MouseMove, path[i - 1] + (path[i] - path[i - 1]) * step / 8.0, keys);
        }
        mouse(QEvent::MouseButtonRelease, path.back(), keys);
    }
    void key(int key, Qt::KeyboardModifiers keys = {}) {
        QKeyEvent press{QEvent::KeyPress, key, keys};
        QCoreApplication::sendEvent(&window, &press);
    }
    [[nodiscard]] QColor pixel(QPointF p) {
        settle(30);
        const QImage image = window.grabWindow();
        return image.pixelColor((p * image.devicePixelRatio()).toPoint());
    }
    void pen(int tool, QColor color, double width, double opacity = 1.0) {
        view->setTool(tool);
        view->setInkColor(color);
        view->setInkWidth(width);
        view->setProperty("inkOpacity", opacity);
    }
};

void writeBook(const QString& path) {
    QPdfWriter writer{path};
    writer.setPageSize(QPageSize{QPageSize::A4});
    writer.setResolution(72);
    QPainter painter{&writer};
    QFont font{QStringLiteral("Arial")};
    font.setPixelSize(40);
    painter.setFont(font);
    painter.drawText(QRect{60, 60, 480, 60}, Qt::AlignLeft, QStringLiteral("Reading with a pen"));
    writer.newPage();
    painter.drawText(QRect{60, 60, 480, 60}, Qt::AlignLeft, QStringLiteral("Second page"));
}

void checkPen() {
    Reader r{writeBook};
    r.view->setProperty("joinStrokesMs", 60000);
    r.pen(View::PencilTool, Qt::blue, 6);

    // The line shows while the button is still down.
    r.mouse(QEvent::MouseButtonPress, r.at(0.2, 0.5));
    for (int i = 1; i <= 20; ++i) r.mouse(QEvent::MouseMove, r.at(0.2 + 0.02 * i, 0.5));
    require(r.notes->count() == 0 && r.view->drawing(), "Nothing is added before the pen lifts.");
    require(near(r.pixel(r.at(0.4, 0.5)), Qt::blue), "The line follows the pen: " + hex(r.pixel(r.at(0.4, 0.5))));
    r.mouse(QEvent::MouseButtonRelease, r.at(0.6, 0.5));
    require(r.notes->count() == 1 && !r.view->drawing(), "Lifting the pen keeps the drawing.");
    require(near(r.pixel(r.at(0.4, 0.5)), Qt::blue), "It stays on the page.");
    require(r.view->tool() == View::PencilTool, "The pencil stays in hand.");

    // Drawn soon after, the next stroke belongs to the same drawing.
    r.drag({r.at(0.4, 0.4), r.at(0.4, 0.6)});
    require(r.notes->count() == 1 && r.notes->editor().all().front()->strokes.size() == 2, "Quick strokes join.");
    require(near(r.pixel(r.at(0.4, 0.42)), Qt::blue), "The second stroke shows.");
    require(r.notes->undo() && r.notes->editor().all().front()->strokes.size() == 1, "Undo takes one stroke.");
    require(near(r.pixel(r.at(0.4, 0.42)), Qt::white), "And clears it from the page.");

    // Escape gives up the stroke in progress, then puts the pencil away.
    r.mouse(QEvent::MouseButtonPress, r.at(0.2, 0.8));
    r.mouse(QEvent::MouseMove, r.at(0.6, 0.8));
    r.key(Qt::Key_Escape);
    r.mouse(QEvent::MouseButtonRelease, r.at(0.6, 0.8));
    require(r.notes->count() == 1 && near(r.pixel(r.at(0.4, 0.8)), Qt::white), "Escape drops the stroke.");
    r.key(Qt::Key_Escape);
    require(r.view->tool() == View::HandTool, "Escape again leaves the tool.");

    // Part of the line is rubbed out.
    r.view->setTool(View::EraserTool);
    r.view->setEraserSize(20);
    r.drag({r.at(0.4, 0.45), r.at(0.4, 0.55)});
    require(near(r.pixel(r.at(0.4, 0.5)), Qt::white), "Erased where the eraser passed.");
    require(near(r.pixel(r.at(0.25, 0.5)), Qt::blue) && near(r.pixel(r.at(0.55, 0.5)), Qt::blue), "Both ends are left.");
    require(r.notes->undo() && near(r.pixel(r.at(0.4, 0.5)), Qt::blue), "One undo brings it back.");
}

void checkMarkerAndColors() {
    Reader r{writeBook};
    r.pen(View::MarkerTool, QColor{255, 224, 0}, 20, 0.5);
    r.drag({r.at(0.2, 0.5), r.at(0.8, 0.5)});
    require(near(r.pixel(r.at(0.5, 0.5)), QColor{255, 240, 128}), "Marker: " + hex(r.pixel(r.at(0.5, 0.5))));
    r.view->setReadingColors(3); // night
    settle(500);
    const QColor night = r.pixel(r.at(0.5, 0.5));
    require(night.lightness() < 140, "Night colours reach the marker: " + hex(night));
}

void checkSelecting() {
    Reader r{writeBook};
    r.pen(View::RectangleTool, Qt::red, 4);
    r.drag({r.at(0.2, 0.3), r.at(0.4, 0.4)});
    require(r.notes->count() == 1 && r.notes->selection().size() == 1, "The new shape is selected.");
    require(r.view->tool() == View::HandTool, "And the Hand comes back.");
    const std::string id = r.notes->selected().front();
    const auto rect = [&] { return r.notes->editor().find(id)->rect; };

    // Move it by its edge, away from the handles.
    r.drag({r.at(0.25, 0.3), r.at(0.45, 0.5)});
    require(std::abs(rect().left - 0.4) < 0.01 && std::abs(rect().top - 0.5) < 0.01, "Moved with the mouse.");
    require(near(r.pixel(r.at(0.4, 0.55)), Qt::red, 60) && near(r.pixel(r.at(0.2, 0.35)), Qt::white), "On the page too.");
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
    const QString typed = r.view->addText(0, 0.9, 0.5, QStringLiteral("ایک نوٹ"), 14);
    const Rect box = r.notes->editor().find(typed.toStdString())->rect;
    require(box.right <= 0.905 && box.left > 0.6, "Urdu is typed towards the left.");
    QString asked;
    QObject::connect(r.view, &View::noteRequested, [&](const QString& id) { asked = id; });
    require(!r.notes->selection().isEmpty(), "Something is selected before the next tool is picked.");
    r.view->setTool(View::NoteTool);
    r.drag({r.at(0.5, 0.7)}); // the first click already places the note
    require(!asked.isEmpty() && r.notes->editor().find(asked.toStdString())->kind == Kind::note, "A note opens for writing.");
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
    require(near(r.pixel(r.at(0.5, 0.25)), Qt::blue), "Seen where it was drawn.");
    r.view->rotateView(-1);
    settle(600);
    r.notes->clearSelection();
    r.measure();
    require(near(r.pixel(r.at(0.25, 0.5)), Qt::blue), "And in its place when turned back.");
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
    require(!near(r.pixel(from), Qt::white, 4), "The PDF engine draws it.");
    r.drag({from, from + QPointF{0, 0.45 * r.size.height()}});
    settle(600);
    require(near(r.pixel(from), Qt::white, 4), "Moved away from its old place: " + hex(r.pixel(from)));
    require(!near(r.pixel(from + QPointF{0, 0.45 * r.size.height()}), Qt::white, 4), "To the new one.");
    r.notes->clearSelection();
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
        {"pen", checkPen},   {"marker", checkMarkerAndColors}, {"selecting", checkSelecting},
        {"text", checkText}, {"turned", checkTurnedAndZoomed}, {"pdf", checkPdfAnnotations}};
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
