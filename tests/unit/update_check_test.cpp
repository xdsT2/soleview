#include "Config.h"
#include "UpdateChecker.h"
#include "UpdateSource.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "%d: %s\n", __LINE__, #condition); return 1; } } while (0)

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    using namespace UpdateSource;
    const QString page = QStringLiteral("https://github.com/xdsT2/soleview/releases/tag/v0.9.5");
    CHECK(parse(302, QUrl(page), {}).tag == "v0.9.5");
    CHECK(parse(302, QUrl("/xdsT2/soleview/releases/tag/v0.9.5"), {}).page == page);
    CHECK(parse(200, {}, R"({"tag_name":"v0.9.5","html_url":"https://other.invalid"})").page == page);
    CHECK(parse(302, QUrl("https://other.invalid/xdsT2/soleview/releases/tag/v0.9.5"), {}).tag.isEmpty());
    CHECK(parse(302, QUrl("http://github.com/xdsT2/soleview/releases/tag/v0.9.5"), {}).tag.isEmpty());
    CHECK(parse(302, QUrl("/xdsT2/other/releases/tag/v0.9.5"), {}).tag.isEmpty());
    CHECK(parse(302, QUrl(page + "/file"), {}).tag.isEmpty());
    CHECK(parse(302, QUrl(page + "-beta"), {}).tag.isEmpty());
    CHECK(parse(200, {}, R"({"tag_name":"v0.9.6","draft":true})").tag.isEmpty());
    CHECK(parse(200, {}, R"({"tag_name":"v0.9.6","prerelease":true})").tag.isEmpty());
    CHECK(parse(200, {}, R"({"tag_name":"garbage"})").tag.isEmpty());
    CHECK(parse(200, {}, "<html>").tag.isEmpty());
    CHECK(parse(403, {}, R"({"tag_name":"v0.9.6"})").tag.isEmpty());
    CHECK(UpdateChecker::compareVersions("v1.0.0-rc.10", "1.0.0-rc.2") > 0);
    CHECK(UpdateChecker::compareVersions("1.0.0-rc.10+build", "v1.0.0-rc.10") == 0);
    CHECK(UpdateChecker::compareVersions("1.0.0-rc", "1.0.0-rc.1") < 0);
    CHECK(UpdateChecker::compareVersions("1.0.0-rc.12", "1.0.0") < 0);
    CHECK(UpdateChecker::compareVersions("1.0.0.1", "1.0.0") > 0);
    CHECK(!parseList(200, "{}", false).valid);
    CHECK(!parseList(403, "[]", true).valid);
    CHECK(!parseList(200, R"([{"tag_name":"v1.0-rc","prerelease":false}])", false).valid);
    CHECK(!parseList(200, R"([{"tag_name":"v1.0","prerelease":"false"}])", false).valid);
    CHECK(!parseList(200, R"([{"tag_name":"v1.0/other","prerelease":true}])", true).valid);
    CHECK(parseList(200, "[]", true).valid);
    const QByteArray feed = R"([
        {"tag_name":"v97.0.0-rc.2","prerelease":true},
        {"tag_name":"v98.0.0","prerelease":false},
        {"tag_name":"v100.0.0","prerelease":false,"draft":true},
        {"tag_name":"v100.0.0-rc.11","prerelease":true,"draft":true},
        {"tag_name":"v101.0.0","prerelease":true,"published_at":null},
        {"tag_name":"v101.0.0","prerelease":false,"published_at":null},
        {"tag_name":"v96.0.0.2","prerelease":true},
        {"tag_name":"v96.0.0","prerelease":false},
        {"tag_name":"v97.0.0-rc.10","prerelease":true,"html_url":"http://bad.invalid"},
        {"tag_name":"v97.0.0-rc.10","prerelease":true}
    ])";
    CHECK(parseList(200, feed, false).items.size() == 2);
    const auto pre = parseList(200, feed, true);
    CHECK(pre.items.size() == 4);
    CHECK(pre.items.at(2).page == "https://github.com/xdsT2/soleview/releases/tag/v97.0.0-rc.10");
    CHECK(parseList(200, feed, true, true).items.at(2).page.isEmpty());

    constexpr qint64 now = 1000000;
    CHECK(due(now, 0, 0) && due(now, now + 1, 0));
    CHECK(!due(now, now - 86399, 0) && due(now, now - 86400, 0));
    CHECK(!due(now, 0, now - 3599) && due(now, 0, now - 3600));
    CHECK(due(now, now - 4000, now - 3600));
    CHECK(!due(now, now + 1, now - 1));

    // 本地 HTTP 响应覆盖实际信号、手动接管、失败退避与配置写入时机。
    QTemporaryDir temp;
    CHECK(temp.isValid());
    qputenv("SOLEVIEW_CONFIG_PATH", temp.filePath("test.ini").toLocal8Bit());
    auto &cfg = Config::instance();
    CHECK(!cfg.prereleaseUpdates());
    cfg.settings().setValue("etc/last_update_check", QDateTime::currentSecsSinceEpoch());
    CHECK(cfg.lastUpdateCheck() == 0);
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost, 0));
    qputenv("SOLEVIEW_UPDATE_URL", "http://127.0.0.1:" + QByteArray::number(server.serverPort()));
    auto &checker = UpdateChecker::instance();
    checker.findChild<QNetworkAccessManager *>()->setProxy(QNetworkProxy::NoProxy);
    int requests = 0, failures = 0, finishes = 0, updates = 0;
    QPointer<QTcpSocket> pending;
    QByteArray response = "403 Forbidden\r\nX-RateLimit-Remaining: 0\r\n\r\n{}";
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            socket->readAll();
            ++requests;
            if (response.isEmpty()) {
                pending = socket;
                return;
            }
            socket->write("HTTP/1.1 " + response);
            socket->disconnectFromHost();
        });
    });
    QEventLoop wait;
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog, &QTimer::timeout, &wait, &QEventLoop::quit);
    QObject::connect(&checker, &UpdateChecker::finished, &wait, [&](bool manual) {
        if (manual) ++finishes;
        wait.quit();
    });
    QObject::connect(&checker, &UpdateChecker::checkFailed, &wait, [&](bool manual) {
        if (manual) ++failures;
    });
    QObject::connect(&checker, &UpdateChecker::updateAvailable, &wait,
                     [&](const QString &version, const QString &, bool manual) {
        if (manual && version == "v99.0.0") ++updates;
    });
    using Mode = UpdateChecker::Mode;
    CHECK(checker.check(Mode::Automatic));
    CHECK(!checker.check(Mode::Automatic));
    CHECK(checker.check(Mode::Manual));
    CHECK(!cfg.lastUpdateCheck() && !cfg.lastUpdateFailure());
    watchdog.start(5000);
    wait.exec();
    CHECK(requests == 1 && finishes == 1 && failures == 1);
    CHECK(!cfg.lastUpdateCheck() && cfg.lastUpdateFailure() > 0);
    CHECK(!cfg.settings().contains("etc/last_update_check"));
    CHECK(!checker.check(Mode::Automatic));
    response = "200 OK\r\nContent-Type: application/json\r\n\r\n{\"tag_name\":\"v99.0.0\"}";
    CHECK(checker.check(Mode::Manual));
    watchdog.start(5000);
    wait.exec();
    CHECK(requests == 2 && finishes == 2 && updates == 1);
    CHECK(cfg.lastUpdateCheck() > 0 && !cfg.lastUpdateFailure());
    CHECK(!checker.check(Mode::Automatic));
    const auto success = cfg.lastUpdateCheck();
    cfg.recordUpdateCheck(false, success + 10);
    CHECK(cfg.lastUpdateCheck() == success && cfg.lastUpdateFailure() == success + 10);

    int changed = 0, noUpdate = 0, notices = 0, lists = 0;
    QString newest;
    ReleaseList result;
    QObject::connect(&checker, &UpdateChecker::channelChanged, &wait, [&](bool) { ++changed; });
    QObject::connect(&checker, &UpdateChecker::listReady, &wait, [&](const ReleaseList &r) {
        ++lists;
        result = r;
    });
    QObject::connect(&checker, &UpdateChecker::upToDate, &wait, [&](bool) { ++noUpdate; });
    QObject::connect(&checker, &UpdateChecker::updateAvailable, &wait,
                     [&](const QString &v, const QString &, bool) { ++notices; newest = v; });
    const auto run = [&](Mode mode) {
        if (!checker.check(mode))
            return false;
        watchdog.start(5000);
        wait.exec();
        return watchdog.isActive() && !checker.isChecking();
    };
    const auto change = [&](bool pre) {
        cfg.settings().setValue("config/prerelease_updates", pre);
        checker.syncChannel();
    };
    const QByteArray json = "200 OK\r\nContent-Type: application/json\r\n\r\n";
    response = json + feed;
    CHECK(run(Mode::List));
    CHECK(lists == 1 && result.valid && result.items.size() == 2);
    CHECK(result.items[0].tag == "v98.0.0" && result.items[1].tag == "v96.0.0");
    CHECK(notices == 0 && cfg.lastUpdateFailure() == success + 10);
    change(true);
    CHECK(changed == 1 && checker.isPrerelease());
    CHECK(!cfg.lastUpdateCheck() && !cfg.lastUpdateFailure());
    CHECK(run(Mode::Automatic));
    CHECK(notices == 1 && newest == "v97.0.0-rc.10" && cfg.lastUpdateCheck() > 0);
    CHECK(!checker.check(Mode::Automatic));
    CHECK(run(Mode::List));
    CHECK(lists == 2 && result.items.size() == 3 && result.items[0].tag == newest);
    CHECK(result.items[1].tag == "v97.0.0-rc.2" && result.items[2].tag == "v96.0.0.2");
    CHECK(notices == 1);
    response = json + R"([{"tag_name":"v100.0.0","prerelease":false}])";
    CHECK(run(Mode::Manual) && noUpdate == 1 && notices == 1);
    response = json + R"([{"tag_name":"v0.0.0-beta","prerelease":true}])";
    CHECK(run(Mode::Manual) && noUpdate == 2 && notices == 1);
    const auto preSuccess = cfg.lastUpdateCheck();
    response = json + "<html>";
    CHECK(run(Mode::List) && lists == 3 && !result.valid && result.items.isEmpty());
    CHECK(!cfg.lastUpdateFailure());
    CHECK(run(Mode::Manual) && failures == 2 && cfg.lastUpdateFailure() > 0);
    response = "403 Forbidden\r\n\r\n{}";
    CHECK(run(Mode::Manual) && failures == 3 && !checker.check(Mode::Automatic));
    response = json + "[" + QByteArray(1024 * 1024, ' ') + "]";
    CHECK(run(Mode::Manual) && failures == 4 && !checker.check(Mode::Automatic));
    const auto preFailure = cfg.lastUpdateFailure();

    // 在途请求已抵达服务端。切回正式版必须立即释放按钮，旧结果不能写入任一通道。
    response.clear();
    const int previous = finishes;
    CHECK(checker.check(Mode::Manual) && !checker.check(Mode::List));
    watchdog.start(3000);
    while (!pending && watchdog.isActive())
        QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
    CHECK(pending && checker.isChecking());
    change(false);
    CHECK(changed == 2 && !checker.isChecking() && finishes == previous + 1);
    CHECK(cfg.lastUpdateCheck() == success && cfg.lastUpdateFailure() == success + 10);
    if (pending->state() == QAbstractSocket::ConnectedState) {
        pending->write("HTTP/1.1 " + json + feed);
        pending->disconnectFromHost();
    }
    response = json + feed;
    CHECK(run(Mode::Manual));
    CHECK(failures == 4 && notices == 2 && newest == "v98.0.0");
    CHECK(!cfg.lastUpdateFailure());
    change(true);
    CHECK(cfg.lastUpdateCheck() == preSuccess && cfg.lastUpdateFailure() == preFailure);
    // 按钮以外的配置变更也要在响应到达时校验，切换不能留下旧列表。
    CHECK(checker.check(Mode::List));
    cfg.settings().remove("config/prerelease_updates");
    watchdog.start(5000);
    wait.exec();
    CHECK(watchdog.isActive() && !checker.isPrerelease() && !checker.isChecking());
    CHECK(lists == 3 && notices == 2 && failures == 4);
    cfg.settings().setValue("config/check_updates", false);
    cfg.recordUpdateCheck(true, 1);
    CHECK(!checker.check(Mode::Automatic));
    cfg.settings().sync();
    return 0;
}
