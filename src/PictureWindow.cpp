#include "PictureWindow.h"

#include <QGuiApplication>
#include <QScreen>
#ifdef Q_OS_WIN
#include <QImage>
#include <QWindow>
#include <windows.h>
#endif

namespace PictureWindow {

QRect workArea(const QWidget *window, const QPoint &point)
{
    QScreen *screen = QGuiApplication::screenAt(point);
    if (!screen)
        screen = window->screen();
    if (!screen)
        return {};
    const QRect area = screen->availableGeometry();
#ifdef Q_OS_WIN
    // 小数缩放下 Qt 的逻辑工作区反算为物理像素时可能多出一行或一列。
    // 以显示器原点为基准向内取整，避免越过任务栏，兼容负坐标副屏。
    const qreal dpr = screen->devicePixelRatio();
    if (!qFuzzyCompare(dpr, qreal(qRound(dpr)))) {
        const QPoint base = screen->geometry().topLeft();
        const HMONITOR monitor = MonitorFromPoint({base.x(), base.y()}, MONITOR_DEFAULTTONULL);
        MONITORINFO info{};
        info.cbSize = sizeof(info);
        if (monitor && GetMonitorInfoW(monitor, &info)) {
            const RECT &r = info.rcWork;
            const int x = qCeil((r.left - base.x()) / dpr);
            const int y = qCeil((r.top - base.y()) / dpr);
            return QRect(base.x() + x, base.y() + y, qFloor((r.right - base.x()) / dpr) - x,
                         qFloor((r.bottom - base.y()) / dpr) - y);
        }
    }
#endif
    return area;
}

#ifdef Q_OS_WIN
// 直接 setGeometry 会让 DWM 在新坐标短暂显示旧尺寸的位图。
// 将目标帧和位置一次提交，让窗口边缘与图片在同一个合成帧里改变。
static void presentLayered(QWidget *host, QWidget *canvas, QWidget *badge, const QRect &frame)
{
    const HWND hwnd = reinterpret_cast<HWND>(host->winId());
    if (!(GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_LAYERED) || !host->screen())
        return;
    const qreal dpr = host->devicePixelRatioF();
    const QSize pixels = frame.size() * dpr;
    // Qt 在 Windows 上保留屏幕的原生原点，只缩放相对该原点的逻辑坐标。
    const QPoint base = host->screen()->geometry().topLeft();
    const QPoint topLeft = base + (frame.topLeft() - base) * dpr;
    POINT origin{topLeft.x(), topLeft.y()};
    SIZE size{pixels.width(), pixels.height()};
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = size.cx;
    info.bmiHeader.biHeight = -size.cy;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp) {
        HGDIOBJ saved = SelectObject(dc, bmp);
        {
            QImage image(static_cast<uchar *>(bits), size.cx, size.cy,
                         QImage::Format_ARGB32_Premultiplied);
            image.setDevicePixelRatio(dpr);
            image.fill(Qt::transparent);
            canvas->resize(frame.size());
            canvas->render(&image);
            if (badge && badge->isVisible())
                badge->render(&image, badge->pos() + QPoint(0, frame.height() - host->height()));
        }
        POINT source{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        // UpdateLayeredWindow 不会重算系统圆角区域。放大前先放开旧剪裁，
        // 避免新图右侧和下侧被上一帧截断，提交后立即交回系统重算。
        RECT clip{};
        const bool expand = GetWindowRgnBox(hwnd, &clip) > NULLREGION
                            && (clip.right < size.cx || clip.bottom < size.cy);
        if (expand) {
            HRGN region = CreateRectRgn(0, 0, qMax(clip.right, size.cx), qMax(clip.bottom, size.cy));
            if (region && !SetWindowRgn(hwnd, region, FALSE))
                DeleteObject(region);
        }
        const bool presented = UpdateLayeredWindow(hwnd, nullptr, &origin, &size, dc, &source,
                                                   0, &blend, ULW_ALPHA);
        if (clip.right || clip.bottom)
            SetWindowRgn(hwnd, nullptr, FALSE);
        // 系统已移动 HWND 时，Qt 再 setGeometry 到同一位置不会收到
        // WM_MOVE / WM_SIZE。只在 Qt 尚未知情时用系统的默认处理补齐通知。
        if (presented && host->windowHandle()->geometry() != frame) {
            WINDOWPOS pos{hwnd, nullptr, origin.x, origin.y, size.cx, size.cy,
                          SWP_NOZORDER | SWP_NOACTIVATE};
            DefWindowProcW(hwnd, WM_WINDOWPOSCHANGED, 0, reinterpret_cast<LPARAM>(&pos));
        }
        SelectObject(dc, saved);
        DeleteObject(bmp);
    }
    DeleteDC(dc);
}
#endif

void present(QWidget *host, QWidget *canvas, QWidget *badge, const QRect &frame)
{
    if (host->geometry() == frame)
        return;
#ifdef Q_OS_WIN
    presentLayered(host, canvas, badge, frame);
#else
    Q_UNUSED(canvas);
    Q_UNUSED(badge);
#endif
    // 非分层窗口、资源不足或系统拒绝提交时仍走原有 Qt 路径。
    if (host->geometry() != frame)
        host->setGeometry(frame);
}

} // namespace PictureWindow
