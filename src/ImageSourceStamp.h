#pragma once

#include <QDateTime>
#include <QFileInfo>

// 进程内缓存的文件快照。调用方决定是否允许访问磁盘（UNC 和包内虚拟路径
// 在主线程跳过）。同一 QFileInfo 复用一次查询，精度为毫秒，不改变磁盘缓存版本。
struct ImageSourceStamp
{
    qint64 bytes = -1;
    qint64 modifiedMs = 0;

    static ImageSourceStamp read(const QFileInfo &info)
    {
        if (!info.isFile())
            return {};
        const auto modified = info.lastModified();
        return {info.size(), modified.isValid() ? modified.toMSecsSinceEpoch() : 0};
    }

    bool matches(const ImageSourceStamp &other) const
    {
        return bytes >= 0 && bytes == other.bytes && modifiedMs == other.modifiedMs;
    }
};
