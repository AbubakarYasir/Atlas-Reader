#pragma once

// Drives the whole program as a reader does: finds what is on screen by the name a
// screen reader speaks, clicks it, types, presses keys, and reads the result there.

#include "app/annotations/AnnotationDocument.h"
#include "app/reader/ReaderController.h"
#include "app/reader/ReaderViewport.h"

#include <QAccessible>
#include <QDeadlineTimer>
#include <QDesktopServices>
#include <QDropEvent>
#include <QGuiApplication>
#include <QMimeData>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTest>
#include <QUrl>
#include <QWheelEvent>

#include <algorithm>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace atlas::testing {

inline void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

// Takes what would leave Atlas: web pages, folders, the email program.
class Door final : public QObject {
    Q_OBJECT
public:
    QList<QUrl> opened;
    Door() {
        for (const char* scheme : {"http", "https", "mailto", "file"}) QDesktopServices::setUrlHandler(QLatin1String(scheme), this, "take");
    }
    ~Door() override {
        for (const char* scheme : {"http", "https", "mailto", "file"}) QDesktopServices::unsetUrlHandler(QLatin1String(scheme));
    }
public slots:
    void take(const QUrl& url) { opened.append(url); }
};

struct Found {
    QString name;
    QAccessible::Role role{QAccessible::NoRole};
    QAccessible::State state;
    QRect place; // on the screen
    QQuickWindow* window{};
    QObject* object{};
    QString about; // the second thing a screen reader says
    [[nodiscard]] explicit operator bool() const { return window != nullptr; }
};

class AppDriver final {
public:
    Door door;
    QQuickWindow* main{};

    AppDriver() {
        QAccessible::setActive(true);
        until([this] {
            for (QWindow* window : QGuiApplication::topLevelWindows()) {
                if (window->isVisible() && window->transientParent() == nullptr) main = qobject_cast<QQuickWindow*>(window);
            }
            return main != nullptr;
        }, "the window");
        main->requestActivate();
        wait(300);
    }

    static void wait(int ms) { QTest::qWait(ms); }
    static void until(const std::function<bool()>& done, const std::string& what, int limit = 15000) {
        QDeadlineTimer end{limit};
        while (!done()) {
            require(!end.hasExpired(), "Timed out: " + what);
            QTest::qWait(20);
        }
    }

    // ---- what is on screen
    [[nodiscard]] static std::vector<QQuickWindow*> windows() {
        std::vector<QQuickWindow*> all;
        for (QWindow* window : QGuiApplication::topLevelWindows()) {
            if (auto* quick = qobject_cast<QQuickWindow*>(window); quick && quick->isVisible() && quick->type() != Qt::ToolTip) all.push_back(quick);
        }
        return all;
    }
    // The window that is waiting for an answer, or the main one.
    [[nodiscard]] QQuickWindow* front() const {
        QQuickWindow* top = main;
        for (QQuickWindow* window : windows()) {
            if (window != main && window->type() == Qt::Dialog) top = window;
        }
        return top;
    }
    [[nodiscard]] static std::vector<Found> all(QQuickWindow* window) {
        std::vector<Found> found;
        walk(QAccessible::queryAccessibleInterface(window), window, found, 0);
        return found;
    }
    [[nodiscard]] Found find(const QString& name, QAccessible::Role role = QAccessible::NoRole, QQuickWindow* in = nullptr) const {
        Found last;
        for (Found& one : all(in ? in : front())) {
            if (one.name == name && (role == QAccessible::NoRole || one.role == role)) last = one; // the last is the uppermost
        }
        return last;
    }
    [[nodiscard]] bool shows(const QString& name, QAccessible::Role role = QAccessible::NoRole) const { return static_cast<bool>(find(name, role)); }
    // Whether these words stand anywhere on screen, also as a part of a longer text.
    [[nodiscard]] bool says(const QString& words) const {
        for (const Found& one : all(front())) {
            if (one.name.contains(words)) return true;
        }
        return false;
    }
    [[nodiscard]] std::string names() const {
        QStringList list;
        for (const Found& one : all(front())) {
            if (!one.name.isEmpty()) list << one.name.left(40);
        }
        return list.join(QStringLiteral(" | ")).toStdString();
    }

    // The interface's own word in the language it runs in.
    [[nodiscard]] QString word(const char* key) const {
        QQmlEngine* engine = qmlEngine(main);
        auto* strings = engine ? engine->singletonInstance<QObject*>("AtlasReader", "I18n") : nullptr;
        QVariant result;
        if (strings) QMetaObject::invokeMethod(strings, "t", Q_RETURN_ARG(QVariant, result), Q_ARG(QVariant, QString::fromLatin1(key)));
        return result.toString() == QLatin1String(key) ? QString{} : result.toString();
    }
    // As if chosen in the title bar search.
    void runCommand(const QString& command) const {
        require(QMetaObject::invokeMethod(main, "runCommand", Q_ARG(QVariant, command)), "Atlas takes commands by name.");
        wait(100);
    }
    // The last things done, for the report of a crash.
    void trace(int step, const std::string& what) const {
        if (qEnvironmentVariableIsSet("ATLAS_TRACE")) std::cerr << "step " << step << ": " << what << std::endl;
    }
    // Windows for choosing a file, folder or colour: Qt draws them itself on this platform.
    [[nodiscard]] static bool isFileWindow(QQuickWindow* window) {
        return std::ranges::any_of(all(window), [](const Found& one) {
            const QQmlContext* context = one.object ? qmlContext(one.object) : nullptr;
            return context && context->baseUrl().toString().contains(QStringLiteral("QtQuick/Dialogs"));
        });
    }
    // They are shut: a test touches only its own folder.
    void leaveFileWindows() {
        QDeadlineTimer end{5000};
        while (isFileWindow(front())) {
            require(!end.hasExpired(), "A window for choosing files stays open.");
            QTest::keyClick(keyWindow(), Qt::Key_Escape);
            wait(50);
            if (const Found no = isFileWindow(front()) ? find(QStringLiteral("Cancel")) : Found{}) clickAt(no.window, no.window->mapFromGlobal(no.place.center()));
        }
    }

    // In the window for choosing a file, which is in the folder of the book: a name, then its button.
    void chooseFile(const QString& name) {
        until([this] { return isFileWindow(front()); }, "the window for choosing a file");
        // The window of Qt, which only tests use, forgets the name when the list of files comes late.
        for (int times = 0; times < 3 && isFileWindow(front()); ++times) {
            for (const Found& one : all(front())) {
                if (one.role != QAccessible::EditableText || one.state.invisible) continue;
                clickAt(one.window, one.window->mapFromGlobal(one.place.center()));
                key(Qt::Key_A, Qt::ControlModifier);
                type(name);
                key(Qt::Key_Return);
                break;
            }
            for (const QDeadlineTimer end{3000}; isFileWindow(front()) && !end.hasExpired();) wait(50);
            if (isFileWindow(front())) click(shows(QStringLiteral("Save")) ? QStringLiteral("Save") : QStringLiteral("Open"));
            for (const QDeadlineTimer end{1000}; isFileWindow(front()) && !end.hasExpired();) wait(50);
        }
        until([this] { return !isFileWindow(front()); }, "the file window closed, there is " + names(), 5000);
    }

    // ---- hands
    void clickAt(QQuickWindow* window, QPoint place, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers keys = {}) {
        QTest::mouseMove(window, place);
        QTest::mouseClick(window, button, keys, place);
        wait(60);
    }
    void click(const QString& name, QAccessible::Role role = QAccessible::NoRole, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers keys = {}) {
        Found target;
        QDeadlineTimer end{8000};
        for (;;) {
            target = find(name, role);
            if (target && !target.state.disabled) break;
            require(!end.hasExpired(), (target ? "Greyed: \"" : "Not on screen: \"") + name.toStdString() + "\". There is: " + names());
            wait(50);
        }
        const QPoint middle = target.window->mapFromGlobal(target.place.center());
        require(QRect({}, target.window->size()).contains(middle), "Outside its window: " + name.toStdString());
        clickAt(target.window, middle, button, keys);
    }
    void rightClick(const QString& name, QAccessible::Role role = QAccessible::NoRole) { click(name, role, Qt::RightButton); }
    void doubleClickAt(QPoint place) {
        QTest::mouseClick(main, Qt::LeftButton, {}, place);
        QTest::mouseDClick(main, Qt::LeftButton, {}, place);
        wait(100);
    }
    void drag(const std::vector<QPoint>& path, Qt::KeyboardModifiers keys = {}, int rest = 80) {
        QTest::mousePress(main, Qt::LeftButton, keys, path.front());
        for (std::size_t i = 1; i < path.size(); ++i) {
            for (int step = 1; step <= 10; ++step) {
                QTest::mouseMove(main, path[i - 1] + (path[i] - path[i - 1]) * step / 10);
                QCoreApplication::processEvents();
            }
        }
        QTest::mouseRelease(main, Qt::LeftButton, keys, path.back());
        if (rest > 0) wait(rest);
    }
    void wheel(QPoint place, int notches, Qt::KeyboardModifiers keys = {}) {
        QWheelEvent event{place, main->mapToGlobal(place), {}, {0, notches * 120}, Qt::NoButton, keys, Qt::NoScrollPhase, false};
        QCoreApplication::sendEvent(main, &event);
        wait(60);
    }
    void key(Qt::Key key, Qt::KeyboardModifiers keys = {}) {
        QTest::keyClick(keyWindow(), key, keys);
        wait(60);
    }
    void type(const QString& words) {
        for (const QChar letter : words) {
            QKeyEvent press{QEvent::KeyPress, 0, Qt::NoModifier, QString{letter}};
            QKeyEvent release{QEvent::KeyRelease, 0, Qt::NoModifier, QString{letter}};
            QCoreApplication::sendEvent(keyWindow(), &press);
            QCoreApplication::sendEvent(keyWindow(), &release);
        }
        wait(60);
    }
    // `over` looks at the window while the files are still held above it.
    void drop(const QStringList& files, QPoint place, const std::function<void()>& over = {}) {
        QMimeData data;
        QList<QUrl> urls;
        for (const QString& file : files) urls << QUrl::fromLocalFile(file);
        data.setUrls(urls);
        QDragEnterEvent enter{place, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier};
        QCoreApplication::sendEvent(main, &enter);
        QDragMoveEvent move{place, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier};
        QCoreApplication::sendEvent(main, &move);
        wait(50);
        if (over) over();
        QDropEvent event{QPointF{place}, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier};
        QCoreApplication::sendEvent(main, &event);
        wait(100);
    }
    // Windows gives the keyboard back to the window under a closed one; the
    // offscreen platform of the tests has to be asked.
    [[nodiscard]] QQuickWindow* keyWindow() const {
        QQuickWindow* wanted = front();
        if (QGuiApplication::focusWindow() != wanted) {
            wanted->requestActivate();
            until([&] { return QGuiApplication::focusWindow() == wanted; }, "the keyboard", 3000);
        }
        return wanted;
    }

    // ---- the open book
    [[nodiscard]] atlas::app::ReaderViewport* page() const {
        for (auto* view : main->findChildren<atlas::app::ReaderViewport*>()) {
            if (view->isVisible() && view->width() > 0) return view;
        }
        return allPages(main->contentItem());
    }
    [[nodiscard]] atlas::app::AnnotationDocument* comments() const {
        auto* view = page();
        return view ? view->annotations() : nullptr;
    }
    void bookIsOpen() const {
        until([this] {
            auto* view = page();
            return view && view->pageCount() > 0 && !view->loading() && view->property("textReady").toBool() && view->annotations()
                && view->annotations()->editable();
        }, "the open book");
        wait(200);
    }
    // A place on the first page in view, as a part of its width and height, in the window.
    [[nodiscard]] QPoint at(double x, double y) const {
        auto* view = page();
        require(view != nullptr, "A page is open.");
        const QPointF a{view->width() * 0.4, view->height() * 0.4};
        const QPointF b{view->width() * 0.6, view->height() * 0.6};
        const QVariantMap first = view->pasteSpot(a.x(), a.y());
        const QVariantMap second = view->pasteSpot(b.x(), b.y());
        const auto along = [](double from, double to, double fa, double fb, double wanted) { return from + (wanted - fa) * (to - from) / (fb - fa); };
        const QPointF place{along(a.x(), b.x(), first[QStringLiteral("fx")].toDouble(), second[QStringLiteral("fx")].toDouble(), x),
                            along(a.y(), b.y(), first[QStringLiteral("fy")].toDouble(), second[QStringLiteral("fy")].toDouble(), y)};
        require(QRectF{0, 0, view->width(), view->height()}.contains(place), "The place is in view.");
        return view->mapToScene(place).toPoint();
    }

private:
    static atlas::app::ReaderViewport* allPages(QQuickItem* item) {
        if (auto* view = qobject_cast<atlas::app::ReaderViewport*>(item); view && view->isVisible() && view->width() > 0) return view;
        for (QQuickItem* child : item->childItems()) {
            if (!child->isVisible()) continue;
            if (auto* view = allPages(child)) return view;
        }
        return nullptr;
    }
    static void walk(QAccessibleInterface* node, QQuickWindow* window, std::vector<Found>& out, int depth) {
        if (!node || !node->isValid() || depth > 64 || out.size() > 5000) return;
        const auto state = node->state();
        if (state.invisible) return;
        if (depth > 0 && !node->rect().isEmpty()) out.push_back({node->text(QAccessible::Name), node->role(), state, node->rect(), window, node->object(), node->text(QAccessible::Description)});
        for (int i = 0; i < node->childCount(); ++i) walk(node->child(i), window, out, depth + 1);
    }
};

} // namespace atlas::testing
