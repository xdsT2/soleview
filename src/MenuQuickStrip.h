#pragma once

#include "MenuDragController.h"
#include "UiStyle.h"

#include <QCoreApplication>
#include <QHelpEvent>
#include <QPainter>
#include <QToolTip>

namespace MenuEditor {

// 顶部快捷栏只负责格子的显示、命中与操作反馈。保存与回滚统一由菜单页处理。
class QuickSlotStrip : public QWidget
{
public:
    QuickSlotStrip(QWidget *parent, MenuEditor::DragController *drag) : QWidget(parent), m_drag(drag)
    {
        setObjectName(QStringLiteral("appMenuQuickStrip"));
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setFixedHeight(kRailH);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    QStringList ids;
    int maxSlots = AppMenu::kMaxQuickActions;
    int selected = -1;                       // 当前选中格（-1 = 无）
    // 点格子 / 占位 → 快选（-1 = 追加新格）；点 × → 移除；拖动 → 换位；
    // 从候选药丸拖进来 → 满格覆盖替换 / 未满格插入（原型两套落点提示）。
    std::function<void(int)> onPick;
    std::function<void(int)> onRemove;
    std::function<void(int, int)> onReorder;
    std::function<void(int, const QString &, bool)> onDropCommand;


    void setIds(const QStringList &next, int keepSelected)
    {
        ids = next;
        selected = ids.isEmpty() ? -1 : qBound(-1, keepSelected, int(ids.size()) - 1);
        updateGeometry();
        update();
    }

    void setMaxSlots(int n)
    {
        maxSlots = qBound(1, n, AppMenu::kMaxQuickActionsCeiling);
        updateGeometry();
        update();
    }

    QSize sizeHint() const override
    {
        return QSize(kRailPad * 2 + maxSlots * 44 + (maxSlots - 1) * kGap, kRailH);
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            const auto *help = static_cast<QHelpEvent *>(event);
            const int cells = cellCount();
            const int i = indexAt(help->pos(), cells);
            if (i >= 0 && i < ids.size()) {
                const QRectF cell = cellRectFor(i, cells);
                const auto label = AppMenu::quickLabel(ids.at(i));
                if (cellText(QFontMetrics(UiStyle::font(11)), cell, label) != label) {
                    QToolTip::showText(help->globalPos(), label + u'\n' + toolTip(), this, cell.toRect());
                    return true;
                }
            }
        }
        return QWidget::event(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF rail = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

        // 轨道（原型 .ap-quick-rail）：card-sub 底 + 虚线；有候选悬停时转实线强调。
        p.setPen(QPen(m_replaceIndex >= 0 ? UiStyle::apple::accentColor()
                                          : UiStyle::apple::lineStrongColor(),
                      1, m_replaceIndex >= 0 ? Qt::SolidLine : Qt::DashLine));
        p.setBrush(UiStyle::apple::cardSubColor());
        p.drawRoundedRect(rail, 9, 9);

        p.setFont(UiStyle::font(11));
        const QFontMetrics fm(UiStyle::font(11));

        const int cells = cellCount();
        const int hovered = indexAt(m_hoverPos, cells);
        if (cells == 0) {
            p.setPen(QPen(UiStyle::apple::mutedColor()));
            p.drawText(rail.adjusted(kRailPad + 4, 0, -kRailPad - 4, 0),
                       Qt::AlignLeft | Qt::AlignVCenter,
                       QCoreApplication::translate("SettingsDialog", "未选择快捷项时将隐藏整行"));
            return;
        }

        for (int i = 0; i < cells; ++i) {
            const QRectF cell = cellRectFor(i, cells);
            const bool placeholder = i >= ids.size();
            if (placeholder) {
                const int rest = maxSlots - ids.size();
                const bool hot = i == hovered;
                p.setPen(QPen(hot ? UiStyle::apple::accentColor()
                                  : UiStyle::apple::lineStrongColor(),
                              1, Qt::DashLine));
                p.setBrush(hot ? QBrush(UiStyle::apple::accentSoftColor()) : QBrush(Qt::NoBrush));
                p.drawRoundedRect(cell, 8, 8);
                p.setPen(hot ? UiStyle::apple::accentColor()
                             : UiStyle::apple::mutedColor());
                const QString text = QCoreApplication::translate("SettingsDialog", "+ 余 %1")
                                         .arg(qMax(1, rest));
                p.drawText(cell, Qt::AlignCenter,
                           fm.elidedText(text, Qt::ElideRight, int(cell.width()) - 8));
                continue;
            }

            const QString id = ids.at(i);
            const bool danger = id == QLatin1String("delete_file")
                                || id == QLatin1String("group_danger");
            const bool draggingSrc = m_dragging && m_dragFrom == i;
            p.save();
            if (draggingSrc)
                p.setOpacity(0.35);
            p.setPen(QPen(UiStyle::apple::cardBorderColor(), 1));
            const QColor slotBg = UiStyle::isLight() ? QColor(0xf3, 0xf3, 0xf6)
                                                     : QColor(255, 255, 255, 16);
            p.setBrush(i == hovered ? UiStyle::apple::hoverColor() : slotBg);
            p.drawRoundedRect(cell, 8, 8);
            if (i == selected) {
                p.setPen(QPen(UiStyle::apple::accentColor(), 1.5));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(cell.adjusted(0.75, 0.75, -0.75, -0.75), 7.4, 7.4);
            }

            // 覆盖替换预览（原型 .ap-quick-slot.replace-target）：整格主题蓝 + 「替换」。
            if (m_replaceIndex == i) {
                QColor fill = UiStyle::apple::accentColor();
                fill.setAlpha(224);
                p.setPen(QPen(UiStyle::apple::accentColor(), 1.5));
                p.setBrush(fill);
                p.drawRoundedRect(cell, 8, 8);
                p.setPen(QPen(QColor(255, 255, 255), 1));
                p.setFont(UiStyle::font(11));
                p.drawText(cell, Qt::AlignCenter, QCoreApplication::translate("SettingsDialog", "替换"));
                p.restore();
                continue;
            }

            const AppMenu::QuickItem *quick = AppMenu::findQuickItem(id);
            const QColor ink = danger ? UiStyle::apple::dangerColor()
                                      : UiStyle::apple::textColor();
            const QPixmap px = MenuIcons::pixmap(
                quick ? QLatin1String(quick->icon) : QStringLiteral("image"), ink, 18);
            p.drawPixmap(QPointF(cell.center().x() - 9, cell.top() + 5), px);
            p.setPen(QPen(ink));
            const QString text = cellText(fm, cell, AppMenu::quickLabel(id));
            p.drawText(cell.adjusted(3, 0, -3, -4), Qt::AlignHCenter | Qt::AlignBottom, text);

            // 悬停格右上角的 × （原型 .ap-slot-rm：悬停才出现）。
            if (i == hovered) {
                const QRectF rm = removeRectFor(cell);
                p.setPen(QPen(UiStyle::apple::mutedColor(), 1.2,
                              Qt::SolidLine, Qt::RoundCap));
                const QPointF c = rm.center();
                p.drawLine(QPointF(c.x() - 3, c.y() - 3), QPointF(c.x() + 3, c.y() + 3));
                p.drawLine(QPointF(c.x() + 3, c.y() - 3), QPointF(c.x() - 3, c.y() + 3));
            }
            p.restore();
        }

        // 插入指示：格边 2.5px 主题蓝竖条（内部换位与未满格外部拖入共用）。
        if ((m_dragging || m_dropActive) && m_insertIndex >= 0
            && !(m_dragging && (m_insertIndex == m_dragFrom
                                || m_insertIndex == m_dragFrom + 1))) {
            const qreal x = m_insertIndex >= cells
                ? cellRectFor(cells - 1, cells).right() + kGap / 2.0
                : cellRectFor(m_insertIndex, cells).left() - kGap / 2.0;
            p.setPen(QPen(UiStyle::apple::accentColor(), 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(x, rail.top() + 6), QPointF(x, rail.bottom() - 6));
        }
    }

    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton) {
            QWidget::mousePressEvent(e);
            return;
        }
        const int cells = cellCount();
        const int idx = indexAt(e->position().toPoint(), cells);
        m_pressed = idx;
        if (idx < 0) {
            QWidget::mousePressEvent(e);
            return;
        }
        if (idx >= ids.size()) {          // 占位格：直接进快选（追加）
            if (onPick)
                onPick(-1);
            return;
        }
        // × 命中：移出，不进入选中 / 拖动。
        const QRectF removeHit = removeRectFor(cellRectFor(idx, cells)).adjusted(-2, -2, 2, 2);
        if (idx == indexAt(m_hoverPos, cells) && removeHit.contains(e->position())) {
            m_pressed = -1;
            if (onRemove)
                onRemove(idx);
            return;
        }
        m_drag->press(this, e->globalPosition().toPoint(), { ids.at(idx), idx });
        if (selected != idx) {
            selected = idx;
            update();
        }
    }

    void mouseMoveEvent(QMouseEvent *e) override
    {
        const int cells = cellCount();
        const int previous = indexAt(m_hoverPos, cells);
        m_hoverPos = e->position().toPoint();
        if (indexAt(m_hoverPos, cells) != previous)
            update();
        QWidget::mouseMoveEvent(e);
    }

    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton) {
            QWidget::mouseReleaseEvent(e);
            return;
        }
        const int pressed = m_pressed;
        m_pressed = -1;
        if (pressed >= 0 && pressed < ids.size() && pressed == selected && onPick)
            onPick(pressed);   // 单击已选格 → 快选替换
        else if (pressed >= 0 && pressed < ids.size())
            update();
    }

    void leaveEvent(QEvent *e) override
    {
        m_hoverPos = {-1, -1};
        update();
        QWidget::leaveEvent(e);
    }

    void keyPressEvent(QKeyEvent *e) override
    {
        if (ids.isEmpty()) {
            if ((e->key() == Qt::Key_Enter || e->key() == Qt::Key_Return
                 || e->key() == Qt::Key_Space) && onPick) {
                onPick(-1);
                return;
            }
            QWidget::keyPressEvent(e);
            return;
        }
        int next = selected;
        switch (e->key()) {
        case Qt::Key_Left:  next = qMax(0, selected - 1); break;
        case Qt::Key_Right: next = qMin(int(ids.size()) - 1, selected + 1); break;
        case Qt::Key_Home:  next = 0; break;
        case Qt::Key_End:   next = int(ids.size()) - 1; break;
        case Qt::Key_Delete:
            if (selected >= 0 && onRemove)
                onRemove(selected);
            e->accept();
            return;
        case Qt::Key_Enter:
        case Qt::Key_Return:
        case Qt::Key_Space:
            if (onPick)
                onPick(selected);
            e->accept();
            return;
        default: QWidget::keyPressEvent(e); return;
        }
        selected = next;
        update();
        e->accept();
    }

    void focusInEvent(QFocusEvent *e) override
    {
        QWidget::focusInEvent(e);
        update();
    }

    void focusOutEvent(QFocusEvent *e) override
    {
        QWidget::focusOutEvent(e);
        update();
    }

public:
    void hover(const MenuEditor::DragItem &item, QPoint global)
    {
        // 拖动期间只显示插入或替换提示，不能让旧格的移除按钮留下来。
        m_hoverPos = {-1, -1};
        m_dragFrom = item.quickIndex;
        m_dragging = item.fromQuick();
        const auto pos = mapFromGlobal(global);
        m_dropActive = rect().contains(pos) && AppMenu::isQuickCandidate(item.id);
        m_insertIndex = -1;
        m_replaceIndex = -1;
        if (m_dropActive) {
            if (!m_dragging && ids.size() >= maxSlots)
                m_replaceIndex = indexAt(pos, cellCount());
            else
                m_insertIndex = externalInsertIndexAt(pos.x());
        }
        update();
    }

    void clearDrag()
    {
        m_pressed = m_dragFrom = m_insertIndex = m_replaceIndex = -1;
        m_dragging = m_dropActive = false;
        update();
    }

    void release(const MenuEditor::DragItem &item, QPoint global)
    {
        hover(item, global);
        const int replace = m_replaceIndex;
        const int insert = m_insertIndex;
        clearDrag();
        // 控制器截获了移动和松手。按松手位置重新命中，增删格子后也用新的格宽。
        m_hoverPos = mapFromGlobal(global);
        if (item.fromQuick()) {
            const int from = item.quickIndex;
            if (insert >= 0 && ids.value(from) == item.id && onReorder)
                onReorder(from, insert > from ? insert - 1 : insert);
        } else if (onDropCommand && (replace >= 0 || insert >= 0)) {
            onDropCommand(replace >= 0 ? replace : insert, item.id, replace >= 0);
        }
    }

private:
    static QString cellText(const QFontMetrics &fm, const QRectF &cell, const QString &label)
    {
        return fm.elidedText(label, Qt::ElideRight, qMax(0, int(cell.width()) - 6));
    }

    int externalInsertIndexAt(qreal x) const
    {
        const int cells = cellCount();
        for (int i = 0; i < ids.size(); ++i) {
            const QRectF cell = cellRectFor(i, cells);
            if (x < cell.center().x())
                return i;
        }
        return ids.size();
    }

    int cellCount() const { return ids.size() + (ids.size() < maxSlots ? 1 : 0); }

    QRectF cellRectFor(int index, int cells) const
    {
        const qreal avail = width() - 2.0 * kRailPad;
        const qreal cellW = (avail - (cells - 1) * kGap) / qMax(1, cells);
        return QRectF(kRailPad + index * (cellW + kGap),
                      (height() - kSlotH) / 2.0, cellW, kSlotH);
    }

    QRectF removeRectFor(const QRectF &cell) const
    {
        return QRectF(cell.right() - 18, cell.top() + 2, 16, 16);
    }

    int indexAt(const QPoint &pos, int cells) const
    {
        for (int i = 0; i < cells; ++i) {
            if (cellRectFor(i, cells).contains(pos))
                return i;
        }
        return -1;
    }

    static constexpr int kRailH = 58;    // 58 = 5 + 46 + 5 + 描边
    static constexpr int kRailPad = 5;
    static constexpr int kGap = 6;
    static constexpr int kSlotH = 46;
    QPoint m_hoverPos{-1, -1};
    int m_pressed = -1;
    int m_dragFrom = -1;
    int m_insertIndex = -1;
    int m_replaceIndex = -1;
    bool m_dragging = false;
    bool m_dropActive = false;
    MenuEditor::DragController *m_drag;
};

} // namespace MenuEditor
