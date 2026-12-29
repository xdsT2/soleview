#pragma once

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

namespace UpdateSource {

inline QUrl latest()
{
    return QUrl(QStringLiteral("https://github.com/xdsT2/soleview/releases/latest"));
}

inline QUrl api()
{
    return QUrl(QStringLiteral("https://api.github.com/repos/xdsT2/soleview/releases/latest"));
}

struct Release {
    QString tag;
    QString page;
};

// 不跟随网页跳转，也不从 HTML 猜版本。仅接受本仓正式版标签，链接由本地生成。
inline Release parse(int status, const QUrl &location, const QByteArray &body, bool custom = false)
{
    QString tag;
    QString customPage;
    if (!custom && (status == 301 || status == 302 || status == 303
                    || status == 307 || status == 308)) {
        const QUrl target = latest().resolved(location);
        const QString prefix = QStringLiteral("/xdsT2/soleview/releases/tag/");
        if (!target.isValid() || target.scheme() != QStringLiteral("https")
            || target.host() != QStringLiteral("github.com") || target.port(443) != 443
            || !target.userInfo().isEmpty() || !target.path().startsWith(prefix, Qt::CaseInsensitive))
            return {};
        tag = target.path().mid(prefix.size());
    } else if (status == 200) {
        const QJsonObject obj = QJsonDocument::fromJson(body).object();
        if (obj.value(QStringLiteral("draft")).toBool()
            || obj.value(QStringLiteral("prerelease")).toBool())
            return {};
        tag = obj.value(QStringLiteral("tag_name")).toString().trimmed();
        if (custom) {
            const QUrl page(obj.value(QStringLiteral("html_url")).toString());
            if (page.isValid() && page.scheme() == QStringLiteral("https")
                && !page.host().isEmpty() && page.userInfo().isEmpty())
                customPage = page.toString();
        }
    }

    static const QRegularExpression stable(QStringLiteral(R"(\A[vV]?[0-9]{1,9}(?:\.[0-9]{1,9}){1,3}\z)"));
    if (!stable.match(tag).hasMatch())
        return {};
    return {tag, custom ? customPage : latest().resolved(QUrl(QStringLiteral("tag/") + tag)).toString()};
}

inline bool due(qint64 now, qint64 success, qint64 failure)
{
    // 手动重查失败后按最新结果退避，异常的未来时间戳不阻止检查。
    if (failure > 0 && failure <= now && (failure >= success || success > now))
        return now - failure >= 3600;
    return success <= 0 || success > now || now - success >= 24 * 3600;
}

} // namespace UpdateSource
