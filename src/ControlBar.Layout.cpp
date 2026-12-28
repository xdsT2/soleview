#include "ControlBar.h"

#include "Chrome.h"
#include "ControlBarMetrics.h"
#include "DockLayout.h"

#include <utility>

namespace Chrome {
using namespace DockMetrics;

// 出厂布局保留三档。自定义布局另外按实际宽度收纳，档位只确定目标轨道宽。
namespace {
constexpr int kTierBreath = 24;      // 每侧呼吸位
constexpr int kTierHysteresis = 6;   // 跨档回滞：拉宽回上一档要多出的宽度
} // namespace

int ControlBar::tierLevel() const
{
    return static_cast<int>(m_tier);
}

ControlBar::Tier ControlBar::resolveTier(int availableWidth) const
{
    // 长胶囊先压缩滑条，余量再不足时才进入收纳档。
    const int baseTrack = (m_style == Style::Capsule) ? kCapsuleTrackWide : kIslandTrackWide;
    const int mediumTrack = (m_style == Style::Capsule) ? kCapsuleTrackMedium : kCompactTrack;
    const auto threshold = [&](Tier tier, int track) {
        const auto row = m_layoutKeys.isEmpty() ? defaultItems(tier, track)
                                                : customItems(m_layoutKeys, track, false);
        return naturalWidth(row) + 2 * kTierBreath;
    };
    const int wideThreshold = threshold(Tier::Wide, baseTrack);
    const int mediumThreshold = threshold(Tier::Medium, mediumTrack);
    // 回到更宽档要多 6 逻辑 px：阈值附近拖宽/拖窄不会来回跳档。
    if (availableWidth >= wideThreshold + (m_tier == Tier::Wide ? 0 : kTierHysteresis)) {
        return Tier::Wide;
    }
    if (availableWidth >= mediumThreshold + (m_tier == Tier::Medium ? 0 : kTierHysteresis)) {
        return Tier::Medium;
    }
    return Tier::Narrow;
}

int ControlBar::naturalWidth(const QVector<Item> &items)
{
    return items.isEmpty() ? 0 : items.last().rect.right() + 1 + kIslandPadX;
}

void ControlBar::setAvailableWidth(int width)
{
    const int available = qMax(160, width);
    if (m_tierResolved && available == m_availableWidth)
        return;
    m_availableWidth = available;
    m_tierResolved = true;
    const Tier previous = m_tier;
    m_tier = resolveTier(available);
    recomputeWidth();
    if (previous != m_tier)
        emit tierChanged(tierLevel());
}

void ControlBar::recomputeWidth()
{
    const bool edge = m_style == Style::Edge;
    const bool capsule = m_style == Style::Capsule;
    const int target = m_tier == Tier::Wide
        ? (edge ? kEdgeTrackMax : capsule ? kCapsuleTrackWide : kIslandTrackWide)
        : capsule ? (m_tier == Tier::Medium ? kCapsuleTrackMedium : kCapsuleTrackNarrow)
                  : kCompactTrack;

    QVector<Item> next;
    m_hiddenKeys.clear();
    if (m_layoutKeys.isEmpty()) {
        const int fixed = naturalWidth(defaultItems(m_tier, 0));
        m_trackWidth = qBound(kCapsuleTrackMin, m_availableWidth - fixed, target);
        next = defaultItems(m_tier, m_trackWidth);
    } else {
        next = fitCustomItems(target);
    }

    // 布局测量不含居中偏移。贴底样式只在最终放置阶段平移一次。
    m_preferredWidth = naturalWidth(next);
    const int width = edge ? m_availableWidth : qMin(m_preferredWidth, m_availableWidth);
    if (width > m_preferredWidth) {
        const int offset = (width - m_preferredWidth) / 2;
        for (auto &item : next)
            item.rect.translate(offset, 0);
    } else if (width < m_preferredWidth) {
        // 低于应用最小窗口宽度的嵌入场景，固定控件也不能落到壳外。
        const qreal scale = qreal(width) / m_preferredWidth;
        for (auto &item : next) {
            const int x = qRound(item.rect.left() * scale);
            const int end = qRound((item.rect.right() + 1) * scale);
            item.rect.setLeft(x);
            item.rect.setWidth(end - x);
            if (item.action == Action::PageSlider)
                m_trackWidth = item.rect.width();
        }
    }
    syncInputState(next);
    m_items = std::move(next);
    setFixedWidth(width);
    update();
}

// 按下和松手之间发生重排时，不可把原位置上的新命令当作被按下的命令。
// 键盘焦点跟随语义项，收起后落在「更多」。分隔线不参与交互。
void ControlBar::syncInputState(const QVector<Item> &next)
{
    const auto match = [&](int old, int now) {
        return old >= 0 && old < m_items.size() && now >= 0 && now < next.size()
               && m_items.at(old).action == next.at(now).action
               && m_items.at(old).key == next.at(now).key;
    };
    if (m_press >= 0 && !match(m_press, m_press)) {
        m_press = -1;
        m_dragging = false;
        m_feedback->setPressed(-1);
    }
    if (m_hover >= 0 && !match(m_hover, m_hover)) {
        m_hover = -1;
        m_tip->hideNow();
    }
    if (m_keyboardFocus && !match(m_focus, m_focus)) {
        int focus = -1;
        for (int i = 0; i < next.size(); ++i) {
            if (match(m_focus, i)) {
                focus = i;
                break;
            }
            if (next.at(i).action == Action::More)
                focus = i;
        }
        m_focus = qMax(0, focus);
    }
    m_feedback->setHover(m_keyboardFocus ? m_focus : m_hover);
}

// 三档共用同一套动作与状态：换档只改「谁在岛上、谁进更多」，不改任何命令语义。
QVector<ControlBar::Item> ControlBar::defaultItems(Tier t, int trackWidth) const
{
    QVector<Item> out;
    int x = kIslandPadX;
    const int y = kIslandY;
    const bool wide = t == Tier::Wide;
    const bool medium = t == Tier::Medium;
    const bool capsule = m_style == Style::Capsule;
    auto place = [&](Action a, int w, int h = kIslandBtn) {
        out.append(Item{ a, QRect(x, y + (kIslandBtn - h) / 2, w, h) });
        x += w;
    };

    // —— 打开 / 总览 / 缩略图（总览内同格位切成「分组方式」）——
    if (wide || medium) {
        place(Action::Open, kIslandBtn);
        x += kIslandInnerGap;
        // 图片总览入口紧挨缩略图条入口（2026-11-19 定稿：打开、总览、缩略图条）。
        // 总览打开后同一格位切成「分组方式」（2026-11-22 派单）：按钮尺寸不变，
        // 退出总览仍回到「缩略图栏」。
        place(Action::Overview, kIslandBtn);
        x += kIslandInnerGap;
        place(m_overviewActive ? Action::GroupBy : Action::List, kIslandBtn);
        x += kIslandGroupGap;
    }

    if (wide) {
        place(Action::ZoomOut, kIslandBtn);
        x += kIslandInnerGap;
        place(Action::ZoomValue, kZoomCapsuleW, kZoomCapsuleH);
        x += kIslandInnerGap;
        place(Action::ZoomIn, kIslandBtn);
        x += kIslandGroupGap;
    }

    // —— 旋转 / 全屏：只有宽档上岛 ——
    if (wide) {
        place(Action::Rotate, kIslandBtn);
        x += kIslandInnerGap;
        // #6 独立「无损保存」钮：有待保存变更时紧跟旋转钮右侧；不进工具栏排序体系。
        if (m_savePending) {
            place(Action::SaveLossless, kIslandBtn);
            x += kIslandInnerGap;
        }
        place(Action::Fullscreen, kIslandBtn);
        x += kIslandGroupGap;
    }

    if (!wide) {
        if (m_savePending) {
            place(Action::SaveLossless, kIslandBtn);
            x += kIslandInnerGap;
        }
        place(Action::More, kIslandBtn);
        x += kIslandGroupGap;
    }
    place(Action::Prev, kIslandNavBtn);
    x += kIslandInnerGap;
    place(Action::Next, kIslandNavBtn);
    x += kIslandGroupGap + (wide ? kProgressPadX : 0);
    place(Action::PageSlider, trackWidth, capsule ? qRound(kCapsuleTrackHeight) : kIslandBtn);
    x += kIslandGroupGap + (wide ? 8 : 0);
    place(Action::Lock, kIslandBtn);

    return out;
}

// ==================== #9 底栏自定义布局 ====================
namespace {
// 竖分隔线：1px 线 + 两侧各 6px，作为布局元素参与排布，可重复。
constexpr int kSepWidth = 13;
} // namespace

ControlBar::Action ControlBar::actionForKey(const QString &key) const
{
    using namespace DockLayout;
    if (key == QLatin1String(Key::Open))        return Action::Open;
    if (key == QLatin1String(Key::Overview))    return Action::Overview;
    if (key == QLatin1String(Key::List))        return m_overviewActive ? Action::GroupBy : Action::List;
    if (key == QLatin1String(Key::ZoomOut))     return Action::ZoomOut;
    if (key == QLatin1String(Key::ZoomValue))   return Action::ZoomValue;
    if (key == QLatin1String(Key::ZoomIn))      return Action::ZoomIn;
    if (key == QLatin1String(Key::Rotate))      return Action::Rotate;
    if (key == QLatin1String(Key::SaveLossless)) return Action::SaveLossless;
    if (key == QLatin1String(Key::Fullscreen))  return Action::Fullscreen;
    if (key == QLatin1String(Key::Lock))        return Action::Lock;
    return Action::Command;
}

void ControlBar::setButtonLayout(const QStringList &keys)
{
    const QStringList want = DockLayout::customOrder(keys);
    if (want == m_layoutKeys)
        return;
    m_layoutKeys = want;
    m_tierResolved = false;
    setAvailableWidth(m_availableWidth);
    update();
}

QStringList ControlBar::buttonLayout() const
{
    return m_layoutKeys.isEmpty() ? DockLayout::defaultOrder() : m_layoutKeys;
}

QStringList ControlBar::hiddenKeys() const
{
    return m_hiddenKeys;
}

QString ControlBar::buttonLayoutDump() const
{
    QStringList keys;
    for (const Item &it : items()) {
        if (!it.key.isEmpty())
            keys << it.key;
        else if (it.action == Action::Separator)
            keys << QStringLiteral("sep");
    }
    return keys.join(QLatin1Char(','));
}

QRect ControlBar::itemRectFor(const QString &key) const
{
    for (const Item &it : items()) {
        if (it.key == key)
            return it.rect;
    }
    return QRect();
}

// 只调整此帧的可见集合，永远不把折叠后的顺序写回配置。
// 先缩滑条，再从末尾收普通动作。翻页组、锁和已启用的待保存入口留在原相对位置。
QVector<ControlBar::Item> ControlBar::fitCustomItems(int targetTrack)
{
    using namespace DockLayout;
    QStringList visible = m_layoutKeys;
    if (!m_savePending)
        visible.removeAll(QLatin1String(Key::SaveLossless));
    int fixed = naturalWidth(customItems(visible, 0, false));
    for (int i = visible.size() - 1; i >= 0 && fixed + kCapsuleTrackMin > m_availableWidth; --i) {
        const QString &key = visible.at(i);
        if (key == QLatin1String(Key::SaveLossless) || kindOf(key) != Kind::Action)
            continue;
        m_hiddenKeys.prepend(visible.takeAt(i));
        fixed = naturalWidth(customItems(visible, 0, true));
    }
    // 极窄无边框窗口可能只剩翻页组、待保存和锁。先收起装饰分隔线，保住滑条。
    if (fixed + kCapsuleTrackMin > m_availableWidth && visible.removeAll(QLatin1String(Key::Separator))) {
        fixed = naturalWidth(customItems(visible, 0, !m_hiddenKeys.isEmpty()));
    }
    m_trackWidth = qBound(kCapsuleTrackMin, m_availableWidth - fixed, targetTrack);
    return customItems(visible, m_trackWidth, !m_hiddenKeys.isEmpty());
}

QVector<ControlBar::Item> ControlBar::customItems(const QStringList &keys, int trackWidth, bool more) const
{
    QVector<Item> out;
    out.reserve(keys.size() + 3);
    int x = kIslandPadX;
    bool separator = false;
    const auto place = [&](Action action, int width, const QString &key = QString()) {
        if (separator && action != Action::Lock) {
            out.append({ Action::Separator, QRect(x, kIslandY, kSepWidth, kIslandBtn), {} });
            x += kSepWidth;
        } else if (!out.isEmpty()) {
            x += kIslandInnerGap;
        }
        separator = false;
        const int height = action == Action::PageSlider && m_style == Style::Capsule
                               ? qRound(kCapsuleTrackHeight) : kIslandBtn;
        out.append({ action, QRect(x, kIslandY + (kIslandBtn - height) / 2, width, height), key });
        x += width;
    };

    for (const QString &key : keys) {
        if (key == QLatin1String(DockLayout::Key::Separator)) {
            // 延迟到下一个可见项才输出，避免隐藏按钮后留下首尾或连续竖线。
            separator = !out.isEmpty();
        } else if (key == QLatin1String(DockLayout::Key::Pager)) {
            if (more)
                place(Action::More, kIslandBtn);
            place(Action::Prev, kIslandNavBtn);
            place(Action::Next, kIslandNavBtn);
            place(Action::PageSlider, trackWidth);
        } else {
            const Action action = actionForKey(key);
            if (action == Action::SaveLossless && !m_savePending)
                continue;
            place(action, action == Action::ZoomValue ? kZoomCapsuleW : kIslandBtn, key);
        }
    }
    return out;
}

QVector<int> ControlBar::hiddenActionIds() const
{
    QVector<int> out;
    if (hasCustomLayout())
        return out; // 自定义「更多」读取 hiddenKeys()
    if (m_tier == Tier::Narrow)
        out << 0 << 1 << 2;
    if (m_tier != Tier::Wide)
        out << 3 << 4 << 5 << 6 << 7;
    return out;
}

QRect ControlBar::moreButtonRect() const
{
    for (const Item &it : items()) {
        if (it.action == Action::More) {
            return it.rect;
        }
    }
    return QRect();
}

void ControlBar::focusMore()
{
    const QVector<Item> list = items();
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].action == Action::More) {
            // 用 TabFocusReason：菜单返回属于键盘续接，focusInEvent 才不会把
            // 焦点位打回 -1；随后把位置钉在「更多」上。
            setFocus(Qt::TabFocusReason);
            m_keyboardFocus = true;
            m_focus = i;
            m_feedback->setHover(i);
            update();
            return;
        }
    }
}

bool ControlBar::moreFocusHeld() const
{
    const QVector<Item> list = items();
    // 只看自己的键盘焦点位：离屏冒烟里窗口不是活动窗口，hasFocus() 恒为 false，
    // 但焦点环已按 m_keyboardFocus 绘出（截图可核对）。
    return m_keyboardFocus && m_focus >= 0 && m_focus < list.size()
           && list[m_focus].action == Action::More;
}

QString ControlBar::layoutDump() const
{
    QStringList hidden;
    for (int id : hiddenActionIds()) {
        hidden << QString::number(id);
    }
    const QRect more = moreButtonRect();
    // 可见条目落点（枚举序 : x,y,w,h），供 #6 底栏按钮落位与点击区取证。
    QStringList itemParts;
    for (const Item &it : items()) {
        itemParts << QStringLiteral("%1:%2,%3,%4,%5")
                         .arg(static_cast<int>(it.action))
                         .arg(it.rect.x()).arg(it.rect.y())
                         .arg(it.rect.width()).arg(it.rect.height());
    }
    return QStringLiteral("style=%1 tier=%2 avail=%3 width=%4 track=%5 hidden=[%6] more=%7,%8,%9,%10 kbd=%11 focus=%12 savePending=%13 items=[%14]")
        .arg(styleKey(m_style))
        .arg(tierLevel())
        .arg(m_availableWidth)
        .arg(width())
        .arg(m_trackWidth)
        .arg(hidden.join(u','))
        .arg(more.x())
        .arg(more.y())
        .arg(more.width())
        .arg(more.height())
        .arg(m_keyboardFocus ? 1 : 0)
        .arg(m_focus)
        .arg(m_savePending ? 1 : 0)
        .arg(itemParts.join(u'|'));
}

QRect ControlBar::progressRect() const
{
    return sliderRect();
}

QRect ControlBar::sliderRect() const
{
    const QVector<Item> list = items();
    for (const Item &it : list) {
        if (it.action == Action::PageSlider) {
            return it.rect;
        }
    }
    return QRect();
}

int ControlBar::hitIndex(const QPoint &pos) const
{
    const QVector<Item> list = items();
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].action != Action::Separator && list[i].rect.contains(pos)) {
            return i;
        }
    }
    return -1;
}

} // namespace Chrome
