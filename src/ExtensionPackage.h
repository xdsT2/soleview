#pragma once

#include <QByteArray>
#include <QString>

#include <optional>

class QIODevice;
class QUrl;

namespace ExtPackage {

// 两个组件各自提供键名和包名前缀，共用相同的查找顺序和下载限制。
struct Source {
    const char *environment;
    const char *legacyEnvironment;
    const char *settingsKey;
    const char *prefix;

    QString resolve() const;
    bool allowsDownload(const QUrl &url) const;

private:
    QByteArray environmentValue() const;
};

QString findLocalZip(const QString &appDir, const QString &prefix, const QString &version);
std::optional<QString> localPath(const QString &source);
QString readSha256(QIODevice &input);
QString appVersion();
bool versionCompatible(const QString &componentVersion);
QString readVersionFile(const QString &path);

} // namespace ExtPackage
