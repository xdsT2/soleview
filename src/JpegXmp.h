#pragma once

#include <QByteArray>
#include <QFile>
#include <QtEndian>

namespace JpegXmp {

// 顺序扫 JPEG 段，取第一份标准 XMP 包。不做整文件读：8K 原图动辄十几 MB，
// 识别走的是「打开图片」同一条热路径，只允许按段长 seek。
inline QByteArray readPacket(QFile &f)
{
    // APP1 签名末尾的 NUL 也属于签名，之后才是 XML。
    constexpr char kXmpSig[] = "http://ns.adobe.com/xap/1.0/";
    constexpr int kXmpSigLen = sizeof(kXmpSig);

    // JPEG 以 SOI 开头：FF D8。
    if (f.size() < 4)
        return {};
    f.seek(0);
    const QByteArray head = f.read(2);
    if (head.size() != 2 || head.at(0) != '\xFF' || head.at(1) != '\xD8')
        return {};

    qint64 pos = 2;
    const qint64 size = f.size();
    while (pos + 4 < size) {
        f.seek(pos);
        const QByteArray mk = f.read(2);
        if (mk.size() != 2 || static_cast<quint8>(mk.at(0)) != 0xFF)
            return {};
        const quint8 marker = static_cast<quint8>(mk.at(1));
        // 填充字节 FF FF…：向后跳过。
        if (marker == 0xFF) {
            pos += 1;
            continue;
        }
        // 无载荷标记。
        if (marker == 0xD8 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
            pos += 2;
            continue;
        }
        // 图像数据开始：XMP 只可能在它之前。
        if (marker == 0xDA || marker == 0xD9)
            return {};
        const QByteArray lenBytes = f.read(2);
        if (lenBytes.size() != 2)
            return {};
        const int segLen = qFromBigEndian<quint16>(lenBytes.constData());
        if (segLen < 2)
            return {};
        if (marker == 0xE1 && segLen >= 2 + kXmpSigLen + 4) {
            const QByteArray payload = f.read(segLen - 2);
            if (payload.size() == segLen - 2
                && payload.startsWith(QByteArray::fromRawData(kXmpSig, kXmpSigLen))) {
                return payload.mid(kXmpSigLen);
            }
        }
        pos += 2 + segLen;
    }
    return {};
}

} // namespace JpegXmp
