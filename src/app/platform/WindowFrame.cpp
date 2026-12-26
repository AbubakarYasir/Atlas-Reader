#include "app/platform/WindowFrame.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QOperatingSystemVersion>
#include <QScreen>

#include <private/qwindow_p.h>

#include <cstdlib>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#endif

namespace atlas::app {
namespace {

bool isWindows11() { return QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows11; }

#ifdef Q_OS_WIN
// A maximised window reaches past the screen by the width of its frame. The part we
// draw ends where the taskbar begins, and leaves a line for one that hides itself.
// The place asks for the screen: a window on its way to another one still belongs to the first.
void keepOnScreen(RECT& client) {
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (GetMonitorInfoW(MonitorFromRect(&client, MONITOR_DEFAULTTONEAREST), &monitor) == FALSE) return;
    // While Windows restores the window it still calls it maximised: the place tells.
    const RECT& room = monitor.rcWork;
    if (client.left > room.left || client.top > room.top || client.right < room.right || client.bottom < room.bottom) return;
    client = room;
    if (EqualRect(&monitor.rcWork, &monitor.rcMonitor) == FALSE) return;
    for (const UINT edge : {ABE_BOTTOM, ABE_TOP, ABE_LEFT, ABE_RIGHT}) {
        APPBARDATA bar{};
        bar.cbSize = sizeof(bar);
        bar.uEdge = edge;
        bar.rc = monitor.rcMonitor;
        if (SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &bar) == 0) continue;
        if (edge == ABE_BOTTOM) --client.bottom;
        else if (edge == ABE_TOP) ++client.top;
        else if (edge == ABE_LEFT) ++client.left;
        else --client.right;
    }
}
#endif

} // namespace

WindowFrame::WindowFrame(QObject* parent) : QObject{parent} {
    // Windows also says the mouse has left while it is still there, so its place decides.
    watch_.setInterval(50);
    connect(&watch_, &QTimer::timeout, this, [this] {
        if (!mouseOverButton()) setButton(false, false);
    });
    if (auto* app = QCoreApplication::instance()) app->installNativeEventFilter(this);
}

WindowFrame::~WindowFrame() {
    if (auto* app = QCoreApplication::instance()) app->removeNativeEventFilter(this);
}

void WindowFrame::attach([[maybe_unused]] QWindow* window, [[maybe_unused]] const QRect& normalPlace) {
#ifdef Q_OS_WIN
    if (!window || QGuiApplication::platformName() != QLatin1String("windows")) return;
    window_ = window;
    id_ = window->winId();
    const auto handle = reinterpret_cast<HWND>(id_);
    SetWindowLongPtrW(handle, GWL_STYLE,
                      GetWindowLongPtrW(handle, GWL_STYLE) | WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    const MARGINS shadow{0, 0, 1, 0};
    DwmExtendFrameIntoClientArea(handle, &shadow);
    SetWindowPos(handle, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
    // A window that opens maximised has no size to go back to until it is told.
    WINDOWPLACEMENT placement{};
    placement.length = sizeof(placement);
    if (IsZoomed(handle) != FALSE && !normalPlace.isEmpty() && window->screen() && GetWindowPlacement(handle, &placement) != FALSE) {
        const QPoint corner = window->screen()->geometry().topLeft();
        const QPoint work = window->screen()->availableGeometry().topLeft() - corner; // the placement counts from there
        const double scale = window->devicePixelRatio();
        const QPoint from = ((normalPlace.topLeft() - corner - work) * scale) + corner;
        const QSize size = normalPlace.size() * scale;
        placement.rcNormalPosition = {from.x(), from.y(), from.x() + size.width(), from.y() + size.height()};
        SetWindowPlacement(handle, &placement);
    }
    EnableMenuItem(GetSystemMenu(handle, FALSE), SC_CLOSE, MF_BYCOMMAND | MF_ENABLED); // Qt greys it for a window without named buttons
    drawsBorder_ = isWindows11();
    applyBorderColor();
    emit attached();
#endif
}

// Through setFlags() Qt would give the window its own frame styles again.
void WindowFrame::nameButtons() {
    if (!window_) return;
    auto& flags = QWindowPrivate::get(window_)->windowFlags;
    flags.setFlag(Qt::CustomizeWindowHint, false);
    flags |= Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint;
}

void WindowFrame::setBorderColor(const QColor& color) {
    if (color == borderColor_) return;
    borderColor_ = color;
    applyBorderColor();
    emit borderColorChanged();
}

void WindowFrame::applyBorderColor() const {
#ifdef Q_OS_WIN
    if (!drawsBorder_ || !window_ || !borderColor_.isValid()) return;
    const COLORREF color = RGB(borderColor_.red(), borderColor_.green(), borderColor_.blue());
    DwmSetWindowAttribute(reinterpret_cast<HWND>(id_), DWMWA_BORDER_COLOR, &color, sizeof(color));
#endif
}

bool WindowFrame::overButton([[maybe_unused]] QPoint onScreen) const {
#ifdef Q_OS_WIN
    if (!window_ || !maximizeButton_ || !maximizeButton_->isVisible()) return false;
    POINT at{onScreen.x(), onScreen.y()};
    ScreenToClient(reinterpret_cast<HWND>(id_), &at);
    return maximizeButton_->contains(maximizeButton_->mapFromScene(QPointF(at.x, at.y) / window_->devicePixelRatio()));
#else
    return false;
#endif
}

bool WindowFrame::mouseOverButton() const {
#ifdef Q_OS_WIN
    POINT mouse{};
    return GetCursorPos(&mouse) != FALSE && overButton({mouse.x, mouse.y});
#else
    return false;
#endif
}

void WindowFrame::setButton(bool hovered, bool pressed) {
    if (hovered) watch_.start();
    else watch_.stop();
    if (hovered == hovered_ && pressed == pressed_) return;
    hovered_ = hovered;
    pressed_ = pressed;
    emit buttonChanged();
}

void WindowFrame::toggleMaximized() {
    if (!window_) return;
#ifdef Q_OS_WIN
    const auto handle = reinterpret_cast<HWND>(id_);
    PostMessageW(handle, WM_SYSCOMMAND, IsZoomed(handle) != FALSE ? SC_RESTORE : SC_MAXIMIZE, 0);
#endif
}

void WindowFrame::showSystemMenu([[maybe_unused]] bool atPicture) {
#ifdef Q_OS_WIN
    if (!window_) return;
    const auto handle = reinterpret_cast<HWND>(id_);
    const HMENU menu = GetSystemMenu(handle, FALSE);
    if (!menu) return;
    const bool maximized = IsZoomed(handle) != FALSE;
    const auto allow = [menu](UINT item, bool on) { EnableMenuItem(menu, item, MF_BYCOMMAND | (on ? MF_ENABLED : MF_GRAYED)); };
    allow(SC_RESTORE, maximized);
    allow(SC_MOVE, !maximized);
    allow(SC_SIZE, !maximized);
    allow(SC_MINIMIZE, true);
    allow(SC_MAXIMIZE, !maximized);
    allow(SC_CLOSE, true);
    SetMenuDefaultItem(menu, maximized ? SC_RESTORE : SC_MAXIMIZE, FALSE);
    POINT at{};
    GetCursorPos(&at);
    const POINT click = at;
    const bool mirrored = QGuiApplication::isRightToLeft();
    if (atPicture) {
        RECT inside{};
        GetClientRect(handle, &inside);
        at = {mirrored ? inside.right : 0, static_cast<LONG>(48 * window_->devicePixelRatio())};
        ClientToScreen(handle, &at);
    }
    const UINT flags = TPM_RETURNCMD | TPM_RIGHTBUTTON | (mirrored ? TPM_LAYOUTRTL | TPM_RIGHTALIGN : 0U);
    const auto opened = GetTickCount64();
    const auto command = TrackPopupMenu(menu, flags, at.x, at.y, 0, handle, nullptr);
    POINT now{};
    GetCursorPos(&now);
    if (atPicture && command == 0 && GetTickCount64() - opened <= GetDoubleClickTime() && (GetAsyncKeyState(VK_LBUTTON) & 0x8001) != 0
        && std::abs(now.x - click.x) <= GetSystemMetrics(SM_CXDOUBLECLK) && std::abs(now.y - click.y) <= GetSystemMetrics(SM_CYDOUBLECLK)) {
        PostMessageW(handle, WM_CLOSE, 0, 0); // the second click of a double click shut the menu
        return;
    }
    if (command != 0) PostMessageW(handle, WM_SYSCOMMAND, static_cast<WPARAM>(command), MAKELPARAM(at.x, at.y));
#endif
}

bool WindowFrame::nativeEventFilter([[maybe_unused]] const QByteArray& type, [[maybe_unused]] void* message, [[maybe_unused]] qintptr* result) {
#ifdef Q_OS_WIN
    const auto* event = static_cast<const MSG*>(message);
    if (!window_ || event->hwnd != reinterpret_cast<HWND>(id_)) return false;
    const auto style = GetWindowLongPtrW(event->hwnd, GWL_STYLE);
    if ((style & WS_THICKFRAME) == 0) return false; // Full Screen has no frame at all
    // Mouse messages come straight from the queue: Qt gives no place for a result there.
    const auto answer = [result](qintptr value) {
        if (result) *result = value;
        return true;
    };
    switch (event->message) {
    case WM_NCCALCSIZE: // all of the window is ours to draw
        if (event->wParam == FALSE) return false;
        if (IsZoomed(event->hwnd) != FALSE) keepOnScreen(reinterpret_cast<NCCALCSIZE_PARAMS*>(event->lParam)->rgrc[0]);
        return answer(0);
    case WM_NCHITTEST:
        if (!isWindows11() || !overButton({GET_X_LPARAM(event->lParam), GET_Y_LPARAM(event->lParam)})) return false;
        return answer(HTMAXBUTTON);
    case WM_NCMOUSEMOVE:
        if (event->wParam == HTMAXBUTTON) setButton(true, pressed_);
        return false;
    case WM_MOUSELEAVE: // all we hear when the snap layouts open: they lay a window over the button
        if (isWindows11() && mouseOverButton()) setButton(true, pressed_);
        return false;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK: // left to Windows, it would draw its own old button
        if (event->wParam != HTMAXBUTTON) return false;
        setButton(true, true);
        return answer(0);
    case WM_NCLBUTTONUP: {
        if (event->wParam != HTMAXBUTTON) return false;
        const bool click = pressed_;
        setButton(true, false);
        if (click) toggleMaximized();
        return answer(0);
    }
    default: return false;
    }
#else
    return false;
#endif
}

} // namespace atlas::app
