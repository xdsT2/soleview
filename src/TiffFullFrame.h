#pragma once

#include <QImage>
#include <atomic>

namespace TiffFullFrame {

// 仅供通过尺寸、物理内存和在飞预算检查的整图解码任务使用。保持原始 RGB
// 和 ICC，色彩转换仍由 DisplayFrame 负责。格式不支持、取消或读取失败返回空图。
QImage read(const QString &path, QSize expectedSize, const std::atomic_bool &cancel);

} // namespace TiffFullFrame
