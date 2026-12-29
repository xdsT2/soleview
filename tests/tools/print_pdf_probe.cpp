// X-1 / #13：PDF 几何验收耗材生成器。
// 只用 QPrinter::PdfFormat 落临时 PDF，不接实体打印机、不弹 GUI。
// 同时写 expected.txt，供 verify_print_pdf.py 解析 MediaBox / cm 矩阵核对。
#include "PrintLayout.h"
#include "PrintRender.h"

#include <QColor>
#include <QFile>
#include <QFont>
#include <QGuiApplication>
#include <QImage>
#include <QPageLayout>
#include <QPageSize>
#include <QPrinter>
#include <QTextStream>
#include <QTemporaryDir>

#include <cmath>

namespace {

struct Case {
    const char *name;
    QSize pixels;
    double dpi;
    PrintLayout::Orientation orientation;
    PrintLayout::Mode mode;
    QSizeF paperMm;
    PrintLayout::MarginsMm margins;
    QImage image;
    QMarginsF deviceMargins{};
};

// 模拟「预览 paintRequested」路径：显式 compute + paintPrintPage。
PrintLayout::Result previewPath(QPrinter &printer, const QImage &image,
                                const Case &c)
{
    const PrintLayout::Input in = PrintRender::makeInput(
        printer, image.size(), c.dpi, c.dpi, c.margins, c.mode);
    const PrintLayout::Result layout = PrintLayout::compute(in);
    if (!PrintRender::paintPrintPage(printer, image, layout))
        return {};
    return layout;
}

// 与 PrintWorkflow 确认设备之后的输出路径一致。
PrintLayout::Result directPath(QPrinter &printer, const QImage &image,
                               const Case &c)
{
    const auto layout = PrintLayout::compute(PrintRender::makeInput(
        printer, image.size(), c.dpi, c.dpi, c.margins, c.mode));
    if (!PrintRender::paintOutputPage(printer, image, layout, false))
        return {};
    return layout;
}

void makePrinter(QPrinter &printer, const QString &path, const QSizeF &paperMm,
                 PrintLayout::Orientation orientation)
{
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    printer.setPageSize(QPageSize(paperMm, QPageSize::Millimeter, QString(),
                                  QPageSize::ExactMatch));
    printer.setPageOrientation(orientation == PrintLayout::Orientation::Landscape
                                   ? QPageLayout::Landscape
                                   : QPageLayout::Portrait);
    // PDF 允许 0 边距：可打印区 = 整张纸。
    printer.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Millimeter);
}

} // namespace

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QTemporaryDir temporary(QCoreApplication::applicationDirPath() + "/print-test-XXXXXX");
    if (argc < 2 && !temporary.isValid()) {
        return 2;
    }
    const QString outDir = argc < 2 ? temporary.path() : QCoreApplication::arguments().at(1);

    // 同一彩色样本分别走预览、灰度和彩色输出。可传入一张真实测试照片。
    QImage sample;
    if (argc > 2) {
        if (!sample.load(QCoreApplication::arguments().at(2))) return 5;
    } else {
        sample = QImage(180, 120, QImage::Format_ARGB32_Premultiplied);
        sample.fill(Qt::transparent);
        for (int y = 10; y < 110; ++y)
            for (int x = 10; x < 170; ++x)
                sample.setPixelColor(x, y, x < 90 ? Qt::red : Qt::blue);
    }
    const auto original = sample.copy();
    for (const auto &name : {QStringLiteral("preview-color"), QStringLiteral("output-gray"),
                             QStringLiteral("output-color")}) {
        QPrinter printer(QPrinter::HighResolution);
        makePrinter(printer, outDir + "/" + name + ".pdf", PrintLayout::a4Mm(),
                    PrintLayout::Orientation::Landscape);
        const auto layout = PrintLayout::compute(PrintRender::makeInput(
            printer, sample.size(), 96, 96, {10, 10, 10, 10}, PrintLayout::Mode::FitPage));
        const bool ok = name == "preview-color"
            ? PrintRender::paintPrintPage(printer, sample, layout)
            : PrintRender::paintOutputPage(printer, sample, layout, name == "output-gray");
        if (!ok || original != sample)
            return 6;
    }

    QImage portrait(1200, 1800, QImage::Format_RGB32);
    portrait.fill(QColor(0x30, 0x90, 0xd0));
    QImage landscape(1800, 1200, QImage::Format_RGB32);
    landscape.fill(QColor(0xd0, 0x70, 0x30));
    QImage actual(3000, 2000, QImage::Format_RGB32);
    actual.fill(QColor(0x40, 0xb0, 0x70));
    QImage marginImg(1200, 1800, QImage::Format_RGB32);
    marginImg.fill(QColor(0x80, 0x50, 0xc0));
    QImage clipped(6000, 4000, QImage::Format_RGB32);
    clipped.fill(QColor(0xc0, 0x40, 0x50));

    const Case cases[] = {
        {"portrait", QSize(1200, 1800), 300.0, PrintLayout::Orientation::Portrait,
         PrintLayout::Mode::FitPage, PrintLayout::a4Mm(), {}, portrait},
        {"landscape", QSize(1800, 1200), 300.0, PrintLayout::Orientation::Landscape,
         PrintLayout::Mode::FitPage, PrintLayout::a4Mm(), {}, landscape},
        {"actual300", QSize(3000, 2000), 300.0, PrintLayout::Orientation::Landscape,
         PrintLayout::Mode::ActualSize, PrintLayout::a4Mm(), {}, actual},
        {"margins", QSize(1200, 1800), 300.0, PrintLayout::Orientation::Portrait,
         PrintLayout::Mode::FitPage, PrintLayout::a4Mm(),
         {10.0, 12.0, 14.0, 16.0}, marginImg},
        // 用 PDF 的设备页边距模拟打印机非零原点。右侧用户边距比设备要求更大。
        {"deviceMargins", QSize(1200, 1800), 300.0, PrintLayout::Orientation::Portrait,
         PrintLayout::Mode::FitPage, PrintLayout::a4Mm(),
         {0.0, 0.0, 12.0, 0.0}, marginImg, {7.0, 9.0, 8.0, 12.0}},
        {"clipped", QSize(6000, 4000), 300.0, PrintLayout::Orientation::Landscape,
         PrintLayout::Mode::ActualSize, PrintLayout::a4Mm(),
         {10.0, 10.0, 10.0, 10.0}, clipped},
    };

    QFile expected(outDir + QStringLiteral("/expected.txt"));
    if (!expected.open(QIODevice::WriteOnly | QIODevice::Text)) {
        return 3;
    }
    QTextStream ts(&expected);

    for (const Case &c : cases) {
        const QString path = outDir + QStringLiteral("/") + QString::fromLatin1(c.name)
                             + QStringLiteral(".pdf");
        QPrinter printer(QPrinter::HighResolution);
        makePrinter(printer, path, c.paperMm, c.orientation);
        if (!c.deviceMargins.isNull()
            && !printer.setPageMargins(c.deviceMargins, QPageLayout::Millimeter))
            return 4;
        const PrintLayout::Result r = previewPath(printer, c.image, c);
        if (r.imageRectMm.isEmpty()) return 7;
        // name|paperW|paperH|imgX|imgY|imgW|imgH|printL|printT|printR|printB|clipped
        ts << c.name << '|'
           << r.paperRectMm.width() << '|' << r.paperRectMm.height() << '|'
           << r.imageRectMm.left() << '|' << r.imageRectMm.top() << '|'
           << r.imageRectMm.width() << '|' << r.imageRectMm.height() << '|'
           << r.printableRectMm.left() << '|' << r.printableRectMm.top() << '|'
           << r.printableRectMm.right() << '|' << r.printableRectMm.bottom() << '|'
           << (r.clipped ? 1 : 0) << '\n';
    }

    // 预览触发打印 vs 直接打印：同一组输入，两条入口，几何应完全一致。
    {
        const Case c = {"same", QSize(3000, 2000), 300.0,
                        PrintLayout::Orientation::Landscape,
                        PrintLayout::Mode::ActualSize, PrintLayout::a4Mm(),
                        {5.0, 5.0, 5.0, 5.0}, actual};
        QPrinter p1(QPrinter::HighResolution);
        makePrinter(p1, outDir + QStringLiteral("/preview-path.pdf"),
                    c.paperMm, c.orientation);
        const PrintLayout::Result r1 = previewPath(p1, c.image, c);
        QPrinter p2(QPrinter::HighResolution);
        makePrinter(p2, outDir + QStringLiteral("/direct-path.pdf"),
                    c.paperMm, c.orientation);
        const PrintLayout::Result r2 = directPath(p2, c.image, c);
        if (r1.imageRectMm.isEmpty() || r1.imageRectMm != r2.imageRectMm
            || r1.clipRectMm != r2.clipRectMm)
            return 8;
        ts << "same|"
           << r1.imageRectMm.left() << '|' << r1.imageRectMm.top() << '|'
           << r1.imageRectMm.width() << '|' << r1.imageRectMm.height() << '|'
           << r2.imageRectMm.left() << '|' << r2.imageRectMm.top() << '|'
           << r2.imageRectMm.width() << '|' << r2.imageRectMm.height() << '\n';
    }
    expected.flush();
    return 0;
}
