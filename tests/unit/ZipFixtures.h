#pragma once

#include "FixtureBytes.h"
#include "PsdPch.h"
#include "Psdminiz.h"

#include <QString>
#include <QVector>

namespace Fixtures {

struct ZipEntry {
    QString name;
    QByteArray raw;
    quint16 method = 0;  // 0 为存储，8 为 deflate
    quint16 flags = 0;
};

// 跳过 qCompress 的 4 字节原长和 2 字节 zlib 头。
// 保留旧样本末尾的 Adler-32，解码器在 deflate 流结束处停止。
inline QByteArray rawDeflate(const QByteArray &in)
{
    const QByteArray stream = qCompress(in);
    return stream.size() > 6 ? stream.mid(6) : in;
}

inline QByteArray buildZip(const QVector<ZipEntry> &entries)
{
    QByteArray body, directory;
    for (const ZipEntry &entry : entries) {
        const quint32 offset = quint32(body.size());
        const QByteArray name = entry.name.toUtf8();
        const QByteArray &raw = entry.raw;
        const QByteArray payload = entry.method == 8 ? rawDeflate(raw) : raw;
        const quint32 crc = quint32(mz_crc32(MZ_CRC32_INIT,
            reinterpret_cast<const unsigned char *>(raw.constData()), size_t(raw.size())));

        // 局部头与中央目录的这组字段须一致。
        const auto fields = [&](QByteArray &out) {
            wrLE16(out, 20);  // 解压所需版本
            wrLE16(out, entry.flags);
            wrLE16(out, entry.method);
            wrLE16(out, 0);   // 修改时间
            wrLE16(out, 0);   // 修改日期
            wrLE32(out, crc);
            wrLE32(out, quint32(payload.size()));
            wrLE32(out, quint32(raw.size()));
            wrLE16(out, quint16(name.size()));
            wrLE16(out, 0);   // 扩展字段长度
        };

        wrLE32(body, 0x04034b50);
        fields(body);
        body.append(name);
        body.append(payload);

        wrLE32(directory, 0x02014b50);
        wrLE16(directory, 20);  // 制作版本
        fields(directory);
        wrLE16(directory, 0);   // 注释长度
        wrLE16(directory, 0);   // 起始磁盘
        wrLE16(directory, 0);   // 内部属性
        wrLE32(directory, 0);   // 外部属性
        wrLE32(directory, offset);
        directory.append(name);
    }

    const quint32 start = quint32(body.size());
    body.append(directory);
    wrLE32(body, 0x06054b50);  // EOCD
    wrLE16(body, 0);
    wrLE16(body, 0);
    wrLE16(body, quint16(entries.size()));
    wrLE16(body, quint16(entries.size()));
    wrLE32(body, quint32(directory.size()));
    wrLE32(body, start);
    wrLE16(body, 0);
    return body;
}

} // namespace Fixtures
