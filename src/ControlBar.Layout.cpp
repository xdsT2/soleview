#include "ControlBar.h"

#include "Chrome.h"
#include "ControlBarMetrics.h"
#include "DockLayout.h"

namespace Chrome {
using namespace DockMetrics;

// 档位阈值按「该档整条岛的自然宽度 + 左右各 24px 呼吸位」定，
// 这样不会出现「岛比可用宽度还宽」的挤出，也不会过早收掉低频项。
// 宽档沿用 596 定稿；中档收到页码与锁定；窄档只留上一张/下一张/更多。
// 阈值由控件与本地化文案的真实宽度算出，不是浏览器原型里的 650/383 固定值。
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
    const int wideThreshold = naturalWidthFor(Tier::Wide, baseTrack) + 2 * kTierBreath;
    const int mediumThreshold = naturalWidthFor(Tier::Medium, mediumTrack) + 2 * kTierBreath;
    // 回到更宽档要多 6 逻辑 px：阈值附近拖宽/拖窄不会来回跳档。
    if (availableWidth >= wideThreshold + (m_tier == Tier::Wide ? 0 : kTierHysteresis)) {
        return Tier::Wide;
    }
    if (availableWidth >= mediumThreshold + (m_tier == Tier::Medium ? 0 : kTierHysteresis)) {
        return Tier::Medium;
    }
    return Tier::Narrow;
}

int ControlBar::naturalWidthFor(Tier t, int trackWidth) const
{
    if (!m_layoutKeys.isEmpty() && t != Tier::Narrow) {
        return customNaturalWidth(t, trackWidth);
    }
    const QVector<Item> list = itemsFor(t, trackWidth);
    if (list.isEmpty()) {
        return 0;
    }
    // 自然宽度只量内容左对齐排到末项右缘的宽度，不含 Edge 整组居中偏移
    // （m_groupOffset 是展示期的水平居中量，不能进档位阈值；否则上一档残留的
    // 居中偏移会把下一档阈值撑大，窄窗回落到中档时被误判成窄档）。
    return list.last().rect.right() + 1 + kIslandPadX - m_groupOffset;
}

void ControlBar::setAvailableWidth(int width)
{
    const int w = qMax(160, width);
    if (m_tierResolved && w == m_availableWidth) {
        return;
    }
    m_availableWidth = w;
    m_tierResolved = true;
    const Tier want = resolveTier(w);
    const bool changed = want != m_tier;
    m_tier = want;
    recomputeWidth();
    if (changed) {
        emit tierChanged(tierLevel());
    }
}

void ControlBar::recomputeWidth()
{
    const bool edge = (m_style == Style::Edge);
    const bool capsule = (m_style == Style::Capsule);
    m_groupOffset = 0;   // 宽度测算先按左端起排，居中偏移在末尾按自然宽反推
    if (m_tier == Tier::Wide) {
        if (edge) {
            // 操作区自然宽（不含滑条）；滑条在剩余宽度内取 [下限, 上限]，
            // 最大化窗口时被上限卡住，两侧留白而不是拉伸到边。
            const int fixed = naturalWidthFor(Tier::Wide, 0);
            m_trackWidth = qBound(kIslandTrackWide, m_availableWidth - fixed, kEdgeTrackMax);
        } else if (capsule) {
            // #124 原型：宽档固定 248px；只有可用宽不足时才收缩（下限 48）。
            m_trackWidth = kCapsuleTrackWide;
        } else {
            m_trackWidth = kIslandTrackWide;
        }
    } else if (capsule) {
        // #124：中档 164 / 窄档 108 都保留凹槽长胶囊滑条。
        m_trackWidth = (m_tier == Tier::Medium) ? kCapsuleTrackMedium
                                                : kCapsuleTrackNarrow;
    } else {
        m_trackWidth = kCompactTrack;
    }
    int width = naturalWidthFor(m_tier, m_trackWidth);
    // 极窄窗：先缩短轨道（下限 48），保住翻页热区与每个按钮的点击面积。
    if (width > m_availableWidth && m_trackWidth > kCapsuleTrackMin) {
        m_trackWidth = qMax(kCapsuleTrackMin, m_trackWidth - (width - m_availableWidth));
        width = naturalWidthFor(m_tier, m_trackWidth);
    }
    m_preferredWidth = width;
    // 悬浮：任何档位都不得宽于可用宽度（宁可两侧留白，也不让岛被窗口裁掉）；
    // 贴边：外壳任何档位都铺满可用宽度，只有内部按钮组 / 滑条随档位变化并整组居中，
    // 背景板不跟着内容宽度塌成小方块。
    const bool fillWidth = edge;
    setFixedWidth(fillWidth ? m_availableWidth : qMin(width, m_availableWidth));
    // Edge：整组（操作区 + 滑条）在满宽条内水平居中；其余样式从左端起排。
    if (fillWidth) {
        const int total = naturalWidthFor(m_tier, m_trackWidth);
        m_groupOffset = qMax(0, (m_availableWidth - total) / 2 - kIslandPadX);
    }
    update();
}

QVector<ControlBar::Item> ControlBar::items() const
{
    return itemsFor(m_tier, m_trackWidth);
}

// 三档共用同一套动作与状态：换档只改「谁在岛上、谁进更多」，不改任何命令语义。
QVector<ControlBar::Item> ControlBar::itemsFor(Tier t, int trackWidth) const
{
    // 自定义布局：走通用排布（默认布局仍走下面的现行分支，逐像素不变）。
    if (!m_layoutKeys.isEmpty()) {
        return customItems(t, trackWidth);
    }
    QVector<Item> out;
    int x = kIslandPadX + m_groupOffset;
    const int y = kIslandY;
    const bool wide = t == Tier::Wide;
    const bool medium = t == Tier::Medium;
    const bool capsule = (m_style == Style::Capsule);
    // 长胶囊三档默认滑条长度（#124）：宽 248 / 中 164 / 窄 108。
    if (capsule && trackWidth <= 0) {
        trackWidth = wide ? kCapsuleTrackWide
                          : (medium ? kCapsuleTrackMedium : kCapsuleTrackNarrow);
    }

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

ControlBar::Action ControlBar::actionForKey(const QString &key)
{
    using namespace DockLayout;
    if (key == QLatin1String(Key::Open))        return Action::Open;
    if (key == QLatin1String(Key::Overview))    return Action::Overview;
    if (key == QLatin1String(Key::List))        return Action::List;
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
    m_hiddenCache.clear();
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
    return m_layoutKeys.isEmpty() ? QStringList() : m_hiddenCache;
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

// 不裁剪的自然宽度：档位阈值按「整排内容」算，避免自定义后窄窗误判宽档。
int ControlBar::customNaturalWidth(Tier, int trackWidth) const
{
    int w = kIslandPadX * 2;
    for (const QString &key : m_layoutKeys) {
        if (key == QLatin1String(DockLayout::Key::Separator)) {
            w += kSepWidth;
        } else if (key == QLatin1String(DockLayout::Key::Pager)) {
            w += 2 * kIslandBtn + 3 * kIslandInnerGap + trackWidth;
        } else if (key == QLatin1String(DockLayout::Key::SaveLossless)) {
            if (m_savePending)
                w += kIslandBtn + kIslandInnerGap;
        } else if (key == QLatin1String(DockLayout::Key::ZoomValue)) {
            w += kZoomCapsuleW + kIslandInnerGap;
        } else {
            w += kIslandBtn + kIslandInnerGap;
        }
    }
    return w;
}

QVector<ControlBar::Item> ControlBar::customItems(Tier t, int trackWidth) const
{
    QVector<Item> out;
    m_hiddenCache.clear();
    QStringList keys = m_layoutKeys;
    if (t == Tier::Narrow) {
        // 先收集折叠项，再排固定骨架，避免分隔线挤掉翻页或锁。
        keys.clear();
        for (const QString &key : m_layoutKeys) {
            if (key == QLatin1String(DockLayout::Key::Separator)
                || key == QLatin1String(DockLayout::Key::Pager)
                || key == QLatin1String(DockLayout::Key::Lock))
                continue;
            if (key == QLatin1String(DockLayout::Key::SaveLossless)) {
                if (m_savePending)
                    keys << key;
            } else {
                m_hiddenCache << key;
            }
        }
        keys << QString::fromLatin1(DockLayout::Key::Pager)
             << QString::fromLatin1(DockLayout::Key::Lock);
    }
    int x = kIslandPadX + m_groupOffset;
    const int y = kIslandY;


    auto place = [&](Action a, const QString &key, int w, int h) {
        out.append(Item{ a, QRect(x, y + (kIslandBtn - h) / 2, w, h), key });
        x += w;
    };
    auto gap = [&]() {
        if (!out.isEmpty() && out.last().action != Action::Separator)
            x += kIslandInnerGap;
    };

    for (const QString &key : keys) {
        if (key == QLatin1String(DockLayout::Key::Separator)) {
            // 首尾与连续多余的分隔线不画（数据层已去掉，这里再兜一次）。
            if (out.isEmpty() || out.last().action == Action::Separator)
                continue;

            place(Action::Separator, QString(), kSepWidth, kIslandBtn);
            continue;
        }

        if (key == QLatin1String(DockLayout::Key::Pager)) {
            if (!m_hiddenCache.isEmpty()) {
                gap();
                place(Action::More, QString(), kIslandBtn, kIslandBtn);
            }
            gap();
            place(Action::Prev, QString(), kIslandBtn, kIslandBtn);
            x += kIslandInnerGap;
            place(Action::Next, QString(), kIslandBtn, kIslandBtn);
            x += kIslandInnerGap;
            place(Action::PageSlider, QString(), trackWidth, kIslandBtn);
            continue;
        }

        const Action a = actionForKey(key);
        if (a == Action::SaveLossless && !m_savePending)
            continue;   // 条件动作：没有待保存变更时不占位

        const int w = (a == Action::ZoomValue) ? kZoomCapsuleW : kIslandBtn;
        gap();
        place(a, key, w, kIslandBtn);
    }

    // 末尾分隔线不该出现（锁固定末端时数据层已保证）。
    while (!out.isEmpty() && out.last().action == Action::Separator)
        out.removeLast();
    return out;
}

QVector<int> ControlBar::hiddenActionIds() const
{
    QVector<int> out;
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
        if (list[i].rect.contains(pos)) {
            return i;
        }
    }
    return -1;
}

} // namespace Chrome
