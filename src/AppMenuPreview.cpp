#include "AppMenuPreview.h"

#include <QApplication>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QScreen>
#include <QShowEvent>
#include <QTimer>
#include <QToolTip>

#include "MenuIcons.h"
#include "MenuMark.h"
#include "MenuRowColumns.h"
#include "UiStyle.h"

// 设置页使用紧凑行高和真实菜单的配色、列宽规则，
// 只做两层内的呈现与定位，不执行任何命令。

namespace {
constexpr int kRowH         = 30;
constexpr int kQuickH       = 48;
constexpr int kIconSize     = 16;
constexpr int kIconPadX     = 8;
constexpr int kIconTextGap  = 8;
constexpr int kMenuRadius   = 10;
constexpr int kRowRadius    = 6;
constexpr int kPad          = 5;    // 描边内边距（与 QMenu 的 4+1 对齐）
constexpr int kPopupGap     = 4;    // 两层之间
constexpr int kSepH         = 9;    // 分段线占位高度
constexpr int kMinPreviewW  = 160;  // 900 最低窗压缩下限
constexpr int kPreviewW     = 256;  // 一级固定宽度（1440 / 1068 同值）
constexpr int kPopupW       = 238;  // 二级起宽

namespace MenuStyle = UiStyle::apple::main;

QFont quickLabelFont(QFont font)
{
    font.setPixelSize(10);
    return font;
}

int labelSpace(const QRectF &row, const MenuRowColumns &columns)
{
    return columns.labelWidth(kIconPadX + kIconSize + kIconTextGap, row.width() - kIconPadX);
}

int quickLabelSpace(const QRectF &row)
{
    return qMax(0, int(row.width()) - 2);
}

void drawArrow(QPainter &p, const QPointF &rightCenter, bool enabled)
{
    const QPen pen(enabled ? MenuStyle::menuShortcut() : MenuStyle::tertiary(), 1.5);
    QPen cap = pen;
    cap.setCapStyle(Qt::RoundCap);
    cap.setJoinStyle(Qt::RoundJoin);
    p.setPen(cap);
    p.setBrush(Qt::NoBrush);
    QPainterPath path;
    path.moveTo(rightCenter.x() - 3.6, rightCenter.y() - 4.2);
    path.lineTo(rightCenter.x() + 1.2, rightCenter.y());
    path.lineTo(rightCenter.x() - 3.6, rightCenter.y() + 4.2);
    p.drawPath(path);
}

// 菜单表面：圆角 10 + 1px 描边，与 CtxMenu 一致（投影由 DWM 负责）。
void paintSurface(QPainter &p, const QRectF &surface)
{
    QPainterPath bg;
    bg.addRoundedRect(surface.adjusted(0.5, 0.5, -0.5, -0.5), kMenuRadius, kMenuRadius);
    p.fillPath(bg, MenuStyle::menuSolid());
    p.setPen(QPen(MenuStyle::menuBorder(), 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawPath(bg);
}

// 一行菜单的列布局（与 CtxMenu::paintEvent 的正文行同一套）：
// 图标 16 → 8px → 标签 → 勾/点列 → 快捷键列(≥76) → 箭头 12。
template <typename Rows>
QString nextRow(const Rows &rows, const QString &active, int delta)
{
    int start = delta > 0 ? -1 : int(rows.size());
    for (int i = 0; i < rows.size(); ++i) {
        if (rows.at(i).id == active) {
            start = i;
            break;
        }
    }
    for (int i = start + delta; i >= 0 && i < rows.size(); i += delta) {
        const auto &row = rows.at(i);
        if (!row.separator && row.enabled)
            return row.id;
    }
    return active;
}

template <typename RowT, typename RectT>
void paintRows(QPainter &p, const QVector<RowT> &rows, const QVector<RectT> &rowRects,
               const QString &hotId, const QString &pressedId, const QFont &fLabel,
               const QFont &fShort, bool drawFocusRing)
{
    const QColor feedback = !pressedId.isEmpty() && hotId == pressedId
        ? UiStyle::feedback::press() : UiStyle::feedback::hover();
    const QFontMetrics fmL(fLabel);
    const QFontMetrics fmS(fShort);
    const QFont quickFont = quickLabelFont(fShort);
    const QFontMetrics fmQuick(quickFont);

    for (int i = 0; i < rows.size() && i < rowRects.size(); ++i) {
        const RowT &r = rows.at(i);
        const QRectF row = rowRects.at(i);
        const bool hot = !hotId.isEmpty() && r.id == hotId && !r.separator;
        if (r.quick) {
            const QColor ink = !r.enabled ? MenuStyle::tertiary()
                             : r.danger ? MenuStyle::danger() : MenuStyle::text();
            if (hot && r.enabled) {
                p.setPen(Qt::NoPen);
                p.setBrush(feedback);
                p.drawRoundedRect(row.adjusted(1, 1, -1, -1), 7, 7);
            }
            MenuIcons::paint(p, r.icon, QRectF(row.center().x() - 8, row.top() + 6, 16, 16), ink);
            p.setFont(quickFont);
            p.setPen(ink);
            p.drawText(row.adjusted(1, 22, -1, -3), Qt::AlignCenter,
                       fmQuick.elidedText(r.label, Qt::ElideRight, quickLabelSpace(row)));
            continue;
        }
        if (r.separator) {
            // 分段线：左右内缩 7px，与 CtxMenu 的分隔线同规格
            p.setPen(QPen(MenuStyle::hairline(), 1.0));
            const qreal y = int(row.center().y()) + 0.5;
            p.drawLine(QPointF(row.left() + 7, y), QPointF(row.right() - 7, y));
            continue;
        }
        const bool enabled = r.enabled;
        if (hot && enabled) {
            QPainterPath path;
            path.addRoundedRect(row.adjusted(1, 1, -1, -1), kRowRadius, kRowRadius);
            p.fillPath(path, feedback);
        }

        const qreal iconX = row.left() + kIconPadX;
        const qreal iconY = row.center().y() - kIconSize / 2.0;
        qreal x = iconX + kIconSize + kIconTextGap;

        const qreal right = row.right() - kIconPadX;
        const MenuRowColumns columns(fmS, r.shortcut, r.isGroup, r.checked || r.radio);
        const QColor ink = !enabled ? MenuStyle::tertiary()
                         : r.danger ? MenuStyle::danger() : MenuStyle::text();
        if (!r.icon.isEmpty())
            MenuIcons::paint(p, r.icon, QRectF(iconX, iconY, kIconSize, kIconSize), ink);
        p.setFont(fLabel);
        p.setPen(ink);
        const int labelAvail = labelSpace(row, columns);
        const QString label = fmL.elidedText(r.label, Qt::ElideRight, labelAvail);
        p.drawText(QRectF(x, row.top(), labelAvail, row.height()),
                   Qt::AlignVCenter | Qt::AlignLeft, label);

        if (r.checked) {
            const QPointF center(columns.markCenter(right), row.center().y());
            MenuMark::drawCheck(p, center, enabled ? MenuStyle::accentHi() : MenuStyle::tertiary(), r.radio);
        }

        if (!r.shortcut.isEmpty()) {
            p.setFont(fShort);
            p.setPen(enabled ? MenuStyle::menuShortcut() : MenuStyle::tertiary());
            p.drawText(QRectF(columns.shortcutLeft(right), row.top(), columns.shortcutWidth, row.height()),
                       Qt::AlignVCenter | Qt::AlignRight, r.shortcut);
        }

        if (r.isGroup) {
            drawArrow(p, QPointF(right - MenuRowColumns::arrowWidth + 3.0, row.center().y()), enabled);
        }

        if (drawFocusRing && hot) {
            p.setPen(QPen(MenuStyle::accentRing(), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(row.adjusted(1, 1, -1, -1), kRowRadius, kRowRadius);
        }
    }
}

template <typename RowT>
int menuContentWidth(const QVector<RowT> &rows, const QFont &fLabel, const QFont &fShort)
{
    const QFontMetrics fmL(fLabel);
    const QFontMetrics fmS(fShort);
    int content = 0;
    for (const RowT &r : rows) {
        if (r.separator)
            continue;
        const MenuRowColumns columns(fmS, r.shortcut, r.isGroup, r.checked || r.radio);
        const int w = 2 * kIconPadX + kIconSize + kIconTextGap
                      + fmL.horizontalAdvance(r.label) + columns.trailingWidth;
        content = qMax(content, w);
    }
    return content + kPad * 2 + 2;
}

QRect screenRectFor(const QPoint &globalPoint)
{
    QScreen *screen = QGuiApplication::screenAt(globalPoint);
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    return screen ? screen->availableGeometry() : QRect(0, 0, 1920, 1080);
}
} // namespace

// ===========================================================================
// AppMenuPreview
// ===========================================================================

AppMenuPreview::AppMenuPreview(QWidget *parent) : QFrame(parent)
{
    setFrameShape(QFrame::NoFrame);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setMinimumWidth(kMinPreviewW);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    m_labelFont = UiStyle::font(13);
    m_shortcutFont = UiStyle::font(11);
    m_popup = new Popup(this);
    m_popup->installEventFilter(this);
}

QSize AppMenuPreview::sizeHint() const
{
    int h = kPad * 2;
    bool quick = false;
    for (const Row &r : m_rows) {
        if (r.quick) {
            if (!quick)
                h += kQuickH;
            quick = true;
        } else {
            h += r.separator ? kSepH : kRowH;
        }
    }
    return QSize(kPreviewW, qMax(h, kRowH + kPad * 2));
}

void AppMenuPreview::setModel(const QVector<Row> &level1,
                              const QHash<QString, QVector<Row>> &children,
                              const QString &expandedId)
{
    m_rows = level1;
    m_children = children;
    m_hoverId.clear();
    m_pressedId.clear();

    const QString want = expandedId.isEmpty() ? m_expandedId : expandedId;
    bool exists = false;
    for (const Row &r : std::as_const(m_rows)) {
        if (r.id == want && r.isGroup && m_children.contains(r.id)) {
            exists = true;
        }
    }
    if (!exists) {
        closePopup();
        m_expandedId.clear();
    } else {
        m_expandedId = want;
    }

    bool activeOk = false;
    for (const Row &r : std::as_const(m_rows)) {
        if (r.id == m_activeId) {
            activeOk = true;
        }
    }
    if (!activeOk) {
        m_activeId.clear();   // 默认不高亮任何行：只有键盘/大纲定位才点亮
    }

    rebuildGeometry();
    update();
    if (!m_expandedId.isEmpty()) {
        for (int i = 0; i < m_rows.size(); ++i) {
            if (m_rows.at(i).id == m_expandedId) {
                openPopupAt(i);
                break;
            }
        }
    }
    // 面板高度贴合内容：菜单末行之后不留空面板；超高时由外层滚动区接管
    setFixedHeight(sizeHint().height());
    updateGeometry();
}

void AppMenuPreview::highlightFromOutline(const QString &id, bool expand)
{
    if (id.isEmpty()) {
        return;
    }
    int hit = -1;
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).id == id) {
            hit = i;
            break;
        }
    }
    // 优先查实际二级菜单，兼容已移动的命令及临时升到一级的全景入口。
    bool childHit = false;
    for (int i = 0; hit < 0 && i < m_rows.size(); ++i) {
        const auto it = m_children.constFind(m_rows.at(i).id);
        if (it == m_children.cend())
            continue;
        for (const auto &child : *it) {
            if (child.id == id) {
                hit = i;
                childHit = true;
                break;
            }
        }
    }
    // 叶子 / 分组下的节点：向上找最近的一级入口
    for (QString p = AppMenu::parentOf(id); hit < 0 && !p.isEmpty(); p = AppMenu::parentOf(p)) {
        for (int i = 0; i < m_rows.size(); ++i) {
            if (m_rows.at(i).id == p) {
                hit = i;
                break;
            }
        }
    }
    // 根组标题：定位该段首个可见入口
    if (hit < 0) {
        for (int i = 0; i < m_rows.size(); ++i) {
            for (QString p = AppMenu::parentOf(m_rows.at(i).id); !p.isEmpty();
                 p = AppMenu::parentOf(p)) {
                if (p == id) {
                    hit = i;
                    break;
                }
            }
            if (hit >= 0) {
                break;
            }
        }
    }
    if (hit < 0) {
        // 目标行不在预览里（例如被关掉的入口）：清掉旧高亮，避免停在无关行上
        if (!m_activeId.isEmpty()) {
            m_activeId.clear();
            update();
        }
        return;
    }
    m_activeId = m_rows.at(hit).id;
    update();
    if (expand && m_rows.at(hit).isGroup) {
        openPopupAt(hit);
        if (childHit)
            m_popup->setActiveId(id);
    }
}

void AppMenuPreview::setLocalizeOutlineFn(std::function<void(const QString &)> fn)
{
    m_localizeOutline = std::move(fn);
}

QStringList AppMenuPreview::probeItems(const QString &container) const
{
    // 读实际渲染模型，探针不能重新推算一份“预期”顺序。
    QStringList ids;
    if (container == QLatin1String("main") || container == QLatin1String("quick")) {
        const bool quick = container == QLatin1String("quick");
        for (const auto &row : m_rows)
            if (!row.separator && row.quick == quick)
                ids.append(row.id);
    } else {
        const auto found = m_children.constFind(container);
        if (found != m_children.cend())
            for (const auto &row : *found)
                if (!row.separator)
                    ids.append(row.id);
    }
    return ids;
}

QRect AppMenuPreview::probeRowRect(const QString &id)
{
    rebuildGeometry();
    for (int i = 0; i < m_rows.size() && i < m_geom.rowRects.size(); ++i) {
        if (m_rows.at(i).id == id) {
            return m_geom.rowRects.at(i).toRect();
        }
    }
    return QRect();
}

void AppMenuPreview::setExpanded(const QString &groupId)
{
    if (groupId.isEmpty()) {
        closePopupKeepActive();
        return;
    }
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).id == groupId && m_rows.at(i).isGroup) {
            openPopupAt(i);
            return;
        }
    }
}

void AppMenuPreview::rebuildGeometry()
{
    m_geom.menuSurface = rect();
    m_geom.rowRects.clear();
    const int width = qMax(0, rect().width() - kPad * 2);
    qreal y = kPad;
    int quickCount = 0;
    while (quickCount < m_rows.size() && m_rows.at(quickCount).quick)
        ++quickCount;
    if (quickCount > 0) {
        const qreal cellWidth = qreal(width) / quickCount;
        for (int i = 0; i < quickCount; ++i)
            m_geom.rowRects.append(QRectF(kPad + i * cellWidth, y, cellWidth, kQuickH));
        y += kQuickH;
    }
    for (int i = quickCount; i < m_rows.size(); ++i) {
        const Row &r = m_rows.at(i);
        const qreal h = r.separator ? kSepH : kRowH;
        m_geom.rowRects.append(QRectF(kPad, y, width, h));
        y += h;
    }
}

int AppMenuPreview::rowAt(const QPoint &pos) const
{
    for (int i = 0; i < m_geom.rowRects.size(); ++i) {
        if (!m_rows.at(i).separator && m_geom.rowRects.at(i).toRect().contains(pos)) {
            return i;
        }
    }
    return -1;
}

void AppMenuPreview::repaintActive()
{
    update();
}

void AppMenuPreview::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    paintSurface(p, QRectF(rect()));

    if (m_rows.isEmpty()) {
        p.setFont(m_labelFont);
        p.setPen(MenuStyle::tertiary());
        p.drawText(rect().adjusted(kPad, kPad, -kPad, -kPad),
                   Qt::AlignCenter | Qt::TextWordWrap, tr("当前没有可显示的菜单项"));
        return;
    }
    const bool pointer = !m_hoverId.isEmpty();
    paintRows(p, m_rows, m_geom.rowRects, pointer ? m_hoverId : m_activeId, m_pressedId,
              m_labelFont, m_shortcutFont, hasFocus() && !pointer);
}

void AppMenuPreview::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QFrame::mousePressEvent(event);
        return;
    }
    setFocus(Qt::MouseFocusReason);
    const int row = rowAt(event->position().toPoint());
    if (row < 0) {
        return;
    }
    m_pressedId = m_hoverId = m_activeId = m_rows.at(row).id;
    update();
    if (m_rows.at(row).isGroup) {
        if (m_expandedId == m_activeId) {
            closePopupKeepActive();
        } else {
            openPopupAt(row);
        }
        return;
    }
    relocalize(m_activeId);
    event->accept();
}

void AppMenuPreview::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_pressedId.clear();
        update();
    }
    QFrame::mouseReleaseEvent(event);
}

void AppMenuPreview::mouseMoveEvent(QMouseEvent *event)
{
    const int row = rowAt(event->position().toPoint());
    const QString hover = (row >= 0) ? m_rows.at(row).id : QString();
    if (hover != m_hoverId) {
        m_hoverId = hover;
        update();
    }
    QFrame::mouseMoveEvent(event);
}

void AppMenuPreview::leaveEvent(QEvent *event)
{
    if (!m_hoverId.isEmpty() || !m_pressedId.isEmpty()) {
        m_pressedId.clear();
        m_hoverId.clear();
        update();
    }
    QFrame::leaveEvent(event);
}

bool AppMenuPreview::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        const auto *help = static_cast<QHelpEvent *>(event);
        const int i = rowAt(help->pos());
        if (i >= 0) {
            const auto &item = m_rows.at(i);
            const auto &row = m_geom.rowRects.at(i);
            const QFontMetrics fm(item.quick ? quickLabelFont(m_shortcutFont) : m_labelFont);
            const MenuRowColumns columns(QFontMetrics(m_shortcutFont), item.shortcut, item.isGroup,
                                         item.checked || item.radio);
            const int space = item.quick ? quickLabelSpace(row) : labelSpace(row, columns);
            if (fm.elidedText(item.label, Qt::ElideRight, space) != item.label) {
                QToolTip::showText(help->globalPos(), item.label, this, row.toRect());
                return true;
            }
        }
        QToolTip::hideText();
        event->ignore();
        return true;
    }
    if (event->type() == QEvent::Hide && m_popup && m_popup->isVisible()) {
        closePopup();
    }
    return QFrame::event(event);
}

bool AppMenuPreview::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_popup && event->type() == QEvent::Hide && !m_popupClosing) {
        // 点击外部 / Qt 主动收起：二级消失，一级常驻并保留当前定位
        m_expandedId.clear();
        update();
    }
    return QFrame::eventFilter(watched, event);
}

void AppMenuPreview::focusInEvent(QFocusEvent *event)
{
    update();
    QFrame::focusInEvent(event);
}

void AppMenuPreview::focusOutEvent(QFocusEvent *event)
{
    // 焦点去二级浮层时保持一级高亮；真正离开预览区才清悬停
    m_hoverId.clear();
    m_pressedId.clear();
    update();
    QFrame::focusOutEvent(event);
}

void AppMenuPreview::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    rebuildGeometry();
    if (!m_expandedId.isEmpty()) {
        for (int i = 0; i < m_rows.size(); ++i) {
            if (m_rows.at(i).id == m_expandedId) {
                openPopupAt(i);
                break;
            }
        }
    }
}

void AppMenuPreview::keyPressEvent(QKeyEvent *event)
{
    if (handleKey(event->key(), event->modifiers())) {
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

bool AppMenuPreview::handleKey(int key, Qt::KeyboardModifiers)
{
    m_hoverId.clear();
    m_pressedId.clear();
    const bool popupOpen = m_popup && m_popup->isVisible();

    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down: {
        if (popupOpen) {
            return m_popup->handleKey(key, Qt::NoModifier);
        }
        moveActiveUpDown(key == Qt::Key_Down ? 1 : -1);
        return true;
    }
    case Qt::Key_Right:
        if (popupOpen) {
            return m_popup->handleKey(key, Qt::NoModifier);
        }
        activeToChild();
        return true;
    case Qt::Key_Left:
        if (popupOpen) {
            closePopupKeepActive();
            return true;
        }
        activeToParent();
        return true;
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
        if (popupOpen) {
            return m_popup->handleKey(key, Qt::NoModifier);
        }
        activateCurrent();
        return true;
    case Qt::Key_Escape:
        if (popupOpen) {
            closePopupKeepActive();
            return true;
        }
        // 二级已关：只释放预览焦点，不能让 Esc 冒泡去关掉整个设置页
        clearFocus();
        m_activeId.clear();
        update();
        return true;
    default:
        return false;
    }
}

void AppMenuPreview::moveActiveUpDown(int delta)
{
    m_activeId = nextRow(m_rows, m_activeId, delta);
    update();
}

void AppMenuPreview::activeToChild()
{
    if (m_rows.isEmpty()) {
        return;
    }
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).id != m_activeId) {
            continue;
        }
        if (m_rows.at(i).isGroup) {
            openPopupAt(i);
        } else {
            relocalize(m_activeId);
        }
        return;
    }
}

void AppMenuPreview::activeToParent()
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).id == m_activeId) {
            relocalize(m_activeId);
            return;
        }
    }
}

void AppMenuPreview::activateCurrent()
{
    activeToChild();
}

void AppMenuPreview::relocalize(const QString &id)
{
    if (m_localizeOutline) {
        m_localizeOutline(id);
    }
    closePopupKeepActive();
}

void AppMenuPreview::openPopupAt(int row)
{
    if (row < 0 || row >= m_rows.size()) {
        return;
    }
    const Row &r = m_rows.at(row);
    const auto it = m_children.constFind(r.id);
    if (!r.isGroup || it == m_children.constEnd() || it->isEmpty()) {
        return;
    }

    m_expandedId = r.id;
    m_popup->setRows(*it);

    const QRect anchor = m_geom.rowRects.at(row).toRect();
    const QPoint anchorGlobal = mapToGlobal(QPoint(anchor.left(), anchor.top()));
    const QPoint anchorRight = mapToGlobal(QPoint(anchor.right(), anchor.top()));
    const QRect screen = screenRectFor(anchorGlobal);

    const int w = m_popup->width();
    const int h = m_popup->height();
    // 右侧优先，但不越过设置窗右缘（规格 §3.2：屏幕或设置窗右侧不足时向左）
    QWidget *win = window();
    const QRect winRect = win ? QRect(win->mapToGlobal(QPoint(0, 0)), win->size()) : screen;
    const int boundRight = qMin(screen.right(), winRect.right());
    int x = anchorRight.x() + kPopupGap;
    if (x + w > boundRight) {
        const int flipped = anchorGlobal.x() - w - kPopupGap;
        if (flipped >= screen.left()) {
            x = flipped;
        } else {
            x = qMax(screen.left(), boundRight - w);
        }
    }
    int y = anchorGlobal.y();
    if (y + h > screen.bottom()) {
        y = qMax(screen.top(), screen.bottom() - h);
    }
    m_popup->move(x, y);
    m_popup->show();
    m_popup->setFocus(Qt::PopupFocusReason);
    update();
    emit expandedChanged(r.id);
}

void AppMenuPreview::closePopupKeepActive()
{
    if (!m_popup || !m_popup->isVisible()) {
        m_expandedId.clear();
        return;
    }
    m_popupClosing = true;
    m_popup->hide();
    m_popupClosing = false;
    m_expandedId.clear();
    update();
}

void AppMenuPreview::closePopup()
{
    closePopupKeepActive();
}

// ===========================================================================
// 二级浮层
// ===========================================================================

AppMenuPreview::Popup::Popup(AppMenuPreview *owner)
    : QWidget(owner, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint),
      m_owner(owner)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setObjectName(QStringLiteral("appMenuPreviewPopup"));
    m_labelFont = UiStyle::font(13);
    m_shortcutFont = UiStyle::font(11);
}

void AppMenuPreview::Popup::setRows(const QVector<Row> &rows)
{
    m_rows = rows;
    bool activeOk = false;
    for (const Row &r : std::as_const(m_rows)) {
        if (r.id == m_activeId) {
            activeOk = true;
        }
    }
    if (!activeOk) {
        m_activeId.clear();
    }
    const QRect screen = screenRectFor(m_owner ? m_owner->mapToGlobal(QPoint(0, 0))
                                               : QPoint(0, 0));
    int width = qMax(kPopupW, menuContentWidth(m_rows, m_labelFont, m_shortcutFont));
    width = qMin(width, qMax(kPopupW, screen.width() - 16));
    m_pressedId.clear();
    m_rowsRect.clear();
    int y = kPad;
    for (const auto &row : std::as_const(m_rows)) {
        const int h = row.separator ? kSepH : kRowH;
        m_rowsRect.append(QRect(kPad, y, width - 2 * kPad, h));
        y += h;
    }
    setFixedSize(width, y + kPad);
    update();
}

int AppMenuPreview::Popup::rowAt(const QPoint &pos) const
{
    for (int i = 0; i < m_rowsRect.size(); ++i) {
        if (m_rowsRect.at(i).contains(pos)) {
            return i;
        }
    }
    return -1;
}

QRect AppMenuPreview::Popup::rowRect(int i) const
{
    return (i >= 0 && i < m_rowsRect.size()) ? m_rowsRect.at(i) : QRect();
}

void AppMenuPreview::Popup::setActiveId(const QString &id)
{
    m_activeId = id;
    update();
}

bool AppMenuPreview::Popup::handleKey(int key, Qt::KeyboardModifiers)
{
    switch (key) {
    case Qt::Key_Up:
    case Qt::Key_Down: {
        m_pressedId.clear();
        m_activeId = nextRow(m_rows, m_activeId, key == Qt::Key_Down ? 1 : -1);
        update();
        return true;
    }
    case Qt::Key_Return:
    case Qt::Key_Enter:
    case Qt::Key_Space:
    case Qt::Key_Right:
        if (m_owner && !m_activeId.isEmpty()) {
            m_owner->relocalize(m_activeId);
        }
        return true;
    case Qt::Key_Left:
    case Qt::Key_Escape:
        if (m_owner) {
            m_owner->closePopupKeepActive();
            m_owner->setFocus(Qt::OtherFocusReason);
        }
        return true;
    default:
        return false;
    }
}

void AppMenuPreview::Popup::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    paintSurface(p, QRectF(rect()));

    paintRows(p, m_rows, m_rowsRect, m_activeId, m_pressedId, m_labelFont, m_shortcutFont, false);
}

void AppMenuPreview::Popup::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    const int row = rowAt(event->position().toPoint());
    if (row < 0) {
        if (m_owner) {
            m_owner->closePopupKeepActive();
        }
        return;
    }
    if (m_rows.at(row).separator)
        return;
    m_pressedId = m_activeId = m_rows.at(row).id;
    update();
    if (m_owner) {
        m_owner->relocalize(m_activeId);
        m_owner->setFocus(Qt::OtherFocusReason);
    }
    event->accept();
}

void AppMenuPreview::Popup::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_pressedId.clear();
        update();
    }
    QWidget::mouseReleaseEvent(event);
}

void AppMenuPreview::Popup::mouseMoveEvent(QMouseEvent *event)
{
    const int row = rowAt(event->position().toPoint());
    const QString id = row >= 0 && !m_rows.at(row).separator ? m_rows.at(row).id : QString();
    if (id != m_activeId)
        setActiveId(id);
    QWidget::mouseMoveEvent(event);
}

void AppMenuPreview::Popup::leaveEvent(QEvent *event)
{
    m_pressedId.clear();
    setActiveId({});
    QWidget::leaveEvent(event);
}

void AppMenuPreview::Popup::keyPressEvent(QKeyEvent *event)
{
    if (handleKey(event->key(), event->modifiers())) {
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}
