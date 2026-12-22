// AtlasButton must show its whole label at its natural width. A label once took
// its width from the row it was laid out in, and every button in the app
// collapsed to an empty box; screenshots were the only thing that showed it.
#include <QDir>
#include <QFile>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QTemporaryDir>

#include <cmath>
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

// The real button and tokens with a stand-in for the language singleton, which
// otherwise needs the whole application behind it.
void prepareModule(const QDir& dir) {
    const QDir source(QStringLiteral(ATLAS_QML_DIR));
    for (const auto* name : {"AtlasButton.qml", "Theme.qml"})
        require(QFile::copy(source.filePath(QLatin1String(name)), dir.filePath(QLatin1String(name))), "component is copied");
    write(dir.filePath(QStringLiteral("I18n.qml")),
          "pragma Singleton\nimport QtQuick\nQtObject { readonly property string uiFamily: Qt.application.font.family }\n");
    write(dir.filePath(QStringLiteral("qmldir")), "singleton Theme 1.0 Theme.qml\nsingleton I18n 1.0 I18n.qml\nAtlasButton 1.0 AtlasButton.qml\n");
}

std::unique_ptr<QQuickItem> makeButton(QQmlEngine& engine, const QDir& dir, const QByteArray& properties) {
    QQmlComponent component(&engine);
    component.setData("import QtQuick\nimport \".\"\nAtlasButton { " + properties + " }",
                      QUrl::fromLocalFile(dir.filePath(QStringLiteral("Case.qml"))));
    std::unique_ptr<QObject> object(component.create());
    if (!object) throw std::runtime_error("button did not load: " + component.errorString().toStdString());
    auto* item = qobject_cast<QQuickItem*>(object.get());
    require(item != nullptr, "button is an item");
    (void)object.release();
    QCoreApplication::processEvents();
    return std::unique_ptr<QQuickItem>(item);
}

QQuickItem* labelOf(const QQuickItem& button) {
    auto* label = button.findChild<QQuickItem*>(QStringLiteral("buttonLabel"));
    if (!label) { // the content item is a visual child
        auto* content = button.property("contentItem").value<QQuickItem*>();
        require(content != nullptr, "button has content");
        label = content->findChild<QQuickItem*>(QStringLiteral("buttonLabel"));
    }
    require(label != nullptr, "button has a label");
    return label;
}

void requireWholeLabel(const QQuickItem& button, const std::string& what) {
    auto* label = labelOf(button);
    // A row moves its items when a frame is prepared. There is no window here,
    // so ask for that step directly.
    for (auto* item = label->parentItem(); item != nullptr; item = item->parentItem()) item->ensurePolished();
    require(label->implicitWidth() > 0, what + ": label has text");
    require(label->width() + 0.5 >= label->implicitWidth(), what + ": label is cut off");
    require(!label->property("truncated").toBool(), what + ": label is elided");
    const QRectF bounds = label->mapRectToItem(&button, QRectF{0, 0, label->width(), label->height()});
    require(bounds.left() >= 0 && bounds.right() <= button.width() + 0.5, what + ": label spills out of the button");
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

        requireWholeLabel(*makeButton(engine, dir, "text: \"Add folder\""), "plain");
        requireWholeLabel(*makeButton(engine, dir, "text: \"Export\"; iconName: \"arrow_export\""), "with icon");
        requireWholeLabel(*makeButton(engine, dir, "text: \"OK\"; width: 88"), "wider than its label");
        requireWholeLabel(*makeButton(engine, dir, "text: \"\xD9\x85\xD9\x86\xD8\xB3\xD9\x88\xD8\xAE \xDA\xA9\xD8\xB1\xDB\x8C\xDA\xBA\""), "Urdu");

        QImage dot{16, 16, QImage::Format_ARGB32};
        dot.fill(Qt::black);
        require(dot.save(dir.filePath(QStringLiteral("dot.png"))), "icon is written");
        // The icon leads the text: on its left in English, on its right in Arabic and Urdu.
        for (const bool rtl : {false, true}) {
            const auto button = makeButton(engine, dir, QByteArray{"text: \"Save\"; iconName: \"save\"; icon.source: \"dot.png\"; LayoutMirroring.enabled: "}
                                                            + (rtl ? "true" : "false") + "; LayoutMirroring.childrenInherit: true");
            auto* label = labelOf(*button);
            requireWholeLabel(*button, "with its icon");
            const qreal middle = label->mapRectToItem(button.get(), QRectF{0, 0, label->width(), label->height()}).center().x();
            require(rtl ? middle < button->width() / 2 : middle > button->width() / 2, "the icon is on the side reading starts from");
        }

        const auto changed = makeButton(engine, dir, "text: \"OK\"");
        const qreal before = changed->implicitWidth();
        changed->setProperty("text", QStringLiteral("Check again now"));
        QCoreApplication::processEvents();
        require(changed->implicitWidth() > before, "the button grows with its text");
        requireWholeLabel(*changed, "after a language change");

        const auto narrow = makeButton(engine, dir, "text: \"A very long label for a small button\"; width: 80");
        const auto* label = labelOf(*narrow);
        require(label->width() > 0 && label->width() <= 80, "a narrow button elides inside its edges");

        const auto iconOnly = makeButton(engine, dir, "iconName: \"add\"");
        require(std::abs(iconOnly->implicitWidth() - iconOnly->implicitHeight()) < 4, "an icon-only button is square");
    } catch (const std::exception& error) {
        std::cerr << "FAILED: " << error.what() << '\n';
        return 1;
    }
    std::cout << "button layout tests passed\n";
    return 0;
}
