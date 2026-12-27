#pragma once

// 全部使用 Qt 逻辑像素。导航栏的尺寸与绘制见 SettingsNavigation.h。
namespace SettingsMetrics {

inline constexpr int kDlgW = 1068;
inline constexpr int kDlgH = 784;
inline constexpr int kDlgMinW = 900;
inline constexpr int kDlgMinH = 660;

// 设置窗顶部和页脚
inline constexpr int kTopBarH = 50;
inline constexpr int kBrandH = 46;
inline constexpr int kFooterH = 46;
inline constexpr int kComboH = 28;
inline constexpr int kRowMinH = 44;
inline constexpr int kRowPadX = 11;
inline constexpr int kRowPadY = 9;
inline constexpr int kGroupTop = 16;
inline constexpr int kPageFirstGap = 18;
inline constexpr int kPageGroupGap = 18;
inline constexpr int kPageRowH = 44;
inline constexpr int kPageCtlW = 190;

// 内容列与普通控件
inline constexpr int kGenContentMaxW = 660;
inline constexpr int kGenColumnPadX = 26;
inline constexpr int kGenCompactPadX = 24;
inline constexpr int kGenPaneTop = 0;
inline constexpr int kGenPaneBottom = 28;
inline constexpr int kGenFirstGap = 18;
inline constexpr int kGenGroupGap = 18;
inline constexpr int kGenRowH = 44;
inline constexpr int kGenRowPadX = 14;
inline constexpr int kGenTextGap = 16;
inline constexpr int kGenCtrlH = 28;

// 紧凑窗口
inline constexpr int kGenCompactGroupGap = 12;
inline constexpr int kGenCompactRowH = 38;
inline constexpr int kGenCompactFirstGap = 12;
inline constexpr int kGenCompactPaneTop = 0;
inline constexpr int kGenCompactThreshold = 920;

} // namespace SettingsMetrics
