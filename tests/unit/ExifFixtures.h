#pragma once

#include "FixtureBytes.h"

namespace Fixtures {

// #51 的彩色 TIFF 样本，IFD0 → Exif IFD → 可选的 Interop IFD。
// colorSpace < 0 省略 0xA001，interopIndex 为空时省略 0xA005。
inline QByteArray buildColorTiff(int colorSpace, const QByteArray &interopIndex)
{
    const bool hasInterop = !interopIndex.isEmpty();
    const int exifIfd = 26;  // 8 字节头 + 只有一条指针的 IFD0
    const int exifEntries = (colorSpace >= 0 ? 1 : 0) + (hasInterop ? 1 : 0);
    const int interopIfd = exifIfd + 2 + 12 * exifEntries + 4;

    QByteArray tiff;
    tiff.append("II", 2);
    wrLE16(tiff, 42);
    wrLE32(tiff, 8);

    // IFD0
    wrLE16(tiff, 1);
    wrLE16(tiff, 0x8769);
    wrLE16(tiff, 4);
    wrLE32(tiff, 1);
    wrLE32(tiff, quint32(exifIfd));
    wrLE32(tiff, 0);

    // Exif IFD
    wrLE16(tiff, quint16(exifEntries));
    if (colorSpace >= 0) {
        wrLE16(tiff, 0xA001);
        wrLE16(tiff, 3);            // SHORT
        wrLE32(tiff, 1);
        wrLE16(tiff, quint16(colorSpace));
        wrLE16(tiff, 0);           // 内联值高位补零
    }
    if (hasInterop) {
        wrLE16(tiff, 0xA005);
        wrLE16(tiff, 4);            // LONG
        wrLE32(tiff, 1);
        wrLE32(tiff, quint32(interopIfd));
    }
    wrLE32(tiff, 0);

    // Interop IFD
    if (hasInterop) {
        wrLE16(tiff, 1);
        wrLE16(tiff, 0x0001);
        wrLE16(tiff, 2);            // ASCII
        wrLE32(tiff, quint32(interopIndex.size()));
        QByteArray inlineVal = interopIndex.left(4);
        inlineVal.append(QByteArray(4 - inlineVal.size(), char(0)));
        tiff.append(inlineVal);
        wrLE32(tiff, 0);
    }
    return tiff;
}

} // namespace Fixtures
