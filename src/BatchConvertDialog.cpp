#include "BatchConvertDialog.h"

#include "AppIcon.h"
#include "Config.h"
#include "DecodeService.h"
#include "DirectoryLoader.h"
#include "PopupComboBox.h"
#include "UiStyle.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSizeGrip>
#include <QSlider>
#include <QStylePainter>
#include <QUrl>
#include <QVBoxLayout>

namespace {

QString convertStyle()
{
    return UiShell::DialogShell::shellQss() + UiStyle::resolveQss(QStringLiteral(R"(
QLabel { color: @GenText@; font-size: 12px; }
QLabel#dlgTitle { font-size: 14px; font-weight: 600; color: @GenText@; }
QFrame#convertCard { background: @GenCardBg@; border: 1px solid @GenCardLine@; border-radius: 10px; }
QLabel#sectionTitle, QLabel#fileCaption { font-size: 13px; font-weight: 600; }
QLabel#previewInfo, QLabel#progressCount, QLabel#rowLabel { color: @GenDesc@; }
QLabel#qualityValue { font-weight: 600; }
QLabel#qualityValue:disabled { color: @GenDesc@; font-weight: 400; }
QScrollArea#convertOptions, QWidget#optionsPanel {
    background: transparent; border: none;
}
QListWidget#fileList { padding: 0; border: none; background: transparent; outline: 0; }
QListWidget#fileList::item { padding: 0 6px; border-radius: 5px; }
QListWidget#fileList::item:hover { background: @GenHover@; }
QListWidget#fileList::item:selected { background: %1; color: @GenText@; }
QListWidget#fileList::indicator, QCheckBox#selectAll::indicator {
    width: 14px; height: 14px; border: 1px solid @GenCtrlLine@; border-radius: 4px;
    background: @GenCtrlBg@;
}
QListWidget#fileList::indicator:checked, QCheckBox#selectAll::indicator:checked {
    background: @GenAccent@; border-color: @GenAccent@; image: url(:/ui/check-light.png);
}
QCheckBox#selectAll::indicator:indeterminate { background: @GenCtrlBg@; border: 4px solid @GenAccent@; }
QRadioButton, QCheckBox { font-size: 12px; spacing: 6px; color: @GenText@; }
QRadioButton::indicator { width: 14px; height: 14px; border: 1px solid @GenCtrlLine@;
    border-radius: 8px; background: @GenCtrlBg@; }
QRadioButton::indicator:checked { width: 14px; height: 14px; border: 1px solid @GenAccent@;
    border-radius: 8px; background: qradialgradient(cx:0.5, cy:0.5, radius:0.5, fx:0.5, fy:0.5,
    stop:0 %2, stop:0.38 %2, stop:0.47 @GenAccent@, stop:1 @GenAccent@); }
QLineEdit, QComboBox { min-height: 30px; background: @GenCtrlBg@; color: @GenText@;
    border: 1px solid @GenCtrlLine@; border-radius: 6px; font-size: 13px; }
QLineEdit:focus, QComboBox:focus { border-color: @GenAccent@; }
QLineEdit:read-only { color: @GenDesc@; }
QComboBox:hover { background: @GenHover@; }
QComboBox::down-arrow { image: none; width: 0; height: 0; }
QPushButton#keepRatio, QPushButton#browseOutput, QPushButton#openOutput {
    padding: 0 10px; min-height: 30px; background: @GenCtrlBg@; color: @GenText@;
    border: 1px solid @GenCtrlLine@; border-radius: 6px;
}
QPushButton#openOutput:disabled { color: @GenDisabled@; background: transparent; }
QPushButton#keepRatio:hover, QPushButton#browseOutput:hover, QPushButton#openOutput:hover {
    background: @GenHover@;
}
QPushButton#keepRatio:checked { background: %1; border-color: @GenAccent@; }
QPushButton#btnSubtle, QPushButton#addFiles {
    min-height: 26px; padding: 0 6px; background: transparent; color: %3; font-size: 12px;
}
QPushButton#btnSubtle:hover, QPushButton#addFiles:hover { background: @GenHover@; }
QPushButton#btnPrimary { background: @GenNavSel@; border: none; color: %2;
    font-size: 13px; font-weight: 600; padding: 0 18px; min-height: 32px; }
QPushButton#btnPrimary:hover { background: %4; }
QPushButton#btnPrimary:pressed { background: %5; }
QPushButton#btnPrimary:disabled { color: @GenDisabled@; background: @GenCtrlBg@; }
QProgressBar#convertProgress { background: @GenCtrlBg@; border: none; border-radius: 2px; }
QProgressBar#convertProgress::chunk { background: @GenNavSel@; border-radius: 2px; }
QSlider#qualitySlider::groove:horizontal { height: 4px; background: @GenCtrlLine@; border-radius: 2px; }
QSlider#qualitySlider::sub-page:horizontal { background: @GenNavSel@; border-radius: 2px; }
QSlider#qualitySlider::handle:horizontal { width: 12px; height: 12px; margin: -5px 0;
    border-radius: 7px; border: 1px solid @GenCtrlLine@; background: @GenKnob@; }
QSlider#qualitySlider::sub-page:horizontal:disabled { background: @GenCtrlLine@; }
QSlider#qualitySlider::handle:horizontal:disabled { background: @GenDisabled@; }
)").arg(UiStyle::fluent::searchHit(), UiStyle::apple::main::onAccent().name(),
         UiStyle::fluent::link(), UiStyle::fluent::accentColor().darker(111).name(),
         UiStyle::fluent::accentColor().darker(122).name()));
}

QPushButton *button(QWidget *parent, const QString &name, const QString &text, const QString &icon = {})
{
    auto *btn = new QPushButton(text, parent);
    btn->setObjectName(name);
    btn->setAutoDefault(false);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFixedHeight(32);
    if (!icon.isEmpty()) btn->setIcon(AppIcon::icon(icon, UiStyle::fluent::textColor()));
    return btn;
}

QLabel *label(QWidget *parent, const QString &name, const QString &text)
{
    auto *l = new QLabel(text, parent);
    l->setTextFormat(Qt::PlainText);
    l->setObjectName(name);
    return l;
}

QVBoxLayout *card(QVBoxLayout *column)
{
    auto *widget = new QFrame(column->parentWidget());
    widget->setObjectName(QStringLiteral("convertCard"));
    auto *layout = new QVBoxLayout(widget);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(10);
    column->addWidget(widget);
    return layout;
}

QString dimensions(QSize size)
{
    return QStringLiteral("%1 × %2").arg(size.width()).arg(size.height());
}

// 长路径、文件名和运行结果不扩大窗口。完整内容可通过悬停或辅助功能读取。
class ElidedLabel final : public QLabel
{
public:
    explicit ElidedLabel(QWidget *parent) : QLabel(parent)
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setTextFormat(Qt::PlainText);
        setMinimumHeight(18);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(contentsRect(), alignment(), fontMetrics().elidedText(text(), Qt::ElideMiddle, width()));
    }
};

// 非编辑状态明确显示省略号与实际输出目录；焦点进入后仍由 QLineEdit 管理光标和选区。
class OutputPathEdit final : public QLineEdit
{
public:
    using QLineEdit::QLineEdit;

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QStyleOptionFrame option;
        initStyleOption(&option);
        const QRect box = style()->subElementRect(QStyle::SE_LineEditContents, &option, this)
                              .adjusted(2, 0, -2, 0);
        if (hasFocus() || text().isEmpty() || fontMetrics().horizontalAdvance(text()) <= box.width()) {
            QLineEdit::paintEvent(event);
            return;
        }
        QStylePainter painter(this);
        painter.drawPrimitive(QStyle::PE_PanelLineEdit, option);
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(box, Qt::AlignLeft | Qt::AlignVCenter,
                         fontMetrics().elidedText(text(), Qt::ElideLeft, box.width()));
    }
};

} // namespace

class ConvertPreview final : public QWidget
{
public:
    explicit ConvertPreview(QWidget *parent) : QWidget(parent)
    {
        setMinimumHeight(104);
    }

    void setPreview(const QImage &image, QSize size, const QString &note)
    {
        m_image = image;
        m_size = size;
        m_note = note;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath path;
        path.addRoundedRect(box, 9, 9);
        painter.fillPath(path, UiStyle::color(UiStyle::fluent::navBg()));
        painter.setPen(UiStyle::color(UiStyle::fluent::cardLine()));
        painter.drawPath(path);
        if (m_image.isNull() || m_size.isEmpty()) {
            painter.setPen(UiStyle::fluent::descColor());
            painter.drawText(rect(), Qt::AlignCenter, m_note);
            return;
        }
        // 按最终宽高完整取景。图片很小时不放大到模糊，超长图至少保留一像素。
        const QSize available = (size() - QSize(20, 20)).boundedTo(m_image.size());
        const QSize fitted = m_size.scaled(available, Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
        QRect target(QPoint(), fitted);
        target.moveCenter(rect().center());
        if (m_image.hasAlphaChannel()) {
            painter.setClipRect(target);
            const bool light = UiStyle::isLight();
            constexpr int cell = UiStyle::canvas::GridCell;
            for (int y = 0; y < target.height(); y += cell)
                for (int x = 0; x < target.width(); x += cell)
                    painter.fillRect(target.x() + x, target.y() + y, cell, cell,
                        ((x / cell + y / cell) % 2) ? UiStyle::canvas::indicatorA(light)
                                                   : UiStyle::canvas::indicatorB(light));
        }
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.drawImage(target, m_image);
    }

private:
    QImage m_image;
    QSize m_size;
    QString m_note;
};

BatchConvertDialog::BatchConvertDialog(const QStringList &files, QWidget *parent)
    : UiShell::DialogShell(parent)
{
    setWindowTitle(tr("图片转换"));
    setObjectName(QStringLiteral("batchConvertDialog"));
    m_pictureDirectory = Config::instance().settings()
        .value(QStringLiteral("config/etc/photo_folder_1")).toString().trimmed();
    buildUi();
    setStyleSheet(convertStyle());
    addFiles(files);
    onReset();

    const QRect area = (parent ? parent->screen() : screen())->availableGeometry().adjusted(8, 8, -8, -8);
    resize(QSize(900, 610).boundedTo(area.size()).expandedTo(minimumSizeHint()));
    const QPoint center = parent && parent->isVisible() ? parent->frameGeometry().center() : area.center();
    const QPoint origin = center - rect().center();
    move(qMax(area.left(), qMin(origin.x(), area.right() + 1 - width())),
         qMax(area.top(), qMin(origin.y(), area.bottom() + 1 - height())));
}

void BatchConvertDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(1, 1, 1, 1);
    root->setSpacing(0);
    auto *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("dlgTitleBar"));
    bar->setFixedHeight(46);
    attachTitleBar(bar);
    auto *title = new QHBoxLayout(bar);
    title->setContentsMargins(18, 0, 12, 0);
    title->setSpacing(8);
    auto *icon = new QLabel(bar);
    icon->setPixmap(AppIcon::pixmap(QStringLiteral("imageproc"), 18, UiStyle::fluent::textColor()));
    title->addWidget(icon);
    title->addWidget(label(bar, QStringLiteral("dlgTitle"), windowTitle()), 1);
    auto *close = button(bar, QStringLiteral("closeBtn"), {}, QStringLiteral("x"));
    close->setFixedWidth(32);
    close->setAccessibleName(tr("关闭"));
    connect(close, &QPushButton::clicked, this, &BatchConvertDialog::reject);
    title->addWidget(close);
    root->addWidget(bar);

    m_body = new QWidget(this);
    auto *columns = new QHBoxLayout(m_body);
    columns->setContentsMargins(18, 14, 18, 14);
    columns->setSpacing(16);
    columns->addWidget(buildQueue(), 4);
    columns->addWidget(buildOptions(), 5);
    root->addWidget(m_body, 1);
    root->addWidget(buildFooter());
}

QWidget *BatchConvertDialog::buildQueue()
{
    auto *left = new QWidget(m_body);
    left->setMinimumWidth(232);
    auto *column = new QVBoxLayout(left);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(8);
    m_preview = new ConvertPreview(left);
    m_preview->setObjectName(QStringLiteral("transformPreview"));
    column->addWidget(m_preview, 6);
    m_previewInfo = new ElidedLabel(left);
    m_previewInfo->setObjectName(QStringLiteral("previewInfo"));
    m_previewInfo->setAlignment(Qt::AlignCenter);
    column->addWidget(m_previewInfo);

    auto *files = card(column);
    files->setContentsMargins(10, 6, 10, 10);
    files->setSpacing(4);
    auto *row = new QHBoxLayout;
    m_fileCaption = label(left, QStringLiteral("fileCaption"), {});
    m_selectAll = new QCheckBox(tr("全选"), left);
    m_selectAll->setObjectName(QStringLiteral("selectAll"));
    m_selectAll->setCursor(Qt::PointingHandCursor);
    auto *add = button(left, QStringLiteral("addFiles"), tr("添加"), QStringLiteral("add"));
    row->addWidget(m_selectAll);
    row->addSpacing(4);
    row->addWidget(m_fileCaption, 1);
    row->addWidget(add);
    files->addLayout(row);
    m_fileList = new QListWidget(left);
    m_fileList->setObjectName(QStringLiteral("fileList"));
    m_fileList->setMinimumHeight(54);
    m_fileList->setIconSize(QSize(16, 16));
    m_fileList->setUniformItemSizes(true);
    m_fileList->setTextElideMode(Qt::ElideMiddle);
    m_fileList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_fileList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    files->addWidget(m_fileList, 1);
    column->setStretch(2, 5);

    connect(m_fileList, &QListWidget::currentRowChanged, this, [this] {
        refreshPreview();
        if (m_dirOriginal->isChecked()) updateTarget();
        updateNamePreview();
    });
    connect(m_fileList, &QListWidget::itemChanged, this, &BatchConvertDialog::refreshQueue);
    connect(m_selectAll, &QCheckBox::clicked, this, [this](bool checked) {
        const QSignalBlocker blocker(m_fileList);
        for (int i = 0; i < m_fileList->count(); ++i)
            m_fileList->item(i)->setCheckState(checked ? Qt::Checked : Qt::Unchecked);
        refreshQueue();
    });
    connect(add, &QPushButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(this, tr("添加图片"),
            QFileInfo(currentFile()).absolutePath(), DirectoryLoader::imageFilter());
        if (!files.isEmpty()) addFiles(files);
    });
    return left;
}

QWidget *BatchConvertDialog::buildOptions()
{
    auto *scroll = new QScrollArea(m_body);
    scroll->setObjectName(QStringLiteral("convertOptions"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setMinimumWidth(378);
    auto *right = new QWidget(scroll->viewport());
    right->setObjectName(QStringLiteral("optionsPanel"));
    auto *column = new QVBoxLayout(right);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(12);
    auto *format = card(column);
    auto *header = new QHBoxLayout;
    header->addWidget(label(right, QStringLiteral("sectionTitle"), tr("格式与尺寸")), 1);
    auto *reset = button(right, QStringLiteral("btnSubtle"), tr("重置"));
    reset->setFixedHeight(28);
    reset->setToolTip(tr("重置转换和输出设置"));
    connect(reset, &QPushButton::clicked, this, &BatchConvertDialog::onReset);
    header->addWidget(reset);
    format->addLayout(header);

    auto addRow = [right](QVBoxLayout *panel, const QString &text) {
        auto *row = new QHBoxLayout;
        row->setSpacing(8);
        auto *l = label(right, QStringLiteral("rowLabel"), text);
        l->setMinimumWidth(68);
        l->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
        row->addWidget(l);
        panel->addLayout(row);
        return row;
    };
    m_format = new PopupComboBox(right);
    m_format->setObjectName(QStringLiteral("formatSelect"));
    m_format->setAccessibleName(tr("格式"));
    m_format->addItem(QStringLiteral("PNG"), QStringLiteral("png"));
    m_format->addItem(QStringLiteral("JPEG"), QStringLiteral("jpg"));
    m_format->addItem(QStringLiteral("BMP"), QStringLiteral("bmp"));
    m_format->addItem(QStringLiteral("WebP"), QStringLiteral("webp"));
    auto *fmt = addRow(format, tr("格式"));
    fmt->addWidget(m_format, 1);

    m_quality = new QSlider(Qt::Horizontal, right);
    m_quality->setObjectName(QStringLiteral("qualitySlider"));
    m_quality->setAccessibleName(tr("品质"));
    m_quality->setRange(50, 100);
    m_qualityValue = label(right, QStringLiteral("qualityValue"), {});
    m_qualityValue->setMinimumHeight(26);
    m_qualityValue->setMinimumWidth(40);
    m_qualityValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto *quality = addRow(format, tr("品质"));
    quality->addWidget(m_quality, 1);
    quality->addWidget(m_qualityValue);
    connect(m_format, &QComboBox::currentIndexChanged, this, [this] {
        updateQuality();
        updateNamePreview();
        updatePreview();
        updateActions();
    });
    connect(m_quality, &QSlider::valueChanged, this, [this] {
        updateQuality();
        updateActions();
    });

    m_rotation = new PopupComboBox(right);
    m_rotation->setObjectName(QStringLiteral("rotationSelect"));
    m_rotation->setAccessibleName(tr("旋转"));
    m_rotation->addItems({tr("不旋转"), tr("逆时针 90°"), tr("顺时针 90°"),
                          tr("旋转 180°"), tr("按 EXIF 自动旋转")});
    addRow(format, tr("旋转"))->addWidget(m_rotation, 1);
    connect(m_rotation, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (m_exif != (index == 4)) refreshPreview();
        else updatePreview();
        updateActions();
    });

    auto *dimensionsRow = addRow(format, tr("尺寸 (px)"));
    m_widthEdit = new QLineEdit(right);
    m_heightEdit = new QLineEdit(right);
    m_widthEdit->setObjectName(QStringLiteral("widthEdit"));
    m_heightEdit->setObjectName(QStringLiteral("heightEdit"));
    m_widthEdit->setAccessibleName(tr("宽度"));
    m_heightEdit->setAccessibleName(tr("高度"));
    for (QLineEdit *edit : {m_widthEdit, m_heightEdit}) {
        auto *validator = new QIntValidator(1, 20000, edit);
        QLocale locale = QLocale::c();
        locale.setNumberOptions(QLocale::RejectGroupSeparator);
        validator->setLocale(locale);
        edit->setValidator(validator);
        edit->setAlignment(Qt::AlignCenter);
        edit->setMinimumWidth(65);
        edit->setToolTip(tr("留空保留原尺寸，可输入 1 至 20000"));
        connect(edit, &QLineEdit::textChanged, this, [this, edit] {
            if (m_keepRatio->isChecked() && !edit->text().isEmpty()) {
                QLineEdit *other = edit == m_widthEdit ? m_heightEdit : m_widthEdit;
                const QSignalBlocker blocker(other);
                other->clear();
            }
            updatePreview();
            updateActions();
        });
    }
    m_keepRatio = button(right, QStringLiteral("keepRatio"), tr("保持比例"));
    m_keepRatio->setCheckable(true);
    connect(m_keepRatio, &QPushButton::toggled, this, [this](bool checked) {
        m_keepRatio->setIcon(AppIcon::icon(checked ? QStringLiteral("lock-closed")
                                                  : QStringLiteral("lock-open"),
                                           UiStyle::fluent::textColor()));
        if (checked && !m_widthEdit->text().isEmpty()) m_heightEdit->clear();
        updatePreview();
        updateActions();
    });
    dimensionsRow->addWidget(m_widthEdit, 1);
    dimensionsRow->addWidget(label(right, {}, QStringLiteral("×")));
    dimensionsRow->addWidget(m_heightEdit, 1);
    dimensionsRow->addWidget(m_keepRatio);

    auto *output = card(column);
    output->addWidget(label(right, QStringLiteral("sectionTitle"), tr("输出文件夹")));
    auto *targets = new QHBoxLayout;
    targets->setSpacing(14);
    m_dirOriginal = new QRadioButton(tr("原文件夹"), right);
    m_dirPicture = new QRadioButton(tr("图片文件夹"), right);
    m_dirCustom = new QRadioButton(tr("自定义"), right);
    m_dirOriginal->setObjectName(QStringLiteral("dirOriginal"));
    m_dirPicture->setObjectName(QStringLiteral("dirPicture"));
    m_dirCustom->setObjectName(QStringLiteral("dirCustom"));
    for (QRadioButton *target : {m_dirOriginal, m_dirPicture, m_dirCustom}) {
        target->setCursor(Qt::PointingHandCursor);
        targets->addWidget(target);
        connect(target, &QRadioButton::toggled, this, [this](bool checked) {
            if (checked) updateTarget();
        });
    }
    targets->addStretch(1);
    output->addLayout(targets);
    m_outDir = new OutputPathEdit(right);
    m_outDir->setObjectName(QStringLiteral("outputDir"));
    m_outDir->setAccessibleName(tr("输出文件夹"));
    m_outDir->setPlaceholderText(tr("选择输出文件夹"));
    m_browseBtn = button(right, QStringLiteral("browseOutput"), tr("浏览…"));
    auto *path = new QHBoxLayout;
    path->setSpacing(8);
    path->addWidget(m_outDir, 1);
    path->addWidget(m_browseBtn);
    output->addLayout(path);
    connect(m_browseBtn, &QPushButton::clicked, this, &BatchConvertDialog::onBrowse);
    connect(m_outDir, &QLineEdit::textChanged, this, [this](const QString &value) {
        if (m_dirCustom->isChecked()) m_customDirectory = value;
        m_lastOutDir.clear();
        m_outDir->setToolTip(value);
        updateActions();
    });

    m_prefix = new QLineEdit(right);
    m_prefix->setObjectName(QStringLiteral("outputPrefix"));
    m_prefix->setAccessibleName(tr("文件名前缀"));
    addRow(output, tr("文件名前缀"))->addWidget(m_prefix, 1);
    m_namePreview = new ElidedLabel(right);
    m_namePreview->setObjectName(QStringLiteral("namePreview"));
    auto *example = addRow(output, tr("文件名示例"));
    example->addWidget(m_namePreview, 1);
    connect(m_prefix, &QLineEdit::textChanged, this, [this] {
        updateNamePreview();
        updateActions();
    });
    column->setStretch(0, 1);
    column->setStretch(1, 1);
    scroll->setWidget(right);
    right->setAutoFillBackground(false);
    return scroll;
}

QWidget *BatchConvertDialog::buildFooter()
{
    auto *footer = new QWidget(this);
    footer->setObjectName(QStringLiteral("dlgFooter"));
    footer->setFixedHeight(UiStyle::FooterH);
    auto *layout = new QHBoxLayout(footer);
    layout->setContentsMargins(18, 0, 18, 0);
    layout->setSpacing(10);
    auto *status = new QVBoxLayout;
    status->setSpacing(5);
    auto *line = new QHBoxLayout;
    m_progressText = new ElidedLabel(footer);
    m_progressText->setObjectName(QStringLiteral("progressText"));
    m_progressCount = label(footer, QStringLiteral("progressCount"), {});
    line->addWidget(m_progressText, 1);
    line->addWidget(m_progressCount);
    status->addLayout(line);
    m_progress = new QProgressBar(footer);
    m_progress->setObjectName(QStringLiteral("convertProgress"));
    m_progress->setFixedHeight(4);
    m_progress->setTextVisible(false);
    m_progress->hide();
    status->addWidget(m_progress);
    layout->addLayout(status, 1);
    layout->setAlignment(status, Qt::AlignVCenter);
    layout->addSpacing(6);
    auto *close = button(footer, QStringLiteral("genNeutral"), tr("关闭"));
    connect(close, &QPushButton::clicked, this, &BatchConvertDialog::reject);
    layout->addWidget(close);

    m_openFolderBtn = button(footer, QStringLiteral("openOutput"), tr("打开文件夹"),
                             QStringLiteral("folder-open"));
    connect(m_openFolderBtn, &QPushButton::clicked, this, [this] {
        const QString dir = m_lastOutDir.isEmpty() ? m_outDir->text().trimmed() : m_lastOutDir;
        if (!dir.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });
    layout->addWidget(m_openFolderBtn);
    m_convertBtn = button(footer, QStringLiteral("btnPrimary"), tr("开始"));
    m_convertBtn->setMinimumWidth(112);
    connect(m_convertBtn, &QPushButton::clicked, this, &BatchConvertDialog::onConvertClicked);
    layout->addWidget(m_convertBtn);
    auto *grip = new QSizeGrip(footer);
    grip->setFixedSize(12, 12);
    layout->addWidget(grip, 0, Qt::AlignBottom);
    return footer;
}

void BatchConvertDialog::addFiles(const QStringList &files)
{
    const int before = m_files.size();
    QSet<QString> known;
    for (const auto &file : m_files) known.insert(file.toCaseFolded());
    {
        const QSignalBlocker blocker(m_fileList);
        for (const auto &file : files) {
            if (file.isEmpty()) continue;
            const QFileInfo info(file);
            const QString path = info.absoluteFilePath();
            if (known.contains(path.toCaseFolded())) continue;
            known.insert(path.toCaseFolded());
            m_files.append(path);
            auto *item = new QListWidgetItem(info.fileName(), m_fileList);
            item->setCheckState(Qt::Checked);
            item->setSizeHint(QSize(0, 29));
            item->setToolTip(QDir::toNativeSeparators(path).toHtmlEscaped());
        }
    }
    if (m_files.size() > before) {
        if (before == 0) m_customDirectory = defaultDirectory();
        m_fileList->setCurrentRow(before);
        updateTarget();
    }
    refreshQueue();
}

void BatchConvertDialog::setCurrentFile(const QString &path)
{
    const QString target = QFileInfo(path).absoluteFilePath();
    for (int i = 0; i < m_files.size(); ++i) {
        if (m_files.at(i).compare(target, Qt::CaseInsensitive) == 0) {
            m_fileList->setCurrentRow(i);
            return;
        }
    }
}

QString BatchConvertDialog::currentFile() const
{
    return m_files.value(m_fileList->currentRow());
}

void BatchConvertDialog::refreshQueue()
{
    if (m_running) return;
    m_rows.clear();
    for (int i = 0; i < m_fileList->count(); ++i) {
        if (m_fileList->item(i)->checkState() == Qt::Checked) m_rows.append(i);
    }
    const bool partial = !m_rows.isEmpty() && m_rows.size() != m_files.size();
    m_selectAll->setTristate(partial);
    m_selectAll->setCheckState(partial ? Qt::PartiallyChecked :
        (m_rows.isEmpty() ? Qt::Unchecked : Qt::Checked));
    m_selectAll->setEnabled(!m_files.isEmpty());
    m_fileCaption->setText(tr("已选 %1 / %2").arg(m_rows.size()).arg(m_files.size()));
    updateActions();
}

void BatchConvertDialog::refreshPreview()
{
    m_source = {};
    m_exif = m_rotation->currentIndex() == 4;
    const QString path = currentFile();
    m_previewInfo->clear();
    m_preview->setPreview({}, {}, path.isEmpty() ? tr("没有可转换的图片") : tr("正在预览…"));
    if (path.isEmpty() || m_loadingPreview) return;

    // 快速按方向键时至多解一张，完成后只处理当前行，避免把大图排满线程池。
    m_loadingPreview = true;
    auto *watcher = new QFutureWatcher<BatchConvert::Preview>(this);
    connect(watcher, &QFutureWatcher<BatchConvert::Preview>::finished, this,
            [this, watcher, path, exif = m_exif] {
        m_loadingPreview = false;
        watcher->deleteLater();
        if (currentFile() != path || m_exif != exif) {
            refreshPreview();
            return;
        }
        m_source = watcher->result();
        updatePreview();
    });
    watcher->setFuture(DecodeService::instance().submit(DecodeService::Lane::Heavy,
        [path, exif = m_exif] { return BatchConvert::preview(path, exif); }));
}

void BatchConvertDialog::updatePreview()
{
    if (m_loadingPreview) return;
    const auto config = options();
    QSize oriented = m_source.original;
    if (config.rotation == 1 || config.rotation == 2) oriented.transpose();
    const QSize target = BatchConvert::outputSize(oriented, config);
    m_widthEdit->setPlaceholderText(target.isEmpty() ? tr("原始") : QString::number(target.width()));
    m_heightEdit->setPlaceholderText(target.isEmpty() ? tr("原始") : QString::number(target.height()));
    const bool empty = currentFile().isEmpty();
    m_preview->setPreview(BatchConvert::rotated(m_source.image, config.rotation), target,
                          empty ? tr("没有可转换的图片") : tr("无法预览"));
    QString info;
    if (!target.isEmpty() && !m_source.image.isNull()) {
        info = QStringLiteral("%1  %2   →   %3  %4")
            .arg(QFileInfo(currentFile()).suffix().toUpper(), dimensions(m_source.original),
                 m_format->currentText(), dimensions(target));
    }
    m_previewInfo->setText(info);
    m_previewInfo->setToolTip(info);
}

void BatchConvertDialog::updateNamePreview()
{
    const QString name = currentFile().isEmpty() ? QStringLiteral("—") :
                         BatchConvert::outputName(currentFile(), options());
    m_namePreview->setText(name);
    m_namePreview->setToolTip(name.toHtmlEscaped());
}

void BatchConvertDialog::updateQuality()
{
    const QString ext = m_format->currentData().toString();
    const bool adjustable = ext == QLatin1String("jpg") || ext == QLatin1String("webp");
    m_quality->setEnabled(adjustable);
    m_quality->setVisible(adjustable);
    m_qualityValue->setEnabled(adjustable);
    m_qualityValue->setAlignment((adjustable ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    m_qualityValue->setText(adjustable ? QStringLiteral("%1%").arg(m_quality->value()) : tr("无损"));
}

QString BatchConvertDialog::defaultDirectory() const
{
    const QDir base = m_files.isEmpty() ? QDir::home() : QFileInfo(m_files.first()).dir();
    return QDir::toNativeSeparators(base.absoluteFilePath(QStringLiteral("converted")));
}

void BatchConvertDialog::updateTarget()
{
    const bool custom = m_dirCustom->isChecked();
    m_outDir->setReadOnly(!custom);
    const QString path = m_dirOriginal->isChecked()
        ? (currentFile().isEmpty() ? QString() : QFileInfo(currentFile()).absolutePath())
        : (custom ? m_customDirectory : m_pictureDirectory);
    m_outDir->setText(QDir::toNativeSeparators(path));
    m_outDir->setCursorPosition(m_outDir->text().size());
    updateActions();
}

void BatchConvertDialog::onBrowse()
{
    const QString dir = QFileDialog::getExistingDirectory(this, tr("选择输出文件夹"), m_outDir->text());
    if (dir.isEmpty()) return;
    m_customDirectory = QDir::toNativeSeparators(dir);
    m_dirCustom->setChecked(true);
    updateTarget();
}

void BatchConvertDialog::onReset()
{
    m_rotation->setCurrentIndex(0);
    m_widthEdit->clear();
    m_heightEdit->clear();
    m_keepRatio->setChecked(true);
    m_format->setCurrentIndex(0);
    m_quality->setValue(90);
    m_prefix->setText(QStringLiteral("converted_"));
    m_customDirectory = defaultDirectory();
    m_dirCustom->setChecked(true);
    updateTarget();
    updateQuality();
    updateNamePreview();
    updatePreview();
}

BatchConvert::Options BatchConvertDialog::options() const
{
    BatchConvert::Options config;
    config.rotation = m_rotation->currentIndex();
    config.bounds = QSize(m_widthEdit->text().toInt(), m_heightEdit->text().toInt());
    config.keepRatio = m_keepRatio->isChecked();
    config.extension = m_format->currentData().toString();
    if (config.extension == QLatin1String("jpg") || config.extension == QLatin1String("webp"))
        config.quality = m_quality->value();
    if (!m_dirOriginal->isChecked()) config.directory = QDir::fromNativeSeparators(m_outDir->text().trimmed());
    config.prefix = m_prefix->text();
    return config;
}

QString BatchConvertDialog::validationError() const
{
    if (m_files.isEmpty()) return tr("没有可转换的图片");
    if (m_rows.isEmpty()) return tr("请勾选要转换的图片");
    for (const QLineEdit *edit : {m_widthEdit, m_heightEdit}) {
        if (!edit->text().isEmpty() && !edit->hasAcceptableInput())
            return tr("留空保留原尺寸，可输入 1 至 20000");
    }
    const QString path = m_outDir->text().trimmed();
    if (m_dirPicture->isChecked() && (path.isEmpty() || !QFileInfo(path).isDir()))
        return tr("图片文件夹未设置或不可用，请选择其他位置");
    if (!m_dirOriginal->isChecked() && (path.isEmpty() || !QDir::isAbsolutePath(path)))
        return tr("请选择完整的输出路径");
    static const QRegularExpression invalid(QStringLiteral(R"([\\/:*?"<>|\x00-\x1f])"));
    if (m_prefix->text().contains(invalid)) return tr("文件名前缀包含无效字符");
    return {};
}

void BatchConvertDialog::updateActions()
{
    if (m_running) return;
    const QString error = validationError();
    m_convertBtn->setEnabled(error.isEmpty());
    m_convertBtn->setText(tr("开始转换"));
    m_progress->hide();
    m_progressCount->clear();
    const QString hint = error.isEmpty() ? tr("保留原图，重名时自动改名") : error;
    m_progressText->setText(hint);
    m_progressText->setToolTip(hint);
    const QString dir = m_lastOutDir.isEmpty() ? m_outDir->text().trimmed() : m_lastOutDir;
    m_openFolderBtn->setVisible(!dir.isEmpty() && QFileInfo(dir).isDir());
    m_openFolderBtn->setToolTip(QDir::toNativeSeparators(dir));
}

void BatchConvertDialog::onConvertClicked()
{
    if (m_running) {
        requestCancel();
        return;
    }
    if (!validationError().isEmpty()) {
        updateActions();
        return;
    }
    m_job = options();
    m_done = m_failed = 0;
    m_lastOutDir.clear();
    m_running = true;
    m_cancelRequested = false;
    m_body->setEnabled(false);
    m_openFolderBtn->hide();
    m_convertBtn->setText(tr("取消"));
    m_progress->setRange(0, m_rows.size());
    m_progress->setValue(0);
    m_progress->show();
    const QSignalBlocker blocker(m_fileList);
    // 清除上一次的标记，包括本次已取消勾选的行。
    for (int row = 0; row < m_fileList->count(); ++row) {
        auto *item = m_fileList->item(row);
        item->setIcon({});
        item->setText(QFileInfo(m_files.at(row)).fileName());
        item->setToolTip(QDir::toNativeSeparators(m_files.at(row)).toHtmlEscaped());
    }
    convertNext();
}

void BatchConvertDialog::convertNext()
{
    if (m_done == m_rows.size() || m_cancelRequested) {
        finish();
        return;
    }
    const int row = m_rows.at(m_done);
    const QString path = m_files.at(row);
    const QString status = tr("正在转换…") + QLatin1Char(' ') + QFileInfo(path).fileName();
    m_progressText->setText(status);
    m_progressText->setToolTip(status.toHtmlEscaped());
    m_progressCount->setText(QStringLiteral("%1 / %2").arg(m_done).arg(m_rows.size()));
    auto *watcher = new QFutureWatcher<BatchConvert::Result>(this);
    connect(watcher, &QFutureWatcher<BatchConvert::Result>::finished, this, [this, watcher, row] {
        const auto result = watcher->result();
        watcher->deleteLater();
        const QSignalBlocker blocker(m_fileList);
        auto *item = m_fileList->item(row);
        QString reason;
        switch (result.error) {
        case BatchConvert::Error::None: break;
        case BatchConvert::Error::Read: reason = tr("无法读取图片"); break;
        case BatchConvert::Error::Size: reason = tr("尺寸过大或内存不足"); break;
        case BatchConvert::Error::Transform: reason = tr("无法旋转或缩放"); break;
        case BatchConvert::Error::Folder: reason = tr("无法创建输出文件夹"); break;
        case BatchConvert::Error::Write: reason = tr("无法写入文件"); break;
        case BatchConvert::Error::NameConflict: reason = tr("同名文件过多"); break;
        }
        if (result.error == BatchConvert::Error::None) {
            m_lastOutDir = QFileInfo(result.path).absolutePath();
            item->setIcon(AppIcon::icon(QStringLiteral("checkmark-circle"), UiStyle::apple::okColor()));
            item->setToolTip(QDir::toNativeSeparators(result.path).toHtmlEscaped());
        } else {
            ++m_failed;
            item->setIcon(AppIcon::icon(QStringLiteral("error-circle"), UiStyle::apple::dangerColor()));
            item->setText(item->text() + QStringLiteral(" · ") + reason);
            item->setToolTip(QDir::toNativeSeparators(m_files.at(row)).toHtmlEscaped() + QLatin1Char('\n') + reason);
        }
        m_progress->setValue(++m_done);
        convertNext();
    });
    watcher->setFuture(DecodeService::instance().submit(DecodeService::Lane::Heavy,
        [path, job = m_job] { return BatchConvert::convert(path, job); }));
}

void BatchConvertDialog::finish()
{
    m_running = false;
    m_body->setEnabled(true);
    updateActions();
    m_progress->show();
    const QString total = QStringLiteral("%1 / %2").arg(m_done).arg(m_rows.size());
    m_progressCount->setText(total);
    const bool cancelled = m_cancelRequested && m_done < m_rows.size();
    const QString summary = (cancelled ? tr("已取消") : tr("转换完成")) + QStringLiteral(" · ")
        + tr("成功 %1 张").arg(m_done - m_failed)
        + (m_failed ? tr("（失败 %1 张）").arg(m_failed) : QString());
    m_progressText->setText(summary);
    m_progressText->setToolTip(summary);
}

void BatchConvertDialog::requestCancel()
{
    m_cancelRequested = true;
    m_convertBtn->setEnabled(false);
    m_progressText->setText(tr("正在取消…"));
    m_progressText->setToolTip(tr("处理完当前图片后停止"));
}

void BatchConvertDialog::reject()
{
    if (m_running) requestCancel();
    else UiShell::DialogShell::reject();
}

void BatchConvertDialog::closeEvent(QCloseEvent *event)
{
    if (m_running) {
        requestCancel();
        event->ignore();
    } else {
        UiShell::DialogShell::closeEvent(event);
    }
}
