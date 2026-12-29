#pragma once

#include "DialogShell.h"
#include "PrintLayout.h"
#include "PrintSettings.h"

#include <QImage>
#include <QPrinter>
#include <QString>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPrintPreviewWidget;
class QPushButton;
class PillToggle;

// 预览和原生打印共用 PrintLayout 与 PrintRender。视图缩放只改变预览显示比例。
class PrintPreviewDialog : public UiShell::DialogShell
{
    Q_OBJECT
public:
    PrintPreviewDialog(const QImage &image, double dpiX, double dpiY,
                       QWidget *parent = nullptr);
    ~PrintPreviewDialog() override;

    // 探针用：当前控件状态下的布局摘要（不绘制、不弹打印机）。
    QString stateReport() const;

private:
    QWidget *buildTitleBar();
    QWidget *buildPreview();
    QWidget *buildControls();
    QWidget *buildFooter();
    void updateDeviceLabel();
    void updatePage();
    void resetPage();
    void onPaintRequested(QPrinter *printer);
    void onPrintClicked();

    PrintLayout::Result layoutFor(const QPrinter &printer) const;
    PrintLayout::MarginsMm margins() const;
    void refreshInfo(const PrintLayout::Result &layout, bool painted);

    QImage m_image;
    double m_dpiX = 0.0;
    double m_dpiY = 0.0;
    QPrinter m_printer{QPrinter::HighResolution};
    PrintSettings::Device m_device;
    QLabel *m_deviceName = nullptr;
    QLabel *m_deviceStatus = nullptr;
    PillToggle *m_gray = nullptr;
    QPrintPreviewWidget *m_preview = nullptr;
    QComboBox *m_paper = nullptr;
    QComboBox *m_orientation = nullptr;
    QComboBox *m_mode = nullptr;
    QDoubleSpinBox *m_left = nullptr;
    QDoubleSpinBox *m_top = nullptr;
    QDoubleSpinBox *m_right = nullptr;
    QDoubleSpinBox *m_bottom = nullptr;
    QLabel *m_dimensions = nullptr;
    QLabel *m_printed = nullptr;
    QLabel *m_original = nullptr;
    QLabel *m_note = nullptr;
    QLabel *m_warning = nullptr;
    QPushButton *m_print = nullptr;
};
