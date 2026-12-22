#pragma once

// One open book in a real window, driven with the mouse and the keyboard and
// checked on the pixels of the window.

#include "app/annotations/AnnotationDocument.h"
#include "app/document/DocumentCapabilityCheck.h"
#include "app/index/SqliteLibraryIndex.h"
#include "app/reader/ReaderController.h"
#include "app/reader/ReaderViewport.h"

#include <QDeadlineTimer>
#include <QFile>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QHoverEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPageSize>
#include <QPointingDevice>
#include <QTabletEvent>
#include <QPainter>
#include <QPdfWriter>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QUrl>

#include <cmath>
#include <filesystem>
#include <functional>
#include <memory>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace atlas::testing {

using namespace atlas::annotations;
using namespace atlas::app;
using View = ReaderViewport;

inline void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

inline void waitFor(const std::function<bool()>& done, const char* what) {
    QDeadlineTimer limit{20000};
    while (!done()) {
        require(!limit.hasExpired(), std::string{"Timed out: "} + what);
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    }
}

inline void settle(int ms) {
    QDeadlineTimer limit{ms};
    while (!limit.hasExpired()) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}

inline std::filesystem::path fsPath(const QString& path) { return std::filesystem::path{path.toStdU16String()}; }

inline bool near(QColor a, QColor b, int by = 12) {
    return std::abs(a.red() - b.red()) <= by && std::abs(a.green() - b.green()) <= by && std::abs(a.blue() - b.blue()) <= by;
}
inline std::string hex(QColor c) { return c.name().toStdString(); }

// One open book in a window, with everything the app gives it.
struct Reader {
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
        view = new View;
        view->setParentItem(window.contentItem()); // now it sees the window's pen events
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
    void hover(QPointF p) {
        QHoverEvent event{QEvent::HoverMove, p - view->position(), window.mapToGlobal(p), QPointF{}};
        QCoreApplication::sendEvent(view, &event);
    }
    // A pen as Windows sends it: the pen event, then a mouse event with its place.
    void stylus(QEvent::Type type, QPointF p, double pressure, QPointingDevice::PointerType end = QPointingDevice::PointerType::Pen,
                Qt::MouseButton button = Qt::LeftButton) {
        static const QPointingDevice tip{QStringLiteral("pen"), 1, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Pen,
                                         QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2};
        static const QPointingDevice back{QStringLiteral("eraser"), 2, QInputDevice::DeviceType::Stylus, QPointingDevice::PointerType::Eraser,
                                          QInputDevice::Capability::Position | QInputDevice::Capability::Pressure, 1, 2};
        const bool up = type == QEvent::TabletRelease;
        QTabletEvent event{type, end == QPointingDevice::PointerType::Eraser ? &back : &tip, p, window.mapToGlobal(p), pressure, 0, 0, 0, 0, 0, {},
                           type == QEvent::TabletMove ? Qt::NoButton : button, up ? Qt::MouseButtons{} : Qt::MouseButtons{button}};
        QCoreApplication::sendEvent(&window, &event);
        mouse(up ? QEvent::MouseButtonRelease : type == QEvent::TabletPress ? QEvent::MouseButtonPress : QEvent::MouseMove, p, {}, button);
    }
    void finger(QEvent::Type type, QPointF p) {
        static const QPointingDevice screen{QStringLiteral("screen"), 3, QInputDevice::DeviceType::TouchScreen, QPointingDevice::PointerType::Finger,
                                            QInputDevice::Capability::Position, 10, 0};
        QMouseEvent event{type, p, window.mapToGlobal(p), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                          type == QEvent::MouseButtonRelease ? Qt::MouseButtons{} : Qt::MouseButtons{Qt::LeftButton}, {}, &screen};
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
        return image.pixelColor((p * image.width() / window.width()).toPoint()); // the picture may not know its own scale
    }
    // The page is drawn by a worker, so a busy computer gets time.
    [[nodiscard]] bool shows(QPointF p, QColor wanted, int by = 12) {
        for (QDeadlineTimer limit{5000}; !limit.hasExpired(); settle(50)) {
            if (near(pixel(p), wanted, by)) return true;
        }
        return near(pixel(p), wanted, by);
    }
    void pen(int tool, QColor color, double width, double opacity = 1.0) {
        view->setTool(tool);
        view->setInkColor(color);
        view->setInkWidth(width);
        view->setProperty("inkOpacity", opacity);
    }
};

inline void writeBook(const QString& path) {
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

} // namespace atlas::testing
