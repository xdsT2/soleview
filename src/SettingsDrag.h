#pragma once

#include <QApplication>
#include <QGraphicsDropShadowEffect>
#include <QGraphicsOpacityEffect>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPointer>
#include <QToolTip>

#include <functional>

// 设置窗口内部的指针手势。只在按下至释放间监听，保留 Qt 的隐式鼠标捕获。
// Item 是页面自己的值类型，不向外部应用传递拖放数据。命中和提交规则由页面负责。
// 先结束手势再提交，避免写盘失败弹窗或重建行控件时重入拖动。
template<class Item>
class SettingsDrag : public QObject
{
public:
    SettingsDrag(QWidget *page, const QString &name, QPoint offset = {})
        : QObject(page), m_name(name), m_offset(offset) {}

    std::function<void(const Item &, QPoint)> hover;
    std::function<void(const Item &, QPoint)> drop;
    std::function<void()> clear;

    void press(QWidget *source, QPoint global, const Item &item, bool dimSource)
    {
        if (m_source)
            finish();
        m_dimSource = dimSource;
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
        if (type == QEvent::ToolTip && m_active)
            return true;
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
            const Item item = m_item;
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
            if (m_dimSource && !m_source->graphicsEffect()) {
                m_dim = new QGraphicsOpacityEffect(m_source);
                m_dim->setOpacity(0.32);
                m_source->setGraphicsEffect(m_dim);
            }
            showGhost();
        }
        if (m_ghost) {
            auto *host = m_ghost->parentWidget();
            const QPoint local = host->mapFromGlobal(global);
            const QPoint pos = local - m_ghost->rect().center() + m_offset;
            m_ghost->move(qBound(0, pos.x(), qMax(0, host->width() - m_ghost->width())),
                          qBound(0, pos.y(), qMax(0, host->height() - m_ghost->height())));
            m_ghost->show();
            m_ghost->raise();
        }
        if (hover)
            hover(m_item, global);
        return true;
    }

private:
    virtual QPixmap badge(const Item &item, QWidget *source) const = 0;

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
        const QPixmap image = badge(m_item, m_source);
        if (image.isNull())
            return;
        auto *label = new QLabel(m_source->window());
        label->setObjectName(m_name);
        label->setAttribute(Qt::WA_TransparentForMouseEvents);
        label->setFocusPolicy(Qt::NoFocus);
        label->setPixmap(image);
        label->resize(image.deviceIndependentSize().toSize());
        auto *shadow = new QGraphicsDropShadowEffect(label);
        shadow->setBlurRadius(28);
        shadow->setOffset(0, 10);
        shadow->setColor(QColor(0, 0, 0, 107));
        label->setGraphicsEffect(shadow);
        m_ghost = label;
    }

    QPointer<QWidget> m_source;
    QPointer<QLabel> m_ghost;
    QPointer<QGraphicsOpacityEffect> m_dim;
    const QString m_name;
    const QPoint m_offset;
    Item m_item;
    bool m_dimSource = false;
    QPoint m_origin;
    bool m_active = false;
};
