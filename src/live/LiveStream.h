#pragma once

#include <QString>

namespace LivePhoto { struct Info; }

namespace LiveStream {
// 共享内存传 RGB32。stdin 接收 next 或从零开始的帧序号，
// stdout 每次返回 FRAME 宽 高 序号 总帧数 帧率、END 或 ERROR。
// 搭配 --probe-only，旧版组件即使不认识该变量也不会打开独立窗口。
inline constexpr char keyEnv[] = "SOLEVIEW_LIVE_INLINE_KEY";
inline constexpr qint64 maxPixels = 4096LL * 4096;
int run(const LivePhoto::Info &info, const QString &key);
}
