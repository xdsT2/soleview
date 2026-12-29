#include "PrintWorkflow.h"

#include "Config.h"
#include "PrintRender.h"

#include <QCoreApplication>
#include <QMessageBox>
#include <QPrintDialog>

namespace PrintWorkflow {

QString run(QWidget *parent, const QImage &image, double dpiX, double dpiY, bool gray,
            PrintLayout::MarginsMm margins, PrintLayout::Mode mode,
            const QPrinter *preview, bool alreadyClipped, const PrintSettings::Device &shown)
{
    auto &settings = Config::instance().settings();
    QPrinter out(QPrinter::HighResolution);
    const auto device = PrintSettings::prepare(out, settings);
    const auto title = QCoreApplication::translate("MainWindow", "打印");
    if (device.name.isEmpty()) {
        QMessageBox::information(parent, title, QCoreApplication::translate(
            "PrintWorkflow", "没有可用的打印机。请检查设备连接或安装虚拟打印机。"));
        return {};
    }
    if (device.fallback && (!shown.fallback || shown.name != device.name)) {
        QMessageBox::information(parent, title, QCoreApplication::translate(
            "PrintWorkflow", "上次使用的打印机不可用，已切换到“%1”。").arg(device.name));
    }
    if (preview)
        out.setPageLayout(preview->pageLayout());

    // 原生窗口确认的纸型、方向和设备优先，取消或后续确认失败均不写偏好。
    QPrintDialog dialog(&out, parent);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    const auto layout = PrintLayout::compute(
        PrintRender::makeInput(out, image.size(), dpiX, dpiY, margins, mode));
    if (layout.printableRectMm.isEmpty()) {
        QMessageBox::warning(parent, title, QCoreApplication::translate(
            "PrintPreviewDialog", "请减小页边距或换用更大的纸张。"));
        return {};
    }
    if (layout.clipped && !alreadyClipped
        && QMessageBox::question(parent, title, QCoreApplication::translate(
            "PrintPreviewDialog", "新的打印设置会裁切图片。仍要打印吗？"),
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return {};

    if (!PrintRender::paintOutputPage(out, image, layout, gray)) {
        QMessageBox::warning(parent, title, QCoreApplication::translate(
            "MainWindow", "打印失败，请检查打印机或输出位置。"));
        return {};
    }
    PrintSettings::remember(settings, out.printerName(), gray);
    return out.printerName();
}

} // namespace PrintWorkflow
