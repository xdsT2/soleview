#include "ControlBar.h"

#include "Chrome.h"
#include "ChromePaint.h"
#include "ControlBarMetrics.h"
#include "DockLayout.h"
#include "HudShell.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QVariantAnimation>
#include <QWheelEvent>

namespace Chrome {
using namespace DockMetrics;

ControlBar::ControlBar(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setFixedSize(320, kIslandH);
    setGraphicsEffect(new HudEffect(this, kIslandRadius));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(tr("底部控制栏"));
    setAccessibleDescription(tr("打开、缩略图、缩放、旋转、全屏、上一张、进度、下一张、锁定与更多"));
    m_feedback = new ButtonFeedback(this);
    connect(m_feedback, &ButtonFeedback::changed, this, [this]() { update(); });
    m_tip = new TooltipHint(this);
    m_zoomFade = new QVariantAnimation(this);
    m_zoomFade->setDuration(100);
    m_zoomFade->setStartValue(0.0);
    m_zoomFade->setEndValue(1.0);
    m_zoomFade->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_zoomFade, &QVariantAnimation::valueChanged, this, [this]() { update(); });
    connect(m_zoomFade, &QVariantAnimation::finished, this, [this]() {
        m_prevZoomText.clear();
        update();
    });
    recomputeWidth();
}

void ControlBar::setPage(int current, int total)
{
    m_pageCount = qMax(0, total);
    m_page = m_pageCount > 0 ? qBound(1, current, m_pageCount) : 1;
    update();
}

void ControlBar::setCurrentFileName(const QString &fileName)
{
    if (m_currentFileName == fileName) {
        return;
    }
    m_currentFileName = fileName;
    update();
}

void ControlBar::setLocked(bool locked)
{
    if (m_locked == locked) {
        return;
    }
    m_locked = locked;
    // 锁图标的插值按动作标识保存，与窄窗换档后的按钮位置无关。
    m_feedback->setChecked(static_cast<int>(Action::Lock), locked);
    update();
}

ControlBar::Style ControlBar::styleFromString(const QString &key)
{
    if (key == QLatin1String("capsule"))
        return Style::Capsule;
    if (key == QLatin1String("edge"))
        return Style::Edge;
    return Style::Floating;   // 未知 / 缺省一律回落悬浮，底栏不会消失
}

QString ControlBar::styleKey(Style style)
{
    switch (style) {
    case Style::Capsule: return QStringLiteral("capsule");
    case Style::Edge:    return QStringLiteral("edge");
    case Style::Floating: break;
    }
    return QStringLiteral("floating");
}

void ControlBar::setSavePending(bool pending)
{
    if (m_savePending == pending) {
        return;
    }
    m_savePending = pending;
    m_tierResolved = false;
    setAvailableWidth(m_availableWidth);
    update();
}

void ControlBar::setStyle(Style style)
{
    if (m_style == style) {
        return;
    }
    m_style = style;
    // 投影只属于悬浮外壳：贴边条贴在窗口下沿，投影会被窗口边缘裁掉并与
    // 顶部条的分隔线打架。这里只把投影强度清零，不替换/删除 effect ——
    // MainWindow 持有 HudEffect 指针做显隐淡入淡出，删掉会变悬空指针。
    if (auto *fx = qobject_cast<HudEffect *>(graphicsEffect())) {
        fx->setShadowOpacity(style == Style::Edge ? 0.0 : 1.0);
        fx->invalidateShadow();
    }
    m_tierResolved = false;
    setAvailableWidth(m_availableWidth);
    update();
}

void ControlBar::setOverviewActive(bool active)
{
    if (m_overviewActive == active) {
        return;
    }
    m_overviewActive = active;
    recomputeWidth();
}

void ControlBar::setGroupingActive(bool active)
{
    if (m_groupingActive == active) {
        return;
    }
    m_groupingActive = active;
    update();
}

void ControlBar::setOpenPickerActive(bool active)
{
    if (m_openPickerActive == active) {
        return;
    }
    m_openPickerActive = active;
    update();
}

QRect ControlBar::openButtonRect() const
{
    const QVector<Item> list = items();
    for (const Item &it : list) {
        if (it.action == Action::Open) {
            return it.rect;
        }
    }
    return QRect();
}

// 总览内外同位置的那颗按钮：总览打开是「分组方式」，关闭是「缩略图栏」。
QRect ControlBar::groupButtonRect() const
{
    for (const Item &it : items()) {
        if (it.action == Action::GroupBy || it.action == Action::List) {
            return it.rect;
        }
    }
    return QRect();
}

void ControlBar::setZoomState(const QString &text, int kind)
{
    if (m_zoomText == text && m_zoomKind == kind) {
        return;
    }
    m_prevZoomText = m_zoomText;
    m_zoomText = text;
    m_zoomKind = kind;
    if (reducedMotion()) {
        m_zoomFade->stop();
        m_prevZoomText.clear();
        update();
        return;
    }
    m_zoomFade->stop();
    m_zoomFade->start();
    update();
}

void ControlBar::setWeakened(bool weakened)
{
    if (m_weakened == weakened) {
        return;
    }
    m_weakened = weakened;
    static_cast<HudEffect *>(graphicsEffect())->setShadowOpacity(weakened ? 0.45 : 1.0);
    update();
}

bool ControlBar::keepVisible() const
{
    // 判定「底岛仍在操作中」时，弹窗必须限定为底岛自己拥有的菜单。
    // QApplication::activePopupWidget() 是全局量：画布右键菜单、设置页 QComboBox
    // 下拉、顶栏三横菜单都会点亮它。旧逻辑只判 != nullptr，等价于「任何弹窗
    // 都算底岛操作中」，于是这些与底岛无关的菜单会把本该隐藏的悬浮岛唤出来。
    // 顶栏已有 isTopBarPopup 做同样的归属判定，这里与之对称、互不影响。
    bool ownPopup = false;
    for (QObject *o = QApplication::activePopupWidget(); o; o = o->parent()) {
        if (o == this || o->property("dockOwnedPopup").toBool()) {
            ownPopup = true;
            break;
        }
    }
    // 其余合法保持条件不变：鼠标真正悬停岛体 / 键盘焦点 / 滑杆拖动。
    // 底部热区与底栏锁定由 MainWindow::updateDockProximity 单独判定。
    return m_keyboardFocus || m_dragging || m_hover >= 0 || ownPopup;
}

int ControlBar::clampedPage(int page) const
{
    return qBound(1, page, qMax(1, m_pageCount));
}

int ControlBar::sliderPageFromX(int x) const
{
    const QRect track = sliderRect();
    if (track.isNull()) {
        return m_page;
    }
    const qreal inset = sliderInset();
    const qreal left = track.left() + inset;
    const qreal right = track.right() - inset;
    const qreal ratio = qBound(0.0, (x - left) / qMax(1.0, right - left), 1.0);
    const int maxPage = qMax(1, m_pageCount);
    return qBound(1, qRound(1.0 + ratio * (maxPage - 1)), maxPage);
}

qreal ControlBar::sliderInset() const
{
    // 长胶囊的白色圆球半径 9-10px，滑块圆心距轨道两端 12px，避免压出圆角。
    return (m_style == Style::Capsule) ? 12.0 : 7.0;
}

void ControlBar::showCapsulePageWhileDragging()
{
    // #115：三形态统一——悬停 / 拖拽进度滑条时弹出「N / Total · 文件名」浮标。
    if (m_dragging) {
        const QRect track = sliderRect();
        if (track.isValid()) {
            m_tip->hover(tipText(Action::PageSlider), mapToGlobal(track.center()), true);
        }
    }
}

QString ControlBar::tipText(Action action) const
{
    switch (action) {
    case Action::Open: return tr("打开");
    case Action::List: return tr("缩略图栏");
    case Action::GroupBy: return tr("分组方式");
    case Action::Overview: return tr("图片总览");
    case Action::ZoomOut: return m_overviewActive ? tr("缩小缩略图") : tr("缩小");
    case Action::ZoomValue:
        // 总览态（kind=3）：胶囊只显示缩略图档位，点击不循环切画布。
        if (m_zoomKind == 3) return tr("缩略图大小");
        // 提示跟着下一步操作走：100% 时点它去适合窗口，其余状态都先回原始尺寸。
        return m_zoomKind == 1 ? tr("适合窗口") : tr("查看原始尺寸（100%）");
    case Action::ZoomIn: return m_overviewActive ? tr("放大缩略图") : tr("放大");
    case Action::Rotate: return tr("旋转：左键逆时针 90°，右键顺时针 90°");
    case Action::SaveLossless: return tr("无损保存：把当前旋转 / 翻转写回原文件（不改压缩数据）");
    case Action::Fullscreen: return tr("全屏 / 还原 (F11)");
    case Action::Prev: return tr("上一张图片 (←)");
    case Action::PageSlider: {
        // #115：滑条旁不常驻数字，悬停 / 拖拽弹出「N / Total · 文件名」浮标。
        const QString base = QStringLiteral("%1 / %2")
                                 .arg(clampedPage(m_page))
                                 .arg(qMax(1, m_pageCount));
        const auto page = m_currentFileName.isEmpty()
                              ? base : QStringLiteral("%1 · %2").arg(base, m_currentFileName);
        return !m_dragging && sliderEnabled() ? tr("%1 · 右键查看跳转记录").arg(page) : page;
    }
    case Action::PageValue: return tr("当前页码 / 总页数");
    case Action::Next: return tr("下一张图片 (→)");
    case Action::Lock: return tr("保持底部控制栏显示");
    case Action::More: return tr("更多命令");
    case Action::Command: return QString();   // 按 key 取提示，见 keyTip()
    default: break;
    }
    return QString();
}

void ControlBar::applyPageFromX(int x)
{
    const int page = sliderPageFromX(x);
    if (page == m_page) {
        return;
    }
    m_page = page;
    update();
    if (m_dragging && (!m_previewClock.isValid() || m_previewClock.elapsed() >= 60)) {
        m_previewClock.restart();
        emit pagePreviewRequested(m_page);
    }
}

void ControlBar::activate(Action action, Qt::MouseButton button, const QString &key)
{
    switch (action) {
    case Action::Command:
        // 自定义布局的普通动作：只上报语义 key，由宿主换算成 CommandCatalog 里
        // 已有的命令，不新增命令体系、不改命令 ID。
        if (!key.isEmpty())
            emit commandRequested(key);
        break;
    case Action::Open: emit openClicked(); break;
    case Action::List: emit listClicked(); break;
    case Action::GroupBy: emit groupByClicked(); break;
    case Action::Overview: emit overviewClicked(); break;
    case Action::ZoomIn: emit zoomInClicked(); break;
    case Action::ZoomOut: emit zoomOutClicked(); break;
    case Action::ZoomValue: emit zoomToggleClicked(); break;
    case Action::Rotate:
        if (button == Qt::RightButton) {
            emit rotateRightClicked();
        } else {
            emit rotateLeftClicked();
        }
        break;
    case Action::SaveLossless: emit saveLosslessClicked(); break;
    case Action::Fullscreen: emit fullscreenClicked(); break;
    case Action::Prev:
        if (button == Qt::RightButton) emit prev10Clicked();
        else if (button == Qt::MiddleButton) emit prevFolderClicked();
        else emit prevClicked();
        break;
    case Action::Next:
        if (button == Qt::RightButton) emit next10Clicked();
        else if (button == Qt::MiddleButton) emit nextFolderClicked();
        else emit nextClicked();
        break;
    case Action::Lock: emit lockToggled(); break;
    case Action::More: {
        const QRect r = moreButtonRect();
        emit moreClicked(r.isNull() ? mapToGlobal(QPoint(width() / 2, 0))
                                    : mapToGlobal(r.center()));
        break;
    }
    default: break;
    }
}

QString ControlBar::keyTip(const QString &key) const
{
    using namespace DockLayout;
    if (key == QLatin1String(Key::Open))         return tr("打开");
    if (key == QLatin1String(Key::Overview))     return tr("图片总览");
    if (key == QLatin1String(Key::List))         return tr("缩略图栏");
    if (key == QLatin1String(Key::ZoomOut))      return tr("缩小");
    if (key == QLatin1String(Key::ZoomValue))    return tr("缩放比例");
    if (key == QLatin1String(Key::ZoomIn))       return tr("放大");
    if (key == QLatin1String(Key::Rotate))       return tr("向左旋转 90°");
    if (key == QLatin1String(Key::RotateRight))  return tr("向右旋转 90°");
    if (key == QLatin1String(Key::SaveLossless)) return tr("无损保存");
    if (key == QLatin1String(Key::Fullscreen))   return tr("全屏 / 还原");
    if (key == QLatin1String(Key::Delete))       return tr("删除");
    if (key == QLatin1String(Key::Copy))         return tr("复制图片");
    if (key == QLatin1String(Key::SaveAs))       return tr("另存为");
    if (key == QLatin1String(Key::Print))        return tr("打印");
    if (key == QLatin1String(Key::Info))         return tr("图片信息");
    if (key == QLatin1String(Key::Reveal))       return tr("定位文件");
    if (key == QLatin1String(Key::Resize))       return tr("调整大小");
    if (key == QLatin1String(Key::Pin))          return tr("窗口置顶");
    if (key == QLatin1String(Key::Borderless))   return tr("无边框查看");
    if (key == QLatin1String(Key::Bookmark))     return tr("添加书签");
    if (key == QLatin1String(Key::OpenWith))     return tr("用图像编辑器打开");
    if (key == QLatin1String(Key::Separator))    return tr("分隔线");
    return QString();
}

void ControlBar::probeHover(int index)
{
    m_hover = index;
    m_feedback->setHover(index);
    const QVector<Item> list = items();
    if (index >= 0 && index < list.size()) {
        m_tip->hover(tipText(list[index].action),
                     mapToGlobal(list[index].rect.center()));
    }
    update();
}

void ControlBar::probePress(int index)
{
    m_press = index;
    m_feedback->setPressed(index);
    update();
}

void ControlBar::moveFocus(int step)
{
    const int n = items().size();
    if (n <= 0) {
        return;
    }
    int next = (m_focus < 0) ? (step > 0 ? 0 : n - 1) : m_focus + step;
    while (next >= 0 && next < n && items().at(next).action == Action::Separator)
        next += step;
    if (next < 0 || next >= n) {
        m_focus = -1;
        m_keyboardFocus = false;
        m_feedback->setHover(-1);
        update();
        focusNextPrevChild(step > 0);
        return;
    }
    m_focus = next;
    m_feedback->setHover(next);
    update();
}

void ControlBar::mousePressEvent(QMouseEvent *e)
{
    m_tip->hideNow();
    const QVector<Item> list = items();
    const int idx = hitIndex(e->pos());
    const Action action = (idx >= 0 && idx < list.size()) ? list[idx].action : Action::None;

    if (e->button() == Qt::RightButton) {
        if (action == Action::PageSlider && sliderEnabled() && !m_dragging) {
            e->accept();
            emit pageHistoryRequested(mapToGlobal(sliderRect().center()));
            return;
        }
        // 右键语义全部在本栏消费掉：不 accept 的话松开右键会继续向上冒泡，
        // 主窗口 contextMenuEvent 会在旋转/翻页按钮上弹出画布右键菜单。
        if (action == Action::Prev) { e->accept(); emit prev10Clicked(); return; }
        if (action == Action::Next) { e->accept(); emit next10Clicked(); return; }
        if (action == Action::Rotate) { e->accept(); emit rotateRightClicked(); return; }
    }
    if (e->button() == Qt::MiddleButton) {
        if (action == Action::Prev) { emit prevFolderClicked(); return; }
        if (action == Action::Next) { emit nextFolderClicked(); return; }
    }
    if (e->button() == Qt::LeftButton) {
        if (m_keyboardFocus) {
            m_keyboardFocus = false;
            m_focus = -1;
        }
        m_press = idx;
        m_feedback->setPressed(idx);
        if (action == Action::PageSlider && sliderEnabled()) {
            m_dragging = true;
            m_previewClock.invalidate();
            applyPageFromX(e->pos().x());
            showCapsulePageWhileDragging();
            return;
        }
        update();
    }
    QWidget::mousePressEvent(e);
}

void ControlBar::contextMenuEvent(QContextMenuEvent *event)
{
    // 底栏任何一处右击都不该把画布右键菜单弹出来：右键在这里只表达按钮语义
    // （旋转 / 跨 10 张翻页），空白区域的右键同样静默消费。显式 accept 后
    // QWidget 不再向上转发，主窗口收不到这次 QContextMenuEvent。
    event->accept();
}

void ControlBar::mouseReleaseEvent(QMouseEvent *e)
{
    m_capsulePointer = e->position();
    const int pressedIndex = m_press;
    m_press = -1;
    m_feedback->setPressed(-1);
    if (m_dragging) {
        m_dragging = false;
        const QRect track = sliderRect();
        m_tip->hideNow();
        if (track.contains(e->pos())) {
            m_tip->hover(tipText(Action::PageSlider), mapToGlobal(track.center()));
        }
        update();
        if (pressedIndex >= 0 && pressedIndex < items().size()
            && items()[pressedIndex].action == Action::PageSlider
            && m_previewClock.isValid()) {
            // 即使拖回原页，也要让画布退出跟手预览并取消尚未返回的解码。
            emit pageRequested(m_page);
        }
        QWidget::mouseReleaseEvent(e);
        return;
    }
    update();
    if (e->button() != Qt::LeftButton || pressedIndex < 0
        || pressedIndex != hitIndex(e->pos())) {
        QWidget::mouseReleaseEvent(e);
        return;
    }
    const QVector<Item> list = items();
    if (pressedIndex < list.size()) {
        activate(list[pressedIndex].action, e->button(), list[pressedIndex].key);
    }
    QWidget::mouseReleaseEvent(e);
}

void ControlBar::mouseMoveEvent(QMouseEvent *e)
{
    m_capsulePointer = e->position();
    if (m_dragging && (e->buttons() & Qt::LeftButton)) {
        applyPageFromX(e->pos().x());
        showCapsulePageWhileDragging();
        return;
    }
    const QVector<Item> list = items();
    m_hover = hitIndex(e->pos());
    m_feedback->setHover(m_hover);
    if (m_hover >= 0 && list[m_hover].action == Action::PageSlider) {
        setCursor(sliderEnabled() ? Qt::SizeHorCursor : Qt::ArrowCursor);
    } else {
        setPointerCursor(this, m_hover >= 0);
    }
    if (e->buttons() != Qt::NoButton) {
        m_tip->hideNow();
    } else if (m_hover >= 0) {
        const Item &it = list.at(m_hover);
        // 锁 / 旋转 / 滑条：提示锚定在控件中央，滑条提示落在轨道正上方；
        // 其余按钮跟随指针。
        const bool centered = (it.action == Action::Lock || it.action == Action::Rotate
                               || it.action == Action::PageSlider);
        const QPoint anchor = centered ? mapToGlobal(it.rect.center())
                                       : e->globalPosition().toPoint();
        const QString tip = (it.action == Action::Command) ? keyTip(it.key)
                                                           : tipText(it.action);
        m_tip->hover(tip, anchor);
    } else {
        m_tip->hideNow();
    }
    update();
    QWidget::mouseMoveEvent(e);
}

void ControlBar::leaveEvent(QEvent *)
{
    m_capsulePointer = QPointF(-1, -1);
    m_hover = -1;
    m_feedback->setHover(-1);
    setPointerCursor(this, false);
    m_tip->hideNow();
    update();
}

void ControlBar::focusInEvent(QFocusEvent *e)
{
    const bool byKeyboard = (e->reason() == Qt::TabFocusReason
                             || e->reason() == Qt::BacktabFocusReason
                             || e->reason() == Qt::ShortcutFocusReason);
    m_keyboardFocus = byKeyboard;
    m_focus = byKeyboard ? 0 : -1;
    if (byKeyboard) {
        m_feedback->setHover(m_focus);
    }
    update();
    QWidget::focusInEvent(e);
}

void ControlBar::focusOutEvent(QFocusEvent *e)
{
    m_capsulePointer = QPointF(-1, -1);
    m_focus = -1;
    m_keyboardFocus = false;
    m_press = -1;
    m_dragging = false;
    m_feedback->reset();
    m_tip->hideNow();
    update();
    QWidget::focusOutEvent(e);
}

bool ControlBar::event(QEvent *e)
{
    if (e->type() == QEvent::ShortcutOverride && m_keyboardFocus) {
        auto *ke = static_cast<QKeyEvent *>(e);
        switch (ke->key()) {
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_Space:
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Escape:
            ke->accept();
            return true;
        default:
            break;
        }
    }
    return QWidget::event(e);
}

void ControlBar::keyPressEvent(QKeyEvent *e)
{
    if (!m_keyboardFocus) {
        QWidget::keyPressEvent(e);
        return;
    }
    if (m_focus >= 0 && m_focus < items().size()
        && items()[m_focus].action == Action::PageSlider) {
        if (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right) {
            const int step = e->key() == Qt::Key_Left ? -1 : 1;
            if (sliderEnabled()) {
                const int page = clampedPage(m_page + step);
                if (page != m_page) {
                    m_page = page;
                    update();
                    emit pageRequested(m_page);
                }
            }
            e->accept();
            return;
        }
    }
    switch (e->key()) {
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down:
        moveFocus((e->key() == Qt::Key_Left || e->key() == Qt::Key_Up) ? -1 : 1);
        e->accept();
        return;
    case Qt::Key_Space:
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (!e->isAutoRepeat() && m_focus >= 0) {
            m_press = m_focus;
            m_feedback->setPressed(m_press);
            m_feedback->setHover(m_focus);
            update();
        }
        e->accept();
        return;
    case Qt::Key_Escape:
        clearFocus();
        e->accept();
        return;
    default:
        break;
    }
    QWidget::keyPressEvent(e);
}

void ControlBar::keyReleaseEvent(QKeyEvent *e)
{
    if (m_keyboardFocus
        && (e->key() == Qt::Key_Space || e->key() == Qt::Key_Return
            || e->key() == Qt::Key_Enter)
        && !e->isAutoRepeat()) {
        const int i = m_press;
        m_press = -1;
        m_feedback->setPressed(-1);
        update();
        const QVector<Item> list = items();
        if (i >= 0 && i == m_focus && i < list.size() && list[i].action != Action::PageSlider) {
            activate(list[i].action, Qt::LeftButton, list[i].key);
        }
        e->accept();
        return;
    }
    QWidget::keyReleaseEvent(e);
}

void ControlBar::wheelEvent(QWheelEvent *e)
{
    m_tip->hideNow();
    const QVector<Item> list = items();
    const int idx = hitIndex(e->position().toPoint());
    const bool onSlider = (idx >= 0 && idx < list.size()
                           && list[idx].action == Action::PageSlider);
    const int delta = e->angleDelta().y();
    if (onSlider && sliderEnabled()) {
        if (delta > 0) {
            emit prevClicked();
        } else if (delta < 0) {
            emit nextClicked();
        }
    }
    e->accept();
}

} // namespace Chrome
