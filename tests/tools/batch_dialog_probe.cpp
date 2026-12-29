// 由 CTest 通过 Qt 的 -plugin 参数启动，验证真实 --batch 窗口和后台输出。
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QGenericPlugin>
#include <QImageReader>
#include <QLineEdit>
#include <QListWidget>
#include <QProgressBar>
#include <QPushButton>
#include <QSharedPointer>
#include <QTemporaryDir>
#include <QTimer>

class BatchProbe final : public QGenericPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "batch_dialog_probe.json")

    QObject *create(const QString &, const QString &) override
    {
        auto *session = new QObject;
        QTimer::singleShot(0, session, [session] {
            for (auto *w : QApplication::topLevelWidgets()) {
                if (w->isVisible() && w->objectName() == "batchConvertDialog") {
                    check(w, session);
                    return;
                }
            }
            QCoreApplication::exit(10);
        });
        return session;
    }

    static void check(QWidget *window, QObject *session)
    {
        auto *list = window->findChild<QListWidget *>("fileList");
        auto *format = window->findChild<QComboBox *>("formatSelect");
        auto *rotate = window->findChild<QComboBox *>("rotationSelect");
        auto *width = window->findChild<QLineEdit *>("widthEdit");
        auto *prefix = window->findChild<QLineEdit *>("outputPrefix");
        auto *dir = window->findChild<QLineEdit *>("outputDir");
        auto *start = window->findChild<QPushButton *>("btnPrimary");
        auto *progress = window->findChild<QProgressBar *>("convertProgress");
        if (!list || !format || !rotate || !width || !prefix || !dir || !start || !progress
            || list->count() != 2 || list->item(0)->text() != "single.png"
            || list->item(1)->text() != "p3-64.png" || dir->isReadOnly())
            return QCoreApplication::exit(11);
        const auto tmp = QSharedPointer<QTemporaryDir>::create(
            QCoreApplication::applicationDirPath() + QStringLiteral("/ctest-batch/output-XXXXXX"));
        if (!tmp->isValid()) return QCoreApplication::exit(12);
        dir->setText(tmp->path());
        prefix->setText("../");
        if (start->isEnabled()) return QCoreApplication::exit(13);
        prefix->setText("test ");
        format->setCurrentIndex(format->findData("jpg"));
        const auto file = tmp->filePath("test single.jpg");
        const auto other = tmp->filePath("test p3-64.jpg");
        auto *poll = new QTimer(session);
        connect(poll, &QTimer::timeout, window, [=, stage = 0]() mutable {
            if (!list->isEnabled()) return;
            if (stage != 4 && progress->value() != progress->maximum()) return;
            if (stage == 0) {
                if (QImageReader(file).format() != "jpeg" || QImage(file).size() != QSize(64, 48)
                    || QImage(other).size() != QSize(64, 64))
                    return QCoreApplication::exit(14);
                list->item(1)->setCheckState(Qt::Unchecked);
                rotate->setCurrentIndex(2);
                width->setText("24");
            } else if (stage == 1) {
                if (QImage(file).size() != QSize(64, 48)
                    || QImage(tmp->filePath("test single_converted.jpg")).size() != QSize(24, 32)
                    || QDir(tmp->path()).entryList(QDir::Files).size() != 3
                    || !list->item(1)->icon().isNull())
                    return QCoreApplication::exit(15);
                format->setCurrentIndex(format->findData("webp"));
            } else if (stage == 2) {
                if (QImage(tmp->filePath("test single.webp")).size() != QSize(24, 32))
                    return QCoreApplication::exit(16);
                format->setCurrentIndex(format->findData("bmp"));
            } else if (stage == 3) {
                if (QImage(tmp->filePath("test single.bmp")).size() != QSize(24, 32))
                    return QCoreApplication::exit(17);
                list->item(1)->setCheckState(Qt::Checked);
                format->setCurrentIndex(format->findData("png"));
            } else if (stage == 4) {
                if (progress->value() != 1 || progress->maximum() != 2
                    || QImage(tmp->filePath("test single.png")).size() != QSize(24, 32)
                    || QFileInfo::exists(tmp->filePath("test p3-64.png")))
                    return QCoreApplication::exit(18);
                // 已有普通文件不能当目录，两个输出都应失败并保留原文件。
                dir->setText(file);
            } else {
                const bool ok = list->item(0)->text().contains(QStringLiteral(" · "))
                    && list->item(1)->text().contains(QStringLiteral(" · "))
                    && QImage(file).size() == QSize(64, 48);
                return QCoreApplication::exit(ok ? 0 : 19);
            }
            ++stage;
            start->click();
            if (stage == 4) start->click(); // 首个文件已提交，立即取消，不调度第二个。
        });
        poll->start(25);
        start->click();
    }
};

#include "batch_dialog_probe.moc"
