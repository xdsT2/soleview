#pragma once

#include "BatchConvertJob.h"
#include "DialogShell.h"

#include <QList>
#include <QStringList>

class ConvertPreview;
class QCheckBox;
class QCloseEvent;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QSlider;
class QVBoxLayout;

// 文件列表的当前行控制预览，勾选状态独立决定要写出的文件。
class BatchConvertDialog : public UiShell::DialogShell
{
    Q_OBJECT
public:
    explicit BatchConvertDialog(const QStringList &files, QWidget *parent = nullptr);
    void setCurrentFile(const QString &path);

protected:
    void reject() override;
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onBrowse();
    void onConvertClicked();
    void onReset();

private:
    void buildUi();
    QWidget *buildQueue();
    QWidget *buildOptions();
    QWidget *buildFooter();
    void addFiles(const QStringList &files);
    void refreshQueue();
    void refreshPreview();
    void updatePreview();
    void updateNamePreview();
    void updateTarget();
    void updateActions();
    void updateQuality();
    void requestCancel();
    void convertNext();
    void finish();
    BatchConvert::Options options() const;
    QString currentFile() const;
    QString defaultDirectory() const;
    QString validationError() const;

    QStringList m_files;
    QString m_customDirectory;
    QString m_pictureDirectory;
    QString m_lastOutDir;
    BatchConvert::Preview m_source;
    bool m_loadingPreview = false;
    bool m_exif = false;
    bool m_running = false;
    bool m_cancelRequested = false;
    BatchConvert::Options m_job;
    QList<int> m_rows;
    int m_done = 0;
    int m_failed = 0;

    QWidget *m_body = nullptr;
    QLabel *m_fileCaption = nullptr;
    QCheckBox *m_selectAll = nullptr;
    QListWidget *m_fileList = nullptr;
    ConvertPreview *m_preview = nullptr;
    QLabel *m_previewInfo = nullptr;

    QComboBox *m_rotation = nullptr;
    QLineEdit *m_widthEdit = nullptr;
    QLineEdit *m_heightEdit = nullptr;
    QPushButton *m_keepRatio = nullptr;
    QComboBox *m_format = nullptr;
    QSlider *m_quality = nullptr;
    QLabel *m_qualityValue = nullptr;

    QRadioButton *m_dirOriginal = nullptr;
    QRadioButton *m_dirPicture = nullptr;
    QRadioButton *m_dirCustom = nullptr;
    QLineEdit *m_outDir = nullptr;
    QPushButton *m_browseBtn = nullptr;
    QLineEdit *m_prefix = nullptr;
    QLabel *m_namePreview = nullptr;

    QProgressBar *m_progress = nullptr;
    QLabel *m_progressText = nullptr;
    QLabel *m_progressCount = nullptr;
    QPushButton *m_convertBtn = nullptr;
    QPushButton *m_openFolderBtn = nullptr;
};
