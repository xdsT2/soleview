#include "ImageCache.h"

#include "ArchiveStore.h"
#include "Config.h"
#include "DecodeLimits.h"
#include "ExtraImageLoader.h"
#include "ImageProbe.h"
#include "PathNormalize.h"
#include "PsdLoader.h"
#include "RawImageLoader.h"
#include "RegionProvider.h"
#include "SvgLoader.h"

#include <QFile>
#include <QImageIOHandler>
#include <QImageReader>
#include <QPointer>
#include <QTransform>
#include <QVector>

namespace {

// ---- 无压缩 classic TIFF 的 stride 快帧 ----
// Qt 的 tiff 插件谎报支持 ScaledSize，comp=1 的大 TIFF 实际会整图解码：top100 里
// 6200²、18281×10283 这类样本翻页时先卡住再清。这里只读 IFD0 的 StripOffsets，
// 按目标预览尺寸做行抽样（只读被采样的行，O(预览行数 × 行宽) 磁盘量），
// 不解整图、不引入新解码器。只处理 classic / compression=1 / planar=1 /
// 8 或 16bit / 大小端；其余（LZW、分平面、浮点、压缩）返回空交回 QImageReader。
namespace TiffFast {

quint16 rd16(const QByteArray &b, int p, bool le)
{
    if (p < 0 || p + 2 > b.size()) return 0;
    return le ? (quint16(uchar(b.at(p))) | (quint16(uchar(b.at(p + 1))) << 8))
              : (quint16(uchar(b.at(p))) << 8 | quint16(uchar(b.at(p + 1))));
}

quint32 rd32(const QByteArray &b, int p, bool le)
{
    if (p < 0 || p + 4 > b.size()) return 0;
    return le ? (quint32(uchar(b.at(p))) | (quint32(uchar(b.at(p + 1))) << 8)
                 | (quint32(uchar(b.at(p + 2))) << 16) | (quint32(uchar(b.at(p + 3))) << 24))
              : (quint32(uchar(b.at(p))) << 24 | (quint32(uchar(b.at(p + 1))) << 16)
                 | (quint32(uchar(b.at(p + 2))) << 8) | quint32(uchar(b.at(p + 3))));
}

struct Layout
{
    quint32 width = 0;
    quint32 height = 0;
    quint16 compression = 0;
    quint16 photometric = 0;
    quint16 planar = 0;
    quint16 spp = 0;
    quint16 bits = 0;
    quint32 rowsPerStrip = 0;
    QVector<quint64> stripOffsets;
    QVector<quint64> stripCounts;
};

// 取 IFD 条目的数值数组：<=4 字节内联，否则按偏移去文件里读。
bool tagValues(QFile &f, const QByteArray &entry, bool le, QVector<quint32> &vals)
{
    const quint16 type = rd16(entry, 2, le);
    const quint32 count = rd32(entry, 4, le);
    const int unit = (type == 1 || type == 2) ? 1 : (type == 3 ? 2 : (type == 4 ? 4 : 0));
    if (unit == 0 || count == 0 || count > 1000000u)
        return false;
    const qint64 bytes = qint64(unit) * qint64(count);
    QByteArray raw;
    if (bytes <= 4) {
        raw = entry.mid(8, int(bytes));
    } else {
        const quint32 off = rd32(entry, 8, le);
        if (off == 0 || !f.seek(off)) return false;
        raw = f.read(bytes);
        if (raw.size() != bytes) return false;
    }
    vals.clear();
    vals.reserve(int(count));
    for (quint32 i = 0; i < count; ++i) {
        if (type == 1 || type == 2) vals.append(uchar(raw.at(int(i))));
        else if (type == 3) vals.append(rd16(raw, int(i * 2), le));
        else vals.append(rd32(raw, int(i * 4), le));
    }
    return true;
}

bool parse(const QString &path, Layout &L)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QByteArray head = f.read(8);
    if (head.size() != 8) return false;
    const bool le = head.startsWith("II");
    if (!le && !head.startsWith("MM")) return false;
    if (rd16(head, 2, le) != 42) return false;
    const quint32 ifdOff = rd32(head, 4, le);
    if (ifdOff < 8 || !f.seek(ifdOff)) return false;

    const QByteArray cntRaw = f.read(2);
    if (cntRaw.size() != 2) return false;
    const quint16 n = rd16(cntRaw, 0, le);
    if (n == 0 || n > 4096) return false;
    const QByteArray entries = f.read(qint64(n) * 12);
    if (entries.size() != qint64(n) * 12) return false;

    QVector<quint32> bits;
    for (quint16 i = 0; i < n; ++i) {
        const QByteArray e = entries.mid(int(i) * 12, 12);
        const quint16 tag = rd16(e, 0, le);
        if (tag != 256 && tag != 257 && tag != 258 && tag != 259 && tag != 262
            && tag != 273 && tag != 277 && tag != 278 && tag != 279 && tag != 284)
            continue;
        QVector<quint32> v;
        if (!tagValues(f, e, le, v)) continue;
        if (v.isEmpty()) continue;
        switch (tag) {
        case 256: L.width = v.first(); break;
        case 257: L.height = v.first(); break;
        case 258: bits = v; break;
        case 259: L.compression = quint16(v.first()); break;
        case 262: L.photometric = quint16(v.first()); break;
        case 273: for (quint32 x : v) L.stripOffsets.append(x); break;
        case 277: L.spp = quint16(v.first()); break;
        case 278: L.rowsPerStrip = v.first(); break;
        case 279: for (quint32 x : v) L.stripCounts.append(x); break;
        case 284: L.planar = quint16(v.first()); break;
        default: break;
        }
        // tagValues 可能移动了文件游标，下一次条目值读取都按自己的偏移 seek。
    }
    if (L.compression != 1 || L.planar != 1) return false;   // 只接无压缩、分块（chunky）
    if (L.width == 0 || L.height == 0 || L.spp < 1 || L.spp > 8) return false;
    if (L.photometric != 1 && L.photometric != 2) return false;  // 灰度 / RGB
    // RGB 至少要 3 个样本/像素：畸形文件 photo=2+spp=1 会让 sample() 的
    // sampleAt(0/1/2) 越过单样本缓冲读出垃圾像素（QByteArray::at 有界不崩）。
    if (L.photometric == 2 && L.spp < 3) return false;
    if (L.rowsPerStrip == 0) return false;
    if (bits.isEmpty()) return false;
    if (bits.size() == 1) bits.fill(bits.first(), L.spp);
    if (bits.size() < L.spp) return false;
    L.bits = quint16(bits.first());
    if (L.bits != 8 && L.bits != 16) return false;
    for (quint32 b : bits) if (quint16(b) != L.bits) return false;
    const quint64 strips = (quint64(L.height) + L.rowsPerStrip - 1) / L.rowsPerStrip;
    if (L.stripOffsets.size() < int(strips) || L.stripCounts.size() < int(strips))
        return false;
    return true;
}

QImage sample(const QString &path, const Layout &L, const QSize &scaled)
{
    if (scaled.width() <= 0 || scaled.height() <= 0) return {};
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const qint64 fileSize = f.size();
    const bool le = f.read(2) == QByteArray("II");
    const int bytesPerSample = L.bits / 8;
    const qint64 rowBytes = qint64(L.width) * L.spp * bytesPerSample;
    if (rowBytes <= 0 || rowBytes > 16 * 1024 * 1024) return {};

    QImage img(scaled, QImage::Format_RGB32);
    if (img.isNull()) return {};
    QByteArray rowBuf;
    QVector<quint32> srcX(scaled.width());
    for (int i = 0; i < scaled.width(); ++i)
        srcX[i] = quint32((quint64(i) * L.width) / quint64(scaled.width()));

    for (int j = 0; j < scaled.height(); ++j) {
        const quint64 srcY = (quint64(j) * L.height) / quint64(scaled.height());
        const quint64 strip = srcY / L.rowsPerStrip;
        const quint64 inStrip = srcY % L.rowsPerStrip;
        if (strip >= quint64(L.stripOffsets.size())) return {};
        const qint64 off = qint64(L.stripOffsets[int(strip)]) + qint64(inStrip) * rowBytes;
        const qint64 avail = qint64(L.stripCounts[int(strip)]) - qint64(inStrip) * rowBytes;
        if (off < 0 || avail < rowBytes || off + rowBytes > fileSize) return {};
        if (!f.seek(off)) return {};
        rowBuf.resize(int(rowBytes));
        if (f.read(rowBuf.data(), rowBytes) != rowBytes) return {};

        QRgb *line = reinterpret_cast<QRgb *>(img.scanLine(j));
        for (int i = 0; i < scaled.width(); ++i) {
            const qint64 p = qint64(srcX[i]) * L.spp * bytesPerSample;
            if (p < 0 || p + qint64(L.spp) * bytesPerSample > rowBytes) return {};
            auto sampleAt = [&](quint16 c) -> uchar {
                const qint64 q = p + qint64(c) * bytesPerSample;
                if (bytesPerSample == 1) return uchar(rowBuf.at(int(q)));
                const quint16 v = le ? (quint16(uchar(rowBuf.at(int(q))))
                                        | (quint16(uchar(rowBuf.at(int(q + 1)))) << 8))
                                     : (quint16(uchar(rowBuf.at(int(q)))) << 8
                                        | quint16(uchar(rowBuf.at(int(q + 1)))));
                return uchar(v >> 8);   // 16bit 取高 8 位，与 makeImage 的降采样口径一致
            };
            if (L.photometric == 1) {
                const uchar g = sampleAt(0);
                line[i] = qRgb(g, g, g);
            } else {
                line[i] = qRgb(sampleAt(0), sampleAt(1), sampleAt(2));
            }
        }
    }
    return img;
}

} // namespace TiffFast

// D2-1 快帧：按视口尺寸降采样读一帧；后端不支持 / 读回尺寸不符就返回空图，
// 调用方静默退回全量。RAW/PSD/SVG 不走这里（各自 loader 没有廉价降采样路径）。
QImage scaledReaderPreview(const QString &path, const QSize &previewSize, bool keyRepeat = false)
{
    if (!previewSize.isValid()) {
        return QImage();
    }
    QImageReader fast(path);
    fast.setAutoTransform(true);
    QSize src = fast.size();
    if (!src.isValid() || src.width() <= 0 || src.height() <= 0) {
        return QImage();
    }
    // EXIF 旋转 90/270 时 size() 是转之前的，先转置再按视口适配
    const QImageIOHandler::Transformations t = fast.transformation();
    const bool swapsAxes = t.testFlag(QImageIOHandler::TransformationRotate90);
    if (swapsAxes)
        src.transpose();
    // 快帧只负责降采样。小图直接走全量，是否拉伸由画布的缩放策略决定。
    if (src.width() <= previewSize.width() && src.height() <= previewSize.height())
        return {};
    QSize scaled = src.scaled(previewSize, Qt::KeepAspectRatio);
    if (scaled.isEmpty()) {
        return QImage();
    }

    // 无压缩 classic TIFF 走自己的 stride 抽样：Qt 的 tiff 插件对这类文件
    // supportsOption(ScaledSize) 直接返回 false（实测 top100 的 comp=1 样本），
    // 所以这条路径必须放在插件能力检查之前。布局尺寸与 QImageReader 看到的
    // 不一致时（内嵌缩略图 / SubIFD）不接管，交回原路径。
    const QByteArray format = fast.format().toLower();
    if (keyRepeat && format == "jpeg" && !PathNormalize::isUncPath(path)
        && !DecodeLimits::exceeds(src)) {
        // #120：连按的两次请求只隔约 33ms。只用内嵌图顶住当前一帧；
        // 方向沿用主图的 Qt 变换，拿不到可靠缩略图仍走下方插件预览。
        QImage thumb = ImageProbe::jpegThumbnail(path, swapsAxes ? src.transposed() : src);
        if (!thumb.isNull()) {
            if (t.testFlag(QImageIOHandler::TransformationMirror)) thumb.flip(Qt::Horizontal);
            if (t.testFlag(QImageIOHandler::TransformationFlip)) thumb.flip(Qt::Vertical);
            if (swapsAxes) thumb = thumb.transformed(QTransform().rotate(90));
            return thumb;
        }
        // 无缩略图的相机照片使用 JPEG 的 1/8 解码档，避免连翻中反复插值到全视口。
        // 小图沿用普通预览尺寸。停手升清仍按原始视口和全分辨率请求。
        if (qMax(src.width(), src.height()) >= 3072) {
            const QSize eighth((src.width() + 7) / 8, (src.height() + 7) / 8);
            if (eighth.width() < scaled.width() && eighth.height() < scaled.height()) {
                scaled = eighth;
                fast.setQuality(25);
            }
        }
    }
    const bool mayBeTiff = format.isEmpty() || format == "tif" || format == "tiff";
    TiffFast::Layout layout;
    if (mayBeTiff && t == QImageIOHandler::TransformationNone && TiffFast::parse(path, layout)
        && QSize(int(layout.width), int(layout.height)) == src) {
        const QImage stride = TiffFast::sample(path, layout, scaled);
        if (!stride.isNull())
            return stride;
    }

    // 门限外的图不走进插件预览车道：个别插件（TIFF/BMP）会忽略 ScaledSize
    // 直接整图解码，22000² 1-bit 就能抬到 ~920 MB 峰值（BUG-20261127-02）。
    if (!fast.supportsOption(QImageIOHandler::ScaledSize) || DecodeLimits::exceeds(src)) {
        return QImage();
    }
    // 插件先按文件原始轴缩放，再由 autoTransform 旋转。
    fast.setScaledSize(swapsAxes ? scaled.transposed() : scaled);
    const QImage prev = fast.read();
    // 个别插件谎报支持 ScaledSize：读回尺寸不符就当没有快帧
    return (prev.isNull() || prev.size() != scaled) ? QImage() : prev;
}

} // namespace

bool ImageCache::startPreviewDecode(const QString &path, const QSize &previewSize,
                                    quint64 generation,
                                    const std::shared_ptr<std::atomic<bool>> &cancel,
                                    PreviewHint hint)
{
    if (path.isEmpty() || !previewSize.isValid() || !cancel) {
        return false;
    }
    // 提交时在 GUI 线程读一次配置（跨线程读 QSettings 不安全），与全量车道同口径。
    const bool previewLive = m_previewLiveKnown.load();
    const bool previewOn = previewLive ? m_previewLiveOn.load()
                                       : Config::instance().previewMode();
    if (!previewOn) {
        return false;
    }
    // #73：能走全览降采样的大图，全量车道已经是一次低成本读取（3.3 s / 十几 MB），
    // 预览车道再解一遍只会互相抢 CPU（实测同一张 152 MB PNG 并行解，两条路各慢到
    // 6.2 s）。这里直接放弃预览，把这张图完全交给全量车道。
    if (RegionProvider::supportsOverview(path)) {
        // #53：UNC 上这次头探测是 GUI 线程的 SMB 读（QImageReader::size 会 open）。
        // 网络 PNG 直接放弃预览车道：大图预览会再读一遍网络，双读比省下的首帧更亏。
        if (PathNormalize::isUncPath(path)) {
            return false;
        }
        const QSize size = RegionProvider::probeSize(path);
        if (size.isEmpty() || RegionProvider::wantsOverview(size, previewSize)) {
            return false;
        }
    }
    const bool noRaw = Config::instance().noRawLoad();
    const bool rawThumb = Config::instance().rawThumbnail();
    if (isRawFilePath(path) && (noRaw || !rawThumb)) {
        return false;
    }
    // 同一代次内去重；旧代次的在飞条目允许被新代次覆盖（A→B→A 快速回跳）。
    // 初始代次就是 0，缺键时不能用 value(path, 0) 伪造一次命中。
    const auto pending = m_previewInFlight.constFind(path);
    if (pending != m_previewInFlight.cend() && pending.value() == generation) {
        return true;   // 同代次已有预览在飞：调用方可以安全地只等它
    }
    m_previewInFlight.insert(path, generation);
    const quint64 previewSeq = m_previewSeq->load(std::memory_order_acquire);

    // 预览快车道走 InteractiveFast 车道（轻活、专接普通图与快帧，不被大图堵死）。
    const auto previewSeqPtr = m_previewSeq;   // shared_ptr 副本，worker 跨线程读不碰 this
    DecodeService::instance().submit(DecodeService::Lane::InteractiveFast,
                      [this, guard = QPointer<ImageCache>(this), path, previewSize, generation,
                       previewSeq, cancel, rawThumb, previewSeqPtr, hint]() {
        // 取消/换代检测：cancel 在换代时被置真，previewSeq 落后表示又有新 requestFull。
        // 不读 this 的 m_generation/m_previewSeq——那些是 owner 成员，退出时 worker
        // 若还在跑会悬空。
        const auto stale = [previewSeq, cancel, previewSeqPtr]() {
            return cancel->load()
                || previewSeq != previewSeqPtr->load(std::memory_order_acquire);
        };
        QImage img;
        if (ArchiveStore::isEntryPath(path)) {
            if (!stale()) {
                QString ignored;
                img = ArchiveStore::decode(path, previewSize, &ignored);
            }
        } else if (PsdLoader::isPsdPath(path) || SvgLoader::isSvgPath(path)) {
            // PSD/SVG 没有「按比例读一帧」的廉价路径：全量车道本身就是一次
            // 合成/栅格化，再解一遍预览只会翻倍耗时。
        } else if (ExtraImageLoader::isExtraPath(path)) {
            if (!stale()) {
                img = scaledReaderPreview(path, previewSize);
            }
        } else if (isRawFilePath(path)) {
            // RAW 内嵌缩略图通常几十毫秒：先顶住首屏，全尺寸在重车道继续解。
            if (!stale() && rawThumb) {
                img = loadRawThumbnail(path);
            }
        } else if (!stale()) {
            img = scaledReaderPreview(path, previewSize, hint == PreviewHint::KeyRepeat);
        }
        // 取消后也回主线程清在飞标记；img 为空时 finishPreview 只做清理。
        // 回主线程用 guard 判活（owner 销毁后不投递），functor 捕获 this（执行时存活）。
        QMetaObject::invokeMethod(guard, [this, path, img, generation]() {
            finishPreview(path, img, generation);
        }, Qt::QueuedConnection);
    });
    return true;
}

void ImageCache::finishPreview(const QString &path, const QImage &img, quint64 generation)
{
    const auto pending = m_previewInFlight.find(path);
    if (pending == m_previewInFlight.end() || pending.value() != generation) {
        unmarkIfIdle();
        return;
    }
    m_previewInFlight.erase(pending);
    const bool current = generation == m_generation.load();
    if (current && img.isNull() && m_deferredFull.remove(path) > 0
        && path == m_lastRequestedPath) {
        // 预览不可用（含原图更小）时续上同一请求。重新 requestFull 会再试一次
        // 已失败的预览，还会把回退误计为高频翻页，改变队列的代次。
        m_queue.push(path, false, ++m_queueOrder);
        startNext();
    }
    unmarkIfIdle();
    if (!current || img.isNull())
        return;
    // 顺序翻页不换代次：只允许「最新目标」的预览落屏，旧页预览晚到不能盖回去。
    if (path != m_lastRequestedPath) {
        return;
    }
    if (m_fullEmitted.contains(path) || cacheFresh(path)) {
        return;
    }
    emit previewReady(path, img);
}

void ImageCache::setPreviewModeLive(bool known, bool on)
{
    // 主线程写入、解码线程读取：只改两个原子量，不碰队列与缓存。
    m_previewLiveKnown.store(known);
    m_previewLiveOn.store(on);
}
