#pragma once

#include "UiStyle.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QCursor>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QStylePainter>
#include <QTimer>

class PopupChoiceDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    int currentRow = -1;
    QModelIndex hoverIndex;
    bool keyboardNavigation = false;

    QSize sizeHint(const QStyleOptionViewItem &opt, const QModelIndex &idx) const override
    {
        const QString reason = idx.data(Qt::UserRole + 1).toString();
        // #110：设置窗按原型 .ap-pop-item 的 26px 行高；带禁用原因的行仍留两行。
        const auto *combo = qobject_cast<const QComboBox *>(parent());
        const bool apple = combo && combo->window()
                           && combo->window()->property("appleHig").toBool();
        if (!reason.isEmpty())
            return QSize(opt.rect.width(), 46);
        return QSize(opt.rect.width(), apple ? 26 : 30);
    }

    void paint(QPainter *p, const QStyleOptionViewItem &opt,
               const QModelIndex &idx) const override
    {
        p->save();
        p->setRenderHint(QPainter::Antialiasing, true);

        const bool enabled = idx.flags() & Qt::ItemIsEnabled;
        const bool hot = enabled && (keyboardNavigation
            ? (opt.state & QStyle::State_Selected) != 0 : idx == hoverIndex);
        const bool isCurrent = idx.row() == currentRow;
        const QString reason = idx.data(Qt::UserRole + 1).toString();
        // #110 只换设置窗这一套（顶层窗口带 appleHig 标记）：图片转换等其它
        // 对话框的同一个控件保持原有中性悬停，避免半套换肤。
        const auto *combo = qobject_cast<const QComboBox *>(parent());
        const bool apple = combo && combo->window()
                           && combo->window()->property("appleHig").toBool();
        const QColor hotText = apple ? QColor(Qt::white) : UiStyle::fluent::textColor();

        // 原型弹层内边距 5px 已由 QSS 给到，苹果档不再二次内缩；其它对话框保持原样。
        const int insetX = apple ? 0 : 2;
        QRect r = opt.rect.adjusted(insetX, 1, -insetX, -1);
        if (hot) {
            // #110：悬停/键盘命中项是 Apple Blue 蓝底白字圆角条（10px 弹层内 6px 条）。
            p->setPen(Qt::NoPen);
            p->setBrush(apple ? UiStyle::apple::accentColor()
                              : UiStyle::feedback::hover());
            p->drawRoundedRect(r, apple ? 6 : 6, apple ? 6 : 6);
        }
        if (!enabled)
            p->setOpacity(0.45);

        // 勾：当前值左侧 18px 区域，用两条线段画，不依赖位图。
        if (isCurrent) {
            QPen pen(hot ? hotText
                         : (apple ? UiStyle::apple::textColor()
                                  : UiStyle::fluent::textColor()),
                     1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p->setPen(pen);
            const qreal cx = r.left() + (apple ? 13 : 12);
            const qreal cy = r.top() + (reason.isEmpty() ? r.height() / 2.0
                                                          : 14.0);
            p->drawLine(QPointF(cx - 3, cy), QPointF(cx - 0.5, cy + 3));
            p->drawLine(QPointF(cx - 0.5, cy + 3), QPointF(cx + 4, cy - 3));
        }

        QFont f = opt.font;
        f.setPixelSize(apple ? 13 : 14);
        f.setWeight(QFont::Normal);
        p->setFont(f);
        p->setPen(hot ? hotText
                      : (enabled ? (apple ? UiStyle::apple::textColor()
                                          : UiStyle::fluent::textColor())
                                 : (apple ? UiStyle::apple::mutedColor()
                                          : UiStyle::fluent::descColor())));
        // 原型 .ap-pop-item：左内缩 6 + 勾选槽 14 + 间距 6 → 文字起点 26。
        const int textLeft = apple ? 26 : 24;
        const QRect textRect = reason.isEmpty()
            ? r.adjusted(textLeft, 0, -10, 0)
            : QRect(r.left() + textLeft, r.top() + 3, r.width() - textLeft - 10, 20);
        const QString text = p->fontMetrics().elidedText(
            idx.data(Qt::DisplayRole).toString(), Qt::ElideRight, textRect.width());
        p->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, text);

        // 禁用原因：次行小字，始终可见，不用悬停才看到。
        if (!reason.isEmpty()) {
            QFont rf = opt.font;
            rf.setPixelSize(12);
            p->setFont(rf);
            p->setPen(UiStyle::apple::mutedColor());
            const QRect rr(r.left() + textLeft, r.top() + 23, r.width() - textLeft - 10, 18);
            p->drawText(rr, Qt::AlignLeft | Qt::AlignVCenter,
                        p->fontMetrics().elidedText(reason, Qt::ElideRight, rr.width()));
        }

        p->restore();
    }
};

class PopupComboBox : public QComboBox
{
public:
    explicit PopupComboBox(QWidget *parent = nullptr) : QComboBox(parent)
    {
        auto *d = new PopupChoiceDelegate(this);
        m_delegate = d;
        view()->setItemDelegate(d);
        view()->installEventFilter(this);
        view()->viewport()->installEventFilter(this);
        view()->window()->installEventFilter(this);
        m_pointerTimer.setInterval(16);
        connect(&m_pointerTimer, &QTimer::timeout, this, [this]() {
            const QPoint pointer = QCursor::pos();
            if (pointer == m_lastPointer)
                return;
            m_lastPointer = pointer;
            m_delegate->keyboardNavigation = false;
            QWidget *viewport = view()->viewport();
            const QPoint local = viewport->mapFromGlobal(pointer);
            m_delegate->hoverIndex = viewport->rect().contains(local)
                ? view()->indexAt(local) : QModelIndex();
            viewport->update();
        });
        setCursor(Qt::PointingHandCursor);
        setProperty("fluent", QStringLiteral("v2"));
        // #110 毛玻璃弹层：顶层弹窗必须自身透明，10px 圆角才不会被方形窗口底吃掉。
        view()->window()->setAttribute(Qt::WA_TranslucentBackground, true);
        view()->setFrameShape(QFrame::NoFrame);
    }

    // 弹出前按最长值 + 原因算宽度：最小与按钮同宽，最大 290，屏幕边缘交给 Qt。
    void showPopup() override
    {
        int need = width();
        const QFontMetrics fm(font());
        for (int i = 0; i < count(); ++i) {
            int w = fm.horizontalAdvance(itemText(i)) + 44;
            const QString reason = itemData(i, Qt::UserRole + 1).toString();
            if (!reason.isEmpty())
                w = qMax(w, fm.horizontalAdvance(reason) + 44);
            need = qMax(need, w);
        }
        view()->setMinimumWidth(qMin(need, 290));
        m_delegate->currentRow = currentIndex();
        m_delegate->hoverIndex = {};
        if (count() == 0)
            return;
        setPopupOpen(true);
        QComboBox::showPopup();
        // #110 原型 .ap-pop-menu.flip-up：贴近屏幕底边时整体翻到触发器上方，
        // 保证列表不被任务栏/屏幕下缘裁掉（Qt 在部分平台只做屏幕内平移）。
        QWidget *popup = view() ? view()->window() : nullptr;
        if (popup && popup != this && popup->isVisible()) {
            const QPoint anchor = mapToGlobal(QPoint(width() / 2, height()));
            QScreen *screen = QGuiApplication::screenAt(anchor);
            if (!screen)
                screen = QGuiApplication::primaryScreen();
            if (screen) {
                const QRect avail = screen->availableGeometry();
                QRect geo = popup->geometry();
                const int margin = 4;
                if (geo.bottom() > avail.bottom() - margin) {
                    const int aboveBottom = mapToGlobal(QPoint(0, 0)).y() - margin;
                    const int top = qMax(avail.top() + margin, aboveBottom - geo.height());
                    if (top < geo.top())
                        popup->move(geo.left(), top);
                }
            }
        }
    }

protected:
    void hidePopup() override
    {
        QComboBox::hidePopup();
        setPopupOpen(false);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        m_delegate->keyboardNavigation = true;
        QComboBox::keyPressEvent(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_delegate->keyboardNavigation = false;
        QComboBox::mousePressEvent(event);
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (m_popupOpen && event->type() == QEvent::KeyPress) {
            m_delegate->keyboardNavigation = true;
            view()->viewport()->update();
        } else if (event->type() == QEvent::Hide && watched == view()->viewport()) {
            setPopupOpen(false);
        }
        return QComboBox::eventFilter(watched, event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QStylePainter p(this);
        QStyleOptionComboBox option;
        initStyleOption(&option);
        option.subControls &= ~QStyle::SC_ComboBoxArrow;
        p.drawComplexControl(QStyle::CC_ComboBox, option);
        p.drawControl(QStyle::CE_ComboBoxLabel, option);
        p.setRenderHint(QPainter::Antialiasing, true);
        // 原型 .ap-select-chev：设置窗是右侧 16×16 的 Apple Blue 圆角徽章 + 白色小箭头，
        // 其它对话框仍是原来的灰色细箭头（同一个控件，不半套换肤）。
        const bool apple = window() && window()->property("appleHig").toBool();
        const qreal cy = height() / 2.0;
        const qreal direction = m_popupOpen ? -1.0 : 1.0;
        if (apple) {
            const QRectF badge(width() - 5 - 16, cy - 8, 16, 16);
            p.setPen(Qt::NoPen);
            p.setBrush(UiStyle::apple::accentColor());
            p.drawRoundedRect(badge, 4.5, 4.5);
            p.setPen(QPen(QColor(Qt::white), 1.5, Qt::SolidLine,
                          Qt::RoundCap, Qt::RoundJoin));
            const qreal bx = badge.center().x();
            const qreal by = badge.center().y();
            p.drawLine(QPointF(bx - 3.5, by - 1.5 * direction),
                       QPointF(bx, by + 2.0 * direction));
            p.drawLine(QPointF(bx, by + 2.0 * direction),
                       QPointF(bx + 3.5, by - 1.5 * direction));
            return;
        }
        p.setPen(QPen(UiStyle::apple::mutedColor(), 1.5, Qt::SolidLine,
                      Qt::RoundCap, Qt::RoundJoin));
        const qreal cx = width() - 15;
        p.drawLine(QPointF(cx - 3.5, cy - 1.5 * direction),
                   QPointF(cx, cy + 2.0 * direction));
        p.drawLine(QPointF(cx, cy + 2.0 * direction),
                   QPointF(cx + 3.5, cy - 1.5 * direction));
    }

private:
    void setPopupOpen(bool open)
    {
        if (m_popupOpen == open)
            return;
        m_popupOpen = open;
        if (open) {
            m_lastPointer = QCursor::pos();
            m_pointerTimer.start();
        } else {
            m_pointerTimer.stop();
            m_delegate->hoverIndex = {};
            m_delegate->keyboardNavigation = false;
        }
        for (QWidget *row : window()->findChildren<QWidget *>(QStringLiteral("settingRow"))) {
            if (!row->isVisible())
                continue;
            row->setProperty("popupSuppressHover", open);
            row->style()->unpolish(row);
            row->style()->polish(row);
            row->update();
        }
        update();
    }

    PopupChoiceDelegate *m_delegate = nullptr;
    bool m_popupOpen = false;
    QPoint m_lastPointer;
    QTimer m_pointerTimer;
};
