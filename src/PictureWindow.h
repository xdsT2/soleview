#pragma once

#include <QGuiApplication>
#include <QScreen>
#include <QWidget>

// 只用于窗口化无边框。坐标一律用 Qt 逻辑像素，允许副屏位于负坐标。
namespace PictureWindow {

inline QRect workArea(const QWidget *window, const QPoint &point)
{
    QScreen *host = QGuiApplication::screenAt(point);
    if (!host)
        host = window->screen();
    return host ? host->availableGeometry() : QRect();
}

inline QRect confined(QRect frame, const QRect &work)
{
    if (work.isValid()) {
        frame.moveLeft(qBound(work.left(), frame.x(),
                              work.left() + qMax(0, work.width() - frame.width())));
        frame.moveTop(qBound(work.top(), frame.y(),
                             work.top() + qMax(0, work.height() - frame.height())));
    }
    return frame;
}

// 一轮连续缩放共用一个中心。奇偶尺寸交替或碰到工作区边沿时，不能把
// 取整和避让的偏差逐帧累加。手动移窗、拖边或换屏后再以新位置为准。
struct Placement {
    QRect last;
    QPointF center;

    QRect forImage(const QWidget *window, const QSize &image)
    {
        const QRect current = window->geometry();
        if (current != last)
            center = QRectF(current).center();
        const QRect work = workArea(window, current.center());
        QSize size = image.expandedTo(window->minimumSize());
        if (work.isValid())
            size = size.boundedTo(work.size());
        QRectF frame(QPointF(), size);
        frame.moveCenter(center);
        last = confined(QRect(frame.topLeft().toPoint(), size), work);
        return last;
    }
};

} // namespace PictureWindow
