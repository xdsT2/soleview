#pragma once

#include <QByteArray>
#include <QtEndian>

namespace ImageBytes {

// 图像头可能只读了一个窗口。截断字段返回 0，用减法检查剩余长度，避免偏移相加溢出。
inline quint16 rd16(const QByteArray &data, int offset, bool le)
{
    if (offset < 0 || offset > data.size() - 2)
        return 0;
    const char *p = data.constData() + offset;
    return le ? qFromLittleEndian<quint16>(p) : qFromBigEndian<quint16>(p);
}

inline quint32 rd32(const QByteArray &data, int offset, bool le)
{
    if (offset < 0 || offset > data.size() - 4)
        return 0;
    const char *p = data.constData() + offset;
    return le ? qFromLittleEndian<quint32>(p) : qFromBigEndian<quint32>(p);
}

} // namespace ImageBytes
