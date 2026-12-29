#pragma once

#include "UpdateSource.h"

#include <QObject>
#include <QRect>
#include <QSize>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;
class QWidget;

// 正式版检查优先走网页 latest。预发布或手动查阅版本列表才请求 Releases 列表。
//
// 设计约束（HANDOFF 第 10 期）：
//  - 网络走 QNetworkAccessManager，默认使用系统代理；请求 8s 超时。
//  - 自动检查在启动后延迟 5s 才发，成功后 24h、失败后 1h 再允许启动检查。
//  - 自动失败静默，手动失败提示稍后重试。
//  - 版本比较是逐段数字比较，不按字符串比（0.10.0 > 0.9.9）。
class UpdateChecker : public QObject
{
    Q_OBJECT
public:
    enum class Mode { Manual, Automatic, List };

    static UpdateChecker &instance();

    // 手动检查可复用在途的自动请求。列表只用于查看发布说明，不触发通知或频控。
    bool check(Mode mode);
    void syncChannel();
    bool isPrerelease() const { return m_prerelease; }
    bool isChecking() const { return m_reply != nullptr; }

    // 版本比较：a < b → -1，a == b → 0，a > b → 1。
    // 规则：剥掉前缀 v/V 与 +build 元数据；核心段按数字逐段比，缺段按 0；
    // 同号时预发布（0.4.0-dev）低于正式版（0.4.0）。
    static int compareVersions(const QString &a, const QString &b);
    static bool isNewer(const QString &candidate, const QString &current);

signals:
    void channelChanged(bool prerelease);
    void started(UpdateChecker::Mode mode);
    void listReady(const UpdateSource::ReleaseList &releases);
    // 一次检查结束（任何结果都发），用于恢复「检查更新」按钮。
    void finished(bool manual);
    // version 已带 v 前缀（如 v0.4.1），url 为 Release 页面。
    void updateAvailable(const QString &version, const QString &url, bool manual);
    void upToDate(bool manual);
    void checkFailed(bool manual);

private:
    explicit UpdateChecker(QObject *parent = nullptr);

    enum class Source { Web, Api, Custom };
    void request(Source source, const QUrl &url);
    void onReplyFinished();
    void onTimeout();

    QNetworkAccessManager *m_nam = nullptr;
    QNetworkReply *m_reply = nullptr;
    QTimer *m_timeout = nullptr;
    Source m_source = Source::Web;
    Mode m_mode = Mode::Automatic;
    bool m_prerelease = false;
    bool m_timedOut = false;
};

// 把 UpdateChecker 的结果变成顶部提示条。
// 手动/自动共用：有新版都提示（带「前往下载」），失败/已最新只在手动检查时提示。
class UpdateNotifier : public QObject
{
    Q_OBJECT
public:
    explicit UpdateNotifier(QWidget *fallbackAnchor, QObject *parent = nullptr);

private:
    QWidget *targetAnchor() const;

    QWidget *m_fallback = nullptr;
};

// 顶部更新提示条的几何唯一真源（2026-12-06：不再铺满顶部热区、固定避让顶栏）。
// 提示条只是锚点窗口里的一个子控件，所以窗口尺寸变化时必须按这里重排；
// 单独拆出来也方便离屏单测核对「不与顶栏 0..38 重叠」。
namespace UpdateToastGeometry {
// 胶囊高（px）。比桌面 Toast 的 30px 略矮 2px，让主窗口提示条落在 48..75，
// 正好停在顶部居中 Toast 槽（y=76 起）之上，两个浮层同时出现也不叠字。
constexpr int kPlateHeight = 28;

// 锚点窗口是否带顶栏时胶囊的上沿（锚点客户区坐标）：
// 主窗口 48（38px 顶栏 + 10px 间距之下，顶栏展开/滑入/收起都不会压到它）；
// 设置对话框等无顶栏弹窗 12。
int topFor(bool anchorHasTopBar);

// 胶囊自身矩形：宽度按内容算（不超过锚点宽 - 24），水平居中，竖向按 topFor。
QRect rectFor(const QSize &anchorSize, int plateWidth, bool anchorHasTopBar);
} // namespace UpdateToastGeometry
