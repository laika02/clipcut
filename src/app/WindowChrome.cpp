#include "app/WindowChrome.hpp"

#include <QWindow>

#ifdef Q_OS_WIN
#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QSet>
#include <windows.h>

namespace {

// Qt maps Qt::FramelessWindowHint to WS_POPUP without WS_THICKFRAME,
// WS_CAPTION or WS_MAXIMIZEBOX. Windows only offers Snap to windows that have
// those styles, so they are restored here. WM_NCCALCSIZE then makes the client
// area cover the whole window, so the native caption and border are not drawn.
// Qt keeps zero frame margins for frameless windows, which matches this layout.
class SnapFilter final : public QAbstractNativeEventFilter {
public:
    QSet<HWND> windows;

    bool nativeEventFilter(const QByteArray &type, void *message, qintptr *result) override
    {
        if (type != "windows_generic_MSG") return false;
        auto *msg = static_cast<MSG *>(message);
        if (msg->message != WM_NCCALCSIZE || !msg->wParam || !windows.contains(msg->hwnd)) return false;
        auto *params = reinterpret_cast<NCCALCSIZE_PARAMS *>(msg->lParam);
        if (IsZoomed(msg->hwnd)) {
            // A maximized sizable window extends past the monitor by its frame
            // thickness. Keep the client area within the monitor work area.
            MONITORINFO monitor{};
            monitor.cbSize = sizeof(monitor);
            if (GetMonitorInfoW(MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
                RECT &client = params->rgrc[0];
                RECT clipped{};
                if (IntersectRect(&clipped, &client, &monitor.rcWork)) client = clipped;
            }
        }
        // Leave rgrc[0] as the full window rectangle: no non-client area.
        *result = 0;
        return true;
    }
};

SnapFilter *filter()
{
    static SnapFilter *instance = [] {
        auto *created = new SnapFilter;
        QCoreApplication::instance()->installNativeEventFilter(created);
        return created;
    }();
    return instance;
}

} // namespace

void enableNativeSnap(QWindow *window)
{
    if (!window || !(window->flags() & Qt::FramelessWindowHint)) return;
    const auto hwnd = reinterpret_cast<HWND>(window->winId());
    if (!hwnd) return;
    filter()->windows.insert(hwnd);
    QObject::connect(window, &QObject::destroyed, QCoreApplication::instance(), [hwnd] { filter()->windows.remove(hwnd); });
    auto style = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
    style &= ~DWORD(WS_POPUP);
    style |= WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    SetWindowLongPtrW(hwnd, GWL_STYLE, static_cast<LONG_PTR>(style));
    // Recalculate the (now empty) non-client area without moving the window.
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

#else

void enableNativeSnap(QWindow *) {}

#endif
