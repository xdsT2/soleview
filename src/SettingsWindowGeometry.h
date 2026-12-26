#pragma once

#include <QPointF>
#include <QSize>
#include <Qt>

namespace SettingsWindowGeometry {

inline constexpr int cornerRadius = 12;

// 逻辑像素。圆角最外侧是透明区域，需向内多留一段可斜拖的空间。
// 直边维持原来的宽度，四角也会避开左右至少留白 18 的页脚按钮。
inline Qt::Edges resizeEdges(QSize size, QPointF pos)
{
    constexpr int edge = 6;
    constexpr int corner = cornerRadius + 2;
    const bool nearLeft = pos.x() < corner;
    const bool nearRight = pos.x() >= size.width() - corner;
    const bool nearTop = pos.y() < corner;
    const bool nearBottom = pos.y() >= size.height() - corner;
    if ((nearLeft || nearRight) && (nearTop || nearBottom))
        return (nearLeft ? Qt::LeftEdge : Qt::RightEdge)
               | (nearTop ? Qt::TopEdge : Qt::BottomEdge);
    if (pos.x() < edge)
        return Qt::LeftEdge;
    if (pos.x() >= size.width() - edge)
        return Qt::RightEdge;
    if (pos.y() < edge)
        return Qt::TopEdge;
    if (pos.y() >= size.height() - edge)
        return Qt::BottomEdge;
    return {};
}

} // namespace SettingsWindowGeometry
