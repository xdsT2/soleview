#include "SettingsDialog.h"
#include "Config.h"

#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

QString SettingsDialog::settingsIniPath() const
{
    return QFileInfo(Config::instance().settings().fileName()).absoluteFilePath();
}

bool SettingsDialog::isValidSettingsFile(const QString &path, QString *error) const
{
    const auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return fail(QStringLiteral("无法读取文件"));
    }
    const QString text = QString::fromUtf8(f.readAll());
    f.close();

    // ① QSettings 能解析（手改坏的 ini 会在 status 上暴露）：空文件也拒绝。
    {
        QSettings probe(path, QSettings::IniFormat);
        if (probe.status() != QSettings::NoError)
            return fail(QStringLiteral("QSettings 解析失败"));
        if (probe.allKeys().isEmpty())
            return fail(QStringLiteral("没有可读键"));
    }

    // ② 必须含 [config] 段（SoleView 的业务键全在这一段下）。
    bool hasConfigSection = false;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        if (line.trimmed().compare(QStringLiteral("[config]"), Qt::CaseInsensitive) == 0) {
            hasConfigSection = true;
            break;
        }
    }
    if (!hasConfigSection)
        return fail(QStringLiteral("缺少 [config] 段"));

    // ③ 至少 5 个本项目已知键：防止把别的软件的 ini 当设置吃进来。
    //    只做「键名出现过」的粗判——这里的目的不是逐键校值，而是来源识别。
    static const char *const kKnownKeys[] = {
        "two_page_cover", "arrow_keys_scroll", "image_editor", "photo_folder_1",
        "photo_folder_2", "click_side_pageturn", "canvas_bg", "interpolation",
        "edge_action", "default_zoom", "show_side_arrow", "fit_window_to_image",
        "disable_screensaver", "pageturn_wav", "raw_thumbnail", "language",
        "theme", "cache_size_mb", "blur_material", "slideshow_interval_ms",
    };
    int hits = 0;
    for (const char *key : kKnownKeys) {
        if (text.contains(QString::fromLatin1(key)))
            ++hits;
    }
    if (hits < 5)
        return fail(QStringLiteral("已知键不足 5 个（命中 %1）").arg(hits));
    return true;
}

bool SettingsDialog::exportSettingsTo(const QString &path, QString *error)
{
    // 导出前先把内存里的即时项落盘，导出的才是「界面上看到的当前配置」。
    Config::instance().settings().sync();
    const QString src = settingsIniPath();
    QFile in(src);
    if (!in.open(QIODevice::ReadOnly))
        return false;
    const QByteArray data = in.readAll();
    in.close();

    // QSaveFile：先写临时文件再原子替换，导出到已存在的旧文件也不会写一半。
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error)
            *error = out.errorString();
        return false;
    }
    if (out.write(data) != data.size() || !out.commit()) {
        if (error)
            *error = out.errorString();
        return false;
    }
    return true;
}

bool SettingsDialog::applyImportedSettings(const QString &path, QString *error)
{
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error)
            *error = in.errorString();
        return false;
    }
    const QByteArray data = in.readAll();
    in.close();

    const QString dest = settingsIniPath();
    // 备份：导入前的原配置整份留存，导入失败/回滚都有据可查。
    if (QFileInfo::exists(dest)) {
        const QString bak = dest + QStringLiteral(".bak-")
                            + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMddHHmm"));
        QFile::remove(bak);
        if (!QFile::copy(dest, bak)) {
            if (error)
                *error = QStringLiteral("备份原配置失败");
            return false;
        }
    }
    // 覆盖写入同样走 QSaveFile：失败时原文件仍在，不会出现半个 ini。
    QSaveFile out(dest);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error)
            *error = out.errorString();
        return false;
    }
    if (out.write(data) != data.size() || !out.commit()) {
        if (error)
            *error = out.errorString();
        return false;
    }
    // 让运行中的 Config 立刻改为读新文件：不重启也能回读正确；
    // 真正「生效」仍需重启（本单明确不做立即生效）。
    Config::instance().reopenSettings();
    return true;
}

void SettingsDialog::exportSettingsPath(const QString &path)
{
    QString err;
    if (!exportSettingsTo(path, &err)) {
        showSettingsToast(pageSetioTr("导出失败"), false);
        return;
    }
    showSettingsToast(pageSetioTr("设置已导出"), true);
}

bool SettingsDialog::importSettingsPath(const QString &path)
{
    if (m_folderDebounce)
        m_folderDebounce->stop();
    // 先把队列里的即时项写完，再动文件：否则导入后旧内存值会被后续 sync 带回去。
    flushPendingTheme();
    QString err;
    if (!flushPendingWrites(&err)) {
        showSettingsToast(pageSetioTr("导入失败，原配置未改动"), false);
        return false;
    }
    if (!isValidSettingsFile(path, &err)) {
        showSettingsToast(pageSetioTr("不是有效的 SoleView 设置文件"), false);
        return false;
    }
    if (!applyImportedSettings(path, &err)) {
        showSettingsToast(pageSetioTr("导入失败，原配置未改动"), false);
        return false;
    }
    // 界面回填成导入后的值，并把待保存基线重置——避免关闭设置时把旧值又写回去。
    loadFromConfig();
    loadDockEditor();
    captureImgProcBaseline();
    capturePendingBaseline(0);
    updatePendingNote();
    showSettingsToast(pageSetioTr("导入成功，重启 SoleView 后生效"), true);
    return true;
}

void SettingsDialog::onExportSettings()
{
    const QString defName = QStringLiteral("soleview-settings-%1.ini")
                                .arg(QDate::currentDate().toString(QStringLiteral("yyyyMMdd")));
    const QString defDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString path = QFileDialog::getSaveFileName(
        this, pageSetioTr("导出设置"), defDir.isEmpty() ? defName : defDir + QLatin1Char('/') + defName,
        pageSetioTr("SoleView 设置 (*.ini)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".ini"), Qt::CaseInsensitive))
        path += QStringLiteral(".ini");
    exportSettingsPath(path);
}

void SettingsDialog::onImportSettings()
{
    QString path = QFileDialog::getOpenFileName(
        this, pageSetioTr("导入设置"), QFileInfo(settingsIniPath()).absolutePath(),
        pageSetioTr("SoleView 设置 (*.ini);;所有文件 (*)"));
    if (path.isEmpty())
        return;
    importSettingsPath(path);
}
