#pragma once

#include "PrintLayout.h"
#include "PrintSettings.h"

class QImage;
class QWidget;

namespace PrintWorkflow {

// Ctrl+P 和预览页的“打印”使用同一套设备选择、确认、绘制和记忆规则。
QString run(QWidget *parent, const QImage &image, double dpiX, double dpiY, bool gray,
            PrintLayout::MarginsMm margins = {},
            PrintLayout::Mode mode = PrintLayout::Mode::FitPage,
            const QPrinter *preview = nullptr, bool alreadyClipped = false,
            const PrintSettings::Device &shown = {});

} // namespace PrintWorkflow
