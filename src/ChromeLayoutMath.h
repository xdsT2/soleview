#pragma once

// #86 / #97：底栏显隐相关浮层的**唯一判定口径**。
//
// 历史上 applyChromeLayout()/relocateBrowser()/updateStatusBottomInset() 三处各自
// 读不同的显隐状态（相位 m_dockPhase / 目标态 m_dockVisible / 实际 isVisible()），
// 在 setDockVisible() 触发瞬间相位还没更新，导致胶片栏锚点与底栏方向相反、
// 鸟瞰图被底栏压住一拍。这里把几何计算收敛成纯函数，三处共用同一份公式，
// 也便于无窗口单测。

#include <QtGlobal>

namespace ChromeLayoutMath {

// #115 主界面 Apple HIG 融合布局常量（对齐 20261216 定稿原型）。
inline constexpr int kTopBarHeight = 38;        // 顶栏统一高度
inline constexpr int kDockHeight = 44;          // 底栏三形态统一高度
inline constexpr int kDockBottomFloating = 25;  // Floating / Capsule 距窗口底边 25px
inline constexpr int kDockBottomEdge = 0;       // Edge 贴紧最底边
inline constexpr int kStatusBottomFloating = 5; // 悬浮 / 长胶囊可见时底角文字距底 5px
inline constexpr int kStatusBottomEdge = 50;    // 贴底工具条可见时底角文字距底 50px
inline constexpr int kStatusBottomHidden = 8;   // 底栏收起时底角文字距底 8px
inline constexpr int kTopRevealZone = 54;       // 顶栏边缘热区高度
// 显隐只改变顶栏本身。页签、复制与关闭按钮始终位于热区下方。
inline constexpr int kPanelTop = kTopBarHeight + 14;
inline constexpr int kBottomRevealZone = 84;    // 底栏边缘热区高度
inline constexpr int kTopNarrowBreakpoint = 540; // 窄档：折叠顶栏文字、窗控收窄
inline constexpr int kTopMediumBreakpoint = 780; // 中档参考断点（原型 max-width）

// 底栏距窗口底边的像素（Edge = 0，Floating / Capsule = 25）。
inline int dockBottomOffset(bool dockEdge)
{
    return dockEdge ? kDockBottomEdge : kDockBottomFloating;
}

// 底栏控件顶边 y（窗口/内容坐标）。MainWindow 可用它替代硬编码 -61。
inline int dockTopY(int contentY, int contentH, int dockHeight, bool dockEdge)
{
    return contentY + contentH - dockHeight - dockBottomOffset(dockEdge);
}

// 底角元信息距窗口底边的像素（错层规则唯一真源）。
inline int statusBottomGap(bool dockVisible, bool dockEdge)
{
    if (!dockVisible) {
        return kStatusBottomHidden;
    }
    return dockEdge ? kStatusBottomEdge : kStatusBottomFloating;
}

// 全景与实况共用的下沿。即使底栏淡出也预留原位，鼠标靠近时入口不会跳走。
inline int mediaBottom(int dockTop, int filmstripHeight, int animationHeight)
{
    int bottom = dockTop - 8;
    if (animationHeight > 0)
        bottom -= animationHeight + 8;
    if (filmstripHeight > 0)
        bottom -= filmstripHeight + 8;
    return bottom;
}

// 胶片栏下缘锚点（窗口坐标）：
//   底栏可见时避让胶囊 8px；底栏收起时距内容区下缘 16px；
//   GIF 播放栏可见时优先贴播放栏上缘 8px（不破坏叠加场景）。
inline int filmstripBottom(bool dockVisible, int controlY,
                           bool playBarVisible, int playBarY,
                           int contentY, int contentH)
{
    int bottom = dockVisible && controlY >= 0 ? controlY - 8 : contentY + contentH - 16;
    if (playBarVisible) {
        bottom = playBarY - 8;
    }
    return bottom;
}

// 鸟瞰图底部留白：默认 32px；底栏可见且（窄窗 <920 或贴边）时避让底栏；
// 播放栏（<760）与胶片栏可见时再取较大值叠加。
// dockVisible 必须传**实际可见态**（m_control->isVisible()）：setDockVisible()
// 先 show() 再回调本函数，此刻相位仍是旧值，读相位会漏掉「刚显示」那一拍（#97）。
inline int minimapBottomInset(bool dockVisible, bool dockEdge, int width,
                              int controlY, int height,
                              bool playBarVisible, int playBarY,
                              bool browserVisible, int browserY)
{
    int inset = 32;
    if (dockVisible && (width < 920 || dockEdge)) {
        inset = qMax(inset, height - controlY + 10);
    }
    if (playBarVisible && width < 760) {
        inset = qMax(inset, height - playBarY + 10);
    }
    if (browserVisible) {
        inset = qMax(inset, height - browserY + 10);
    }
    return inset;
}

} // namespace ChromeLayoutMath
