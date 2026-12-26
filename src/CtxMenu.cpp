// CtxMenu 顶部快捷区实现（#98 / #99 拆类 2026-12-09）。
// 正文自绘、右边界与宽度口径全部在 StyledMenu；本文件只管快捷区。

#include "CtxMenu.h"

#include "HudShell.h"
#include "MenuIcons.h"
#include "UiStyle.h"

#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QWidgetAction>

namespace {

// #115 2026-12-16 定稿原型：245px 宽菜单、6px 内边距、5 格快捷区（16px 线性图标 +
// 10.5/11px 短标签），区域高 49 + 分隔线上下各 5 + 1px = 60px 预留。
constexpr int kQuickBtnH      = 44;  // 单格高：上 6 + 图标 16 + 间距 3 + 标签 14 + 下 5
constexpr int kQuickGap       = 3;   // 格间隔（原型 grid gap 3px）
constexpr int kQuickTopPad    = 2;   // 区域顶部余量（原型 2px）
constexpr int kQuickBottomPad = 3;   // 区域底部余量（原型 3px）
constexpr int kQuickInsetX    = 2;   // 区域左右内收（对齐 6px 视觉胶囊内缘）
constexpr int kQuickMinBtnW   = 40;  // 每格最小宽（5 格 + 间距 + 内边距 ≤ 228，适配 245）
constexpr int kQuickIcon      = 16;  // 图标边长（原型 16px 线性图标）
constexpr int kQuickIconTop   = 6;   // 图标距格顶（原型 padding-top 6）
constexpr int kQuickLabelH    = 14;  // 短标签行高
constexpr int kQuickLabelGap  = 3;   // 图标与标签间距
constexpr int kQuickAreaH     = kQuickTopPad + kQuickBtnH + kQuickBottomPad;  // 49
constexpr int kQuickSepBelow  = 1;   // 快捷区下方 1px 分隔
constexpr int kQuickSepGap    = 5;   // 分隔线上下留白（原型 .sv-menu-sep margin 5px 6px）
constexpr int kQuickReserve   = kQuickAreaH + 2 * kQuickSepGap + kQuickSepBelow; // 60
constexpr int kQuickBtnRadius = 8;   // 反馈底圆角（原型 8px）
constexpr int kFocusRing      = 2;   // 键盘焦点内框
// 按下底：统一 Apple HIG 色阶。
inline QColor quickPressedBg() { return HudStyle::press(); }

// —— 顶部快捷区占位控件（#92 2026-12-09 治本）——
// 此前用 `QMenu#ctxQuickMenu { padding-top: 72px }` 给快捷区腾高度：Qt 的
// QStyleSheetStyle 对**不对称** padding 有双重计高缺陷——actionGeometry 已含
// 顶部 68px，QMenu::sizeHint().height() 又重复加上一遍（530px → 593px），
// 表现为「退出」行下多出 63px 空黑底；把 sizeHint 压回去又会让 Qt 的
// QMenuPrivate::actionAt 命中测试丢掉最后两行（#85）。
// 改成在菜单顶部插一枚不可激活的 QWidgetAction 占位：高度由本控件 sizeHint
// 精确给出（= kQuickReserve），QMenu 的尺寸/布局/命中测试全部按同一份
// 行矩形计算，既不会有重复计高，也不会矮到丢命中。
//   - 透明 + WA_TransparentForMouseEvents：鼠标事件穿透回 CtxMenu 自己处理；
//   - NoFocus + 动作禁用：键盘导航/回车/Esc 全部自动跳过；
//   - 只占高度，不画任何像素（快捷区由 paintEvent 自绘）。
constexpr int kQuickSpacerW = 8;
class QuickSpacerWidget : public QWidget
{
public:
    explicit QuickSpacerWidget(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setFocusPolicy(Qt::NoFocus);
        setFixedHeight(kQuickReserve);
    }
    QSize sizeHint() const override { return QSize(kQuickSpacerW, kQuickReserve); }
    QSize minimumSizeHint() const override { return sizeHint(); }
};

// 快捷区自绘用到的少量属性助手（正文同款在 StyledMenu.cpp）。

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

} // namespace

CtxMenu::CtxMenu(QWidget *parent, Presentation presentation)
    : StyledMenu(parent, presentation)
{
    StyledMenu::setMinWidth(kContextMenuWidth);
}

void CtxMenu::setMinWidth(int w)
{
    StyledMenu::setMinWidth(qMin(w > 0 ? w : kContextMenuWidth, kContextMenuWidth));
}

bool CtxMenu::isNonBodyAction(const QAction *action) const
{
    return isQuickSpacer(action);
}

QString CtxMenu::displayQuickLabel(const QAction *action) const
{
    const QString quick = propText(action, kQuickLabelProp);
    return quick.isEmpty() ? displayLabel(action) : quick;
}

// ---------------------------------------------------------------------------
// 顶部快捷区（解冻增量 2026-11-14）：与正文共用同一批真实 QAction。
// #92 起顶部 64px 空间改由一枚占位 QWidgetAction 提供（见 QuickSpacerWidget），
// 不再用不对称 QSS padding-top——后者会让 Qt 重复计高、底部多出空黑底。
// 绘制/悬停/按下/键盘/Tooltip 全部由本类自管，不复制行为实现——
// 触发直接走 QAction::trigger()，可用/勾选实时读动作本体。
// ---------------------------------------------------------------------------

void CtxMenu::setQuickActions(const QList<QAction *> &acts)
{
    m_quick = acts;
    m_quickHover = m_quickPressed = m_quickFocus = -1;
    setObjectName(QStringLiteral("ctxQuickMenu"));
    if (acts.isEmpty()) {
        // 用户把快捷区清空（0 格）：占位、整行与下方分隔都不出现，菜单宽回到
        // 正文自身尺寸，不保留 5 格的空位。
        removeQuickSpacer();
        setStyleExtra(QString());
        updateGeometry();
        update();
        return;
    }
    // 占位永远在最顶部（本函数可能在正文 addAction 之后才调用，见
    // MainWindow::buildContextMenu 末尾的 setQuickActions(quick)）。
    ensureQuickSpacer();
    // 正文行最小宽按**实际格数**算：让正文行和快捷区同宽，同时适配 #115 的
    // Apple 紧凑格宽（5 格最小 228px，245px 菜单下均分铺满）。
    const int cells = int(acts.size());
    const int quickRowW = 2 * kQuickInsetX + cells * kQuickMinBtnW
                          + (cells - 1) * kQuickGap + 14;
    const QList<QAction *> current = actions();
    const int content = contentWidth(current, hasShortcutColumn(current),
                                     hasArrowColumn(current));
    const int targetW = qMax(qMax(m_minWidth, content), quickRowW);
    // 全局 QSS 的 QMenu padding(4*2) + item 左右 padding(26+12) 会叠加在 item
    // min-width 上；扣掉这段装饰宽，正文行右缘才与 6px 视觉胶囊右缘对齐。
    const int minItemW = qMax(0, targetW - 8 - 38);
    QString sheet;
    if (minItemW > 0) {
        sheet = QStringLiteral("QMenu#ctxQuickMenu::item { min-width: %1px; }").arg(minItemW);
    }
    setStyleExtra(sheet);
    updateGeometry();
    update();
}

void CtxMenu::ensureQuickSpacer()
{
    if (!m_quickSpacer) {
        m_quickSpacer = new QWidgetAction(this);
        m_quickSpacer->setProperty(kQuickSpacerProp, true);
        // 禁用：Qt 的键盘导航、回车激活、悬停高亮都会自动跳过它，
        // 不需要在每个导航分支里额外打补丁。
        m_quickSpacer->setEnabled(false);
        m_quickSpacer->setDefaultWidget(new QuickSpacerWidget());
    }
    if (actions().value(0) != m_quickSpacer) {
        if (actions().contains(m_quickSpacer)) {
            removeAction(m_quickSpacer);
        }
        if (QAction *first = actions().value(0)) {
            insertAction(first, m_quickSpacer);
        } else {
            addAction(m_quickSpacer);
        }
    }
}

void CtxMenu::removeQuickSpacer()
{
    if (!m_quickSpacer) {
        return;
    }
    QAction *spacer = m_quickSpacer;
    m_quickSpacer = nullptr;
    // 先摘出菜单再延迟删除：若恰好在弹出期间被调用，Qt 可能仍持有它的
    // widget/rect，下一拍释放最稳。
    removeAction(spacer);
    spacer->deleteLater();
}

int CtxMenu::quickBodyTop() const
{
    for (QAction *a : actions()) {
        if (isQuickSpacer(a) || a->isSeparator()) {
            continue;
        }
        return actionGeometry(a).top();
    }
    return contentsMargins().top();
}

void CtxMenu::quickGeometry(QVector<QRect> *buttons, int *sepBelowY) const
{
    buttons->clear();
    const int bodyTop = quickBodyTop();
    int bodyLeft = 0;
    int bodyRight = width();
    for (QAction *a : actions()) {
        if (isQuickSpacer(a) || a->isSeparator()) {
            continue;
        }
        const QRect g = actionGeometry(a);
        bodyLeft = g.left();
        // Qt 原生口径的右边界可能越过自绘窗口右缘；快捷格必须收口在窗口内，
        // 否则 1~5 格按钮会画到菜单外（#98 同源）。
        bodyRight = qMin(g.right(), rect().right());
        break;
    }
    // 快捷区在首条正文行上方：49px 区域 + 分隔线上下 5px + 1px = 60px 预留
    // （由顶部占位动作提供，见 QuickSpacerWidget）。5 格按正文行宽等分，
    // 余数补给前几格，从而横向铺满、不再留右侧空白；窄菜单由 sizeHint 的最小宽兜底。
    const int areaTop = bodyTop - kQuickReserve;
    const int y = areaTop + kQuickTopPad;
    const int contentLeft = bodyLeft + kQuickInsetX;
    const int contentRight = bodyRight - kQuickInsetX;
    const int count = m_quick.size();
    if (count > 0) {
        const int available = qMax(0, contentRight - contentLeft + 1)
                              - (count - 1) * kQuickGap;
        const int base = qMax(kQuickMinBtnW, available / count);
        const int rem = qMax(0, available - base * count);
        int x = contentLeft;
        for (int i = 0; i < count; ++i) {
            const int w = base + (i < rem ? 1 : 0);
            buttons->append(QRect(x, y, w, kQuickBtnH));
            x += w + kQuickGap;
        }
    }
    if (sepBelowY) {
        *sepBelowY = bodyTop - kQuickSepGap - kQuickSepBelow;
    }
}

QRect CtxMenu::quickButtonRect(int idx) const
{
    QVector<QRect> btns;
    quickGeometry(&btns, nullptr);
    return idx >= 0 && idx < btns.size() ? btns.at(idx) : QRect();
}

int CtxMenu::quickIndexAt(const QPoint &pos) const
{
    QVector<QRect> btns;
    quickGeometry(&btns, nullptr);
    for (int i = 0; i < btns.size(); ++i) {
        if (btns.at(i).contains(pos)) {
            return i;
        }
    }
    return -1;
}

void CtxMenu::triggerQuick(int idx)
{
    QAction *a = m_quick.value(idx);
    if (!a || !a->isEnabled()) {
        return;
    }
    // 同一动作对象：触发 = 正文点击/快捷键同一条路径（含删除确认）
    a->trigger();
    close();
}

void CtxMenu::leaveEvent(QEvent *event)
{
    // 鼠标从菜单顶部/左右边缘直接移出时不会经过 mouseMove 的“离开快捷区”分支，
    // 这里统一清掉快捷区悬停，避免高亮残留（Tooltip 由基类统一收）。
    m_quickHover = -1;
    StyledMenu::leaveEvent(event);
}

bool CtxMenu::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip && !m_quick.isEmpty()) {
        auto *help = static_cast<QHelpEvent *>(event);
        if (help->pos().y() < quickBodyTop()) {
            const int index = quickIndexAt(help->pos());
            if (index < 0) {
                showMenuTip(help, {}, {});
                return true;
            }
            auto *action = m_quick.at(index);
            QString text = displayLabel(action);
            const QString shortcut = displayShortcut(action);
            if (!shortcut.isEmpty())
                text += QStringLiteral(" (%1)").arg(shortcut);
            const QString description = itemHint(action);
            if (!description.isEmpty())
                text += u'\n' + description;
            QVector<QRect> cells;
            quickGeometry(&cells, nullptr);
            showMenuTip(help, text, cells.at(index));
            return true;
        }
    }
    return StyledMenu::event(event);
}

void CtxMenu::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_quick.isEmpty()) {
        if (event->pos().y() < quickBodyTop()) {
            const int idx = quickIndexAt(event->pos());
            if (m_quickHover != idx) {
                m_quickHover = idx;
                // 只在 Qt 发送悬停提示事件时显示说明，遵守应用的“关闭提示”设置。
                QToolTip::hideText();
                update();
            }
            setActiveAction(nullptr);   // 悬停快捷区时不亮正文行
            m_keyboardNavigation = false;
            update();
            event->accept();
            return;
        }
        if (m_quickHover != -1) {
            m_quickHover = -1;
            QToolTip::hideText();
            update();
        }
    }
    StyledMenu::mouseMoveEvent(event);
}

void CtxMenu::mousePressEvent(QMouseEvent *event)
{
    if (!m_quick.isEmpty() && event->button() == Qt::LeftButton) {
        const int idx = quickIndexAt(event->pos());
        if (idx >= 0 && m_quick.at(idx)->isEnabled()) {
            m_quickPressed = idx;
            update();
            event->accept();
            return;
        }
    }
    if (m_quickPressed != -1) {
        m_quickPressed = -1;
        update();
    }
    QMenu::mousePressEvent(event);
}

void CtxMenu::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_quickPressed >= 0) {
        const int pressed = m_quickPressed;
        m_quickPressed = -1;
        update();
        if (event->button() == Qt::LeftButton
            && quickButtonRect(pressed).contains(event->pos())) {
            triggerQuick(pressed);
            event->accept();
            return;
        }
    }
    QMenu::mouseReleaseEvent(event);
}

void CtxMenu::keyPressEvent(QKeyEvent *event)
{
    m_keyboardNavigation = true;
    update();
    // —— 焦点在快捷区：左右切换、下进正文、回车/空格触发 ——
    if (m_quickFocus >= 0 && !m_quick.isEmpty()) {
        switch (event->key()) {
        case Qt::Key_Left:
        case Qt::Key_Right: {
            const int dir = event->key() == Qt::Key_Left ? -1 : 1;
            int i = m_quickFocus;
            for (int step = 0; step < m_quick.size(); ++step) {
                i = (i + dir + m_quick.size()) % m_quick.size();
                if (m_quick.at(i)->isEnabled()) {
                    break;
                }
            }
            if (i != m_quickFocus && m_quick.at(i)->isEnabled()) {
                m_quickFocus = i;
                update();
            }
            event->accept();
            return;
        }
        case Qt::Key_Down: {
            m_quickFocus = -1;
            for (QAction *a : actions()) {
                if (!isQuickSpacer(a) && !a->isSeparator() && a->isEnabled()) {
                    setActiveAction(a);
                    break;
                }
            }
            update();
            event->accept();
            return;
        }
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            triggerQuick(m_quickFocus);
            event->accept();
            return;
        case Qt::Key_Up:
            event->accept();   // 快捷区之上无内容
            return;
        default:
            break;
        }
        QMenu::keyPressEvent(event);   // Esc 等交回基类
        return;
    }
    // —— 正文首行向上：返回快捷区（优先同命令按钮，否则首个可用按钮）——
    if (event->key() == Qt::Key_Up && !m_quick.isEmpty()) {
        QAction *firstBody = nullptr;
        for (QAction *a : actions()) {
            if (!isQuickSpacer(a) && !a->isSeparator() && a->isEnabled()) {
                firstBody = a;
                break;
            }
        }
        if (firstBody && activeAction() == firstBody) {
            int idx = -1;
            for (int i = 0; i < m_quick.size(); ++i) {
                if (m_quick.at(i) == firstBody && m_quick.at(i)->isEnabled()) {
                    idx = i;
                    break;
                }
            }
            if (idx < 0) {
                for (int i = 0; i < m_quick.size(); ++i) {
                    if (m_quick.at(i)->isEnabled()) {
                        idx = i;
                        break;
                    }
                }
            }
            if (idx >= 0) {
                m_quickFocus = idx;
                setActiveAction(nullptr);
                update();
                event->accept();
                return;
            }
        }
    }
    StyledMenu::keyPressEvent(event);
}

QSize CtxMenu::sizeHint() const
{
    // 0 格：用户把快捷区清空 → 完全退回纯菜单口径（宽度以 Qt 原生宽度为下限，
    // 不残留任何快捷区 QSS）。
    if (m_quick.isEmpty()) {
        return StyledMenu::sizeHint();
    }
    const QList<QAction *> acts = actions();
    const int content = contentWidth(acts, hasShortcutColumn(acts), hasArrowColumn(acts));
    // 快捷区一行所需宽度（按实际格数，窄窗下不被正文行宽挤压）。
    const int quickRowW = 2 * kQuickInsetX + int(m_quick.size()) * kQuickMinBtnW
                          + (int(m_quick.size()) - 1) * kQuickGap + 14;
    QSize sh = QMenu::sizeHint();
    // 1~5 格：宽度按内容定（快捷行 / 正文最宽行 / m_minWidth 三者取大），
    // **不**套用 QMenu::sizeHint().width() 下限——带 QSS 单侧 padding 且只剩 1 格时
    // Qt 会把宽度算成两倍（实测 1 格 508px vs 正文 256px）。
    sh.setWidth(qMax(qMax(m_minWidth, content), quickRowW));
    // 高度仍走 #85 底线：不压到 QMenu::sizeHint().height() 以下，否则 Qt 的命中
    // 测试会丢掉底部行。
    const int bottom = rowsBottom(acts);
    const int qtHeight = QMenu::sizeHint().height();
    sh.setHeight(bottom > 0 ? qMax(qtHeight, bottom + StyledMenu::kMenuPadX) : qtHeight);
    return sh;
}

void CtxMenu::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    paintBackground(p);
    paintQuickArea(p);
    paintRows(p);
}

void CtxMenu::paintQuickArea(QPainter &p)
{
    // —— 顶部快捷区（#115）：16px 线性图标 + 10.5/11px 短标签，等分铺满；
    //    悬停中性微亮，危险项 Apple 红；键盘焦点 2px 蓝环。 ——
    if (m_quick.isEmpty()) {
        return;
    }
    const QColor colText = HudStyle::text();
    const QColor colDisabled = HudStyle::tertiary();
    const QColor colDanger = HudStyle::danger();
    const QColor colHover = HudStyle::hover();
    const QPoint cursor = mapFromGlobal(QCursor::pos());

    QVector<QRect> btns;
    int sepBelowY = -1;
    quickGeometry(&btns, &sepBelowY);
    const int hoverIdx = m_keyboardNavigation ? -1
                        : (m_quickHover >= 0 ? m_quickHover
                                             : quickIndexAt(cursor));
    for (int i = 0; i < m_quick.size(); ++i) {
        QAction *qa = m_quick.at(i);
        const QRect r = btns.at(i);
        const bool enabled = qa->isEnabled();
        const bool danger = hasFlag(qa, kDangerProp);
        QColor bg;
        if (i == m_quickPressed && enabled) {
            bg = quickPressedBg();
        } else if (i == hoverIdx && enabled) {
            bg = danger ? HudStyle::dangerSoft() : colHover;
        }
        if (bg.isValid()) {
            QPainterPath bgPath;
            bgPath.addRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5),
                                  kQuickBtnRadius, kQuickBtnRadius);
            p.fillPath(bgPath, bg);
        }
        if (m_keyboardNavigation && i == m_quickFocus && enabled) {
            QPainterPath ring;
            ring.addRoundedRect(QRectF(r).adjusted(1.0, 1.0, -1.0, -1.0),
                                kQuickBtnRadius, kQuickBtnRadius);
            QPen ringPen(HudStyle::accentRing(), kFocusRing);
            ringPen.setJoinStyle(Qt::RoundJoin);
            p.setPen(ringPen);
            p.setBrush(Qt::NoBrush);
            p.drawPath(ring);
        }
        const QColor ink = !enabled ? colDisabled : (danger ? colDanger : colText);
        const QString iconId = propText(qa, kIconProp);
        const QRectF iconRect(r.center().x() - kQuickIcon / 2.0,
                              r.top() + kQuickIconTop, kQuickIcon, kQuickIcon);
        if (!iconId.isEmpty()) {
            MenuIcons::paint(p, iconId, iconRect, ink);
        }
        const QString labelText = displayQuickLabel(qa);
        const QRect labelRect(r.left() + 1,
                              r.top() + kQuickIconTop + kQuickIcon + kQuickLabelGap,
                              r.width() - 2, kQuickLabelH);
        QFont fQ = UiStyle::font(11);
        for (int px = 11; px >= 9; --px) {
            fQ.setPixelSize(px);
            if (QFontMetrics(fQ).horizontalAdvance(labelText) <= labelRect.width()) {
                break;
            }
        }
        const QFontMetrics fmQ(fQ);
        p.setFont(fQ);
        p.setPen(ink);
        const QString label = fmQ.elidedText(labelText, Qt::ElideRight, labelRect.width());
        p.drawText(labelRect, Qt::AlignHCenter | Qt::AlignVCenter, label);
        if (qa->isCheckable() && qa->isChecked()) {
            p.setPen(Qt::NoPen);
            p.setBrush(ink);
            p.drawEllipse(QPointF(iconRect.right(), iconRect.top()), 2.2, 2.2);
        }
    }
    if (sepBelowY >= 0 && !btns.isEmpty()) {
        const qreal lineY = sepBelowY + 0.5;
        p.setPen(QPen(HudStyle::hairline(), 1.0));
        p.drawLine(QPointF(StyledMenu::kMenuPadX + 6, lineY),
                   QPointF(width() - StyledMenu::kMenuPadX - 6, lineY));
    }
}
