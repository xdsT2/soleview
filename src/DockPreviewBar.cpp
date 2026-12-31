#include "DockPreviewBar.h"

#include "AppIcon.h"
#include "Config.h"
#include "DockLabels.h"
#include "UiStyle.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QToolTip>

namespace {
constexpr int kDockBtn = 30;
constexpr int kDockGap = 3;
constexpr int kDockSep = 13;
constexpr int kDockPad = 8;

int dockEntryWidth(const QString &key)
{
    if (key == QLatin1String(DockLayout::Key::Separator))
        return kDockSep;
    if (key == QLatin1String(DockLayout::Key::Pager))
        return kDockBtn * 2 + 8 + 40;   // 预览里滑条画 40px 示意
    if (key == QLatin1String(DockLayout::Key::ZoomValue))
        return qMax(74, QFontMetrics(UiStyle::font(10)).horizontalAdvance(dockKeyLabel(key)) + 12);
    return kDockBtn;
}

void drawDockZoomCapsule(QPainter &p, const QRectF &r, const QString &text)
{
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(UiStyle::dockPreview::capsuleBg());
    p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    p.setFont(UiStyle::font(10));
    p.setPen(UiStyle::dockPreview::capsuleInk());
    p.drawText(r, Qt::AlignCenter, text);
    p.restore();
}

} // namespace

DockPreviewBar::DockPreviewBar(QScrollArea *host) : QWidget(host), m_host(host)
{
    setObjectName(QStringLiteral("dockPreviewBar"));
    setAccessibleName(QCoreApplication::translate("SettingsDialog", "工具栏按钮"));
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setFixedHeight(44);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void DockPreviewBar::setState(const DockEdit::Change &state)
{
    m_state = state;
    const int count = m_state.order.size();
    if (m_state.selected < 0 || m_state.selected >= count)
        m_state.selected = -1;
    m_focused = m_state.selected >= 0 ? m_state.selected : qBound(0, m_focused, qMax(0, count - 1));
    clearDrag();
    updateMetrics();
    if (m_state.selected >= 0)
        QTimer::singleShot(0, this, &DockPreviewBar::revealFocus);
}

void DockPreviewBar::setStyleKey(const QString &key)
{
    if (m_style == key)
        return;
    m_style = key;
    updateMetrics();
}

int DockPreviewBar::horizontalPad() const
{
    return kDockPad + (m_style == QLatin1String("capsule") ? 6 : 0);
}

QSize DockPreviewBar::sizeHint() const
{
    return { horizontalPad() * 2 + (m_cells.isEmpty() ? 0 : m_cells.last().right() + 1), 44 };
}

int DockPreviewBar::contentStart() const
{
    return qMax(0, (width() - sizeHint().width()) / 2) + horizontalPad();
}

void DockPreviewBar::updateMetrics()
{
    int x = 0;
    m_cells.clear();
    for (const QString &key : m_state.order) {
        const int w = dockEntryWidth(key);
        m_cells.append(QRect(x, 7, w, kDockBtn));
        x += w + kDockGap;
    }
    setMinimumWidth(sizeHint().width());
    updateGeometry();
    update();
}

QRect DockPreviewBar::cellRect(int index) const
{
    return m_cells.value(index).translated(contentStart(), 0);
}

int DockPreviewBar::indexAt(QPoint local) const
{
    for (int i = 0; i < m_cells.size(); ++i) {
        if (cellRect(i).adjusted(-1, -2, 2, 2).contains(local))
            return i;
    }
    return -1;
}

int DockPreviewBar::insertionAt(QPoint local) const
{
    if (!rect().contains(local) || m_cells.isEmpty())
        return -1;
    for (int i = 0; i < m_cells.size(); ++i) {
        const QRect cell = cellRect(i);
        if (local.x() < cell.left() + cell.width() / 2)
            return i;
    }
    return m_cells.size() - 1; // 锁的右半边和右留白也指向锁前
}

void DockPreviewBar::feedback(int source, int before)
{
    if (m_source == source && m_before == before)
        return;
    m_source = source;
    m_before = before;
    m_hovered = -1;
    update();
}

void DockPreviewBar::clearDrag()
{
    m_pressed.reset();
    m_source = m_before = m_hovered = -1;
    update();
}

void DockPreviewBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const int barWidth = m_style == QLatin1String("edge") ? width() : qMin(width(), sizeHint().width() + 32);
    const QRectF r((width() - barWidth) / 2.0 + 0.5, 0.5, barWidth - 1.0, height() - 1.0);
    // #110：原型 .ap-dock-bar-live —— card-solid 底 + 强发丝描边 + 44 高，
    // 胶囊档全圆角、贴底档只留下方圆角。
    const qreal radius = m_style == QLatin1String("capsule") ? r.height() / 2.0
                    : m_style == QLatin1String("edge")    ? 9.0
                                                           : 10.0;
    QPainterPath shape;
    if (m_style == QLatin1String("edge")) {
        shape.addRoundedRect(r, radius, radius);
        QPainterPath squareTop;
        squareTop.addRect(QRectF(r.left(), r.top(), r.width(), radius));
        shape = shape.united(squareTop);
    } else {
        shape.addRoundedRect(r, radius, radius);
    }
    p.setPen(m_before >= 0 ? QPen(UiStyle::apple::accentColor(), 1.3)
                           : QPen(UiStyle::apple::lineStrongColor(), 1));
    p.setBrush(UiStyle::isLight() ? QColor(255, 255, 255, 235) : QColor(0x28, 0x28, 0x2b));
    p.drawPath(shape);

    for (int i = 0; i < m_cells.size(); ++i) {
        p.save();
        if (i == m_source)
            p.setOpacity(0.32);
        paintEntry(p, i, cellRect(i));
        p.restore();
    }
    if (m_before >= 0) {
        const QRect cell = cellRect(m_before);
        const qreal x = cell.left() - kDockGap / 2.0;
        p.setPen(QPen(UiStyle::apple::accentColor(), 2.5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(x, 6), QPointF(x, height() - 6));
    }
}

void DockPreviewBar::paintEntry(QPainter &p, int index, const QRect &cell) const
{
    const QString &key = m_state.order.at(index);
    const bool selected = index == m_state.selected;
    const QColor accent = UiStyle::apple::accentColor();
    const QColor cellInk = selected ? accent : UiStyle::apple::textColor();
    if (selected || index == m_hovered) {
        p.setPen(selected ? QPen(accent, 1.2) : QPen(Qt::NoPen));
        p.setBrush(selected ? UiStyle::apple::accentSoftColor() : UiStyle::apple::hoverColor());
        p.drawRoundedRect(QRectF(cell), 7, 7);
    }
    if (index == m_focused && hasFocus() && (m_keyboardFocus || property("kbFocus").toBool())) {
        p.setPen(QPen(UiStyle::hud::focusRing(), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(cell).adjusted(1, 1, -1, -1), 7, 7);
    }
    if (DockLayout::isSeparator(key)) {
        p.setPen(QPen(selected ? accent : UiStyle::dockPreview::separator(), 1.5));
        p.drawLine(QPointF(cell.center().x() + 0.5, cell.top() + 5),
                   QPointF(cell.center().x() + 0.5, cell.bottom() - 5));
        return;
    }
    if (key == QLatin1String(DockLayout::Key::Pager)) {
        // #124 保持与主窗口一致，两颗翻页键位于滑条左侧。
        const QRectF left(cell.left(), cell.center().y() - 9, 18, 18);
        const QRectF right(cell.left() + 19, cell.center().y() - 9, 18, 18);
        AppIcon::paint(p, QStringLiteral("chevron-left"), left, cellInk);
        AppIcon::paint(p, QStringLiteral("chevron-right"), right, cellInk);
        const qreal trackL = cell.left() + 42;
        const qreal trackR = cell.right() - 4;
        if (m_style == QLatin1String("capsule")) {
            // #124：长胶囊预览同步为 20px（示意）凹槽长胶囊轨迹 + 白色圆球。
            const qreal th = 20.0;
            const QRectF groove(trackL, cell.center().y() - th / 2.0 + 0.5,
                                trackR - trackL, th);
            p.setPen(QPen(UiStyle::isLight() ? QColor(0, 0, 0, 36)
                                             : QColor(255, 255, 255, 24), 0.8));
            p.setBrush(UiStyle::isLight() ? QColor(214, 216, 221, 235)
                                          : QColor(14, 15, 18, 235));
            p.drawRoundedRect(groove, th / 2.0, th / 2.0);
            const QPointF c(trackL + 8 + (trackR - trackL - 16) * 0.35,
                            groove.center().y());
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 90));
            p.drawEllipse(c + QPointF(0, 1.0), 6.0, 6.0);
            p.setBrush(QColor(0xF5, 0xF5, 0xF7));
            p.drawEllipse(c, 5.5, 5.5);
        } else {
            const qreal trackHeight = 3;
            const QRectF track(trackL, cell.center().y() - trackHeight / 2,
                               trackR - trackL, trackHeight);
            p.setPen(Qt::NoPen);
            p.setBrush(UiStyle::dockPreview::track());
            p.drawRoundedRect(track, 1.5, 1.5);
            p.setBrush(Qt::white);
            p.setPen(QPen(QColor(0, 0, 0, 55), 1));
            p.drawEllipse(QPointF(track.center().x() - track.width() * 0.15,
                                  track.center().y()), 5, 5);
        }
    } else if (key == QLatin1String(DockLayout::Key::Lock)) {
        const bool locked = Config::instance().dockLocked();
        AppIcon::paint(p, QLatin1String(locked ? "lock-closed" : "lock-open"),
                       QRectF(cell.left() + 6, cell.top() + 6, 18, 18), cellInk,
                       locked ? AppIcon::Style::Filled : AppIcon::Style::Regular);
    } else if (key == QLatin1String(DockLayout::Key::ZoomValue)) {
        drawDockZoomCapsule(p, QRectF(cell.left(), cell.center().y() - 10, cell.width(), 20),
                            dockKeyLabel(key));
    } else {
        const QString id = DockLayout::iconId(key);
        if (!id.isEmpty())
            AppIcon::paint(p, id, QRectF(cell.left() + 6, cell.top() + 6, 18, 18), cellInk);
    }
}

void DockPreviewBar::select(int index)
{
    m_state.selected = m_state.selected == index ? -1 : index;
    if (onSelection)
        onSelection();
    update();
}

void DockPreviewBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return QWidget::mousePressEvent(event);
    m_keyboardFocus = false;
    m_pressed = indexAt(event->position().toPoint());
    if (*m_pressed >= 0) {
        m_focused = *m_pressed;
        const QString key = m_state.order.at(m_focused);
        if (key != QLatin1String(DockLayout::Key::Lock) && onPress)
            onPress(event->globalPosition().toPoint(), { key, m_focused });
    }
    event->accept();
    update();
}

void DockPreviewBar::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return QWidget::mouseReleaseEvent(event);
    const int index = indexAt(event->position().toPoint());
    if (m_pressed == index)
        select(index);
    m_pressed.reset();
    event->accept();
}

void DockPreviewBar::mouseMoveEvent(QMouseEvent *event)
{
    const int index = indexAt(event->position().toPoint());
    if (index == m_hovered)
        return;
    m_hovered = index;
    if (index < 0) {
        unsetCursor();
        QToolTip::hideText();
    } else {
        const auto &key = m_state.order.at(index);
        setCursor(key == QLatin1String(DockLayout::Key::Lock) ? Qt::PointingHandCursor
                                                               : Qt::OpenHandCursor);
        if (event->buttons() == Qt::NoButton)
            QToolTip::showText(event->globalPosition().toPoint(), dockKeyLabel(key), this,
                               cellRect(index));
    }
    update();
}

void DockPreviewBar::leaveEvent(QEvent *)
{
    m_hovered = -1;
    update();
}

void DockPreviewBar::revealFocus()
{
    if (m_focused < 0 || m_cells.isEmpty())
        return;
    const QRect cell = cellRect(m_focused);
    auto *bar = m_host->horizontalScrollBar();
    const int visible = m_host->viewport()->width();
    if (cell.left() < bar->value())
        bar->setValue(cell.left() - 4);
    else if (cell.right() >= bar->value() + visible)
        bar->setValue(cell.right() + 5 - visible);
}

void DockPreviewBar::keyPressEvent(QKeyEvent *event)
{
    if (m_cells.isEmpty())
        return QWidget::keyPressEvent(event);
    const int last = m_cells.size() - 1;
    const DockEdit::Item item{ m_state.order.at(m_focused), m_focused };
    const int key = event->key();
    m_keyboardFocus = true;
    if (event->modifiers() == Qt::ControlModifier && (key == Qt::Key_Left || key == Qt::Key_Right)) {
        const int before = m_focused + (key == Qt::Key_Left ? -1 : 2);
        if (const auto next = DockEdit::place(m_state.order, item, before); next && onChange)
            onChange(*next);
    } else if (event->modifiers() != Qt::NoModifier) {
        return QWidget::keyPressEvent(event);
    } else {
        switch (key) {
        case Qt::Key_Left: m_focused = qMax(0, m_focused - 1); break;
        case Qt::Key_Right: m_focused = qMin(last, m_focused + 1); break;
        case Qt::Key_Home: m_focused = 0; break;
        case Qt::Key_End: m_focused = last; break;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            if (!event->isAutoRepeat())
                select(m_focused);
            break;
        case Qt::Key_Delete:
            if (!event->isAutoRepeat()) {
                if (const auto next = DockEdit::remove(m_state.order, item); next && onChange)
                    onChange(*next);
            }
            break;
        default: return QWidget::keyPressEvent(event);
        }
    }
    revealFocus();
    update();
    event->accept();
}
