#include "SettingsDialog.h"

#include "Chrome.h"
#include "SettingsMetrics.h"
#include "SettingsTiming.h"
#include "SettingsWindowGeometry.h"
#include "UiStyle.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QShowEvent>
#include <QTimer>
#include <QWindow>

#ifdef Q_OS_WIN
#  include <qt_windows.h>
#  include <dwmapi.h>
#endif

using namespace SettingsMetrics;

#ifdef Q_OS_WIN
namespace {

void enableNativeFrame(HWND hwnd)
{
    // 留下系统的缩放边框、投影和圆角。客户区由 WM_NCCALCSIZE 铺满。
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style | WS_THICKFRAME | WS_CAPTION);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER
                                            | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    constexpr DWORD cornerPreference = 33; // DWMWA_WINDOW_CORNER_PREFERENCE，Win11+
    constexpr DWORD round = 2;
    DwmSetWindowAttribute(hwnd, cornerPreference, &round, sizeof(round));
}

bool toggleVertical(HWND hwnd, QRect &restore, int defaultHeight)
{
    MONITORINFO screen{};
    screen.cbSize = sizeof(screen);
    RECT rect{};
    if (IsZoomed(hwnd) || !GetWindowRect(hwnd, &rect)
        || !GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &screen))
        return false;
    const auto bounds = [](RECT r) {
        return QRect(r.left, r.top, r.right - r.left, r.bottom - r.top);
    };
    const QRect current = bounds(rect);
    const QRect work = bounds(screen.rcWork);
    const QRect next = SettingsWindowGeometry::verticalTarget(current, work, restore, defaultHeight);
    if (!SetWindowPos(hwnd, nullptr, next.x(), next.y(), next.width(), next.height(),
                      SWP_NOACTIVATE | SWP_NOZORDER))
        return false;
    restore = next.height() == work.height() ? current : QRect();
    return true;
}

} // namespace
#endif

QSize SettingsDialog::minimumSizeHint() const
{
    return QSize(kDlgMinW, kDlgMinH);
}

void SettingsDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    if (m_toast)
        m_toast->reposition();
    // 视口与内容同步缩放。仅在跨过紧凑档阈值时，等原生缩放结束再调整行高。
    if (m_liveResize)
        scheduleResizeFinish();
    else
        finishResize();
}

void SettingsDialog::scheduleResizeFinish()
{
    if (!m_settleTimer) {
        m_settleTimer = new QTimer(this);
        m_settleTimer->setSingleShot(true);
        connect(m_settleTimer, &QTimer::timeout, this, &SettingsDialog::finishResize);
    }
    // 拖动中只要还有新的 WM_SIZE 就一直顺延；真正停手由 WM_EXITSIZEMOVE
    // 立刻触发，这里只是兜底（比如拖动被系统打断没有收到 EXITSIZEMOVE）。
    m_settleTimer->start(200);
}

void SettingsDialog::finishResize()
{
    if (m_settleTimer && m_settleTimer->isActive())
        m_settleTimer->stop();
    if (m_compact == (width() < kGenCompactThreshold))
        return;
    // 仅在切换密度时保留大纲的首个可见行。
    std::function<void()> restore;
    if (m_saveAppMenuScroll && m_appMenuPage && m_appMenuPage->isVisible())
        restore = m_saveAppMenuScroll();
    applyCompactLayout(width() < kGenCompactThreshold);
    if (restore) {
        restore();
        QTimer::singleShot(0, this, restore);
    }
    if (m_toast)
        m_toast->reposition();
}

void SettingsDialog::toggleMaximized()
{
    if (isMaximized())
        showNormal();
    else
        showMaximized();
}

void SettingsDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    if (m_centered)
        return;
    SettingsTiming::mark("shown", SettingsTiming::clock().nsecsElapsed() / 1000);
    m_centered = true;
#ifdef Q_OS_WIN
    if (QGuiApplication::platformName() == QLatin1String("windows"))
        enableNativeFrame(reinterpret_cast<HWND>(winId()));
#endif
    QWidget *host = parentWidget() ? parentWidget()->window() : nullptr;
    if (!host)
        return;
    const QRect g = host->frameGeometry();
    move(g.center() - QPoint(width() / 2, height() / 2));
}

void SettingsDialog::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    const bool native = testAttribute(Qt::WA_OpaquePaintEvent);
    if (isMaximized() || native) {
        path.addRect(QRectF(rect()));
    } else {
        constexpr int radius = SettingsWindowGeometry::cornerRadius;
        path.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    }
    p.fillPath(path, UiStyle::color(UiStyle::apple::windowBg()));
    p.save();
    p.setClipPath(path);
    const auto paintSurface = [this, &p](const QWidget *widget, const QColor &color) {
        if (widget)
            p.fillRect(QRect(widget->mapTo(this, QPoint()), widget->size()), color);
    };
    paintSurface(m_navRail, UiStyle::color(UiStyle::apple::sidebarBg()));
    paintSurface(findChild<QWidget *>(QStringLiteral("pageTopBar")),
                 UiStyle::isLight() ? QColor(245, 245, 247, 209) : QColor(30, 30, 32, 209));
    paintSurface(m_footer, UiStyle::color(UiStyle::pick("#232326", "#efeff3")));
    p.restore();
    if (!native && !isMaximized()) {
        p.setPen(QPen(UiStyle::apple::lineStrongColor(), 1));
        p.drawPath(path);
    }
}

void SettingsDialog::mousePressEvent(QMouseEvent *event)
{
    // #110：没有独立标题栏，窗口顶 50px（侧栏品牌区 46 + 页头 50）整条都是拖动区。
    if (event->button() == Qt::LeftButton && event->position().y() < kTopBarH) {
        if (!isMaximized() && windowHandle() && windowHandle()->startSystemMove()) {
            event->accept();
            return;
        }
        m_dragging = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        return;
    }
    QDialog::mousePressEvent(event);
}

void SettingsDialog::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        if (isMaximized()) {
            // 与 Windows 原生一致：最大化状态下拖标题栏先还原，再按光标在标题栏
            // 里的横向比例接管拖动，避免窗口「跳」到一边。
            const QRect normal = normalGeometry();
            const int normalW = normal.width() > 0 ? normal.width() : kDlgW;
            const qreal ratio = width() > 0 ? event->position().x() / qreal(width()) : 0.5;
            const QPoint g = event->globalPosition().toPoint();
            showNormal();
            move(g.x() - qRound(ratio * normalW), g.y() - kTopBarH / 2);
            m_dragOffset = g - frameGeometry().topLeft();
            finishResize();
            return;
        }
        move(event->globalPosition().toPoint() - m_dragOffset);
    }
    QDialog::mouseMoveEvent(event);
}

void SettingsDialog::mouseReleaseEvent(QMouseEvent *event)
{
    m_dragging = false;
    QDialog::mouseReleaseEvent(event);
}

void SettingsDialog::mouseDoubleClickEvent(QMouseEvent *event)
{
    // 标题与页脚的空白区域。按钮和输入控件优先处理自身双击。
    if (event->button() == Qt::LeftButton) {
        const qreal y = event->position().y();
        const bool onTitle = y < kTopBarH;
        const bool onFooter = m_footer && y >= height() - m_footer->height();
        if (onTitle || onFooter) {
            toggleMaximized();
            event->accept();
            return;
        }
    }
    QDialog::mouseDoubleClickEvent(event);
}

bool SettingsDialog::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
{
#ifdef Q_OS_WIN
    if (eventType == QByteArrayLiteral("windows_generic_MSG")) {
        auto *msg = static_cast<MSG *>(message);
        if (msg && msg->message == WM_NCCALCSIZE && msg->wParam) {
            // 最大化矩形已由 WM_GETMINMAXINFO 限制到工作区，不再扣一次边框。
            *result = 0;
            return true;
        }
        if (msg && msg->message == WM_NCLBUTTONDBLCLK
            && (msg->wParam == HTTOP || msg->wParam == HTBOTTOM)
            && toggleVertical(msg->hwnd, m_verticalRestore, qRound(kDlgH * devicePixelRatioF()))) {
            *result = 0;
            return true;
        }
        if (msg && msg->message == WM_GETMINMAXINFO) {
            MONITORINFO monitor{};
            monitor.cbSize = sizeof(monitor);
            if (GetMonitorInfo(MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
                auto *bounds = reinterpret_cast<MINMAXINFO *>(msg->lParam);
                const RECT area = monitor.rcWork;
                const qreal scale = devicePixelRatioF();
                const int minW = qRound(minimumWidth() * scale);
                const int minH = qRound(minimumHeight() * scale);
                bounds->ptMinTrackSize = {minW, minH};
                bounds->ptMaxTrackSize = {qMax(minW, int(area.right - area.left)),
                                          qMax(minH, int(area.bottom - area.top))};
                // 无边框窗的「最大化」默认按整块屏幕算，会盖住任务栏；这里
                // 把它钉到工作区（rcWork），并给出相对显示器的左上偏移。
                bounds->ptMaxPosition = {area.left - monitor.rcMonitor.left,
                                         area.top - monitor.rcMonitor.top};
                bounds->ptMaxSize = {area.right - area.left, area.bottom - area.top};
                *result = 0;
                return true;
            }
        }
        if (msg && msg->message == WM_NCHITTEST) {
            const int gx = static_cast<short>(msg->lParam & 0xffff);
            const int gy = static_cast<short>((msg->lParam >> 16) & 0xffff);
            POINT point{gx, gy};
            ScreenToClient(msg->hwnd, &point);
            const QPointF local = QPointF(point.x, point.y) / devicePixelRatioF();
            // 最大化后四边贴着工作区，若还返回缩放命中区，边缘会留一圈
            // 「可拖大小」光标，且拖边会先还原再改尺寸，手感很怪。
            if (IsZoomed(msg->hwnd)) {
                *result = HTCLIENT;
                return true;
            }
            const auto edges = SettingsWindowGeometry::resizeEdges(size(), local);
            const bool left = edges.testFlag(Qt::LeftEdge);
            const bool right = edges.testFlag(Qt::RightEdge);
            const bool top = edges.testFlag(Qt::TopEdge);
            const bool bottom = edges.testFlag(Qt::BottomEdge);
            int ht = HTCLIENT;
            if (top && left)
                ht = HTTOPLEFT;
            else if (top && right)
                ht = HTTOPRIGHT;
            else if (bottom && left)
                ht = HTBOTTOMLEFT;
            else if (bottom && right)
                ht = HTBOTTOMRIGHT;
            else if (left)
                ht = HTLEFT;
            else if (right)
                ht = HTRIGHT;
            else if (top)
                ht = HTTOP;
            else if (bottom)
                ht = HTBOTTOM;
            *result = ht;
            return true;
        }
        // 拖动改尺寸的起止：只有系统进入尺寸调整循环（拖边/拖角）才算 live，
        // 程序化 resize 与最大化走 resizeEvent 的一次性重排。
        if (msg && msg->message == WM_ENTERSIZEMOVE) {
            m_liveResize = true;
        } else if (msg && msg->message == WM_EXITSIZEMOVE) {
            m_liveResize = false;
            // 松手立刻补全，不等 200ms 兜底定时器。
            QTimer::singleShot(0, this, &SettingsDialog::finishResize);
        }
    }
#endif
    return QDialog::nativeEvent(eventType, message, result);
}
