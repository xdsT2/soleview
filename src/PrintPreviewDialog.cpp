#include "PrintPreviewDialog.h"

#include "AppIcon.h"
#include "Config.h"
#include "PillToggle.h"
#include "PopupComboBox.h"
#include "PrintRender.h"
#include "PrintWorkflow.h"

#include <QDoubleSpinBox>
#include <QGraphicsView>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPageSize>
#include <QPrintPreviewWidget>
#include <QPrinterInfo>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSizeGrip>
#include <QVBoxLayout>

namespace {

QString printStyle()
{
    return UiShell::DialogShell::shellQss() + UiStyle::resolveQss(QStringLiteral(R"(
QLabel, QComboBox, QDoubleSpinBox, QDoubleSpinBox QLineEdit {
    font-family: "Segoe UI", "Microsoft YaHei UI", Arial; font-size: 13px; }
QLabel { color: @GenText@; background: transparent; }
QLabel#dlgTitle { font-size: 14px; font-weight: 600; color: @GenText@; }
QLabel#previewCaption { color: @GenDesc@; }
QLabel#previewHeading { font-size: 14px; font-weight: 600; }
QLabel#previewPrinted { font-size: 21px; font-weight: 600; }
QLabel#previewWarning { color: %1; }
QFrame#previewCanvas { background: @GenNavBg@; border-radius: 10px; border: 1px solid @GenCardLine@; }
QFrame#previewSection { background: @GenCardBg@; border-radius: 10px; border: 1px solid @GenCardLine@; }
QWidget#printCtrl QComboBox, QFrame#previewStepper {
    background: @GenCtrlBg@; color: @GenText@; border: 1px solid @GenCtrlLine@;
    border-radius: 6px; min-height: 30px; }
QWidget#printCtrl QComboBox::down-arrow { image: none; width: 0; height: 0; }
QWidget#printCtrl QComboBox:hover { background: @GenHover@; }
QWidget#printCtrl QComboBox:focus { border-color: @GenAccent@; }
QFrame#previewStepper QDoubleSpinBox {
    min-height: 24px; border: 1px solid transparent; border-radius: 4px;
    color: @GenText@; background: transparent; font-size: 14px; padding: 0; }
QFrame#previewStepper QDoubleSpinBox:focus { border-color: @GenAccent@; }
QFrame#previewStepper QDoubleSpinBox QLineEdit {
    border: none; background: transparent; padding: 0; font-size: 14px; }
QFrame#previewStepper QPushButton { padding: 0; }
QPushButton[printTool="true"] { min-height: 24px; padding: 0 6px; background: transparent;
    border: 1px solid transparent; color: @GenText@; border-radius: 6px; }
QPushButton[printTool="true"]:hover { background: @GenHover@; }
QPushButton[printTool="true"]:pressed { background: @GenPressed@; }
QPushButton[printTool="true"]:focus { border-color: @GenAccent@; }
QPushButton#previewReset { color: %4; }
QPushButton#btnPrimary { color: %2; background: @GenNavSel@; border-color: @GenNavSel@; min-width: 78px; }
QPushButton#btnPrimary:hover { background: %3; border-color: %3; }
QPushButton#btnPrimary:pressed { background: %5; border-color: %5; }
QPushButton#btnPrimary:disabled { color: @GenDisabled@; background: @GenCtrlBg@; border-color: @GenCtrlBg@; }
)").arg(UiStyle::fluent::statusWarnColor().name(),
        UiStyle::apple::main::onAccent().name(), UiStyle::fluent::accentColor().darker(111).name(),
        UiStyle::fluent::link(), UiStyle::fluent::accentColor().darker(122).name()));
}

QLabel *label(QWidget *parent, const QString &text, const char *name = "previewCaption")
{
    auto *l = new QLabel(text, parent);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(QString::fromLatin1(name));
    return l;
}

QPushButton *button(QWidget *parent, const char *name, const QString &text,
                    const char *icon = nullptr)
{
    auto *b = new QPushButton(parent);
    b->setObjectName(QString::fromLatin1(name));
    b->setCursor(Qt::PointingHandCursor);
    b->setAutoDefault(false);
    if (icon) {
        b->setIcon(AppIcon::icon(QString::fromLatin1(icon), UiStyle::fluent::textColor()));
        b->setAccessibleName(text);
        b->setToolTip(text);
        b->setFixedSize(30, 28);
    } else {
        b->setText(text);
    }
    return b;
}

QPageLayout::Orientation desiredOrientation(const QImage &image, int choice)
{
    if (choice == 1)
        return QPageLayout::Portrait;
    if (choice == 2)
        return QPageLayout::Landscape;
    return image.width() > image.height() ? QPageLayout::Landscape : QPageLayout::Portrait;
}

QString sizeMm(const QSizeF &size)
{
    auto mm = [](qreal value) {
        const auto s = QString::number(value, 'f', 1);
        return s.endsWith(QLatin1String(".0")) ? s.chopped(2) : s;
    };
    return QStringLiteral("%1 × %2 mm").arg(mm(size.width()), mm(size.height()));
}

} // namespace

PrintPreviewDialog::PrintPreviewDialog(const QImage &image, double dpiX, double dpiY,
                                       QWidget *parent)
    : UiShell::DialogShell(parent), m_image(image), m_dpiX(dpiX), m_dpiY(dpiY)
{
    setWindowTitle(tr("打印预览"));
    m_device = PrintSettings::prepare(m_printer, Config::instance().settings());
    m_printer.setColorMode(QPrinter::Color);
    m_printer.setPageOrientation(desiredOrientation(m_image, 0));
    // 无系统打印机时，Qt 以 PDF 预览。PDF 默认排版留白不是硬边距。
    if (m_printer.outputFormat() == QPrinter::PdfFormat)
        m_printer.setPageMargins(QMarginsF(), QPageLayout::Millimeter);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(1, 1, 1, 1);
    root->setSpacing(0);
    root->addWidget(buildTitleBar());

    auto *body = new QHBoxLayout;
    body->setContentsMargins(18, 16, 18, 16);
    body->setSpacing(16);
    body->addWidget(buildPreview(), 1);
    body->addWidget(buildControls());
    root->addLayout(body, 1);
    root->addWidget(buildFooter());
    setStyleSheet(printStyle());

    // 在控件和按钮完整创建后才允许 Qt 请求绘制。
    connect(m_preview, &QPrintPreviewWidget::paintRequested,
            this, &PrintPreviewDialog::onPaintRequested);
    const auto *display = parent ? parent->screen() : screen();
    const QSize available = display->availableGeometry().size() - QSize(32, 32);
    resize(QSize(940, 690).boundedTo(available));
}

PrintPreviewDialog::~PrintPreviewDialog()
{
    // Qt 要求外部传入的 printer 活到预览控件销毁之后。
    delete m_preview;
}

QWidget *PrintPreviewDialog::buildTitleBar()
{
    auto *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("dlgTitleBar"));
    bar->setFixedHeight(46);
    attachTitleBar(bar);
    auto *row = new QHBoxLayout(bar);
    row->setContentsMargins(18, 0, 12, 0);
    row->setSpacing(10);
    auto *icon = label(bar, {});
    icon->setPixmap(AppIcon::pixmap(QStringLiteral("printer"), 18, UiStyle::fluent::accentColor()));
    row->addWidget(icon);
    row->addWidget(label(bar, windowTitle(), "dlgTitle"));
    row->addWidget(label(bar, QStringLiteral("%1 × %2 px").arg(m_image.width()).arg(m_image.height())));
    row->addStretch();
    auto *close = button(bar, "closeBtn", tr("关闭"), "x");
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    row->addWidget(close);
    return bar;
}

QWidget *PrintPreviewDialog::buildPreview()
{
    auto *card = new QFrame(this);
    card->setObjectName(QStringLiteral("previewCanvas"));
    card->setMinimumSize(300, 230);
    auto *column = new QVBoxLayout(card);
    column->setContentsMargins(12, 12, 12, 8);
    column->setSpacing(8);

    m_preview = new QPrintPreviewWidget(&m_printer, card);
    m_preview->setObjectName(QStringLiteral("previewSheet"));
    m_preview->setZoomMode(QPrintPreviewWidget::FitInView);
    if (auto *view = m_preview->findChild<QGraphicsView *>()) {
        view->setFrameShape(QFrame::NoFrame);
        view->setBackgroundBrush(UiStyle::color(UiStyle::fluent::navBg()));
        view->setRenderHint(QPainter::SmoothPixmapTransform);
    }
    column->addWidget(m_preview, 1);

    auto *tools = new QHBoxLayout;
    tools->setSpacing(3);
    m_dimensions = label(card, {});
    m_dimensions->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    tools->addWidget(m_dimensions, 1);
    auto *minus = button(card, "previewZoomOut", tr("缩小预览"), "subtract");
    auto *plus = button(card, "previewZoomIn", tr("放大预览"), "add");
    auto *fit = button(card, "previewFit", tr("显示整页"), "fit-window");
    for (auto *b : {minus, plus, fit})
        b->setProperty("printTool", true);
    auto *percent = label(card, {}, "previewZoomPercent");
    percent->setFixedWidth(44);
    percent->setAlignment(Qt::AlignCenter);
    tools->addWidget(minus);
    tools->addWidget(percent);
    tools->addWidget(plus);
    tools->addSpacing(6);
    tools->addWidget(fit);
    column->addLayout(tools);

    auto refreshZoom = [this, percent]() {
        percent->setText(QString::number(qRound(100 * m_preview->zoomFactor())) + QLatin1Char('%'));
    };
    auto zoom = [this, refreshZoom](qreal factor) {
        m_preview->setZoomFactor(qBound(0.05, m_preview->zoomFactor() * factor, 8.0));
        refreshZoom();
    };
    connect(minus, &QPushButton::clicked, this, [zoom]() { zoom(0.8); });
    connect(plus, &QPushButton::clicked, this, [zoom]() { zoom(1.25); });
    connect(fit, &QPushButton::clicked, m_preview, &QPrintPreviewWidget::fitInView);
    connect(m_preview, &QPrintPreviewWidget::previewChanged, this, refreshZoom);
    return card;
}

QWidget *PrintPreviewDialog::buildControls()
{
    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFixedWidth(320);
    auto *panel = new QWidget(scroll->viewport());
    panel->setObjectName(QStringLiteral("printCtrl"));
    auto *stack = new QVBoxLayout(panel);
    stack->setContentsMargins(0, 0, 0, 0);
    stack->setSpacing(10);

    auto section = [stack, panel](const QString &title, QPushButton *action = nullptr) {
        auto *card = new QFrame(panel);
        card->setObjectName(QStringLiteral("previewSection"));
        auto *column = new QVBoxLayout(card);
        column->setContentsMargins(14, 12, 14, 14);
        column->setSpacing(9);
        auto *header = new QHBoxLayout;
        header->addWidget(label(card, title, "previewHeading"), 1);
        if (action)
            header->addWidget(action);
        column->addLayout(header);
        stack->addWidget(card);
        return column;
    };

    auto *reset = button(panel, "previewReset", tr("重置"));
    reset->setProperty("printTool", true);
    connect(reset, &QPushButton::clicked, this, &PrintPreviewDialog::resetPage);
    auto *page = section(tr("页面设置"), reset);
    auto *fields = new QGridLayout;
    fields->setSpacing(9);
    fields->setColumnStretch(1, 1);
    page->addLayout(fields);
    auto field = [fields, panel](int row, const char *name, const QString &caption) {
        auto *box = new PopupComboBox(panel);
        box->setAccessibleName(caption);
        box->setObjectName(QString::fromLatin1(name));
        box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        box->setMinimumWidth(130);
        auto *buddy = label(panel, caption, "previewField");
        buddy->setBuddy(box);
        fields->addWidget(buddy, row, 0);
        fields->addWidget(box, row, 1);
        return box;
    };
    m_paper = field(0, "previewPaper", tr("纸张大小"));
    const QPageSize initial = m_printer.pageLayout().pageSize();
    m_paper->addItem(initial.name(), QVariant::fromValue(initial));
    auto choices = QPrinterInfo(m_printer).supportedPageSizes();
    if (choices.isEmpty()) {
        for (auto id : {QPageSize::A4, QPageSize::A5, QPageSize::A3, QPageSize::Letter, QPageSize::Legal})
            choices.append(QPageSize(id));
    }
    for (const auto &paper : choices) {
        if (paper.isValid() && !paper.isEquivalentTo(initial))
            m_paper->addItem(paper.name(), QVariant::fromValue(paper));
    }
    m_orientation = field(1, "previewOrientation", tr("纸张方向"));
    m_orientation->addItems({tr("自动（按图像）"), tr("纵向"), tr("横向")});
    m_mode = field(2, "previewMode", tr("打印模式"));
    m_mode->addItems({tr("适应页面"), tr("1:1 实际尺寸")});
    for (auto *box : {m_paper, m_orientation, m_mode})
        connect(box, &QComboBox::currentIndexChanged, this, &PrintPreviewDialog::updatePage);
    auto *grayRow = new QHBoxLayout;
    auto *text = new QVBoxLayout;
    text->setSpacing(2);
    text->addWidget(label(panel, tr("灰度打印"), "previewField"));
    auto *hint = label(panel, tr("仅影响打印输出，预览保持彩色"));
    hint->setWordWrap(true);
    text->addWidget(hint);
    grayRow->addLayout(text, 1);
    m_gray = new PillToggle(panel);
    m_gray->setObjectName(QStringLiteral("previewGrayscale"));
    m_gray->setAccessibleName(tr("灰度打印"));
    m_gray->setToolTip(hint->text());
    m_gray->setChecked(PrintSettings::grayscale(Config::instance().settings()));
    grayRow->addWidget(m_gray);
    page->addLayout(grayRow);

    auto *grid = new QGridLayout;
    grid->setSpacing(9);
    section(tr("页边距") + QStringLiteral("  ·  mm"))->addLayout(grid);
    auto spin = [grid, panel, this](int row, int col, const char *name, const QString &caption) {
        // Windows 和 Qt 的不同样式下原生小三角不一定可见，保留键盘和滚轮输入，
        // 同时给四边统一、可连续按住的减加按钮。
        auto *field = new QFrame(panel);
        field->setObjectName(QStringLiteral("previewStepper"));
        auto *line = new QHBoxLayout(field);
        line->setContentsMargins(2, 0, 2, 0);
        line->setSpacing(0);
        auto *down = button(field, "previewDecrease", caption + QStringLiteral(" −1 mm"), "subtract");
        auto *up = button(field, "previewIncrease", caption + QStringLiteral(" +1 mm"), "add");
        for (auto *b : {down, up}) {
            b->setProperty("printTool", true);
            b->setFixedSize(22, 26);
            b->setIconSize(QSize(14, 14));
            b->setAutoRepeat(true);
        }
        auto *box = new QDoubleSpinBox(field);
        box->setObjectName(QString::fromLatin1(name));
        box->setAccessibleName(caption);
        box->setRange(0.0, 50.0);
        box->setSingleStep(1.0);
        box->setDecimals(1);
        box->setButtonSymbols(QAbstractSpinBox::NoButtons);
        box->setAlignment(Qt::AlignCenter);
        box->setKeyboardTracking(false);
        box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        box->setMinimumWidth(34);
        line->addWidget(down);
        line->addWidget(box, 1);
        line->addWidget(up);
        connect(down, &QPushButton::clicked, box, &QDoubleSpinBox::stepDown);
        connect(up, &QPushButton::clicked, box, &QDoubleSpinBox::stepUp);
        auto *buddy = label(panel, caption, "previewField");
        buddy->setBuddy(box);
        grid->addWidget(buddy, row, col);
        grid->addWidget(field, row, col + 1);
        grid->setColumnStretch(col + 1, 1);
        connect(box, &QDoubleSpinBox::valueChanged, m_preview, &QPrintPreviewWidget::updatePreview);
        return box;
    };
    m_left = spin(0, 0, "previewLeft", tr("左"));
    m_right = spin(0, 2, "previewRight", tr("右"));
    m_top = spin(1, 0, "previewTop", tr("上"));
    m_bottom = spin(1, 2, "previewBottom", tr("下"));

    auto *result = section(tr("打印尺寸"));
    result->setSpacing(6);
    m_printed = label(panel, {}, "previewPrinted");
    m_original = label(panel, {});
    m_note = label(panel, {});
    m_warning = label(panel, {}, "previewWarning");
    for (auto *l : {m_printed, m_original, m_note, m_warning}) {
        l->setWordWrap(true);
        result->addWidget(l);
    }
    stack->addStretch();
    scroll->setWidget(panel);
    return scroll;
}

QWidget *PrintPreviewDialog::buildFooter()
{
    auto *footer = new QWidget(this);
    footer->setObjectName(QStringLiteral("dlgFooter"));
    auto *row = new QHBoxLayout(footer);
    row->setContentsMargins(18, 12, 4, 12);
    row->setSpacing(8);
    auto *device = label(footer, {});
    device->setPixmap(AppIcon::pixmap(QStringLiteral("printer"), 16, UiStyle::fluent::descColor()));
    row->addWidget(device);
    auto *details = new QVBoxLayout;
    details->setSpacing(2);
    m_deviceName = label(footer, {}, "previewDevice");
    m_deviceStatus = label(footer, {}, "previewDeviceStatus");
    m_deviceStatus->setWordWrap(true);
    details->addWidget(m_deviceName);
    details->addWidget(m_deviceStatus);
    row->addLayout(details, 1);
    updateDeviceLabel();
    auto *cancel = button(footer, "btnSubtle", tr("关闭"));
    m_print = button(footer, "btnPrimary", tr("打印…"));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_print, &QPushButton::clicked, this, &PrintPreviewDialog::onPrintClicked);
    row->addWidget(cancel);
    row->addWidget(m_print);
    auto *grip = new QSizeGrip(footer);
    grip->setFixedSize(12, 12);
    row->addWidget(grip, 0, Qt::AlignBottom);
    return footer;
}

void PrintPreviewDialog::updateDeviceLabel()
{
    const QString name = m_device.name.isEmpty()
        ? tr("未找到可用打印机，仍可预览") : m_device.name;
    m_deviceName->setText(fontMetrics().elidedText(name, Qt::ElideMiddle, 350));
    m_deviceName->setToolTip(name);
    m_deviceStatus->setText(tr("上次使用的打印机不可用，已切换到此设备"));
    m_deviceStatus->setVisible(m_device.fallback && !m_device.name.isEmpty());
}

void PrintPreviewDialog::resetPage()
{
    for (auto *box : {m_paper, m_mode, m_orientation}) {
        const QSignalBlocker block(box);
        box->setCurrentIndex(0);
    }
    for (auto *box : {m_left, m_top, m_right, m_bottom}) {
        const QSignalBlocker block(box);
        box->setValue(0.0);
    }
    updatePage();
    m_preview->fitInView();
}

void PrintPreviewDialog::updatePage()
{
    const auto paper = m_paper->currentData().value<QPageSize>();
    const auto orientation = desiredOrientation(m_image, m_orientation->currentIndex());
    if (!m_printer.pageLayout().pageSize().isEquivalentTo(paper))
        m_printer.setPageSize(paper);
    if (m_printer.pageLayout().orientation() != orientation)
        m_printer.setPageOrientation(orientation);
    m_preview->updatePreview();
}

PrintLayout::MarginsMm PrintPreviewDialog::margins() const
{
    return {m_left->value(), m_top->value(), m_right->value(), m_bottom->value()};
}

PrintLayout::Result PrintPreviewDialog::layoutFor(const QPrinter &printer) const
{
    const auto mode = m_mode->currentIndex() == 1 ? PrintLayout::Mode::ActualSize
                                                   : PrintLayout::Mode::FitPage;
    return PrintLayout::compute(PrintRender::makeInput(
        printer, m_image.size(), m_dpiX, m_dpiY, margins(), mode));
}

void PrintPreviewDialog::refreshInfo(const PrintLayout::Result &layout, bool painted)
{
    const QString direction = layout.landscape ? tr("横向") : tr("纵向");
    m_dimensions->setText(direction + QStringLiteral("  ·  ") + sizeMm(layout.paperRectMm.size()));
    m_dimensions->setToolTip(m_dimensions->text());
    const auto physical = PrintLayout::physicalSizeMm(m_image.size(), layout.effectiveDpi);
    const auto output = layout.imageRectMm.intersected(layout.clipRectMm);
    m_printed->setText(output.isEmpty() ? QStringLiteral("—") : sizeMm(output.size()));
    m_original->setText(tr("原图 %1").arg(sizeMm(physical)));
    const auto dpi = layout.effectiveDpi;
    const QString density = qFuzzyCompare(dpi.width(), dpi.height())
        ? QString::number(dpi.width(), 'f', 0)
        : QStringLiteral("%1 × %2").arg(dpi.width(), 0, 'f', 0).arg(dpi.height(), 0, 'f', 0);
    m_note->setText(density + QStringLiteral(" dpi  ·  ")
                    + (layout.dpiEstimated ? tr("估算") : tr("DPI 来自 EXIF")));

    QStringList warnings;
    const auto page = m_printer.pageLayout();
    if (!page.pageSize().isEquivalentTo(m_paper->currentData().value<QPageSize>())
        || page.orientation() != desiredOrientation(m_image, m_orientation->currentIndex())) {
        warnings << tr("打印机不支持此纸张或方向。");
    } else if (layout.printableRectMm.isEmpty()) {
        warnings << tr("请减小页边距或换用更大的纸张。");
    } else if (!painted) {
        warnings << tr("无法生成预览，请检查页面设置。");
    }
    m_print->setEnabled(warnings.isEmpty());
    if (warnings.isEmpty()) {
        if (layout.clipped)
            warnings << tr("超出纸面的部分将被裁掉。选择“适应页面”可保留完整图片。");
        if (layout.hardMarginClamped)
            warnings << tr("部分边距已按打印机要求调整。");
    }
    m_warning->setText(warnings.join(QLatin1Char('\n')));
    m_warning->setVisible(!warnings.isEmpty());
}

void PrintPreviewDialog::onPaintRequested(QPrinter *printer)
{
    const auto layout = layoutFor(*printer);
    const bool painted = PrintRender::paintPrintPage(*printer, m_image, layout);
    refreshInfo(layout, painted);
}

void PrintPreviewDialog::onPrintClicked()
{
    const auto mode = m_mode->currentIndex() == 1 ? PrintLayout::Mode::ActualSize
                                                   : PrintLayout::Mode::FitPage;
    const auto name = PrintWorkflow::run(this, m_image, m_dpiX, m_dpiY, m_gray->isChecked(),
        margins(), mode, &m_printer, layoutFor(m_printer).clipped, m_device);
    if (!name.isEmpty()) {
        m_device = {name, false};
        updateDeviceLabel();
    }
}

QString PrintPreviewDialog::stateReport() const
{
    const PrintLayout::Result r = layoutFor(m_printer);
    const PrintLayout::MarginsMm m = margins();
    return QStringLiteral("orientation=%1 mode=%2 margins=%3,%4,%5,%6 "
                          "paper=%7x%8 draw=%9,%10,%11,%12 dpi=%13 estimated=%14 "
                          "clamped=%15 clipped=%16")
        .arg(m_orientation->currentIndex())
        .arg(m_mode->currentIndex())
        .arg(m.left).arg(m.top).arg(m.right).arg(m.bottom)
        .arg(r.paperRectMm.width()).arg(r.paperRectMm.height())
        .arg(r.imageRectMm.left()).arg(r.imageRectMm.top())
        .arg(r.imageRectMm.width()).arg(r.imageRectMm.height())
        .arg(r.effectiveDpi.width())
        .arg(r.dpiEstimated ? 1 : 0)
        .arg(r.hardMarginClamped ? 1 : 0)
        .arg(r.clipped ? 1 : 0);
}
