#include "ImageProbe.h"

#include <QByteArray>
#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QtEndian>
#include <utility>

#include "ArchiveStore.h"
#include "DecodeService.h"

namespace {

// 头部窗口由元数据和拍摄日期解析共用：JPEG 的 APP1(EXIF) 单段上限 64 KB，PNG 的
// IHDR / eXIf 都在最前面；256 KB 足够覆盖「APP1 + APP2(ICC) + SOF」这一段，
// 又不会为了取一个位深把几十 MB 的原图读进内存。
constexpr int kHeaderBytes = 256 * 1024;

constexpr quint16 kTagOrientation = 0x0112;       // IFD0：EXIF 方向
constexpr quint16 kTagThumbOffset = 0x0201;       // IFD1：JPEGInterchangeFormat
constexpr quint16 kTagThumbLength = 0x0202;       // IFD1：JPEGInterchangeFormatLength
constexpr quint32 kTiffMagic = 42;

quint16 rd16(const QByteArray &d, int off, bool le)
{
    if (off < 0 || off + 2 > d.size()) {
        return 0;
    }
    const uchar *p = reinterpret_cast<const uchar *>(d.constData() + off);
    return le ? qFromLittleEndian<quint16>(p) : qFromBigEndian<quint16>(p);
}

quint32 rd32(const QByteArray &d, int off, bool le)
{
    if (off < 0 || off + 4 > d.size()) {
        return 0;
    }
    const uchar *p = reinterpret_cast<const uchar *>(d.constData() + off);
    return le ? qFromLittleEndian<quint32>(p) : qFromBigEndian<quint32>(p);
}

quint32 be32(const QByteArray &d, int off)
{
    if (off < 0 || off + 4 > d.size()) {
        return 0;
    }
    return qFromBigEndian<quint32>(reinterpret_cast<const uchar *>(d.constData() + off));
}

// 在 TIFF 块起点上取 IFD0 的 Orientation 与 IFD1 的内嵌缩略图存在性。
// 头部窗口可能从中间截断（大 ICC / 大缩略图），所有偏移都按「窗口内可读」
// 校验，越界即视为未知——坏文件不能把探测线程带崩。
void scanTiff(const QByteArray &d, int base, int *orientation, bool *hasThumb,
              QByteArray *thumbnail = nullptr)
{
    if (base < 0 || base + 8 > d.size()) {
        return;
    }
    bool le = true;
    const QByteArray order = d.mid(base, 2);
    if (order == QByteArray("II", 2)) {
        le = true;
    } else if (order == QByteArray("MM", 2)) {
        le = false;
    } else {
        return;
    }
    if (rd16(d, base + 2, le) != kTiffMagic) {
        return;
    }
    // TIFF 内所有偏移都相对 TIFF 起点，不是文件起点。
    const quint64 span = quint64(d.size() - base);
    const quint64 ifd0Rel = rd32(d, base + 4, le);
    if (ifd0Rel < 8 || ifd0Rel + 2 > span) {
        return;
    }
    const int ifd0 = base + int(ifd0Rel);
    const quint16 count = rd16(d, ifd0, le);
    if (ifd0Rel + 2 + quint64(count) * 12 + 4 > span) {
        return;
    }
    for (int i = 0; i < int(count); ++i) {
        const int entry = ifd0 + 2 + i * 12;
        if (rd16(d, entry, le) != kTagOrientation) {
            continue;
        }
        const quint16 type = rd16(d, entry + 2, le);
        const quint32 n = rd32(d, entry + 4, le);
        if (n < 1) {
            continue;
        }
        // SHORT 值内联在值字段前两字节；LONG 直接读四字节。
        quint32 value = 0;
        if (type == 3) {
            value = rd16(d, entry + 8, le);
        } else if (type == 4) {
            value = rd32(d, entry + 8, le);
        }
        if (value >= 1 && value <= 8) {
            *orientation = int(value);
        }
    }
    // IFD0 末尾的四字节是下一个 IFD 的偏移（= IFD1，缩略图那张 IFD）。
    const quint64 ifd1Rel = rd32(d, ifd0 + 2 + int(count) * 12, le);
    if (ifd1Rel < 8 || ifd1Rel + 2 > span) {
        return;
    }
    const int ifd1 = base + int(ifd1Rel);
    const quint16 thumbCount = rd16(d, ifd1, le);
    if (ifd1Rel + 2 + quint64(thumbCount) * 12 > span) {
        return;
    }
    quint64 offset = 0, length = 0;
    for (int i = 0; i < int(thumbCount); ++i) {
        const int entry = ifd1 + 2 + i * 12;
        const quint16 tag = rd16(d, entry, le);
        if (rd16(d, entry + 2, le) != 4 || rd32(d, entry + 4, le) != 1)
            continue; // 这两项必须是单个 LONG，不能把其它字段解释成偏移
        if (tag == kTagThumbOffset)
            offset = rd32(d, entry + 8, le);
        else if (tag == kTagThumbLength)
            length = rd32(d, entry + 8, le);
    }
    // 两个标签都在且非零才算「真的有一张缩略图」。
    *hasThumb = offset && length;
    if (thumbnail && offset && length >= 4 && offset + length <= span)
        *thumbnail = d.mid(base + int(offset), int(length));
}

// 走 JPEG 段链：APP1(Exif) 取方向 / 缩略图，SOF 取采样精度（= 每通道位深）。
// 只走到 SOS 为止——SOF 之前全是元数据段，不碰像素数据。
void scanJpeg(const QByteArray &d, int *orientation, bool *hasThumb, int *bitDepth,
              QByteArray *thumbnail = nullptr)
{
    int pos = 2;   // 跳过 SOI
    while (pos + 4 <= d.size()) {
        if (quint8(d.at(pos)) != 0xFF) {
            return;   // 段链断了：后面的字节不可信，别再猜
        }
        const quint8 marker = quint8(d.at(pos + 1));
        if (marker == 0xDA || marker == 0xD9) {
            return;   // SOS / EOI：不再有元数据段
        }
        if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8)) {
            pos += 2;   // TEM / RSTn / SOI 这类标记后面没有长度字段
            continue;
        }
        const int len = (quint8(d.at(pos + 2)) << 8) | quint8(d.at(pos + 3));
        if (len < 2 || pos + 2 + len > d.size()) {
            return;
        }
        if (marker == 0xE1 && len >= 8 && d.mid(pos + 4, 6) == QByteArray("Exif\0\0", 6)) {
            // IFD1 的地址只能指向本 APP1 的 TIFF 载荷，不能跨段读取正文。
            const auto exif = QByteArray::fromRawData(d.constData() + pos + 10, len - 8);
            scanTiff(exif, 0, orientation, hasThumb, thumbnail);
            if (thumbnail && !thumbnail->isEmpty())
                return;
        } else if (marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8
                   && marker != 0xCC) {
            // SOF：段长(2) 之后第一个字节就是采样精度（8 / 12 / 16）
            if (len >= 3) {
                *bitDepth = quint8(d.at(pos + 4));
            }
        }
        pos += 2 + len;
    }
}

// PNG：IHDR 定 位深与颜色类型，tRNS 也算有 alpha，eXIf 里可能有方向。
void scanPng(const QByteArray &d, int *bitDepth, bool *hasAlpha,
             int *orientation, bool *hasThumb)
{
    // 布局：8 字节签名 + 4 长度 + "IHDR" + 宽(4) + 高(4) + 位深(1) + 颜色类型(1)
    if (d.size() < 26 || d.mid(12, 4) != QByteArray("IHDR", 4)) {
        return;
    }
    const int depth = quint8(d.at(24));
    const int colorType = quint8(d.at(25));
    if (depth >= 1 && depth <= 16) {
        *bitDepth = depth;
    }
    *hasAlpha = colorType == 4 || colorType == 6;   // 灰度+alpha / 真彩+alpha
    int pos = 8;
    while (pos + 8 <= d.size()) {
        const quint32 len = be32(d, pos);
        const QByteArray type = d.mid(pos + 4, 4);
        if (type == QByteArray("IDAT", 4) || type == QByteArray("IEND", 4)) {
            break;   // 像素数据之后不用看
        }
        if (type == QByteArray("tRNS", 4)) {
            *hasAlpha = true;   // 调色板 / 灰度图用 tRNS 补透明色
        } else if (type == QByteArray("eXIf", 4)) {
            scanTiff(d, pos + 8, orientation, hasThumb);
        }
        if (quint64(pos) + 12 + quint64(len) > quint64(d.size())) {
            break;   // 头部窗口截断（iCCP 这类大块）就到此为止
        }
        pos += 12 + int(len);   // 长度(4) + 类型(4) + 数据 + CRC(4)
    }
}

// WebP：VP8X 的标志位直接给出 alpha；EXIF 块里可能有方向。
void scanWebp(const QByteArray &d, bool *hasAlpha, int *orientation, bool *hasThumb)
{
    if (d.size() < 21) {
        return;
    }
    // RIFF(4) + size(4) + "WEBP"(4) + 块类型(4) + 块长(4) + 载荷首字节
    if (d.mid(12, 4) == QByteArray("VP8X", 4)) {
        *hasAlpha = (quint8(d.at(20)) & 0x10) != 0;
    }
    const int exif = d.indexOf(QByteArray("EXIF", 4));
    if (exif > 0) {
        scanTiff(d, exif + 8, orientation, hasThumb);
    }
}

// 格式归类：QImageReader 给的是 "jpeg" / "tiff" 这类规范名，但后缀兜底时可能是
// "jpg" / "tif"，按族归一后再分派解析器。
QString formatFamily(const QString &format)
{
    const QString f = format.toLower();
    if (f == QLatin1String("jpg") || f == QLatin1String("jpeg") || f == QLatin1String("jpe")) {
        return QStringLiteral("jpeg");
    }
    if (f == QLatin1String("tif") || f == QLatin1String("tiff") || f == QLatin1String("cr2")) {
        return QStringLiteral("tiff");
    }
    return f;
}

} // namespace

QImage ImageProbe::jpegThumbnail(const QString &path, QSize encodedSize)
{
    QFile file(path);
    if (encodedSize.isEmpty() || !file.open(QIODevice::ReadOnly))
        return {};
    const auto header = file.read(128 * 1024);
    if (!header.startsWith("\xff\xd8"))
        return {};
    int orientation = 0, depth = 0;
    bool found = false;
    QByteArray jpeg;
    scanJpeg(header, &orientation, &found, &depth, &jpeg);
    if (!jpeg.startsWith("\xff\xd8") || !jpeg.endsWith("\xff\xd9"))
        return {};
    QBuffer data(&jpeg);
    data.open(QIODevice::ReadOnly);
    QImageReader reader(&data, "JPEG");
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(false);
    const auto size = reader.size();
    // 忽略损坏、异常大、裁剪后宽高比失配或过小的旧缩略图。
    if (size.isEmpty() || qMax(size.width(), size.height()) > 512
        || qMax(size.width(), size.height()) < 120
        || size.width() > encodedSize.width() || size.height() > encodedSize.height())
        return {};
    const double ratio = double(size.width()) * encodedSize.height()
                         / (double(size.height()) * encodedSize.width());
    if (qAbs(ratio - 1.) > 0.025)
        return {};
    return reader.read();
}

// 工作线程里的全部工作：只读文件头，不碰 QObject，失败也给一个空结果。
ImageProbeResult ImageProbe::probeFile(const QString &path)
{
    ImageProbeResult result;
    result.format = QFileInfo(path).suffix().toLower();

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return result;

    // 只开一次文件。优先按常规插件探测，扩展名错误时再按内容兜底。
    // 分组基于图片记录的尺寸，不跟随 EXIF 方向互换宽高。
    {
        QImageReader reader(&file);
        reader.setAutoTransform(false);
        const QString format = QString::fromLatin1(reader.format()).toLower();
        if (!format.isEmpty())
            result.format = format;
        result.pixelSize = reader.size();
    }
    if (!result.hasSize() && file.seek(0)) {
        QImageReader fallback(&file);
        fallback.setDecideFormatFromContent(true);
        result.pixelSize = fallback.size();
        if (result.hasSize())
            result.format = QString::fromLatin1(fallback.format()).toLower();
    }
    if (!file.seek(0))
        return result;
    const QByteArray head = file.read(kHeaderBytes);
    result.shotDate = exifShotDate(head);

    const QString family = formatFamily(result.format);
    const bool jpeg = family == QLatin1String("jpeg");
    const bool png = family == QLatin1String("png");
    const bool tiff = family == QLatin1String("tiff");
    const bool webp = family == QLatin1String("webp");
    const bool gif = family == QLatin1String("gif");
    if (jpeg) {
        scanJpeg(head, &result.orientation, &result.hasEmbeddedThumb, &result.bitDepth);
        result.hasAlpha = false;   // JPEG 本身没有 alpha 通道
    } else if (png) {
        scanPng(head, &result.bitDepth, &result.hasAlpha,
                &result.orientation, &result.hasEmbeddedThumb);
    } else if (tiff) {
        // 裸 TIFF / CR2 的文件本身就是 TIFF 块；BitsPerSample 要跟随偏移去找，
        // 这里不做，位深保持未知（0）——不瞎猜。
        scanTiff(head, 0, &result.orientation, &result.hasEmbeddedThumb);
    } else if (webp) {
        scanWebp(head, &result.hasAlpha, &result.orientation, &result.hasEmbeddedThumb);
    } else if (gif) {
        // GIF 逻辑屏幕描述符的标志位：bit0 = 全局调色板里有透明色。
        if (head.size() >= 11) {
            result.hasAlpha = (quint8(head.at(10)) & 0x01) != 0;
        }
    }
    return result;
}

ImageProbe::Entry ImageProbe::readEntry(const QString &path, const Entry &cached)
{
    Entry entry;
    const QFileInfo info(path);
    entry.result.format = info.suffix().toLower();
    // 虚拟条目没有独立时间戳，探测时不解压整图。
    if (ArchiveStore::isEntryPath(path))
        return entry;
    entry.source = ImageSourceStamp::read(info);
    if (entry.source.bytes < 0)
        return entry;
    if (entry.source.matches(cached.source))
        return cached;
    entry.result = probeFile(path);
    return entry;
}

ImageProbe::ImageProbe(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<ImageProbeResult>("ImageProbeResult");
    connect(&DecodeService::instance(), &DecodeService::backgroundResumed,
            this, &ImageProbe::pump);
}

ImageProbe::~ImageProbe()
{
    cancel();
}

void ImageProbe::setFiles(const QStringList &paths)
{
    cancel();
    m_paths = paths;
    pump();
}

void ImageProbe::cancel()
{
    m_paths.clear();
    m_next = 0;
    for (auto *watcher : std::as_const(m_active)) {
        watcher->disconnect(this);
        watcher->cancel();
        watcher->deleteLater();
    }
    m_active.clear();
}

void ImageProbe::pump()
{
    using Lane = DecodeService::Lane;
    auto &service = DecodeService::instance();
    if (service.backgroundFrozen())
        return;

    // 只向共享调度器交付一个车道配额的工作。数万张图也不堆积数万个任务，
    // 切目录后未开始的路径随列表一起释放，不占用前台的解码时间。
    while (m_next < m_paths.size() && m_active.size() < service.laneQuota(Lane::Background)) {
        const qsizetype index = m_next++;
        const QString path = m_paths.at(index);
        const auto *hit = m_cache.object(path);
        const Entry cached = hit ? *hit : Entry{};
        auto *watcher = new QFutureWatcher<Entry>(this);
        m_active.append(watcher);
        connect(watcher, &QFutureWatcher<Entry>::finished, this, [this, watcher, index, path]() {
            m_active.removeOne(watcher);
            watcher->deleteLater();
            const auto future = watcher->future();
            if (future.isCanceled() || future.resultCount() == 0) {
                pump();
                return;
            }
            const Entry entry = future.result();
            if (entry.source.bytes >= 0 && entry.result.hasSize())
                m_cache.insert(path, new Entry(entry));
            else
                m_cache.remove(path);
            pump();
            emit probed(index, entry.result);
        });
        watcher->setFuture(service.submit(Lane::Background,
                                          [path, cached]() { return readEntry(path, cached); }));
    }
}
