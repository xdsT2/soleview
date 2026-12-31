// StyledMenu 自绘实现（#98 / #99 拆类 2026-12-09；#115 Apple HIG 重绘 2026-12-16）。
// 几何（行高/内边距/分隔）走本实例的 QSS 规则（padding 6px；上下文菜单行高 32px、
// 汉堡菜单行高 28px），内容全部自绘；命中区域因此与 Qt 布局严格同源。

#include "StyledMenu.h"

#include "MenuIcons.h"
#include "MenuMark.h"
#include "MenuRowColumns.h"
#include "MenuHints.h"
#include "UiStyle.h"
#include "HudShell.h"

#include <QActionGroup>
#include <QGuiApplication>
#include <QApplication>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QResizeEvent>
#include <QScreen>
#include <QShowEvent>
#include <QTextLayout>
#include <QToolTip>

namespace {

constexpr int kIconSize    = 16;
constexpr int kIconPadX    = 9;    // 行内左右各 9px（原型 item padding 0 9px）
constexpr int kRowRadius   = 7;

QString propText(const QAction *a, const char *key)
{
    const QVariant v = a->property(key);
    return v.isValid() ? v.toString() : QString();
}

bool hasFlag(const QAction *a, const char *key)
{
    const QVariant v = a->property(key);
    return v.isValid() && v.toBool();
}

QStringList wrapTip(const QString &text, const QFont &font, int limit)
{
    const QFontMetrics metrics(font);
    const int width = metrics.horizontalAdvance(text);
    if (width <= limit)
        return {text};

    const auto wrap = [&](int lineWidth) {
        QStringList lines;
        QTextLayout layout(text, font);
        QTextOption option;
        option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        layout.setTextOption(option);
        layout.beginLayout();
        for (;;) {
            auto line = layout.createLine();
            if (!line.isValid())
                break;
            line.setLineWidth(lineWidth);
            lines.append(text.mid(line.textStart(), line.textLength()).trimmed());
        }
        layout.endLayout();
        return lines;
    };
    const auto lines = wrap(limit);
    if (lines.size() < 2 || lines.constLast().size() > 2)
        return lines;

    // 窄屏末行只剩一两个字时，优先在句中标点后换行，避免把完整词语从中间断开。
    if (lines.size() == 2) {
        const auto third = text.size() / 3;
        for (auto i = third; i < text.size() - third; ++i) {
            if (!QStringView(u"，。；：！？,;:!?").contains(text.at(i)))
                continue;
            const auto left = text.left(i + 1).trimmed();
            const auto right = text.mid(i + 1).trimmed();
            if (right.size() > 2 && metrics.horizontalAdvance(left) <= limit
                && metrics.horizontalAdvance(right) <= limit)
                return {left, right};
        }
    }
    // 没有自然断点时，只接受不增加行数的均衡布局。
    const int target = int(width / lines.size()) + metrics.height();
    if (target < limit) {
        const auto balanced = wrap(target);
        if (balanced.size() == lines.size() && balanced.last().size() > lines.last().size())
            return balanced;
    }
    return lines;
}

void drawLock(QPainter &p, const QPointF &center, const QColor &c)
{
    QPen pen(c, 1.2);
    pen.setCapStyle(Qt::RoundCap);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(center.x() - 2.6, center.y() - 1.4, 5.2, 4.4));
    p.drawArc(QRectF(center.x() - 2.0, center.y() - 4.2, 4.0, 4.0), 0, 180 * 16);
}

} // namespace

StyledMenu::StyledMenu(QWidget *parent, Presentation presentation)
    : QMenu(parent), m_presentation(presentation)
{
    setFont(UiStyle::font(labelFontPx()));
    setToolTipsVisible(true);
    // #124：自绘菜单不再继承全局 QMenu 的实底/圆角（会与 13px 圆角自绘面板抢绘制、
    // 在四角露出 8px 圆角差的白边），这里改用干净实例样式：背景/描边全透明，
    // 只保留与 QPushButton/QMenu 布局同源的 item 行高与内边距（命中区与 Qt 同源）。
    m_baseQss = QStringLiteral(
        "QMenu { background: transparent; border: 0px; border-radius: 0px; padding: 4px; }"
        "QMenu::item { height: 32px; padding: 0 12px 0 26px; border-radius: 6px; font-size: 14px; }"
        "QMenu::item:selected { background: transparent; }"
        "QMenu::separator { height: 1px; background: transparent; margin: 4px 7px; }"
        "QMenu::icon { left: 0px; width: 0px; }"
        "QMenu::indicator { width: 0px; height: 0px; left: 0px; }"
        "QMenu::right-arrow { image: none; width: 0px; }");
    // 汉堡主菜单（OriginalActions）按原型收成 28px 行高，其余规则继续继承基线；
    // 上下文右键菜单保持 32px 行高（#115 硬规格）。
    if (m_presentation == Presentation::OriginalActions) {
        m_styleExtra = QStringLiteral("QMenu::item { height: 28px; }");
    }
    setStyleSheet(m_baseQss + QLatin1Char('\n') + m_styleExtra);
}

int StyledMenu::labelFontPx() const
{
    return m_presentation == Presentation::OriginalActions ? 12 : 13;
}

int StyledMenu::shortcutFontPx() const
{
    return 11;
}

int StyledMenu::iconTextGapPx() const
{
    return m_presentation == Presentation::OriginalActions ? 9 : 10;
}

void StyledMenu::setStyleExtra(const QString &extra)
{
    m_styleExtra = extra;
    const QString merged = m_styleExtra.isEmpty()
                               ? m_baseQss
                               : m_baseQss + QLatin1Char('\n') + m_styleExtra;
    setStyleSheet(merged);
}

void StyledMenu::setActionIcon(const QAction *action, const char *iconId, const char *hintId)
{
    m_items[action].icon = QString::fromLatin1(iconId);
    if (hintId)
        setHintId(action, hintId);
}

void StyledMenu::setActionLabel(const QAction *action, const QString &label)
{
    m_items[action].label = label;
}

void StyledMenu::setHintId(const QAction *action, const char *hintId)
{
    m_items[action].hintId = QString::fromLatin1(hintId);
}

QString StyledMenu::itemHint(const QAction *action) const
{
    if (!action || action->isSeparator())
        return {};
    const auto found = m_items.constFind(action);
    if (found != m_items.cend() && !found->hint.isEmpty())
        return found->hint;
    return MenuHints::forCommand(found == m_items.cend() || found->hintId.isEmpty()
                                   ? propText(action, kIdProp) : found->hintId);
}

bool StyledMenu::isNonBodyAction(const QAction *) const
{
    return false;
}

QString StyledMenu::displayLabel(const QAction *action) const
{
    const auto item = m_items.constFind(action);
    if (item != m_items.cend() && !item->label.isEmpty())
        return item->label;
    if (m_presentation == Presentation::ContextMenu) {
        const QString label = propText(action, kLabelProp);
        if (!label.isEmpty())
            return label;
    }
    QString label = action->text().section(QLatin1Char('\t'), 0, 0);
    // 复用菜单栏动作时去掉自绘菜单不会解析的助记符，保留真实文件名中的 &。
    if (action->parent() != this && !action->menu()) {
        const qsizetype marker = label.lastIndexOf(QLatin1String("(&"));
        if (marker >= 0 && marker + 3 < label.size()
            && (label.at(marker + 2).isLetterOrNumber() || label.at(marker + 2) == u'+'
                || label.at(marker + 2) == u'-')
            && label.at(marker + 3) == u')') {
            label.remove(marker, 4);
            label = label.trimmed();
        }
        if (label.startsWith(u'&') && !label.startsWith(QLatin1String("&&")))
            label.remove(0, 1);
        label.replace(QLatin1String("&&"), QLatin1String("&"));
    }
    return label;
}

QString StyledMenu::displayShortcut(const QAction *action) const
{
    if (m_presentation == Presentation::ContextMenu) {
        const QString shortcut = propText(action, kShortcutProp);
        if (!shortcut.isEmpty())
            return shortcut;
    }
    const QString text = action->text();
    const qsizetype tab = text.indexOf(QLatin1Char('\t'));
    return tab >= 0 ? text.mid(tab + 1) : action->shortcut().toString(QKeySequence::NativeText);
}

void StyledMenu::setMinWidth(int w)
{
    // #115：汉堡主菜单与子菜单 236px 最小宽基线（#110 菜单体系从 232/220 对齐原型）。
    if (m_presentation == Presentation::OriginalActions) {
        w = qMax(w, kHamburgerMinWidth);
    }
    m_minWidth = w;
    setMinimumWidth(w);
}

QString StyledMenu::actionToolTip(const QAction *a, const QFontMetrics &fmL,
                                  const QFontMetrics &fmS) const
{
    const QString label = displayLabel(a);
    const QString shortcut = displayShortcut(a);
    const MenuRowColumns columns(fmS, shortcut, a->menu(), a->isCheckable() || hasFlag(a, kRadioProp));
    const int left = kMenuPadX + kIconPadX + kIconSize + iconTextGapPx();
    const int labelAvail = columns.labelWidth(left, width() - kMenuPadX - kIconPadX);
    const bool labelTrunc = !label.isEmpty() && (labelAvail == 0
        || fmL.elidedText(label, Qt::ElideRight, labelAvail) != label);
    const bool scTrunc = !shortcut.isEmpty()
        && fmS.elidedText(shortcut, Qt::ElideRight, columns.shortcutWidth) != shortcut;

    QString tip;
    if (labelTrunc) {
        tip = label;
    }
    if (scTrunc) {
        tip = tip.isEmpty() ? shortcut : tip + QStringLiteral("\n") + shortcut;
    }
    const QString description = itemHint(a);
    if (!description.isEmpty() && description != tip)
        tip = tip.isEmpty() ? description : tip + u'\n' + description;
    return tip;
}

int StyledMenu::contentWidth(const QList<QAction *> &acts) const
{
    const QFontMetrics fmL(UiStyle::font(labelFontPx()));
    const QFontMetrics fmS(UiStyle::font(shortcutFontPx()));
    int content = 0;
    for (const QAction *a : acts) {
        if (a->isSeparator() || isNonBodyAction(a)) {
            continue;
        }
        const bool mark = a->isCheckable() || hasFlag(a, kRadioProp);
        const MenuRowColumns columns(fmS, displayShortcut(a), a->menu(), mark);
        const int w = 2 * kIconPadX + kIconSize + iconTextGapPx()
                      + fmL.horizontalAdvance(displayLabel(a)) + columns.trailingWidth;
        content = qMax(content, w);
    }
    // 外框内边距（本实例 QSS padding 6px 两侧）+ 1px 描边安全量。
    return content + 2 * kMenuPadX + 2;
}

int StyledMenu::rowsBottom(const QList<QAction *> &acts) const
{
    int bottom = 0;
    for (QAction *action : acts) {
        if (isNonBodyAction(action)) {
            continue;
        }
        const QRect row = actionGeometry(action);
        if (row.isValid())
            bottom = qMax(bottom, row.bottom() + 1);
    }
    return bottom;
}

QSize StyledMenu::sizeHint() const
{
    const QList<QAction *> acts = actions();
    const int content = contentWidth(acts);

    QSize sh = QMenu::sizeHint();
    // #98 / #99：宽度无条件以 Qt 原生口径为下限——避免快捷键被裁、子菜单贴合露缝。
    sh.setWidth(qMax(qMax(m_minWidth, content), sh.width()));

    // #85 底线：高度不低于 QMenu::sizeHint()，否则 Qt 命中测试会丢底部行。
    const int bottom = rowsBottom(acts);
    const int qtHeight = sh.height();
    sh.setHeight(bottom > 0 ? qMax(qtHeight, bottom + kMenuPadX) : qtHeight);
    return sh;
}

void StyledMenu::refreshToolTips()
{
    const QList<QAction *> acts = actions();
    const QFontMetrics fmL(UiStyle::font(labelFontPx()));
    const QFontMetrics fmS(UiStyle::font(shortcutFontPx()));
    for (QAction *a : acts) {
        // 主窗 QAction 可能还在别处显示。菜单的宽度、语言与提示不得改写共享动作。
        if (a->parent() != this || a->isSeparator() || isNonBodyAction(a)) {
            continue;
        }
        a->setToolTip(actionToolTip(a, fmL, fmS));
    }
}

void StyledMenu::showMenuTip(QHelpEvent *event, const QString &text, const QRect &area)
{
    if (text.isEmpty() || !toolTipsVisible()) {
        QToolTip::hideText();
        event->ignore();
        return;
    }
    // 父子菜单共用一段不应遮挡的区域。窄屏先收窄提示，保留可点的菜单行。
    const QRect panel(mapToGlobal(QPoint()), size());
    QRect menus = panel;
    for (auto *parent = qobject_cast<StyledMenu *>(parentWidget());
         parent && parent->isVisible(); parent = qobject_cast<StyledMenu *>(parent->parentWidget()))
        menus |= parent->frameGeometry();
    if (auto *current = activeAction(); current && current->menu() && current->menu()->isVisible())
        menus |= current->menu()->frameGeometry();
    const QRect screenRect = screen()->availableGeometry().adjusted(4, 4, -4, -4);
    constexpr int gap = 8;
    const int left = menus.left() - screenRect.left() - gap;
    const int right = screenRect.right() - menus.right() - gap;
    const QFont font = QToolTip::font();
    const QFontMetrics metrics(font);
    // 图形平台与字体缩放会改变提示框的留白，额外预留系统边框和水平光标偏移。
    const int decoration = qMax(36, metrics.height() * 2 + 6);
    const int lineWidth = qBound(110, qMax(left, right) - decoration, 324);
    QStringList lines;
    for (const auto &part : text.split(u'\n'))
        lines.append(wrapTip(part, font, lineWidth));
    // 直接调整原生提示的锚点。Windows 的淡入动画会重置显示后手工移动的位置。
    int width = 0;
    for (const auto &line : lines)
        width = qMax(width, metrics.horizontalAdvance(line));
    width += decoration;
    const int height = int(lines.size()) * metrics.lineSpacing() + 20;
    const QPoint anchor = mapToGlobal(area.center());
    constexpr int cursorOffset = 16;
    int x = menus.right() + 1 + gap, y = anchor.y() - height / 2 - cursorOffset;
    if (right < width && left >= width) {
        x = menus.left() - gap - width;
    } else if (right < width) {
        x = anchor.x() - width / 2;
        const int above = menus.top() - gap - height - cursorOffset;
        const int below = menus.bottom() + 1 + gap;
        if (above >= screenRect.top())
            y = above;
        else if (below + height + cursorOffset <= screenRect.bottom() + 1)
            y = below;
        else
            y = anchor.y() > screenRect.center().y()
                ? panel.top() + area.top() - gap - height - cursorOffset
                : panel.top() + area.bottom() + 1 + gap;
    }
    const QPoint pos(qBound(screenRect.left(), x, qMax(screenRect.left(), screenRect.right() + 1 - width)),
                     qBound(screenRect.top(), y, qMax(screenRect.top(), screenRect.bottom() + 1 - height - cursorOffset)));
    QToolTip::showText(pos, lines.join(u'\n'), this, area);
    event->accept();
}

bool StyledMenu::event(QEvent *event)
{
    if (event->type() != QEvent::ToolTip)
        return QMenu::event(event);
    auto *help = static_cast<QHelpEvent *>(event);
    auto *a = actionAt(help->pos());
    if (!a || a->isSeparator() || isNonBodyAction(a)) {
        showMenuTip(help, {}, {});
        return true;
    }
    const QRect row = actionGeometry(a);
    const QString text = actionToolTip(a, QFontMetrics(UiStyle::font(labelFontPx())),
                                       QFontMetrics(UiStyle::font(shortcutFontPx())));
    showMenuTip(help, text, row);
    return true;
}

void StyledMenu::showEvent(QShowEvent *event)
{
    m_pressedAction.clear();
    m_hoverAction.clear();
    m_keyboardNavigation = false;
    // 父子弹层的命中区域必须相接。斜移经过空隙时，Qt 会在延迟结束后
    // 关掉刚打开的子菜单。按父窗口实际边缘定位，不依赖原生 actionRect 宽度。
    if (auto *parentMenu = qobject_cast<StyledMenu *>(parentWidget())) {
        if (parentMenu->isVisible() && parentMenu->actions().contains(menuAction())) {
            // Qt 在展开时就选中了首项，子菜单还没收到自己的按键。
            m_keyboardNavigation = parentMenu->m_keyboardNavigation;
            QToolTip::hideText();
            QScreen *scr = parentMenu->screen();
            const QRect avail = scr ? scr->availableGeometry() : QRect();
            int left = parentMenu->mapToGlobal(QPoint(parentMenu->width(), 0)).x();
            if (avail.isValid() && left + width() > avail.right() + 1)
                left = qMax(avail.left(), parentMenu->mapToGlobal(QPoint(-width(), 0)).x());
            move(left, y());
        }
    }

    QMenu::showEvent(event);

    // 嵌套子菜单走不透明窗口（#98 实机防黑块），让 autoFillBackground 的补色
    // 与自绘 Apple 玻璃面色一致，四角不露出旧面色方角。
    if (property("appmenu.opaque").toBool()) {
        QPalette pal = palette();
        pal.setColor(QPalette::Window, HudStyle::menuSolid());
        setPalette(pal);
    }
    refreshToolTips();
}

void StyledMenu::resizeEvent(QResizeEvent *event)
{
    QMenu::resizeEvent(event);
    refreshToolTips();
}

void StyledMenu::leaveEvent(QEvent *event)
{
    m_hoverAction.clear();
    m_pressedAction.clear();
    QToolTip::hideText();
    update();
    QMenu::leaveEvent(event);
}

void StyledMenu::trackPointer(QAction *action)
{
    // 焦点变化只使旧行和新行失效，宽度覆盖整个自绘区域。
    if (!m_keyboardNavigation && m_hoverAction == action)
        return;
    const auto invalidate = [this](QAction *row) {
        if (row) {
            const QRect area = actionGeometry(row);
            update(0, area.top(), width(), area.height());
        }
    };
    invalidate(m_keyboardNavigation ? activeAction() : m_hoverAction.data());
    m_keyboardNavigation = false;
    m_hoverAction = action;
    invalidate(action);
}

void StyledMenu::mouseMoveEvent(QMouseEvent *event)
{
    auto *row = actionAt(event->pos());
    // Qt 每次收到移动都会更新当前行。只合并已稳定命中的普通行内空移，
    // 保留初次命中、拖动、键鼠切换、边缘滚动以及子菜单的方向和延迟判断。
    if (row && row == m_hoverAction && row == activeAction() && row->isEnabled()
        && !row->menu() && !m_keyboardNavigation && !m_pressedAction
        && event->buttons() == Qt::NoButton && event->modifiers() == Qt::NoModifier
        && QApplication::activePopupWidget() == this) {
        event->accept();
        return;
    }
    trackPointer(row);
    QMenu::mouseMoveEvent(event);
}

void StyledMenu::mousePressEvent(QMouseEvent *event)
{
    trackPointer(actionAt(event->pos()));
    m_pressedAction = event->button() == Qt::LeftButton ? m_hoverAction.data() : nullptr;
    if (m_pressedAction)
        update(actionGeometry(m_pressedAction));
    QMenu::mousePressEvent(event);
}

void StyledMenu::mouseReleaseEvent(QMouseEvent *event)
{
    trackPointer(actionAt(event->pos()));
    if (m_pressedAction)
        update(actionGeometry(m_pressedAction));
    m_pressedAction.clear();
    QMenu::mouseReleaseEvent(event);
}

void StyledMenu::keyPressEvent(QKeyEvent *event)
{
    m_pressedAction.clear();
    m_keyboardNavigation = true;
    update();
    QMenu::keyPressEvent(event);
}

void StyledMenu::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    paintBackground(painter);
    paintRows(painter, event->rect());
}

void StyledMenu::paintBackground(QPainter &p) const
{
    // #124 治本：
    // 1) 先用 CompositionMode_Source 把窗口缓冲整块写成完全透明（连圆角外的残留
    //    像素也清零），再切回 SourceOver 抗锯齿画 13px 圆角面板 —— 四角 0 白边；
    // 2) 一级、二级与汉堡菜单统一不透明 menuSolid() 实底 + 1px 发丝边框 +
    //    顶部 1px 内高光，棋盘格上不透字，层级之间颜色完全一致。
    p.save();
    p.setCompositionMode(QPainter::CompositionMode_Source);
    p.fillRect(rect(), Qt::transparent);
    p.restore();
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);

    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath bgPath;
    bgPath.addRoundedRect(r, kMenuRadius, kMenuRadius);
    p.fillPath(bgPath, HudStyle::menuSolid());
    p.save();
    p.setClipPath(bgPath);
    p.fillRect(QRectF(r.left() + 12, r.top() + 0.5, r.width() - 24, 1.0),
               HudStyle::glassSpecular());
    p.restore();
    p.setPen(QPen(HudStyle::menuBorder(), 1));
    p.setBrush(Qt::NoBrush);
    p.drawPath(bgPath);
}

void StyledMenu::paintRows(QPainter &p, const QRect &dirty)
{
    const QList<QAction *> acts = actions();
    const QFont fLabel = UiStyle::font(labelFontPx());
    const QFont fShort = UiStyle::font(shortcutFontPx());
    const QFontMetrics fmL(fLabel);
    const QFontMetrics fmS(fShort);
    const QColor colText = HudStyle::text();
    const QColor colDisabled = HudStyle::tertiary();
    const QColor colShortcut = HudStyle::menuShortcut();
    const QColor colDanger = HudStyle::danger();
    const QColor colCheck = HudStyle::accentHi();
    // Qt 用整数行矩形命中；逐一对相邻 QRectF 做 contains 会同时包含公共边。
    const QAction *hot = m_keyboardNavigation ? activeAction() : m_hoverAction.data();
    if (!hot) {
        const auto *parent = activeAction();
        if (parent && parent->menu() && parent->menu()->isVisible())
            hot = parent;
    }
    const qreal contentLeft = kMenuPadX + kIconPadX;
    const qreal contentRight = width() - kMenuPadX - kIconPadX;
    const qreal rowX = kMenuPadX;
    const qreal rowW = qMax<qreal>(0.0, width() - 2 * kMenuPadX);

    for (QAction *a : acts) {
        if (isNonBodyAction(a)) {
            continue;
        }
        const QRect row = actionGeometry(a);
        if (!row.isValid() || row.bottom() < dirty.top() || row.top() > dirty.bottom())
            continue;
        if (a->isSeparator()) {
            const qreal y = row.center().y() + 0.5;
            p.setPen(QPen(HudStyle::hairline(), 1.0));
            p.drawLine(QPointF(kMenuPadX + 6, y), QPointF(width() - kMenuPadX - 6, y));
            continue;
        }
        const QRectF capsule(rowX, row.top(), rowW, row.height());
        const bool enabled = a->isEnabled();
        const bool context = m_presentation == Presentation::ContextMenu;
        const QString iconId = context ? propText(a, kIconProp) : m_items.value(a).icon;
        const bool danger = hasFlag(a, kDangerProp)
                            || (!context && (iconId == QLatin1String("trash")
                                             || iconId == QLatin1String("delete")));
        if (enabled && a == hot) {
            QPainterPath rowPath;
            rowPath.addRoundedRect(capsule.adjusted(0.5, 0.5, -0.5, -0.5),
                                   kRowRadius, kRowRadius);
            p.fillPath(rowPath, a == m_pressedAction ? UiStyle::feedback::press()
                                                      : UiStyle::feedback::hover());
        }

        const QColor ink = !enabled ? colDisabled : danger ? colDanger : colText;
        const qreal iconX = contentLeft;
        const qreal iconY = row.center().y() - kIconSize / 2.0;
        qreal x = iconX + kIconSize + iconTextGapPx();
        const QString label = displayLabel(a);
        const QString shortcut = displayShortcut(a);

        const bool checkable = a->isCheckable() || hasFlag(a, kRadioProp);
        const MenuRowColumns columns(fmS, shortcut, a->menu(), checkable);
        if (!iconId.isEmpty()) {
            MenuIcons::paint(p, iconId, QRectF(iconX, iconY, kIconSize, kIconSize), ink);
        }

        // 标签
        p.setFont(fLabel);
        p.setPen(ink);
        const int labelAvail = columns.labelWidth(x, contentRight);
        const QString labelShown = fmL.elidedText(label, Qt::ElideRight, labelAvail);
        p.drawText(QRectF(x, row.top(), labelAvail, row.height()),
                   Qt::AlignVCenter | Qt::AlignLeft | (context ? 0 : Qt::TextShowMnemonic),
                   labelShown);
        x += fmL.horizontalAdvance(labelShown);
        if (context && hasFlag(a, kLockProp)) {
            drawLock(p, QPointF(x + 8, row.center().y()), colShortcut);
        }

        // 勾 / 单选点：仅勾选中绘制，位置在快捷键列 / 右缘左侧独立列
        if (checkable && a->isChecked()) {
            const qreal markX = columns.markCenter(contentRight);
            const bool radio = context ? hasFlag(a, kRadioProp)
                                       : a->actionGroup() && a->actionGroup()->isExclusive();
            MenuMark::drawCheck(p, QPointF(markX, row.center().y()),
                      !enabled ? colDisabled : colCheck, radio);
        }

        // 快捷键（11px 右对齐；始终相对窗口右缘，不再被 actionGeometry 越界裁成 Ctrl+…）
        if (!shortcut.isEmpty()) {
            p.setFont(fShort);
            p.setPen(!enabled ? colDisabled : colShortcut);
            const QString shortcutShown = fmS.elidedText(shortcut, Qt::ElideRight, columns.shortcutWidth);
            p.drawText(QRectF(columns.shortcutLeft(contentRight), row.top(), columns.shortcutWidth, row.height()),
                       Qt::AlignVCenter | Qt::AlignRight, shortcutShown);
        }

        // 级联箭头 11px
        if (a->menu()) {
            const QPointF tip(contentRight - MenuRowColumns::arrowWidth + 3.0, row.center().y());
            QPen pen(!enabled ? colDisabled : colShortcut, 1.5);
            pen.setCapStyle(Qt::RoundCap);
            pen.setJoinStyle(Qt::RoundJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            QPainterPath path;
            path.moveTo(tip.x() - 3.6, tip.y() - 4.2);
            path.lineTo(tip.x() + 1.2, tip.y());
            path.lineTo(tip.x() - 3.6, tip.y() + 4.2);
            p.drawPath(path);
        }
    }
}
