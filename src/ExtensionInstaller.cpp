#include "ExtensionInstaller.h"

#include "ZipArchive.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QTemporaryFile>
#include <QTimer>
#include <QUrl>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace ExtPackage {
namespace {

constexpr int kMaxPackageBytes = 64 * 1024 * 1024;
constexpr int kTransferTimeoutMs = 15000;

} // namespace

Installer::Installer(const Component &component, QObject *parent)
    : QObject(parent), m_component(component)
{
    m_net = new QNetworkAccessManager(this);
    m_timeout = new QTimer(this);
    m_timeout->setSingleShot(true);
    m_timeout->setInterval(kTransferTimeoutMs);
    connect(m_timeout, &QTimer::timeout, this, [this]() {
        if (m_state != State::Installing)
            return;
        if (m_reply || m_shaReply)
            setFailure(message(Message::Timeout));
    });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this]() {
        if (m_net)
            m_net->disconnect(this);
        stopDownload();
        delete m_net;
        m_net = nullptr;
    });
}

QString Component::exePath() const
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(QLatin1String(exeName));
}

QString Component::versionFilePath() const
{
    return QDir(QCoreApplication::applicationDirPath()).filePath(QLatin1String(versionName));
}

bool Installer::versionCompatible(const QString &componentVersion)
{
    return ExtPackage::versionCompatible(componentVersion);
}

Status Installer::status() const
{
    Status s;
    s.error = m_error;
    s.percent = m_percent;
    if (m_state == State::Installing) {
        s.state = State::Installing;
    } else if (QFile::exists(m_component.exePath())) {
        s.state = State::Installed;
        s.version = ExtPackage::readVersionFile(m_component.versionFilePath());
        if (s.version.isEmpty())
            s.version = QStringLiteral("未知");
        s.path = m_component.exePath();
        s.compatible = versionCompatible(s.version);
    } else if (m_state == State::Failed) {
        s.state = State::Failed;
    } else {
        s.state = State::NotInstalled;
    }
    return s;
}

QString Installer::sourceUrl() const
{
    return m_component.source.resolve();
}

bool Installer::sourceConfigured() const
{
    return !sourceUrl().isEmpty();
}

void Installer::stopDownload()
{
    for (auto *reply : {m_reply, m_shaReply}) {
        if (reply) {
            reply->disconnect(this);
            reply->abort();
            reply->deleteLater();
        }
    }
    m_reply = m_shaReply = nullptr;
    m_timeout->stop();
}

QNetworkReply *Installer::download(const QUrl &url)
{
    QNetworkRequest request{url};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(kTransferTimeoutMs);
    m_timeout->start();
    return m_net->get(request);
}

void Installer::setFailure(const QString &message)
{
    stopDownload();
    m_state = State::Failed;
    m_error = message;
    m_percent = 0;
    emit changed();
}

void Installer::cancelInstall()
{
    if (m_state != State::Installing)
        return;
    stopDownload();
    // 取消不记为失败，已有组件的可用状态继续由文件决定。
    m_state = State::NotInstalled;
    m_error.clear();
    m_percent = 0;
    emit changed();
}

void Installer::startInstall()
{
    if (!m_net || m_state == State::Installing)
        return;
    m_error.clear();
    m_percent = 0;

    const QString source = sourceUrl();
    if (source.isEmpty()) {
        setFailure(message(Message::MissingSource));
        return;
    }

    if (source.startsWith(QLatin1String("\\\\")) || source.startsWith(QLatin1String("//"))) {
        setFailure(message(Message::NetworkShare));
        return;
    }

    m_state = State::Installing;
    emit changed();

    if (const auto zipPath = ExtPackage::localPath(source)) {
        m_percent = 100;
        emit progressChanged(m_percent);
        finishInstallFromFile(*zipPath, *zipPath + QStringLiteral(".sha256"));
        return;
    }

    const QUrl srcUrl(source);
    if (!m_component.source.allowsDownload(srcUrl)) {
        setFailure(message(Message::RequireHttps));
        return;
    }

    m_reply = download(srcUrl);
    connect(m_reply, &QNetworkReply::downloadProgress, this,
            [this](qint64 got, qint64 total) {
                if (m_state != State::Installing)
                    return;
                m_timeout->start();
                if (total > 0) {
                    // 下载只占进度的 90%，剩下 10% 留给校验与写盘。
                    const int p = static_cast<int>(qMin<qint64>(90, got * 90 / total));
                    if (p != m_percent) {
                        m_percent = p;
                        emit progressChanged(m_percent);
                    }
                }
                if (got > kMaxPackageBytes) {
                    setFailure(message(Message::DownloadTooLarge));
                }
            });

    connect(m_reply, &QNetworkReply::finished, this, [this, srcUrl]() {
        QNetworkReply *r = m_reply;
        m_reply = nullptr;
        if (!r)
            return;
        r->deleteLater();
        if (m_state != State::Installing)
            return;
        if (r->error() != QNetworkReply::NoError) {
            // Qt 的 errorString 是英文原文，这里按常见错误补一句「怎么办」，
            // 免得用户只看到 Connection refused 不知道要不要重试。
            QString hint;
            switch (r->error()) {
            case QNetworkReply::ConnectionRefusedError:
            case QNetworkReply::HostNotFoundError:
            case QNetworkReply::RemoteHostClosedError:
                hint = message(Message::ConnectionHint);
                break;
            case QNetworkReply::TimeoutError:
            case QNetworkReply::OperationCanceledError:
                hint = message(Message::TimeoutHint);
                break;
            case QNetworkReply::ContentNotFoundError:
                hint = message(Message::NotFoundHint);
                break;
            default:
                break;
            }
            if (hint.isEmpty())
                setFailure(message(Message::DownloadFailed).arg(r->errorString()));
            else
                setFailure(message(Message::DownloadFailedWithHint).arg(hint, r->errorString()));
            return;
        }
        const QByteArray bytes = r->readAll();
        if (bytes.isEmpty() || bytes.size() > kMaxPackageBytes) {
            setFailure(message(Message::InvalidDownload));
            return;
        }

        // 先取同址 .sha256；没有摘要就没有可信校验，一律按校验失败处理。
        QUrl shaUrl(srcUrl);
        shaUrl.setPath(shaUrl.path() + QStringLiteral(".sha256"));
        m_shaReply = download(shaUrl);
        connect(m_shaReply, &QNetworkReply::finished, this, [this, bytes]() {
            QNetworkReply *sr = m_shaReply;
            m_shaReply = nullptr;
            if (!sr)
                return;
            sr->deleteLater();
            if (m_state != State::Installing)
                return;
            m_timeout->stop();
            if (sr->error() != QNetworkReply::NoError) {
                setFailure(message(Message::MissingChecksum));
                return;
            }
            verifyAndExtract(bytes, ExtPackage::readSha256(*sr));
        });
    });
}

void Installer::finishInstallFromFile(const QString &zipPath, const QString &shaPath)
{
    QFile z(zipPath);
    if (!z.open(QIODevice::ReadOnly)) {
        setFailure(message(Message::CannotReadPackage).arg(zipPath));
        return;
    }
    if (z.size() <= 0 || z.size() > kMaxPackageBytes) {
        setFailure(message(Message::InvalidPackage));
        return;
    }
    const QByteArray bytes = z.readAll();
    z.close();
    QFile s(shaPath);
    QString sha;
    if (s.open(QIODevice::ReadOnly | QIODevice::Text)) {
        sha = ExtPackage::readSha256(s);
        s.close();
    }
    verifyAndExtract(bytes, sha);
}

void Installer::verifyAndExtract(const QByteArray &zipBytes, const QString &expectedSha)
{
    if (expectedSha.size() != 64) {
        setFailure(message(Message::InvalidChecksum));
        return;
    }
    const QString actual = QString::fromLatin1(
        QCryptographicHash::hash(zipBytes, QCryptographicHash::Sha256).toHex());
    if (actual.compare(expectedSha, Qt::CaseInsensitive) != 0) {
        setFailure(message(Message::ChecksumMismatch));
        return;
    }

    // ZipArchive 只认文件：使用独占临时文件落盘后再解析并复核摘要。
    const QString tmpDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    const QString pattern = QLatin1String(m_component.source.prefix) + QStringLiteral("-XXXXXX.zip");
    QTemporaryFile tmp(QDir(tmpDir).filePath(pattern));
    if (!tmp.open() || tmp.write(zipBytes) != zipBytes.size() || !tmp.flush()) {
        setFailure(message(Message::TempWrite));
        return;
    }
    const QString tmpZip = tmp.fileName();
    tmp.close();

    {
        QFile verifyFile(tmpZip);
        if (!verifyFile.open(QIODevice::ReadOnly)) {
            setFailure(message(Message::TempRead));
            return;
        }
        QCryptographicHash hasher(QCryptographicHash::Sha256);
        if (!hasher.addData(&verifyFile)
            || QString::fromLatin1(hasher.result().toHex()).compare(expectedSha, Qt::CaseInsensitive) != 0) {
            setFailure(message(Message::ChecksumMismatch));
            return;
        }
    }

    ZipArchive zip;
    QString zipError;
    if (!zip.open(tmpZip, &zipError)) {
        setFailure(message(Message::InvalidZip).arg(zipError));
        return;
    }

    int exeIndex = -1;
    int verIndex = -1;
    for (int i = 0; i < zip.entries().size(); ++i) {
        const QString name = zip.entries().at(i).name;
        const QString leaf = name.section(QLatin1Char('/'), -1);
        if (leaf.compare(QLatin1String(m_component.exeName), Qt::CaseInsensitive) == 0)
            exeIndex = i;
        else if (leaf.compare(QLatin1String(m_component.versionName), Qt::CaseInsensitive) == 0)
            verIndex = i;
    }
    if (exeIndex < 0 || verIndex < 0) {
        zip.close();
        setFailure(message(Message::MissingFiles));
        return;
    }

    QString readError;
    const QByteArray exeBytes = zip.read(zip.entries().at(exeIndex), &readError);
    const QByteArray verBytes = zip.read(zip.entries().at(verIndex), &readError);
    zip.close();
    tmp.remove();
    if (exeBytes.isEmpty() || verBytes.isEmpty()) {
        setFailure(message(Message::ExtractFailed).arg(readError));
        return;
    }
    // 最低限度的真实性检查：必须是 PE 可执行文件。
    if (exeBytes.size() < 1024 || !exeBytes.startsWith(QByteArray("MZ"))) {
        setFailure(message(Message::InvalidExecutable));
        return;
    }
    const QString version = QString::fromUtf8(verBytes).section(QLatin1Char('\n'), 0, 0).trimmed();
    if (!versionCompatible(version)) {
        setFailure(message(Message::VersionMismatch)
                       .arg(version.isEmpty() ? QStringLiteral("未知") : version, ExtPackage::appVersion()));
        return;
    }

    // 落盘：先在安装目录写临时文件（能立刻暴露「目录不可写」），再替换正式文件。
    const QString dir = QCoreApplication::applicationDirPath();
    const QString exeTmp = m_component.exePath() + QStringLiteral(".new");
    QFile out(exeTmp);
    if (!out.open(QIODevice::WriteOnly)) {
        setFailure(message(Message::DirectoryNotWritable)
                       .arg(QDir::toNativeSeparators(dir)));
        return;
    }
    const bool wrote = out.write(exeBytes) == exeBytes.size();
    out.close();
    if (!wrote) {
        QFile::remove(exeTmp);
        setFailure(message(Message::WriteFailed));
        return;
    }

    const QString exeFinal = m_component.exePath();
#ifdef Q_OS_WIN
    const std::wstring tmpW = QDir::toNativeSeparators(exeTmp).toStdWString();
    const std::wstring finalW = QDir::toNativeSeparators(exeFinal).toStdWString();
    if (!MoveFileExW(tmpW.c_str(), finalW.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        QFile::remove(exeTmp);
        setFailure(message(Message::ReplaceBusy));
        return;
    }
#else
    if (QFile::exists(exeFinal) && !QFile::remove(exeFinal)) {
        QFile::remove(exeTmp);
        setFailure(message(Message::RemoveBusy));
        return;
    }
    if (!QFile::rename(exeTmp, exeFinal)) {
        QFile::remove(exeTmp);
        setFailure(message(Message::RenameFailed));
        return;
    }
#endif

    QFile vf(m_component.versionFilePath());
    if (vf.open(QIODevice::WriteOnly | QIODevice::Text)) {
        vf.write(version.toUtf8() + '\n');
        vf.write(actual.toUtf8() + '\n');
        vf.close();
    }

    m_state = State::Installed;
    m_error.clear();
    m_percent = 100;
    emit progressChanged(m_percent);
    emit changed();
}

bool Installer::uninstall(QString *error)
{
    if (m_state == State::Installing)
        cancelInstall();
    const QString path = m_component.exePath();
    const bool installed = QFile::exists(path);
    if (installed && !QFile::remove(path)) {
        if (error)
            *error = message(Message::UninstallBusy);
        return false;
    }
    QFile::remove(m_component.versionFilePath());
    m_state = State::NotInstalled;
    m_error.clear();
    if (installed)
        m_percent = 0;
    emit changed();
    return true;
}

} // namespace ExtPackage
