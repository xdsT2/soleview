#include "PrintRender.h"

#include <QImage>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QRectF>

namespace PrintRender {

PrintLayout::Input makeInput(const QPrinter &printer, const QSize &imagePixels,
                             double dpiX, double dpiY,
                             const PrintLayout::MarginsMm &userMargins,
                             PrintLayout::Mode mode)
{
    PrintLayout::Input in;
    in.imagePixels = imagePixels;
    in.dpiX = dpiX;
    in.dpiY = dpiY;
    in.margins = userMargins;
    in.mode = mode;

    // pageLayout().pageSize() 始终是纵向口径的纸型，方向单独存。
    const QSizeF sizeMm = printer.pageLayout().pageSize().size(QPageSize::Millimeter);
    in.paperSizeMm = sizeMm;
    in.orientation = printer.pageLayout().orientation() == QPageLayout::Landscape
                         ? PrintLayout::Orientation::Landscape
                         : PrintLayout::Orientation::Portrait;

    // 打印机物理不可打印区：整纸 rect 与可打印 rect 的差。PDF 两者相同 → 全 0。
    const QRectF paper = printer.paperRect(QPrinter::Millimeter);
    const QRectF printable = printer.pageRect(QPrinter::Millimeter);
    in.hardMargins.left = qMax(0.0, printable.left() - paper.left());
    in.hardMargins.top = qMax(0.0, printable.top() - paper.top());
    in.hardMargins.right = qMax(0.0, paper.right() - printable.right());
    in.hardMargins.bottom = qMax(0.0, paper.bottom() - printable.bottom());
    return in;
}

bool paintPrintPage(QPrinter &printer, const QImage &image,
                    const PrintLayout::Result &layout)
{
    const QRect paperDev = printer.paperRect(QPrinter::DevicePixel).toAlignedRect();
    if (image.isNull() || paperDev.isEmpty() || layout.paperRectMm.isEmpty()
        || layout.imageRectMm.isEmpty() || layout.clipRectMm.isEmpty()) {
        return false;
    }

    // 纸张布局以整纸左上角为原点，QPrinter 的默认绘制原点却已在可打印区。
    // 只平移一次，避免打印驱动的硬边距再叠加到已经计算好的留白上。
    const QPointF origin = printer.fullPage() ? QPointF()
        : printer.pageRect(QPrinter::DevicePixel).topLeft();
    QPainter painter(&printer);
    if (!painter.isActive()) {
        return false;
    }
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.translate(-origin);

    const double sx = double(paperDev.width()) / layout.paperRectMm.width();
    const double sy = double(paperDev.height()) / layout.paperRectMm.height();
    const auto toDevice = [&](const QRectF &mm) -> QRectF {
        return QRectF(paperDev.left() + mm.left() * sx,
                      paperDev.top() + mm.top() * sy,
                      mm.width() * sx,
                      mm.height() * sy);
    };

    painter.save();
    painter.setClipRect(toDevice(layout.clipRectMm), Qt::ReplaceClip);
    painter.drawImage(toDevice(layout.imageRectMm), image);
    painter.restore();
    return painter.end() && printer.printerState() != QPrinter::Error
           && printer.printerState() != QPrinter::Aborted;
}

bool paintOutputPage(QPrinter &printer, const QImage &image,
                     const PrintLayout::Result &layout, bool grayscale)
{
    if (!grayscale)
        return paintPrintPage(printer, image, layout);
    // 带透明度的图片不能直接转 Grayscale8，否则透明区域的底色会变黑。
    if (!image.hasAlphaChannel())
        return paintPrintPage(printer, image.convertToFormat(QImage::Format_Grayscale8), layout);
    QImage gray = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (gray.isNull() || !gray.bits())
        return false;
    for (int y = 0; y < gray.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(gray.scanLine(y));
        for (int x = 0; x < gray.width(); ++x) {
            const int level = qGray(line[x]);
            line[x] = qRgba(level, level, level, qAlpha(line[x]));
        }
    }
    return paintPrintPage(printer, gray, layout);
}

} // namespace PrintRender
