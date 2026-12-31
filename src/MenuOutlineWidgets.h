#pragma once

#include "MenuDragController.h"
#include "MenuOutlineDrop.h"
#include "UiStyle.h"

#include <QPainterPath>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>

namespace MenuEditor {

constexpr int kOutlineHeaderHeight = 40;
constexpr int kOutlineCardGap = 10;

// 一级标题、分组标题与子项共用卡片边界，悬停底色只在指针进入时出现。
inline void drawOutlineCard(QPainter &p, const QRectF &bounds, bool top, bool bottom,
                            bool mainEntry, bool hovered, bool hit)
{
    QPainterPath card;
    card.addRoundedRect(bounds, 10, 10);
    if (!top) {
        QPainterPath squareTop;
        squareTop.addRect(QRectF(bounds.left(), bounds.top(), bounds.width(), 10));
        card = card.united(squareTop);
    }
    if (!bottom) {
        QPainterPath squareBottom;
        squareBottom.addRect(QRectF(bounds.left(), bounds.bottom() - 10, bounds.width(), 10));
        card = card.united(squareBottom);
    }
    p.fillPath(card, UiStyle::apple::cardColor());
    p.setPen(QPen(UiStyle::apple::cardBorderColor(), 1));
    p.setBrush(Qt::NoBrush);
    p.save();
    if (mainEntry)
        p.setClipRect(QRectF(0, 1, bounds.width() + 1, bounds.height() - (bottom ? 0 : 1)));
    p.drawPath(card);
    p.restore();
    if (hit || hovered)
        p.fillPath(card, hit ? UiStyle::apple::accentSoftColor() : UiStyle::apple::hoverColor());
}

class OutlineRowWidget : public QWidget
{
public:
    OutlineRowWidget(bool root, QWidget *parent, DragController *drag)
        : QWidget(parent), m_root(root), m_drag(drag)
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumHeight(root ? kOutlineHeaderHeight : 32);
    }

    void setMatchHit(bool hit)
    {
        m_hit = hit;
        update();
    }

    void setCardBottom(bool bottom)
    {
        m_bottom = bottom;
        update();
    }

    void setQuickButton(QWidget *button) { m_quickButton = button; }
    void setDropEnabled(bool enabled) { m_dropEnabled = enabled; }
    bool dropEnabled() const { return m_dropEnabled; }
    void setDragEnabled(bool enabled)
    {
        m_dragEnabled = enabled;
        setCursor(enabled ? Qt::OpenHandCursor : Qt::ArrowCursor);
    }
    void setQuickAvailable(bool available)
    {
        m_quickAvailable = available;
        // 仅为可用的悬停按钮保留空间，避免悬停时文字、行高和鼠标落点跳动。
        if (m_quickButton && m_quickButton->sizePolicy().retainSizeWhenHidden() != available) {
            QSizePolicy policy = m_quickButton->sizePolicy();
            policy.setRetainSizeWhenHidden(available);
            m_quickButton->setSizePolicy(policy);
        }
        refreshQuickButton();
    }
    void setChildFocused(bool focused)
    {
        m_childFocused = focused;
        refreshQuickButton();
    }
    // #110 拖拽落点提示：before / after 画 2px 主题蓝横向插入线；拖到分组标题
    // 或分组卡片上时整行轻描边高亮（原型 .ap-ctx-item-row.insert-before/after +
    // .drop-zone-active）。
    void setDropHint(int hint)
    {
        if (m_dropHint == hint)
            return;
        m_dropHint = hint;
        setProperty("menuDropHint", hint);
        update();
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (m_dragEnabled && event->button() == Qt::LeftButton) {
            m_drag->press(this, event->globalPosition().toPoint(),
                          { property("appMenuId").toString() });
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool mainEntry = property("outlineGrip").toBool();
        drawOutlineCard(p, bounds, m_root, m_bottom, mainEntry, underMouse(), m_hit);
        if (mainEntry) {
            p.setPen(Qt::NoPen);
            p.setBrush(UiStyle::apple::dimColor());
            for (int y : {-4, 0, 4}) {
                p.drawEllipse(QPointF(13, height() / 2.0 + y), 0.8, 0.8);
                p.drawEllipse(QPointF(16, height() / 2.0 + y), 0.8, 0.8);
            }
        }
        if (m_dropHint == 3) {
            p.setPen(QPen(UiStyle::apple::accentColor(), 1.5));
            p.setBrush(UiStyle::apple::accentSoftColor());
            p.drawRoundedRect(bounds.adjusted(0.75, 0.75, -0.75, -0.75), 9, 9);
        }
        if (m_dropHint == 1 || m_dropHint == 2) {
            p.setPen(QPen(UiStyle::apple::accentColor(), 2.0, Qt::SolidLine,
                          Qt::RoundCap));
            const qreal y = m_dropHint == 1 ? 1.0 : height() - 1.0;
            p.drawLine(QPointF(8.0, y), QPointF(width() - 8.0, y));
        }
        if (hasFocus() && property("kbFocus").toBool()) {
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(QColor(UiStyle::fluent::focus()), 2));
            p.drawRoundedRect(QRectF(rect()).adjusted(3, 2, -3, -2), 5, 5);
        }
    }

    void enterEvent(QEnterEvent *e) override { QWidget::enterEvent(e); refreshQuickButton(); update(); }
    void leaveEvent(QEvent *e) override { QWidget::leaveEvent(e); refreshQuickButton(); update(); }
    void focusInEvent(QFocusEvent *e) override { QWidget::focusInEvent(e); update(); }
    void focusOutEvent(QFocusEvent *e) override { QWidget::focusOutEvent(e); update(); }

private:
    void refreshQuickButton()
    {
        if (m_quickButton)
            m_quickButton->setVisible(m_quickAvailable && (underMouse() || m_childFocused));
    }
    bool m_root;
    bool m_hit = false;
    bool m_bottom = false;
    QWidget *m_quickButton = nullptr;
    bool m_quickAvailable = false;
    bool m_childFocused = false;
    bool m_dragEnabled = false;
    bool m_dropEnabled = false;
    int m_dropHint = 0;
    DragController *m_drag;
};

// 坐标和滚动只属于视图。落点规则由 MenuOutlineDrop.h 提供，释放时重新命中。
class OutlineScroll : public QScrollArea
{
public:
    explicit OutlineScroll(QWidget *parent) : QScrollArea(parent)
    {
        setObjectName(QStringLiteral("appMenuScroll"));
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        setFocusPolicy(Qt::NoFocus);
        viewport()->setAutoFillBackground(false);
        // 边缘定时滚动和鼠标滚轮都可能在指针静止时改变命中的行。
        connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this]() {
            if (m_tracking)
                feedback(m_item, m_point);
        });
        m_timer.setInterval(16);
        connect(&m_timer, &QTimer::timeout, this, [this]() {
            auto *bar = verticalScrollBar();
            const int before = bar->value();
            bar->setValue(before + m_step);
            if (before == bar->value())
                m_timer.stop();
        });
    }

    QSize sizeHint() const override { return {0, 120}; }

    QWidget *promotionTarget = nullptr;
    std::function<OutlineRowWidget *(const QPoint &)> rowWidgetAt;
    std::function<const AppMenu::Layout &()> currentLayout;

    void hover(const DragItem &item, QPoint global)
    {
        m_point = viewport()->mapFromGlobal(global);
        if (!viewport()->rect().contains(m_point)) {
            clear();
            return;
        }
        m_item = item;
        m_tracking = true;
        constexpr int edge = 46;
        const int top = m_point.y();
        const int bottom = viewport()->height() - top;
        const auto speed = [](int d) { return qMax(3, qRound((edge - d) * 11.0 / edge)); };
        m_step = top < edge ? -speed(top) : bottom < edge ? speed(bottom) : 0;
        if (!m_step)
            m_timer.stop();
        else if (!m_timer.isActive())
            m_timer.start();
        feedback(item, m_point);
    }

    std::optional<AppMenu::Layout> release(const DragItem &item, QPoint global)
    {
        const QPoint point = viewport()->mapFromGlobal(global);
        if (!viewport()->rect().contains(point))
            return std::nullopt;
        auto result = feedback(item, point);
        clear();
        return result;
    }

    void clear()
    {
        m_tracking = false;
        m_timer.stop();
        setMainHint(false);
        setRowHint(nullptr, 0);
    }

private:
    std::optional<AppMenu::Layout> feedback(const DragItem &item, QPoint point)
    {
        const bool main = promotionTarget && promotionTarget->isVisible()
            && promotionTarget->rect().contains(promotionTarget->mapFrom(viewport(), point));
        auto *row = !main && rowWidgetAt ? rowWidgetAt(point) : nullptr;
        const QString target = row ? row->property("appMenuId").toString() : QString();
        const bool after = row && row->mapFrom(viewport(), point).y() > row->height() / 2;
        std::optional<AppMenu::Layout> proposal;
        if ((main || (row && row->dropEnabled() && !target.isEmpty())) && currentLayout)
            proposal = AppMenu::outlineDrop(currentLayout(), item.id, target, after, item.fromQuick());
        setMainHint(main && proposal.has_value());
        if (proposal && row) {
            const auto *node = AppMenu::find(target);
            setRowHint(row, node && node->kind == AppMenu::Group ? 3 : after ? 2 : 1);
        } else {
            setRowHint(nullptr, 0);
        }
        return proposal;
    }

    void setMainHint(bool active)
    {
        if (!promotionTarget || promotionTarget->property("dropActive").toBool() == active)
            return;
        promotionTarget->setProperty("dropActive", active);
        promotionTarget->style()->unpolish(promotionTarget);
        promotionTarget->style()->polish(promotionTarget);
        promotionTarget->update();
    }

    void setRowHint(OutlineRowWidget *row, int hint)
    {
        if (m_row && m_row != row)
            m_row->setDropHint(0);
        m_row = row;
        if (row)
            row->setDropHint(hint);
    }

    QTimer m_timer;
    DragItem m_item;
    QPoint m_point;
    int m_step = 0;
    bool m_tracking = false;
    QPointer<OutlineRowWidget> m_row;
};

} // namespace MenuEditor
