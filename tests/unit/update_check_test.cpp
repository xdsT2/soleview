#include "Config.h"
#include "UpdateChecker.h"
#include "UpdateSource.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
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
    cfg.settings().setValue("etc/last_update_check", QDateTime::currentSecsSinceEpoch());
    CHECK(cfg.lastUpdateCheck() == 0);
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost, 0));
    qputenv("SOLEVIEW_UPDATE_URL", "http://127.0.0.1:" + QByteArray::number(server.serverPort()));
    auto &checker = UpdateChecker::instance();
    checker.findChild<QNetworkAccessManager *>()->setProxy(QNetworkProxy::NoProxy);
    int requests = 0, failures = 0, finishes = 0, updates = 0;
    QByteArray response = "403 Forbidden\r\nX-RateLimit-Remaining: 0\r\n\r\n{}";
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
            socket->readAll();
            ++requests;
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
    cfg.settings().sync();
    return 0;
}
