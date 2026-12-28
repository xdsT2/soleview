#pragma once

#include <QtGlobal>

// 所有尺寸均为 Qt 逻辑像素。样式切换和跨屏时由 Qt 负责像素缩放。
namespace Chrome::DockMetrics {

inline constexpr int kIslandH = 44;
inline constexpr qreal kIslandRadius = 14.0;
inline constexpr qreal kCapsuleRadius = kIslandH / 2.0;   // Capsule：两端全圆（22px）
inline constexpr int kIslandPadX = 10;      // 左右端内边距（垂直内边距 7 = 44-30 除以 2）
inline constexpr int kIslandBtn = 30;       // 按钮底板与点击区（含锁定）
inline constexpr int kIslandNavBtn = 30;    // 上一张/下一张
inline constexpr int kIslandY = (kIslandH - kIslandBtn) / 2;
inline constexpr int kIslandInnerGap = 3;
inline constexpr int kIslandGroupGap = 3;
inline constexpr int kIslandTrackWide = 120;      // Floating 定稿滑条宽 120
// #124 第二套「长胶囊」三档滑条（对齐 20261216 定稿原型）：宽 248 / 中 164 / 窄 108，
// 均使用 24px 凹槽长胶囊轨道 + 18px 白色圆球，不再画蓝色进度填充。
inline constexpr int kCapsuleTrackWide = 248;
inline constexpr int kCapsuleTrackMedium = 164;
inline constexpr int kCapsuleTrackNarrow = 108;
inline constexpr int kCapsuleTrackMin = 48;       // 极端窄窗兜底下限
inline constexpr qreal kCapsuleTrackHeight = 24.0;
inline constexpr qreal kCapsuleThumbRadius = 9.0;
inline constexpr qreal kCapsuleActiveThumbRadius = 10.0;
inline constexpr int kEdgeTrackMax = 320;         // Edge 滑条上限：最大化窗口时两侧留白，不拉到边
inline constexpr int kZoomCapsuleW = 52;   // 缩放胶囊：点击在 100% / 适合窗口 间切换
inline constexpr int kZoomCapsuleH = 30;   // 与按钮同高，8px 圆角（不再是全圆胶囊）
inline constexpr int kCompactTrack = 72;
inline constexpr int kProgressPadX = 7;     // 进度区左右呼吸位（定稿无内嵌底）

} // namespace Chrome::DockMetrics
