#include "ExtensionPackage.h"

#include "Config.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIODevice>
#include <QRegularExpression>
#include <QSettings>
#include <QStringList>
#include <QUrl>

namespace ExtPackage {

// 安装器会把 zip 和 .sha256 留在 components/，未配置源时也可离线安装。
// 精确版本优先，否则沿用按文件名倒序选取同前缀包的规则。
QString findLocalZip(const QString &appDir, const QString &prefix, const QString &version)
{
    const QDir dir(QDir(appDir).filePath(QStringLiteral("components")));
    if (!dir.exists())
        return {};

    const QString exact =
        dir.filePath(QStringLiteral("%1-%2.zip").arg(prefix, version));
    if (QFileInfo::exists(exact))
        return exact;

    const QStringList names =
        dir.entryList({QStringLiteral("%1-*.zip").arg(prefix)}, QDir::Files, QDir::Name | QDir::Reversed);
    return names.isEmpty() ? QString() : dir.filePath(names.first());
}

QByteArray Source::environmentValue() const
{
    const QByteArray value = qgetenv(environment);
    return value.isEmpty() ? qgetenv(legacyEnvironment) : value;
}

QString Source::resolve() const
{
    const QByteArray env = environmentValue();
    if (!env.isEmpty())
        return QString::fromUtf8(env).trimmed();

    const auto &settings = Config::instance().settings();
    const QString configured = settings.value(QLatin1String(settingsKey)).toString().trimmed();
    if (!configured.isEmpty())
        return configured;
    return findLocalZip(QCoreApplication::applicationDirPath(), QLatin1String(prefix),
                        QCoreApplication::applicationVersion());
}

bool Source::allowsDownload(const QUrl &url) const
{
    if (!url.isValid())
        return false;
    if (url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0)
        return true;
    // 只有环境变量指定的本机测试源允许 HTTP，配置文件不能放宽该限制。
    return url.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) == 0
           && !environmentValue().isEmpty()
           && (url.host() == QLatin1String("127.0.0.1")
               || url.host().compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0);
}

std::optional<QString> localPath(const QString &source)
{
    if (source.startsWith(QLatin1String("file://"), Qt::CaseInsensitive))
        return QUrl(source).toLocalFile();
    if (!source.contains(QLatin1String("://")) || QUrl(source).isLocalFile())
        return QDir::fromNativeSeparators(source);
    return std::nullopt;
}

QString readSha256(QIODevice &input)
{
    // 兼容只有摘要和附带文件名的 .sha256。
    return QString::fromUtf8(input.read(4096)).trimmed()
        .section(QLatin1Char(' '), 0, 0)
        .section(QLatin1Char('\t'), 0, 0);
}

QString appVersion()
{
#if defined(SOLEVIEW_VERSION)
    return QStringLiteral(SOLEVIEW_VERSION);
#elif defined(QUIKVIEW_VERSION)
    return QStringLiteral(QUIKVIEW_VERSION);
#else
    return QStringLiteral("0.0.0");
#endif
}

// "0.8.1" → {0,8,1}；预发布后缀与构建元数据一律忽略。
static QList<int> coreVersion(const QString &raw)
{
    QString v = raw.trimmed();
    if (v.startsWith(QLatin1Char('v')) || v.startsWith(QLatin1Char('V')))
        v.remove(0, 1);
    static const QRegularExpression suffix(QStringLiteral("[^0-9.]"));
    const int cut = v.indexOf(suffix);
    if (cut >= 0)
        v.truncate(cut);
    QList<int> out;
    for (const QString &p : v.split(QLatin1Char('.'), Qt::SkipEmptyParts)) {
        bool ok = false;
        out.append(p.toInt(&ok));
        if (!ok)
            out.append(0);
    }
    return out;
}

QString readVersionFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    const QString text = QString::fromUtf8(f.readAll());
    return text.section(QLatin1Char('\n'), 0, 0).trimmed();
}

bool versionCompatible(const QString &componentVersion)
{
    if (componentVersion.trimmed().isEmpty())
        return false;
    static const QList<int> main = coreVersion(appVersion());
    const QList<int> comp = coreVersion(componentVersion);
    if (main.size() < 2 || comp.size() < 2)
        return false;
    return main.at(0) == comp.at(0) && main.at(1) == comp.at(1);
}

} // namespace ExtPackage
