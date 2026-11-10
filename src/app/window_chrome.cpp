#include "app/window_chrome.hpp"

#include <QGuiApplication>
#include <QQuickItem>
#include <QQuickWindow>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#endif

namespace zeroday {

#ifdef Q_OS_WIN

namespace {
QQuickItem* findByName(QQuickItem* root, const QString& name) {
    if (root->objectName() == name) return root;
    for (auto* child : root->childItems())
        if (auto* found = findByName(child, name)) return found;
    return nullptr;
}

// Topmost visible item under a point (coordinates in `item`'s space), or null.
QQuickItem* deepestAt(QQuickItem* item, const QPointF& point) {
    const auto children = item->childItems();
    for (auto it = children.crbegin(); it != children.crend(); ++it) {
        QQuickItem* child = *it;
        if (!child->isVisible() || child->opacity() <= 0 || child->width() <= 0 || child->height() <= 0) continue;
        const QPointF local = child->mapFromItem(item, point);
        if (!child->contains(local)) continue;
        if (auto* deeper = deepestAt(child, local)) return deeper;
        return child;
    }
    return nullptr;
}

// Controls inside the title bar keep receiving clicks; the rest of the bar is the caption.
bool isInteractive(QQuickItem* item, const QQuickItem* bar) {
    for (; item && item != bar; item = item->parentItem()) {
        if (item->inherits("QQuickAbstractButton") || item->inherits("QQuickTextInput")) return true;
        // Text also accepts the mouse (for links), so only explicit opt-in counts here.
        if (item->property("captionPassthrough").toBool()) return true;
    }
    return false;
}

// Resize border in physical pixels; the window has no visible system frame to grab.
int resizeBorder(HWND hwnd) { return MulDiv(6, static_cast<int>(GetDpiForWindow(hwnd)), 96); }

// Keeps a window with an auto-hiding taskbar from covering the edge that reveals it.
RECT maximizedArea(HWND hwnd) {
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info);
    RECT area = info.rcWork;
    APPBARDATA bar{};
    bar.cbSize = sizeof(bar);
    bar.hWnd = hwnd;
    bar.rc = info.rcMonitor;
    for (const UINT edge : {ABE_LEFT, ABE_TOP, ABE_RIGHT, ABE_BOTTOM}) {
        bar.uEdge = edge;
        if (!SHAppBarMessage(ABM_GETAUTOHIDEBAREX, &bar)) continue;
        if (edge == ABE_LEFT) area.left += 1;
        else if (edge == ABE_TOP) area.top += 1;
        else if (edge == ABE_RIGHT) area.right -= 1;
        else area.bottom -= 1;
    }
    return area;
}
}  // namespace

bool WindowChrome::supported() { return QGuiApplication::platformName() == QLatin1String("windows"); }

WindowChrome::WindowChrome(QQuickWindow* window) : window_(window) {
    QCoreApplication::instance()->installNativeEventFilter(this);
}

WindowChrome::~WindowChrome() {
    if (auto* app = QCoreApplication::instance()) app->removeNativeEventFilter(this);
}

void WindowChrome::apply() {
    if (!window_) return;
    const auto hwnd = reinterpret_cast<HWND>(window_->winId());
    hwnd_ = hwnd;
    // A 1 px extended frame keeps the system shadow on a window whose caption is drawn by QML.
    const MARGINS margins{1, 1, 1, 1};
    DwmExtendFrameIntoClientArea(hwnd, &margins);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

QQuickItem* WindowChrome::titleBar() {
    if (!title_bar_ && window_) title_bar_ = findByName(window_->contentItem(), QStringLiteral("titleBar"));
    return title_bar_;
}

QQuickItem* WindowChrome::maximizeButton() {
    if (!maximize_ && window_) maximize_ = findByName(window_->contentItem(), QStringLiteral("titleMaximize"));
    return maximize_;
}

void WindowChrome::setMaximizeState(bool hover, bool pressed) {
    if (!window_) return;
    if (window_->property("chromeMaxHover").toBool() != hover) window_->setProperty("chromeMaxHover", hover);
    if (window_->property("chromeMaxPressed").toBool() != pressed) window_->setProperty("chromeMaxPressed", pressed);
}

qintptr WindowChrome::hitTest(int x, int y) {
    const auto hwnd = static_cast<HWND>(hwnd_);
    if (!IsZoomed(hwnd)) {
        RECT rect{};
        GetClientRect(hwnd, &rect);
        const int border = resizeBorder(hwnd);
        const bool left = x < border, right = x >= rect.right - border;
        const bool top = y < border, bottom = y >= rect.bottom - border;
        if (top && left) return HTTOPLEFT;
        if (top && right) return HTTOPRIGHT;
        if (bottom && left) return HTBOTTOMLEFT;
        if (bottom && right) return HTBOTTOMRIGHT;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
        if (top) return HTTOP;
        if (bottom) return HTBOTTOM;
    }
    auto* bar = titleBar();
    if (!bar || !bar->isVisible()) return HTCLIENT;
    const qreal ratio = window_->devicePixelRatio();
    const QPointF logical(x / ratio, y / ratio);
    const QRectF barRect(bar->mapToScene(QPointF(0, 0)), QSizeF(bar->width(), bar->height()));
    if (!barRect.contains(logical)) return HTCLIENT;
    if (auto* button = maximizeButton(); button && button->isVisible()) {
        const QRectF buttonRect(button->mapToScene(QPointF(0, 0)), QSizeF(button->width(), button->height()));
        if (buttonRect.contains(logical)) return HTMAXBUTTON;
    }
    // Only the bar's own children decide; the window outline drawn over everything must not hide it.
    auto* hit = deepestAt(bar, bar->mapFromScene(logical));
    if (hit && isInteractive(hit, bar)) return HTCLIENT;
    return HTCAPTION;
}

bool WindowChrome::nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) {
    if (!window_ || !window_->handle() || eventType != "windows_generic_MSG") return false;
    const auto* msg = static_cast<const MSG*>(message);
    const auto hwnd = reinterpret_cast<HWND>(window_->winId());
    if (msg->hwnd != hwnd) return false;
    hwnd_ = hwnd;
    switch (msg->message) {
    case WM_NCCALCSIZE:
        // The whole window is client area. Maximized, Windows would otherwise extend the window
        // past the screen by the (invisible) frame width, so use the monitor's work area.
        if (msg->wParam) {
            auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(msg->lParam);
            if (IsZoomed(hwnd)) params->rgrc[0] = maximizedArea(hwnd);
        }
        if (result) *result = 0;
        return true;
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
        ScreenToClient(hwnd, &point);
        if (result) *result = hitTest(point.x, point.y);
        return true;
    }
    case WM_NCMOUSEMOVE:
        setMaximizeState(msg->wParam == HTMAXBUTTON, false);
        if (msg->wParam == HTMAXBUTTON && !tracking_) {
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE | TME_NONCLIENT, hwnd, 0};
            tracking_ = TrackMouseEvent(&track) != 0;
        }
        return false;
    case WM_NCMOUSELEAVE:
        tracking_ = false;
        setMaximizeState(false, false);
        return false;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (msg->wParam != HTMAXBUTTON) return false;
        setMaximizeState(true, true);
        if (result) *result = 0;
        return true;
    case WM_NCLBUTTONUP:
        if (msg->wParam != HTMAXBUTTON) return false;
        setMaximizeState(true, false);
        if (IsZoomed(hwnd)) window_->showNormal();
        else window_->showMaximized();
        if (result) *result = 0;
        return true;
    default:
        return false;
    }
}

#else  // not Windows: the normal system frame is used

bool WindowChrome::supported() { return false; }
WindowChrome::WindowChrome(QQuickWindow* window) : window_(window) {}
WindowChrome::~WindowChrome() = default;
void WindowChrome::apply() {}
QQuickItem* WindowChrome::titleBar() { return nullptr; }
QQuickItem* WindowChrome::maximizeButton() { return nullptr; }
void WindowChrome::setMaximizeState(bool, bool) {}
qintptr WindowChrome::hitTest(int, int) { return 0; }
bool WindowChrome::nativeEventFilter(const QByteArray&, void*, qintptr*) { return false; }

#endif

}  // namespace zeroday
