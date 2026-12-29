#include "PrintSettings.h"

#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <cstdio>

#define CHECK(condition) do { if (!(condition)) { \
    std::fprintf(stderr, "Failed line %d: %s\n", __LINE__, #condition); return 1; \
} } while (false)

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp(QCoreApplication::applicationDirPath() + "/printer-test-XXXXXX");
    CHECK(tmp.isValid());
    const QString path = tmp.filePath("isolated.ini");
    const QString local("Office");
    const QString saved = QStringLiteral("照片打印机 2");
    const QStringList both{saved, local};
    using namespace PrintSettings;
    {
        QSettings settings(path, QSettings::IniFormat);
        CHECK(!grayscale(settings) && lastPrinter(settings).isEmpty());
        const auto first = choose(lastPrinter(settings), local, both);
        CHECK(first.name == local && !first.fallback);
        remember(settings, saved, true);
    }
    QSettings settings(path, QSettings::IniFormat);
    CHECK(lastPrinter(settings) == saved && grayscale(settings));
    const auto multi = choose(lastPrinter(settings), local, both);
    CHECK(multi.name == saved && !multi.fallback);
    const auto onlyOne = choose(lastPrinter(settings), saved, {saved});
    CHECK(onlyOne.name == saved && !onlyOne.fallback);
    const auto removed = choose(lastPrinter(settings), local, {local});
    CHECK(removed.name == local && removed.fallback);
    const auto defaultGone = choose(lastPrinter(settings), "Offline", {local});
    CHECK(defaultGone.name == local && defaultGone.fallback);
    CHECK(choose(lastPrinter(settings), local, {}).name.isEmpty());
    // 仅解析候选设备（例如打开预览后取消），不能覆盖上一次成功记录。
    CHECK(lastPrinter(settings) == saved && grayscale(settings));
    remember(settings, local, false);
    CHECK(lastPrinter(settings) == local && !grayscale(settings));
    return 0;
}
