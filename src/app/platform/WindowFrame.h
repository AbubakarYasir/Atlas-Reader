#pragma once

// Atlas draws its own title bar. This gives the window back what Windows does for
// any other window: its shadow and round corners, the minimise and maximise
// movements, snapping, the snap layouts over the maximise button, and the window menu.

#include <QAbstractNativeEventFilter>
#include <QColor>
#include <QObject>
#include <QPointer>
#include <QQuickItem>
#include <QRect>
#include <QTimer>
#include <QWindow>

namespace atlas::app {

class WindowFrame final : public QObject, private QAbstractNativeEventFilter {
    Q_OBJECT
    // The button drawn in the title bar. Windows 11 takes the mouse over it, so its
    // hover and press come from here.
    Q_PROPERTY(QQuickItem* maximizeButton MEMBER maximizeButton_ NOTIFY buttonChanged)
    Q_PROPERTY(bool maximizeHovered READ maximizeHovered NOTIFY buttonChanged)
    Q_PROPERTY(bool maximizePressed READ maximizePressed NOTIFY buttonChanged)
    // True when Windows draws the line round the window.
    Q_PROPERTY(bool drawsBorder READ drawsBorder NOTIFY attached)
    Q_PROPERTY(QColor borderColor READ borderColor WRITE setBorderColor NOTIFY borderColorChanged)

public:
    explicit WindowFrame(QObject* parent = nullptr);
    ~WindowFrame() override;

    // For a window without a system frame; does nothing outside Windows. normalPlace is
    // where a window that opens maximised goes when it is restored.
    void attach(QWindow* window, const QRect& normalPlace = {});
    // Tells Qt that the window has its three buttons: for Alt+Space, screen readers and voice
    // control. Only once the fonts are read, see the flags in Main.qml.
    void nameButtons();

    [[nodiscard]] bool maximizeHovered() const { return hovered_; }
    [[nodiscard]] bool maximizePressed() const { return pressed_; }
    [[nodiscard]] bool drawsBorder() const { return drawsBorder_; }
    [[nodiscard]] QColor borderColor() const { return borderColor_; }
    void setBorderColor(const QColor& color);

    // As a click on the button of a system frame, with its movement on the screen.
    Q_INVOKABLE void toggleMaximized();
    // The window menu (Restore, Move, Size, Minimise, Maximise, Close) at the mouse.
    Q_INVOKABLE void showSystemMenu(bool atPicture = false); // under the title bar's picture, or at the mouse

public:
    // A press that became something else (press and hold): the item forgets it, so letting go is no click.
    Q_INVOKABLE static void letGo(QQuickItem* item) {
        if (!item) return;
        item->ungrabMouse();
        item->ungrabTouchPoints();
    }

signals:
    void attached();
    void buttonChanged();
    void borderColorChanged();

private:
    bool nativeEventFilter(const QByteArray& type, void* message, qintptr* result) override;
    void setButton(bool hovered, bool pressed);
    [[nodiscard]] bool overButton(QPoint onScreen) const; // in the pixels of the screen
    [[nodiscard]] bool mouseOverButton() const;
    void applyBorderColor() const;

    QPointer<QWindow> window_;
    WId id_{};
    QPointer<QQuickItem> maximizeButton_;
    QColor borderColor_;
    QTimer watch_; // while the button is lit
    bool hovered_{};
    bool pressed_{};
    bool drawsBorder_{};
};

} // namespace atlas::app
