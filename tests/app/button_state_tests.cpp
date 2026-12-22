// A button that shows a state of Atlas (the tool in use, an open panel) keeps its mark
// when it is clicked again, answers to Enter as to Space, and leaves the keyboard where it was.
// Also the scroll bar, the edge of a panel, and the keys that go far in a grid.
#include <cmath>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlPropertyMap>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QTest>

#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

namespace {

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void write(const QString& path, const QByteArray& content) {
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(content) == content.size(), "test file is written");
}

void prepareModule(const QDir& dir) {
    const QDir source(QStringLiteral(ATLAS_QML_DIR));
    QByteArray module = "singleton I18n 1.0 I18n.qml\nsingleton Theme 1.0 Theme.qml\nsingleton AppState 1.0 AppState.qml\n";
    for (const QString name : {QStringLiteral("Theme.qml"), QStringLiteral("AppState.qml")})
        require(QFile::copy(source.filePath(name), dir.filePath(name)), "a singleton is copied");
    for (const QString name : {QStringLiteral("PanelSplitter"), QStringLiteral("ReadingRuler"), QStringLiteral("MenuCaret"), QStringLiteral("AtlasIconButton"), QStringLiteral("RibbonButton"), QStringLiteral("RibbonSmallButton"), QStringLiteral("PagePinch"), QStringLiteral("AtlasScrollBar"), QStringLiteral("RibbonStrip"), QStringLiteral("AtlasToolTip"), QStringLiteral("TipSurface"), QStringLiteral("SharedTip"), QStringLiteral("ZoomBox")}) {
        require(QFile::copy(source.filePath(name + QStringLiteral(".qml")), dir.filePath(name + QStringLiteral(".qml"))), "component is copied");
        module += (name + QStringLiteral(" 1.0 ") + name + QStringLiteral(".qml\n")).toUtf8();
    }
    write(dir.filePath(QStringLiteral("I18n.qml")),
          "pragma Singleton\nimport QtQuick\nQtObject { property bool rtl: false; readonly property string uiFamily: Qt.application.font.family; function t(key) { return key } function number(text) { return parseFloat(text) } }\n");
    write(dir.filePath(QStringLiteral("qmldir")), module);
}

constexpr auto scene = R"(
import QtQuick
import QtQuick.Controls.Basic
import "."
ApplicationWindow {
    id: root
    width: 800; height: 300; visible: true
    property string tool: "hand"
    property int clicks: 0
    property var buttons: [icon, large, small]
    property alias page: page
    property alias paper: paper
    property alias list: list
    property alias bar: bar
    property alias strip: strip
    property alias last: last
    property int told: 0
    property int runs: 0
    property alias grid: grid
    property alias edge: edge
    property alias ruler: ruler
    property alias tips: tips
    property alias zoomBox: zoomBox
    property int lists: 0
    SharedTip { id: tips }
    Row {
        TextInput { id: page; width: 100; height: 40; focus: true }
        AtlasIconButton { id: icon; text: "Hand"; choice: true; on: root.tool === "hand"; onClicked: { root.tool = "hand"; ++root.clicks } }
        RibbonButton { id: large; text: "Hand"; choice: true; on: root.tool === "hand"; onClicked: { root.tool = "hand"; ++root.clicks } }
        Item {
            id: paper
            property real zoom: 1
            function pinch(factor, x, y, dx, dy) { zoom *= factor }
            width: 200; height: 200
            PagePinch { view: paper }
            ReadingRuler { id: ruler; anchors.fill: parent; view: paper }
        }
        Flickable {
            id: list
            width: 60; height: 200; contentHeight: 2000
            ScrollBar.vertical: AtlasScrollBar { id: bar }
        }
        GridView {
            id: grid
            width: 100; height: 100; cellWidth: 100 / 3; cellHeight: 25; model: 100
            keyNavigationEnabled: true
            delegate: Item {}
            Keys.onPressed: (event) => AppState.listKey(grid, event)
        }
        PanelSplitter {
            id: edge
            height: 200
            onToggled: open = !open
            onMoved: (width) => panelWidth = width
        }
        RibbonSmallButton { id: small; text: "Hand"; choice: true; on: root.tool === "hand"; onClicked: { root.tool = "hand"; ++root.clicks } }
    }
    ZoomBox {
        id: zoomBox
        x: 400; y: 230; height: 24
        onListRequested: ++root.lists
        view: zoomed
    }
    Item {
        id: zoomed
        property real zoom: 1.2
        function zoomStep(by) { zoom += by * 0.25 }
    }
    Item {
        y: 220; width: 200; height: 70
        function commandRun() { ++root.told }
        RibbonStrip {
            id: strip
            anchors.fill: parent
            Row { height: 70; Repeater { model: 5; RibbonButton { required property int index; width: 80; text: "Tool " + index } }
                  RibbonButton { id: last; width: 80; text: "Zoom"; split: true; onRun: ++root.runs } }
            Row { visible: false; height: 70; RibbonButton { text: "Short" } }
        }
    }
}
)";

} // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    try {
        QTemporaryDir temporary;
        require(temporary.isValid(), "temporary folder");
        const QDir dir(temporary.path());
        prepareModule(dir);
        QQmlEngine engine;
        QQmlPropertyMap accessibility;
        accessibility.insert(QStringLiteral("keyboardInUse"), true);
        engine.rootContext()->setContextProperty(QStringLiteral("atlasAccessibility"), &accessibility);
        QQmlComponent component(&engine);
        component.setData(scene, QUrl::fromLocalFile(dir.filePath(QStringLiteral("Case.qml"))));
        const std::unique_ptr<QObject> object(component.create());
        if (!object) throw std::runtime_error(component.errorString().toStdString());
        auto* window = qobject_cast<QQuickWindow*>(object.get());
        require(window != nullptr, "the scene is a window");
        window->requestActivate();
        require(QTest::qWaitForWindowActive(window), "the window is active");
        auto* page = object->property("page").value<QQuickItem*>();

        int clicks = 0;
        for (const QVariant& entry : object->property("buttons").toList()) {
            auto* button = entry.value<QQuickItem*>();
            const std::string name = button->metaObject()->className();
            const QPoint centre = button->mapToScene({button->width() / 2, button->height() / 2}).toPoint();
            page->forceActiveFocus();
            for (int i = 0; i < 2; ++i) {
                QTest::mouseClick(window, Qt::LeftButton, {}, centre);
                require(object->property("clicks").toInt() == ++clicks, name + ": a click runs it.");
                require(button->property("on").toBool(), name + ": the tool in use keeps its mark.");
            }
            require(page->hasActiveFocus(), name + ": a click leaves the keyboard on the page.");
            object->setProperty("tool", QStringLiteral("select"));
            require(!button->property("on").toBool(), name + ": another tool takes the mark away.");
            button->forceActiveFocus(Qt::TabFocusReason);
            for (const Qt::Key key : {Qt::Key_Return, Qt::Key_Enter, Qt::Key_Space}) {
                QTest::keyClick(window, key);
                require(object->property("clicks").toInt() == ++clicks, name + ": the keyboard presses it once.");
            }
        }
        // The tip of an icon button says its name: words on the paper, not an empty box.
        auto* icon = object->property("buttons").toList().constFirst().value<QQuickItem*>();
        auto* tip = object->property("tips").value<QQuickItem*>()->property("tip").value<QObject*>();
        page->forceActiveFocus();
        icon->forceActiveFocus(Qt::TabFocusReason);
        require(QTest::qWaitFor([&] { return tip->property("opened").toBool(); }, 3000), "The tip opens.");
        QTest::qWait(300);
        const auto dark = [&] {
            auto* words = tip->property("contentItem").value<QQuickItem*>();
            const QImage picture = window->grabWindow();
            const double scale = picture.width() / static_cast<double>(window->width());
            auto* box = tip->property("background").value<QQuickItem*>();
            const QRect place = words->mapRectToScene({0, 0, words->width(), words->height()}).toRect();
            require(box->mapRectToScene({0, 0, box->width(), box->height()}).toRect().contains(place), "The words are inside their box.");
            int count = 0;
            for (int y = place.top(); y < place.bottom(); ++y)
                for (int x = place.left(); x < place.right(); ++x) count += qGray(picture.pixel(QPoint(x, y) * scale)) < 110;
            return count;
        };
        const int drawn = dark();
        require(drawn > 15, "The words of the tip are drawn: " + std::to_string(drawn));
        QTest::keyClick(window, Qt::Key_Return);
        require(QTest::qWaitFor([&] { return !tip->property("visible").toBool(); }, 1000), "Pressing the button puts its tip away.");
        QTest::qWait(900);
        require(!tip->property("visible").toBool(), "It stays away.");
        page->forceActiveFocus();
        icon->forceActiveFocus(Qt::TabFocusReason);
        require(QTest::qWaitFor([&] { return tip->property("opened").toBool(); }, 3000), "It comes again with the keyboard.");
        page->forceActiveFocus();

        // The zoom of the status bar is typed where it stands.
        auto* box = object->property("zoomBox").value<QQuickItem*>();
        auto* reader = box->property("view").value<QQuickItem*>();
        const auto typed = [&](const QString& text) {
            QTest::mouseClick(window, Qt::LeftButton, {}, box->mapToScene({20, 12}).toPoint());
            auto* field = window->activeFocusItem();
            require(field != nullptr && field->property("text").toString() == QStringLiteral("%1%").arg(qRound(reader->property("zoom").toDouble() * 100)), "The box shows the zoom.");
            require(field->property("selectedText") == field->property("text"), "A click chooses the number, so typing replaces it.");
            for (const QChar& c : text) QTest::keyClick(window, c.toLatin1());
            QTest::keyClick(window, Qt::Key_Return);
            return reader->property("zoom").toDouble();
        };
        require(std::abs(typed(QStringLiteral("150")) - 1.5) < 1e-9 && reader->hasActiveFocus(), "A number and Enter: the zoom, and back to the page.");
        require(std::abs(typed(QStringLiteral("62.5%")) - 0.625) < 1e-9, "With its sign and a fraction.");
        require(std::abs(typed(QStringLiteral("abc")) - 0.625) < 1e-9 && !reader->hasActiveFocus(), "No number changes nothing.");
        QTest::keyClick(window, Qt::Key_Up);
        require(std::abs(reader->property("zoom").toDouble() - 0.875) < 1e-9, "Up goes a step in.");
        QTest::keyClick(window, Qt::Key_Down, Qt::AltModifier);
        QTest::mouseClick(window, Qt::LeftButton, {}, box->mapToScene({box->width() - 8, 12}).toPoint());
        require(object->property("lists").toInt() == 2, "Alt+Down and the arrow open the list.");
        page->forceActiveFocus();

        // The strip of the reading ruler follows the pointer and stays on the page.
        auto* ruler = object->property("ruler").value<QQuickItem*>();
        const auto stripAt = [&](int y) {
            QTest::mouseMove(window, ruler->mapToScene({50.0, static_cast<double>(y)}).toPoint());
            QTest::qWait(50);
            return ruler->property("stripTop").toDouble();
        };
        require(stripAt(60) == 36 && stripAt(120) == 96, "The strip is under the pointer.");
        require(stripAt(3) == 0 && stripAt(198) == 200 - 48, "It ends where the page ends.");

        // Two fingers going apart on the page zoom it.
        auto* paper = object->property("paper").value<QQuickItem*>();
        const std::unique_ptr<QPointingDevice> screen{QTest::createTouchDevice()};
        const QPoint middle = paper->mapToScene({100, 100}).toPoint();
        QTest::touchEvent(window, screen.get()).press(0, middle - QPoint{20, 0}, window).press(1, middle + QPoint{20, 0}, window);
        for (int out = 25; out <= 80; out += 5) {
            QTest::touchEvent(window, screen.get()).move(0, middle - QPoint{out, 0}, window).move(1, middle + QPoint{out, 0}, window);
            QTest::qWait(16); // as fingers do; moves inside one frame become a single one
        }
        QTest::touchEvent(window, screen.get()).release(0, middle - QPoint{80, 0}, window).release(1, middle + QPoint{80, 0}, window);
        require(paper->property("zoom").toDouble() > 1.5, "Two fingers zoom the page.");

        // A press beside the thumb goes one screen, with Shift straight to that place.
        auto* list = object->property("list").value<QQuickItem*>();
        auto* bar = object->property("bar").value<QQuickItem*>();
        const auto beside = [&](double part) { return bar->mapToScene({bar->width() / 2, bar->height() * part}).toPoint(); };
        const auto at = [&] { return list->property("contentY").toDouble(); };
        QTest::mouseClick(window, Qt::LeftButton, {}, beside(0.9));
        require(std::abs(at() - 200) < 2, "One screen down: " + std::to_string(at()));
        QTest::mouseClick(window, Qt::LeftButton, {}, beside(0.9));
        QTest::mouseClick(window, Qt::LeftButton, {}, beside(0.02));
        require(std::abs(at() - 200) < 2, "Down again and one screen up: " + std::to_string(at()));
        QTest::mousePress(window, Qt::LeftButton, {}, beside(0.95));
        QTest::qWait(1500);
        QTest::mouseRelease(window, Qt::LeftButton, {}, beside(0.95));
        require(at() > 1500 && at() < 1801, "Held, it goes on until the thumb is there: " + std::to_string(at()));
        QTest::mouseClick(window, Qt::LeftButton, Qt::ShiftModifier, beside(0.5));
        require(std::abs(at() - 900) < 60, "With Shift it goes straight there: " + std::to_string(at()));

        // A row of commands wider than the window: arrows at the edges, and the keyboard brings its button into view.
        auto* strip = object->property("strip").value<QQuickItem*>();
        auto* last = object->property("last").value<QQuickItem*>();
        auto* right = strip->findChild<QQuickItem*>(QStringLiteral("ribbonRight"));
        auto* left = strip->findChild<QQuickItem*>(QStringLiteral("ribbonLeft"));
        require(left && right && right->isVisible() && !left->isVisible(), "More to the right only.");
        last->forceActiveFocus(Qt::TabFocusReason);
        const double lastAt = last->mapToItem(strip, {0, 0}).x();
        require(lastAt >= 0 && lastAt + last->width() <= strip->width() + 0.5, "The button with the keyboard is in view: " + std::to_string(lastAt));
        require(QTest::qWaitFor([&] { return left->isVisible() && !right->isVisible(); }), "More to the left only.");
        QTest::keyClick(window, Qt::Key_Return);
        require(object->property("runs").toInt() == 1 && object->property("told").toInt() == 1, "Its command runs once, and the bar is told once.");
        QTest::mouseClick(window, Qt::LeftButton, {}, left->mapToScene({left->width() / 2, 30}).toPoint());
        QTest::mouseClick(window, Qt::LeftButton, {}, left->mapToScene({left->width() / 2, 30}).toPoint());
        require(QTest::qWaitFor([&] { return right->isVisible(); }), "The arrow goes back.");
        require(object->property("told").toInt() == 1, "An arrow is no command.");
        strip->setProperty("current", 1);
        require(!right->isVisible() && !left->isVisible(), "A row that fits has no arrows.");
        // Three books in a row, four rows on the screen.
        auto* grid = object->property("grid").value<QQuickItem*>();
        grid->forceActiveFocus();
        const auto goes = [&](Qt::Key key, int to) {
            QTest::keyClick(window, key);
            const int now = grid->property("currentIndex").toInt();
            require(now == to, "Key " + std::to_string(key) + " goes to " + std::to_string(to) + ", not " + std::to_string(now));
        };
        goes(Qt::Key_Home, 0);
        goes(Qt::Key_PageDown, 12);
        goes(Qt::Key_Right, 13);
        goes(Qt::Key_PageDown, 25);
        goes(Qt::Key_PageUp, 13);
        goes(Qt::Key_End, 99);
        goes(Qt::Key_PageDown, 99);
        goes(Qt::Key_Home, 0);
        goes(Qt::Key_PageUp, 0);

        // The arrow on the edge of a panel hides it and brings it back; hidden, the edge has no width to change.
        auto* edge = object->property("edge").value<QQuickItem*>();
        const QPoint arrow = edge->mapToScene({edge->width() / 2, edge->height() / 2}).toPoint();
        const int width = edge->property("panelWidth").toInt();
        edge->forceActiveFocus();
        QTest::keyClick(window, Qt::Key_Right);
        require(edge->property("panelWidth").toInt() == width + 16, "The arrow keys make the panel wider.");
        QTest::mouseClick(window, Qt::LeftButton, {}, arrow);
        require(!edge->property("open").toBool(), "A click on the arrow hides the panel.");
        QTest::mousePress(window, Qt::LeftButton, {}, arrow + QPoint{0, 80});
        for (int x = 5; x <= 60; x += 5) QTest::mouseMove(window, arrow + QPoint{x, 80});
        QTest::mouseRelease(window, Qt::LeftButton, {}, arrow + QPoint{60, 80});
        require(edge->property("panelWidth").toInt() == width + 16, "A hidden panel is not dragged.");
        QTest::mouseClick(window, Qt::LeftButton, {}, arrow);
        require(edge->property("open").toBool(), "Another click brings it back.");

        std::cout << "Button state tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
