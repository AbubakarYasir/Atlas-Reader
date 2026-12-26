// The window with Atlas's own title bar, as Windows sees it: its frame, the
// maximise button that offers the snap layouts, and the part it may draw in.

#include "app/platform/WindowFrame.h"

#include <QDeadlineTimer>
#include <QGuiApplication>
#include <QOperatingSystemVersion>
#include <QQuickItem>
#include <QQuickWindow>

#include <iostream>
#include <stdexcept>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {
void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
} // namespace

int main(int argc, char** argv) {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QGuiApplication app{argc, argv};
    try {
        QQuickWindow window;
        window.setFlags(Qt::Window | Qt::FramelessWindowHint | Qt::CustomizeWindowHint | Qt::WindowSystemMenuHint); // as in Main.qml
        window.setGeometry(200, 200, 600, 400);
        QQuickItem button{window.contentItem()};
        button.setPosition({500, 0});
        button.setSize({46, 40});
        window.create(); // not shown: nothing appears on the screen of whoever runs this
        const auto handle = reinterpret_cast<HWND>(window.winId());

        atlas::app::WindowFrame frame;
        frame.setProperty("maximizeButton", QVariant::fromValue(&button));
        frame.attach(&window);
        const auto style = GetWindowLongPtrW(handle, GWL_STYLE);
        const auto canClose = [&] { return (GetMenuState(GetSystemMenu(handle, FALSE), SC_CLOSE, MF_BYCOMMAND) & (MF_GRAYED | MF_DISABLED)) == 0; };
        require(canClose(), "Close can be chosen in the window's menu.");
        require(!window.flags().testFlag(Qt::WindowMinimizeButtonHint), "Qt does not hear of the buttons before the fonts are read.");
        frame.nameButtons();
        require(window.flags().testFlags(Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint) && !window.flags().testFlag(Qt::CustomizeWindowHint) && canClose()
                    && GetWindowLongPtrW(handle, GWL_STYLE) == style, "Then it does, and the window stays as it is.");
        require((style & WS_THICKFRAME) != 0 && (style & WS_CAPTION) == WS_CAPTION && (style & WS_MAXIMIZEBOX) != 0, "Windows can snap and animate the window.");

        RECT outer{};
        RECT client{};
        GetWindowRect(handle, &outer);
        GetClientRect(handle, &client);
        require(outer.right - outer.left == client.right && outer.bottom - outer.top == client.bottom, "The frame takes no room from the page.");
        require(window.geometry() == QRect(200, 200, 600, 400), "The window stays where it was put.");

        // Maximised it reaches past the screen, and may draw as far as the taskbar.
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        GetMonitorInfoW(MonitorFromWindow(handle, MONITOR_DEFAULTTONEAREST), &monitor);
        const RECT room = monitor.rcWork;
        const auto drawn = [&](RECT place) {
            NCCALCSIZE_PARAMS params{};
            params.rgrc[0] = place;
            SendMessageW(handle, WM_NCCALCSIZE, TRUE, reinterpret_cast<LPARAM>(&params));
            return params.rgrc[0];
        };
        SetWindowLongPtrW(handle, GWL_STYLE, style | WS_MAXIMIZE);
        const RECT full = drawn({room.left - 8, room.top - 8, room.right + 8, room.bottom + 8});
        require(full.left >= room.left && full.top >= room.top && full.right <= room.right && full.bottom <= room.bottom && full.right - full.left > 100, "It stays on the screen.");
        const RECT own{room.left + 40, room.top + 40, room.left + 640, room.top + 440};
        const RECT back = drawn(own);
        require(EqualRect(&back, &own) != FALSE, "On its way back to its own size it is drawn at that size.");
        SetWindowLongPtrW(handle, GWL_STYLE, style);

        const auto at = [&](double x, double y) {
            POINT p{static_cast<LONG>(x * window.devicePixelRatio()), static_cast<LONG>(y * window.devicePixelRatio())};
            ClientToScreen(handle, &p);
            return MAKELPARAM(p.x, p.y);
        };
        const auto hit = [&](double x, double y) { return SendMessageW(handle, WM_NCHITTEST, 0, at(x, y)); };
        const bool eleven = QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows11;
        require((hit(520, 20) == HTMAXBUTTON) == eleven, "Windows 11 knows the maximise button.");
        require(hit(480, 20) != HTMAXBUTTON && hit(520, 60) != HTMAXBUTTON, "Only the button.");
        button.setVisible(false);
        require(hit(520, 20) != HTMAXBUTTON, "Not while it is hidden.");
        button.setVisible(true);

        // As the mouse does it: through the queue.
        const auto post = [&](UINT message, WPARAM place, LPARAM where) {
            PostMessageW(handle, message, place, where);
            QCoreApplication::processEvents();
        };
        // The window is not shown, so the commands are counted and go no further.
        struct Commands final : QAbstractNativeEventFilter {
            int count{};
            bool nativeEventFilter(const QByteArray&, void* message, qintptr* result) override {
                const auto* event = static_cast<const MSG*>(message);
                if (event->message != WM_SYSCOMMAND || event->wParam != SC_MAXIMIZE) return false;
                ++count;
                if (result) *result = 0;
                return true;
            }
        } commands;
        app.installNativeEventFilter(&commands);
        const int& clicks = commands.count;
        const auto wait = [] {
            QDeadlineTimer limit{200};
            while (!limit.hasExpired()) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        };
        post(WM_NCMOUSEMOVE, HTMAXBUTTON, at(520, 20));
        require(frame.maximizeHovered() && !frame.maximizePressed(), "The button shows the mouse over it.");
        post(WM_NCMOUSELEAVE, 0, 0); // comes when the snap layouts open, with the mouse still there
        require(frame.maximizeHovered(), "It stays lit.");
        for (QDeadlineTimer limit{3000}; frame.maximizeHovered() && !limit.hasExpired();) wait();
        require(!frame.maximizeHovered(), "It goes out once the mouse is elsewhere, as the real one is here.");
        post(WM_NCLBUTTONDOWN, HTMAXBUTTON, at(520, 20));
        require(frame.maximizePressed() && clicks == 0, "It shows the press.");
        post(WM_NCLBUTTONUP, HTMAXBUTTON, at(520, 20));
        require(clicks == 1 && !frame.maximizePressed(), "A click counts once.");
        post(WM_NCLBUTTONUP, HTMAXBUTTON, at(520, 20));
        require(clicks == 1, "A release alone is no click.");
        post(WM_NCLBUTTONDOWN, HTMAXBUTTON, at(520, 20));
        wait();
        post(WM_NCLBUTTONUP, HTMAXBUTTON, at(520, 20));
        require(clicks == 1, "Leaving the button lets the press go.");
        std::cout << "window frame passed\n";
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
    return 0;
}
