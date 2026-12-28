#pragma once

#include "DecodeService.h"
#include "ImageCache.h"
#include "ImageProbe.h"
#include "OverviewPanel.h"

#include <QApplication>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdio>

namespace OverviewProbeChecks {

template<class Ready>
bool waitFor(Ready ready)
{
    QEventLoop loop;
    QTimer tick;
    QObject::connect(&tick, &QTimer::timeout, &loop, [&]() {
        if (ready())
            loop.quit();
    });
    tick.start(10);
    QTimer::singleShot(6000, &loop, &QEventLoop::quit);
    if (!ready())
        loop.exec();
    return ready();
}

// 自造小 JPEG，只在第一个 APP1 段写 IFD0.DateTime。拍摄时间要来自文件头，
// 不能使用文件系统的修改日期。
inline bool addDate(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    auto bytes = file.readAll();
    file.close();
    if (!bytes.startsWith(QByteArray::fromHex("ffd8")))
        return false;
    QByteArray app1 = QByteArray::fromHex(
        "457869660000" "49492a0008000000" "0100"
        "32010200140000001a000000" "00000000");
    app1.append("2018:02:03 09:10:11", 20);
    QByteArray marker = QByteArray::fromHex("ffe100");
    marker.append(static_cast<char>(app1.size() + 2));
    bytes.insert(2, marker + app1);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate)
           && file.write(bytes) == bytes.size();
}

inline int run(const QTemporaryDir &dir)
{
    using Mode = OverviewPanel::GroupMode;
    int failures = 0;
    auto check = [&](bool ok, const char *message) {
        if (!ok) {
            ++failures;
            std::fprintf(stderr, "FAIL overview: %s\n", message);
        }
    };
    auto save = [&](const QString &path, int w, const char *format) {
        QImage img(w, 20, QImage::Format_ARGB32);
        img.fill(qRgba(90, 120, 180, 210));
        check(img.save(path, format), "test image creation");
    };
    const auto small = dir.filePath("small.png");
    const auto large = dir.filePath("large.jpg");
    const auto missing = dir.filePath("missing.png");
    const auto wrong = dir.filePath("misnamed.jpg");
    save(small, 20, "PNG");
    save(large, 80, "JPEG");
    save(wrong, 40, "PNG");
    check(addDate(large), "JPEG date fixture");
    QHash<qsizetype, ImageProbeResult> seen;
    int delivered = 0;
    ImageCache cache;
    OverviewPanel panel(&cache);
    panel.resize(640, 400);
    auto *probe = panel.findChild<ImageProbe *>();
    if (!probe)
        return 1;
    QObject::connect(probe, &ImageProbe::probed, &panel,
                     [&](qsizetype index, const ImageProbeResult &entry) {
        seen.insert(index, entry);
        ++delivered;
        check(QThread::currentThread() == panel.thread(), "signal on the wrong thread");
    });
    const QStringList files{small, missing, large, wrong};
    panel.setFiles(files, 0);
    check(probe->isIdle(), "hidden panel scheduled file reads");

    auto &service = DecodeService::instance();
    service.beginInteractive();
    panel.show();
    panel.setGroupMode(Mode::Size, false);
    check(!probe->isIdle() && seen.isEmpty(), "freeze did not hold pending requests");
    check(panel.fileAtPosition(0) == 0 && panel.fileAtPosition(1) == 1,
          "grouping read files synchronously");
    service.endInteractive();
    check(waitFor([&]() { return probe->isIdle() && seen.size() == 4
                                && panel.fileAtPosition(0) == 2 && panel.fileAtPosition(1) == 3; }),
          "size order did not settle");
    check(seen.value(0).hasAlpha && seen.value(0).pixelSize == QSize(20, 20), "PNG size/alpha");
    check(!seen.value(1).hasSize(), "missing file must stay unknown");
    check(seen.value(2).shotDate == QDate(2018, 2, 3), "EXIF date");
    check(seen.value(3).pixelSize == QSize(40, 20), "wrong extension fallback");
    check(panel.currentIndex() == 0 && panel.currentPosition() == 2, "selection moved to another file");
    panel.selectGroupMode(Mode::Size);
    check(panel.fileAtPosition(0) == 0 && panel.fileAtPosition(3) == 1, "ascending / unknown last");
    panel.selectGroupMode(Mode::Date);
    check(panel.fileAtPosition(0) == 2 && panel.fileAtPosition(1) == 0, "date order");

    panel.hide();
    check(probe->isIdle(), "hidden panel still has pending probes");
    seen.clear();
    save(small, 122, "PNG");
    panel.show();
    check(waitFor([&]() { return probe->isIdle() && seen.size() == 4; }), "reopen did not revalidate");
    check(seen.value(0).pixelSize == QSize(122, 20), "stale dimensions after overwrite");
    panel.setGroupMode(Mode::Size, false);
    check(panel.fileAtPosition(0) == 0, "reopened size order");

    // 先让旧任务进入调度器，在事件循环有机会接收结果前替换整个列表。
    seen.clear();
    delivered = 0;
    panel.setFiles({large, wrong}, 1);
    panel.setFiles({small}, 0);
    check(waitFor([&]() { return probe->isIdle() && !seen.isEmpty(); }), "replacement list stalled");
    check(delivered == 1 && seen.value(0).pixelSize == QSize(122, 20),
          "old request delivered into replacement list");
    panel.setFiles(files, 1);
    panel.hide();
    check(probe->isIdle(), "close did not cancel");
    panel.setFiles({large}, 0);
    check(probe->isIdle(), "closed overview picked up work");
    return failures ? 1 : 0;
}

} // namespace OverviewProbeChecks
