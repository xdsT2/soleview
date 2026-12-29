#pragma once

#include "PrintLayout.h"

#include <QPrinter>

class QImage;

// 打印渲染管线（X-1 / #13）：打印预览与真实打印唯一入口。
// 布局全部由 PrintLayout 算好，这里只做「mm → 设备像素」映射与绘制，
// 不允许任何一侧再写第二套布局/绘制算法。
namespace PrintRender {

// 从打印机当前页面设置组装布局输入：
//   - 纸张尺寸取 printer.pageLayout()（纵向口径）
//   - 方向取 printer 当前方向
//   - 硬边距取 paperRect(MM) 与 pageRect(MM) 之差（PDF 允许为 0）
PrintLayout::Input makeInput(const QPrinter &printer, const QSize &imagePixels,
                             double dpiX, double dpiY,
                             const PrintLayout::MarginsMm &userMargins,
                             PrintLayout::Mode mode);

// 把 PrintLayout 的结果画到 QPrinter 上。内容等比、不旋转；1:1 越界时按
// 可打印区裁切（不缩小）。打印机拒绝绘制、输出失败或布局为空时返回 false。
bool paintPrintPage(QPrinter &printer, const QImage &image,
                    const PrintLayout::Result &layout);

// 只对确认输出的副本转灰度。预览仍直接调用 paintPrintPage。
bool paintOutputPage(QPrinter &printer, const QImage &image,
                     const PrintLayout::Result &layout, bool grayscale);

} // namespace PrintRender
