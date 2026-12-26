// The shared menu: rows that do not apply are gone, a separator stands only between two
// groups that have rows, and the arrow keys go from row to row over both. And the messages
// at the bottom of the window: a problem is never lost to the next message.
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQmlComponent>
#include <QQmlEngine>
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

// The real components with a stand-in for the language singleton.
void prepareModule(const QDir& dir) {
    const QDir source(QStringLiteral(ATLAS_QML_DIR));
    QByteArray module = "singleton Theme 1.0 Theme.qml\nsingleton I18n 1.0 I18n.qml\n";
    require(QFile::copy(source.filePath(QStringLiteral("Theme.qml")), dir.filePath(QStringLiteral("Theme.qml"))), "Theme is copied");
    for (const QString name : {QStringLiteral("TipSurface"), QStringLiteral("AtlasScrollBar"), QStringLiteral("AtlasMenu"), QStringLiteral("AtlasMenuItem"), QStringLiteral("AtlasMenuRow"), QStringLiteral("AtlasMenuSeparator"),
                               QStringLiteral("AtlasIconButton"), QStringLiteral("Notices")}) {
        require(QFile::copy(source.filePath(name + QStringLiteral(".qml")), dir.filePath(name + QStringLiteral(".qml"))), "component is copied");
        module += (name + QStringLiteral(" 1.0 ") + name + QStringLiteral(".qml\n")).toUtf8();
    }
    write(dir.filePath(QStringLiteral("I18n.qml")),
          "pragma Singleton\nimport QtQuick\nQtObject { property bool rtl: false; readonly property string uiFamily: Qt.application.font.family; function t(key) { return key } }\n");
    write(dir.filePath(QStringLiteral("qmldir")), module);
}

constexpr auto scene = R"(
import QtQuick
import QtQuick.Controls.Basic
import "."
ApplicationWindow {
    id: root
    width: 600; height: 500; visible: true
    property bool marked: false
    property string ran: ""
    property alias menu: menu
    property var lines: [first, second, third]
    property alias rename: rename
    readonly property var first: menu.itemAt(2)
    AtlasMenu {
        id: menu
        AtlasMenuItem { applies: root.marked; text: "Copy\tCtrl+C"; onTriggered: root.ran = "copy" }
        AtlasMenuSeparator { id: first }
        AtlasMenuItem { iconName: "add"; text: "Add"; onTriggered: root.ran = "add" }
        AtlasMenuItem { applies: root.marked; text: "Mark"; onTriggered: root.ran = "mark" }
        AtlasMenuItem { id: rename; text: "Rename\tF2"; onTriggered: root.ran = "rename" }
        AtlasMenuSeparator { id: second }
        AtlasMenuItem { applies: root.marked; text: "Underline"; onTriggered: root.ran = "underline" }
        AtlasMenuSeparator { id: third }
        AtlasMenuItem { text: "Delete\tDel"; onTriggered: root.ran = "delete" }
    }
}
)";

constexpr auto noticeScene = R"(
import QtQuick
import QtQuick.Controls.Basic
import "."
ApplicationWindow {
    width: 600; height: 500; visible: true
    property alias notices: notices
    property int pressed: 0
    function offer() { notices.say("Folder added", "Undo", () => ++pressed) }
    Notices { id: notices }
}
)";

void checkNotices(QQmlEngine& engine, const QUrl& address) {
    QQmlComponent component(&engine);
    component.setData(noticeScene, address);
    const std::unique_ptr<QObject> object(component.create());
    if (!object) throw std::runtime_error(component.errorString().toStdString());
    auto* notices = object->property("notices").value<QObject*>();
    auto* problem = notices->findChild<QObject*>(QStringLiteral("problemBar"));
    auto* toast = notices->findChild<QObject*>(QStringLiteral("toast"));
    require(problem != nullptr && toast != nullptr, "both messages are there");
    const auto call = [&](const char* name, const QString& text) { QMetaObject::invokeMethod(notices, name, Q_ARG(QVariant, text)); };
    const auto say = [&](const QString& text) {
        QMetaObject::invokeMethod(notices, "say", Q_ARG(QVariant, text), Q_ARG(QVariant, QVariant{}), Q_ARG(QVariant, QVariant{}));
    };
    const auto shows = [](QObject* notice, const QString& text) {
        return QTest::qWaitFor([&] { return notice->property("text").toString() == text && notice->property("visible").toBool() == !text.isEmpty(); });
    };
    call("report", QStringLiteral("The disk is full"));
    say(QStringLiteral("Text copied"));
    require(shows(problem, QStringLiteral("The disk is full")) && shows(toast, QStringLiteral("Text copied")), "A short message leaves the problem.");
    require(toast->property("y").toDouble() + toast->property("height").toDouble() <= problem->property("y").toDouble(), "It stands above it.");
    call("report", QStringLiteral("The file is read-only"));
    call("report", QStringLiteral("The disk is full"));
    require(shows(problem, QStringLiteral("The disk is full")), "The first problem stays in front.");
    QMetaObject::invokeMethod(notices, "closeProblem");
    require(shows(problem, QStringLiteral("The file is read-only")), "The next one comes when it is closed, and the same one only once.");
    call("solved", QStringLiteral("The file is read-only"));
    require(shows(problem, {}) && !notices->property("problemShown").toBool(), "What was put right goes by itself.");
    notices->setProperty("busyText", QStringLiteral("Saving"));
    require(shows(toast, QStringLiteral("Text copied")), "The short message is read first,");
    require(QTest::qWaitFor([&] { return toast->property("text").toString() == QStringLiteral("Saving"); }, 4000), "then what is still going on.");
    QTest::qWait(3000);
    require(shows(toast, QStringLiteral("Saving")), "A long save does not go quiet.");
    notices->setProperty("busyText", QString{});
    require(shows(toast, {}), "It ends with the work.");
    QMetaObject::invokeMethod(object.get(), "offer");
    require(shows(toast, QStringLiteral("Folder added")), "A message with a button.");
    auto* button = toast->property("actionButton").value<QObject*>();
    require(button != nullptr && button->property("visible").toBool() && button->property("text").toString() == QStringLiteral("Undo"), "Its button is there.");
    QMetaObject::invokeMethod(button, "clicked");
    require(object->property("pressed").toInt() == 1 && shows(toast, {}), "It does its work once, and the message goes.");
}

QString current(QObject* menu) {
    auto* item = qvariant_cast<QQuickItem*>(menu->property("currentItem"));
    if (item == nullptr) {
        const int index = menu->property("currentIndex").toInt();
        if (index < 0) return {};
        QMetaObject::invokeMethod(menu, "itemAt", Q_RETURN_ARG(QQuickItem*, item), Q_ARG(int, index));
    }
    return item != nullptr ? item->property("label").toString() : QString{};
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication app(argc, argv);
    try {
        QTemporaryDir temporary;
        require(temporary.isValid(), "temporary folder");
        const QDir dir(temporary.path());
        prepareModule(dir);
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(scene, QUrl::fromLocalFile(dir.filePath(QStringLiteral("Case.qml"))));
        const std::unique_ptr<QObject> object(component.create());
        if (!object) throw std::runtime_error(component.errorString().toStdString());
        auto* window = qobject_cast<QQuickWindow*>(object.get());
        require(window != nullptr, "the scene is a window");
        window->requestActivate();
        require(QTest::qWaitForWindowActive(window), "the window is active");
        auto* menu = object->property("menu").value<QObject*>();

        const auto shown = [&](int line) {
            return object->property("lines").toList().at(line).value<QObject*>()->property("needed").toBool();
        };
        const auto open = [&](bool marked) {
            object->setProperty("marked", marked);
            QMetaObject::invokeMethod(menu, "popup");
            require(QTest::qWaitFor([&] { return menu->property("opened").toBool(); }), "the menu opens");
        };
        const auto close = [&] {
            QMetaObject::invokeMethod(menu, "close");
            require(QTest::qWaitFor([&] { return !menu->property("visible").toBool(); }), "the menu closes");
        };
        const auto press = [&](Qt::Key key) { QTest::keyClick(window, key); };

        open(false);
        require(!shown(0), "No separator above the first row.");
        require(!shown(1) && shown(2), "One separator where a whole group is missing.");
        press(Qt::Key_Down);
        require(current(menu) == QStringLiteral("Add"), "Down starts at the first row that applies: " + current(menu).toStdString());
        press(Qt::Key_Down);
        require(current(menu) == QStringLiteral("Rename"), "Down passes over what does not apply: " + current(menu).toStdString());
        press(Qt::Key_Down);
        require(current(menu) == QStringLiteral("Delete"), "Down passes over separators: " + current(menu).toStdString());
        press(Qt::Key_Down);
        require(current(menu) == QStringLiteral("Add"), "Down goes round to the top: " + current(menu).toStdString());
        press(Qt::Key_Up);
        require(current(menu) == QStringLiteral("Delete"), "Up goes round to the bottom: " + current(menu).toStdString());
        press(Qt::Key_Home);
        require(current(menu) == QStringLiteral("Add"), "Home goes to the first row: " + current(menu).toStdString());
        press(Qt::Key_End);
        require(current(menu) == QStringLiteral("Delete"), "End goes to the last row: " + current(menu).toStdString());
        press(Qt::Key_Return);
        require(QTest::qWaitFor([&] { return object->property("ran").toString() == QStringLiteral("delete"); }), "Enter runs the row.");
        require(QTest::qWaitFor([&] { return !menu->property("visible").toBool(); }), "Running a row closes the menu.");

        open(false);
        press(Qt::Key_Up);
        require(current(menu) == QStringLiteral("Delete"), "Up in a menu just opened starts at the bottom: " + current(menu).toStdString());
        const double narrow = menu->property("height").toDouble();
        press(Qt::Key_Escape);
        require(QTest::qWaitFor([&] { return !menu->property("visible").toBool(); }), "Esc closes the menu.");

        open(true);
        require(shown(0) && shown(1) && shown(2), "Every group has rows now.");
        require(menu->property("height").toDouble() > narrow + 60, "The menu grows with its rows.");
        const auto room = [&] { return object->property("first").value<QObject*>()->property("rightPadding").toInt(); };
        const int usual = room();
        const double wide = menu->property("width").toDouble();
        close();
        window->setHeight(110);
        open(true);
        require(QTest::qWaitFor([&] { return room() >= usual + 12; }), "The scroll bar of a long menu does not lie over the keys: " + std::to_string(room()));
        require(menu->property("width").toDouble() >= wide, "The keys keep their place.");
        close();
        checkNotices(engine, QUrl::fromLocalFile(dir.filePath(QStringLiteral("Notice.qml"))));
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
    std::cout << "menu tests passed\n";
    return 0;
}
