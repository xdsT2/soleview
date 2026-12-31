#pragma once

#include "TileStore.h"
#include "TileStoreSource.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QThread>
#include <functional>
#include <memory>

namespace TileFixture {

// #92：已落盘层改为后台异步读盘，测试统一用事件循环等回投，绝不赌时序。
inline bool waitUntil(const std::function<bool()> &pred, int timeoutMs = 8000)
{
    QElapsedTimer clock;
    clock.start();
    while (!pred()) {
        if (clock.elapsed() > timeoutMs) {
            return false;
        }
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        QThread::msleep(1);
    }
    return true;
}

// 等本源的已落盘读盘队列排空（待读 + 在飞都为 0）。
inline bool drainDiskReads(const std::shared_ptr<TileStoreSource> &src, int timeoutMs = 8000)
{
    return waitUntil([&]() {
        return src->pendingDiskReads() == 0 && src->inflightDiskReads() == 0;
    }, timeoutMs);
}

// 只翻转目标块倒数第二个字节，触发单块 CRC 失败，保留同一行带的其他块。
inline bool corruptTile(const TileStore::Key &key, int level, int tx, int ty)
{
    qint64 offset = 0;
    qint32 length = 0;
    if (!TileStore::tileBlobRange(key, level, tx, ty, &offset, &length) || length < 2)
        return false;

    QFile file(TileStore::bandPath(key, level, ty));
    const qint64 pos = offset + length - 2;
    char byte = 0;
    if (!file.open(QIODevice::ReadWrite) || !file.seek(pos) || !file.getChar(&byte))
        return false;
    return file.seek(pos) && file.putChar(char(byte ^ 0x5A));
}

} // namespace TileFixture
