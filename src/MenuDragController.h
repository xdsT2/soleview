#pragma once

#include "MenuCatalog.h"
#include "MenuIcons.h"

#include <QApplication>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPointer>
#include <QToolTip>

#include <functional>

namespace MenuEditor {

struct DragItem {
    QString id;
    int quickIndex = -1;
    bool fromQuick() const { return quickIndex >= 0; }
};

// 两个编辑区共用窗内手势。只在按下至释放期间监听，保留 Qt 的隐式鼠标捕获。
// 先结束手势再提交，避免写盘失败弹窗或重建行控件时重入拖动。
class DragController final : public QObject
{
public:
    explicit DragController(QWidget *page) : QObject(page) {}

    std::function<void(const DragItem &, QPoint)> hover;
    std::function<void(const DragItem &, QPoint)> drop;
    std::function<void()> clear;

    void press(QWidget *source, QPoint global, const DragItem &item)
    {
        if (m_source)
            finish();
        m_source = source;
        m_item = item;
        m_origin = global;
        qApp->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        const auto type = event->type();
        if (!m_source || (object == m_source && (type == QEvent::Hide
                                                || type == QEvent::UngrabMouse))
            || (type == QEvent::WindowDeactivate && object == m_source->window())) {
            finish();
            return false;
        }
        if (type == QEvent::ShortcutOverride) {
            event->accept();
            return true;
        }
        if (type == QEvent::KeyPress) {
            // 拖动时不让 Delete、方向键、快捷键等改变被拖对象。
            if (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
                finish();
            return true;
        }
        if (type != QEvent::MouseMove && type != QEvent::MouseButtonRelease)
            return false;
        auto *mouse = static_cast<QMouseEvent *>(event);
        const QPoint global = mouse->globalPosition().toPoint();
        if (type == QEvent::MouseButtonRelease) {
            if (mouse->button() != Qt::LeftButton)
                return false;
            const bool moved = m_active;
            const DragItem item = m_item;
            finish(!moved);
            if (moved && drop)
                drop(item, global);
            return moved;
        }
        if (!(mouse->buttons() & Qt::LeftButton)) {
            finish();
            return false;
        }
        if (!m_active) {
            const QPoint delta = global - m_origin;
            if (QPoint::dotProduct(delta, delta) < 25)
                return false;
            m_active = true;
            QToolTip::hideText();
            if (!m_item.fromQuick() && !m_source->graphicsEffect()) {
                m_dim = new QGraphicsOpacityEffect(m_source);
                m_dim->setOpacity(0.32);
                m_source->setGraphicsEffect(m_dim);
            }
            showGhost();
        }
        if (m_ghost) {
            m_ghost->move(m_ghost->parentWidget()->mapFromGlobal(global)
                          - m_ghost->rect().center());
            m_ghost->show();
            m_ghost->raise();
        }
        if (hover)
            hover(m_item, global);
        return true;
    }

private:
    void finish(bool click = false)
    {
        qApp->removeEventFilter(this);
        if (m_ghost) {
            m_ghost->hide();
            m_ghost->deleteLater();
            m_ghost.clear();
        }
        if (m_dim && m_source && m_source->graphicsEffect() == m_dim)
            m_source->setGraphicsEffect(nullptr);
        m_dim.clear();
        m_source.clear();
        if (!click && clear)
            clear();
        m_active = false;
    }

    void showGhost()
    {
        const auto *node = AppMenu::find(m_item.id);
        if (!node)
            return;
        auto *label = new QLabel(m_source->window());
        label->setObjectName(QStringLiteral("appMenuDragGhost"));
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        label->setFocusPolicy(Qt::NoFocus);
        const QString text = m_item.fromQuick() ? AppMenu::quickLabel(m_item.id)
                                               : AppMenu::label(m_item.id);
        QFont font = m_source->font();
        font.setPixelSize(12);
        const QSize size(11 * 2 + 16 + 7 + QFontMetrics(font).horizontalAdvance(text) + 2, 30);
        const qreal scale = m_source->devicePixelRatioF();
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
        label->setPixmap(image);
        label->resize(size);
        auto *shadow = new QGraphicsDropShadowEffect(label);
        shadow->setBlurRadius(28 * scale);
        shadow->setOffset(0, 10 * scale);
        shadow->setColor(QColor(0, 0, 0, 107));
        label->setGraphicsEffect(shadow);
        m_ghost = label;
    }

    QPointer<QWidget> m_source;
    QPointer<QLabel> m_ghost;
    QPointer<QGraphicsOpacityEffect> m_dim;
    DragItem m_item;
    QPoint m_origin;
    bool m_active = false;
};

} // namespace MenuEditor
