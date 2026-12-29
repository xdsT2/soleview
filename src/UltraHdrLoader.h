#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QImage>
#include <QString>

#include "LoadError.h"
#include "HdrFrame.h"
#include <atomic>

// Ultra HDR JPEG（Google 增益图格式）解码。
//
// 这类文件的扩展名就是 .jpg/.jpeg：一张 SDR 主图 + 一张增益图 + XMP 元数据。
// 普通 JPEG 走原有 QImageReader 路径，本模块只负责「探测到增益图」的那部分：
// 由 libultrahdr（MIT + Apache-2.0）合成线性 HDR，再交给 HdrPreview 的
// 自动曝光 + 曲线出 8bit SDR 预览，与 .hdr/.exr 完全同一条口径。
//
// 缩略图/批量转换等路径不需要走这里：SDR 主图本身就能满足那些场景。
namespace UltraHdrLoader {

// 复用瓦片探测已经保存的 APP1 / APP2 段。这里只用于分派，解码器仍须校验增益图。
inline bool hasGainMapMarker(QByteArrayView bytes)
{
    return bytes.contains("hdrgm:") || bytes.contains("GainMap")
        || bytes.contains("hdr-gain-map") || bytes.contains("urn:iso:std:iso:ts:21496:-1");
}
inline bool supportsSize(const QSize &size)
{
    return !size.isEmpty() && size.width() <= 16384 && size.height() <= 16384
        && qint64(size.width()) * size.height() <= 128LL * 1024 * 1024;
}

// 扩展名是否可能含增益图（.jpg / .jpeg）。真正的判定在 probe()。
bool isCandidatePath(const QString &path);
// 预读只能得到 JPEG 基底，发现标记时交给前台解码。标记本身不能证明有有效增益图。
bool hasGainMapHint(const QString &path);
QByteArray readCandidate(const QString &path);

// 字节流是否确实是 Ultra HDR（主图 + 增益图 + 元数据齐全）。
bool probe(const QByteArray &data);

// probe 的文件版：内部读入整文件再判定。
bool probeFile(const QString &path);

// exposureEv：曝光补偿（每档 ×2 / ×0.5），0 与自动预览一致。
QImage decode(const QByteArray &data, QString *errOut, LoadErrorCategory *catOut,
              float exposureEv = 0.0f, QImage *linear = nullptr,
              HdrFrame::ExposureSample *sample = nullptr, const std::atomic<bool> *cancel = nullptr);

QImage previewExposure(const HdrFrame::ExposureSample &sample, float ev);

} // namespace UltraHdrLoader
