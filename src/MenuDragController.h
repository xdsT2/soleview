#pragma once

#include "MenuCatalog.h"
#include "MenuIcons.h"
#include "SettingsDrag.h"

namespace MenuEditor {

struct DragItem {
    QString id;
    int quickIndex = -1;
    bool fromQuick() const { return quickIndex >= 0; }
};

class DragController final : public SettingsDrag<DragItem>
{
public:
    explicit DragController(QWidget *page)
        : SettingsDrag(page, QStringLiteral("appMenuDragGhost")) {}

    void press(QWidget *source, QPoint global, const DragItem &item)
    {
        SettingsDrag::press(source, global, item, !item.fromQuick());
    }

private:
    QPixmap badge(const DragItem &item, QWidget *source) const override
    {
        const auto *node = AppMenu::find(item.id);
        if (!node)
            return {};
        const QString text = item.fromQuick() ? AppMenu::quickLabel(item.id)
                                               : AppMenu::label(item.id);
        QFont font = source->font();
        font.setPixelSize(12);
        const QSize size(11 * 2 + 16 + 7 + QFontMetrics(font).horizontalAdvance(text) + 2, 30);
        const qreal scale = source->devicePixelRatioF();
        QPixmap image(size * scale);
        image.setDevicePixelRatio(scale);
        image.fill(Qt::transparent);
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(10, 132, 255), 1));
        p.setBrush(QColor(38, 38, 42, 240));
        p.drawRoundedRect(QRectF(QPointF(), QSizeF(size)).adjusted(.5, .5, -.5, -.5), 8, 8);
        MenuIcons::paint(p, QLatin1String(node->icon), QRectF(12, 7, 16, 16), Qt::white);
        p.setPen(Qt::white);
        p.setFont(font);
        p.drawText(QRect(35, 0, size.width() - 46, 30), Qt::AlignLeft | Qt::AlignVCenter, text);
        p.end();
        return image;
    }
};

} // namespace MenuEditor
