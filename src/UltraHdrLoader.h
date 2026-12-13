#pragma once

#include <QByteArray>
#include <QImage>
#include <QString>

#include "LoadError.h"

// Ultra HDR JPEG（Google 增益图格式）解码。
//
// 这类文件的扩展名就是 .jpg/.jpeg：一张 SDR 主图 + 一张增益图 + XMP 元数据。
// 普通 JPEG 走原有 QImageReader 路径，本模块只负责「探测到增益图」的那部分：
// 由 libultrahdr（MIT + Apache-2.0）合成线性 HDR，再交给 HdrPreview 的
// 自动曝光 + 曲线出 8bit SDR 预览，与 .hdr/.exr 完全同一条口径。
//
// 缩略图/批量转换等路径不需要走这里：SDR 主图本身就能满足那些场景。
namespace UltraHdrLoader {

// 扩展名是否可能含增益图（.jpg / .jpeg）。真正的判定在 probe()。
bool isCandidatePath(const QString &path);

// 字节流是否确实是 Ultra HDR（主图 + 增益图 + 元数据齐全）。
bool probe(const QByteArray &data);

// probe 的文件版：内部读入整文件再判定。
bool probeFile(const QString &path);

// exposureEv：曝光补偿（每档 ×2 / ×0.5），0 与自动预览一致。
QImage decode(const QByteArray &data, QString *errOut, LoadErrorCategory *catOut,
              float exposureEv = 0.0f);

} // namespace UltraHdrLoader
