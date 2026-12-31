#pragma once

#include "ExtensionPackage.h"

#include <QObject>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace ExtPackage {

// 安装向导与应用内安装共用同一组文件，安装状态只看文件，不依赖注册表。
struct Component {
    Source source;
    const char *exeName;
    const char *versionName;

    QString exePath() const;
    QString versionFilePath() const;
};

enum class State {
    NotInstalled = 0,
    Installing,
    Installed,
    Failed,
};

struct Status {
    State state = State::NotInstalled;
    QString version;      // 已安装组件的版本
    QString path;         // 组件程序的绝对路径
    QString error;        // 失败原因（可展示）
    int percent = 0;      // 安装进度 0-100
    bool compatible = true;   // 版本是否与主程序可用（major.minor 一致）
};

// 每个组件独立持有网络请求、计时器和进度；只复用安装流程。
class Installer : public QObject
{
    Q_OBJECT
public:
    Status status() const;
    QString sourceUrl() const;
    bool sourceConfigured() const;
    static bool versionCompatible(const QString &componentVersion);

    // 本地或网络 zip 均要求同址 .sha256，校验成功才解包。
    void startInstall();
    void cancelInstall();
    bool uninstall(QString *error);

signals:
    void changed();
    void progressChanged(int percent);

protected:
    explicit Installer(const Component &component, QObject *parent);
    // 保留两个 Manager 各自的 Qt 翻译上下文，按当前语言即时取词。
    enum class Message {
        Timeout, MissingSource, NetworkShare, RequireHttps, DownloadTooLarge,
        ConnectionHint, TimeoutHint, NotFoundHint, DownloadFailed, DownloadFailedWithHint,
        InvalidDownload, MissingChecksum, CannotReadPackage, InvalidPackage,
        InvalidChecksum, ChecksumMismatch, TempWrite, TempRead, InvalidZip,
        MissingFiles, ExtractFailed, InvalidExecutable, VersionMismatch,
        DirectoryNotWritable, WriteFailed, ReplaceBusy, RemoveBusy, RenameFailed,
        UninstallBusy
    };
    virtual QString message(Message id) const = 0;

private:
    void stopDownload();
    QNetworkReply *download(const QUrl &url);
    void setFailure(const QString &message);
    void finishInstallFromFile(const QString &zipPath, const QString &shaPath);
    void verifyAndExtract(const QByteArray &zipBytes, const QString &expectedSha);

    const Component m_component;
    QNetworkAccessManager *m_net = nullptr;
    QNetworkReply *m_reply = nullptr;
    QNetworkReply *m_shaReply = nullptr;
    QTimer *m_timeout = nullptr;
    State m_state = State::NotInstalled;
    QString m_error;
    int m_percent = 0;
};

} // namespace ExtPackage
