#pragma once

#include <QJsonArray>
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

inline QUrl recent()
{
    return QUrl(QStringLiteral("https://api.github.com/repos/xdsT2/soleview/releases?per_page=30"));
}

struct Release {
    QString tag;
    QString page;
};

struct ReleaseList {
    bool valid = false;
    QList<Release> items;
};

inline Release fromObject(const QJsonObject &obj, bool prerelease, bool custom)
{
    const auto draft = obj.value(QStringLiteral("draft"));
    const auto pre = obj.value(QStringLiteral("prerelease"));
    const auto published = obj.value(QStringLiteral("published_at"));
    if ((!draft.isUndefined() && (!draft.isBool() || draft.toBool()))
        || (!pre.isUndefined() && !pre.isBool()) || pre.toBool() != prerelease
        || (!published.isUndefined() && published.toString().trimmed().isEmpty()))
        return {};

    // 本仓也用第四段数字标记测试构建，通道以发布者的 prerelease 标志为准。
    const QString tag = obj.value(QStringLiteral("tag_name")).toString().trimmed();
    static const QRegularExpression version(QStringLiteral(
        R"(\A[vV]?[0-9]{1,9}(?:\.[0-9]{1,9}){1,3}(-[0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*)?\z)"));
    if (tag.size() > 80)
        return {};
    const auto match = version.match(tag);
    if (!match.hasMatch() || (!prerelease && match.capturedLength(1) > 0))
        return {};

    if (!custom)
        return {tag, latest().resolved(QUrl(QStringLiteral("tag/") + tag)).toString()};
    const QUrl page(obj.value(QStringLiteral("html_url")).toString());
    const bool safe = page.isValid() && page.scheme() == QStringLiteral("https")
                      && !page.host().isEmpty() && page.userInfo().isEmpty();
    return {tag, safe ? page.toString() : QString()};
}

// 列表可为空，也可能全是草稿或其它通道。错误页、损坏的 JSON 不能算检查成功。
inline ReleaseList parseList(int status, const QByteArray &body, bool prerelease, bool custom = false)
{
    if (status != 200)
        return {};
    const auto doc = QJsonDocument::fromJson(body);
    if (!doc.isArray() && !(custom && doc.isObject()))
        return {};
    const auto array = doc.isArray() ? doc.array() : QJsonArray{doc.object()};
    ReleaseList result{array.isEmpty(), {}};
    for (const auto &entry : array) {
        const auto obj = entry.toObject();
        if (obj.value(QStringLiteral("draft")).toBool()
            || obj.value(QStringLiteral("published_at")).isNull()) {
            result.valid = true;
            continue;
        }
        const bool pre = obj.value(QStringLiteral("prerelease")).toBool();
        const Release release = fromObject(obj, pre, custom);
        if (release.tag.isEmpty())
            continue;
        result.valid = true;
        if (pre == prerelease)
            result.items.append(release);
    }
    return result;
}

// 不跟随网页跳转，也不从 HTML 猜版本。仅接受本仓正式版标签，链接由本地生成。
inline Release parse(int status, const QUrl &location, const QByteArray &body, bool custom = false)
{
    if (!custom && (status == 301 || status == 302 || status == 303
                    || status == 307 || status == 308)) {
        const QUrl target = latest().resolved(location);
        const QString prefix = QStringLiteral("/xdsT2/soleview/releases/tag/");
        if (!target.isValid() || target.scheme() != QStringLiteral("https")
            || target.host() != QStringLiteral("github.com") || target.port(443) != 443
            || !target.userInfo().isEmpty() || !target.path().startsWith(prefix, Qt::CaseInsensitive))
            return {};
        return fromObject({{QStringLiteral("tag_name"), target.path().mid(prefix.size())}}, false, false);
    } else if (status == 200) {
        return fromObject(QJsonDocument::fromJson(body).object(), false, custom);
    }
    return {};
}

inline bool due(qint64 now, qint64 success, qint64 failure)
{
    // 手动重查失败后按最新结果退避，异常的未来时间戳不阻止检查。
    if (failure > 0 && failure <= now && (failure >= success || success > now))
        return now - failure >= 3600;
    return success <= 0 || success > now || now - success >= 24 * 3600;
}

} // namespace UpdateSource
