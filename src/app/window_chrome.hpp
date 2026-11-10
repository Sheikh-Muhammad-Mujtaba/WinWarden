#pragma once

#include <QAbstractNativeEventFilter>
#include <QPointer>

class QQuickItem;
class QQuickWindow;

namespace zeroday {

// Native caption behaviour for the themed title bar (Windows only; elsewhere a no-op).
//
// The window keeps its normal Win32 frame styles (so Aero Snap, the resize borders, the system menu
// and the Windows 11 snap layouts keep working), but WM_NCCALCSIZE makes the whole window the client
// area so QML draws the title bar. WM_NCHITTEST then reports which parts of the QML title bar act as
// the caption (drag, double-click maximize), the maximize button (HTMAXBUTTON, which shows the snap
// layouts flyout) and the resize borders. The QML side is found by object name:
// "titleBar", "titleMaximize". Interactive controls inside the title bar stay clickable.
class WindowChrome final : public QAbstractNativeEventFilter {
public:
    explicit WindowChrome(QQuickWindow* window);
    ~WindowChrome() override;
    WindowChrome(const WindowChrome&) = delete;
    WindowChrome& operator=(const WindowChrome&) = delete;

    // True where a native frame can be customised (Windows).
    static bool supported();
    // Forces the frame to be recalculated; call before the window is first shown.
    void apply();

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override;

private:
    QQuickItem* titleBar();
    QQuickItem* maximizeButton();
    qintptr hitTest(int clientX, int clientY);
    void setMaximizeState(bool hover, bool pressed);

    QPointer<QQuickWindow> window_;
    QPointer<QQuickItem> title_bar_, maximize_;
    void* hwnd_ = nullptr;
    bool tracking_ = false;
};

}  // namespace zeroday
