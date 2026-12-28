#include "TiffFullFrame.h"

#include "DecodeLimits.h"
#include "DecodeService.h"
#include "ImageSourceStamp.h"
#include "TiffClientIo.h"

#include <QColorSpace>
#include <QFile>
#include <QFileInfo>
#include <QScopeGuard>
#include <QSemaphore>

#include <cmath>
#include <memory>
#include <new>

namespace TiffFullFrame {
namespace {

// 每个线程持有自己的 QFile 和 libtiff 状态。文件名按 TiffIo 的约定活到 TIFFClose。
struct Handle
{
    explicit Handle(const QString &path)
        : tif(TiffIo::open(path, &file, &name, nullptr))
    {
    }
    ~Handle()
    {
        if (tif)
            TIFFClose(tif);
        delete file;
    }
    Q_DISABLE_COPY_MOVE(Handle)

    QFile *file = nullptr;
    QByteArray name;
    TIFF *tif = nullptr;
};

struct Layout
{
    int tileWidth = 0;
    int tileHeight = 0;
    QByteArray profile;
    int dpmX = 0;
    int dpmY = 0;

    int tileBytes() const { return tileWidth * tileHeight * 3; }

    bool matches(const Layout &other) const
    {
        return tileWidth == other.tileWidth && tileHeight == other.tileHeight
               && profile == other.profile && dpmX == other.dpmX && dpmY == other.dpmY;
    }
};

bool inspect(TIFF *tif, QSize size, Layout *layout)
{
    if (!tif || !TIFFIsTiled(tif) || !TIFFLastDirectory(tif))
        return false;
    uint16_t subCount = 0;
    uint64_t *offsets = nullptr;
    if (TIFFGetField(tif, TIFFTAG_SUBIFD, &subCount, &offsets) && subCount)
        return false;

    // 只接单页、正向、无 alpha 的 8 位 RGB LZW。其它情况仍由 Qt TIFF 插件处理。
    uint32_t w = 0, h = 0, tw = 0, th = 0, depth = 1, subfile = 0;
    uint16_t bits = 0, samples = 0, type = 0, photo = 0, planar = 0, orientation = 0, codec = 0;
    TIFFGetField(tif, TIFFTAG_IMAGEWIDTH, &w);
    TIFFGetField(tif, TIFFTAG_IMAGELENGTH, &h);
    TIFFGetField(tif, TIFFTAG_TILEWIDTH, &tw);
    TIFFGetField(tif, TIFFTAG_TILELENGTH, &th);
    uint32_t tileDepth = 1;
    TIFFGetField(tif, TIFFTAG_TILEDEPTH, &tileDepth);
    TIFFGetField(tif, TIFFTAG_IMAGEDEPTH, &depth);
    TIFFGetField(tif, TIFFTAG_SUBFILETYPE, &subfile);
    TIFFGetField(tif, TIFFTAG_BITSPERSAMPLE, &bits);
    TIFFGetField(tif, TIFFTAG_SAMPLESPERPIXEL, &samples);
    TIFFGetFieldDefaulted(tif, TIFFTAG_SAMPLEFORMAT, &type);
    TIFFGetField(tif, TIFFTAG_PHOTOMETRIC, &photo);
    TIFFGetFieldDefaulted(tif, TIFFTAG_PLANARCONFIG, &planar);
    TIFFGetFieldDefaulted(tif, TIFFTAG_ORIENTATION, &orientation);
    TIFFGetField(tif, TIFFTAG_COMPRESSION, &codec);
    if (w != uint32_t(size.width()) || h != uint32_t(size.height())
        || tw < 16 || tw > 1024 || th < 16 || th > 1024
        || tileDepth != 1 || depth != 1 || subfile != 0
        || bits != 8 || samples != 3 || type != SAMPLEFORMAT_UINT || photo != PHOTOMETRIC_RGB
        || planar != PLANARCONFIG_CONTIG || orientation != ORIENTATION_TOPLEFT
        || codec != COMPRESSION_LZW || TIFFTileSize64(tif) != quint64(tw) * th * 3
        || TIFFNumberOfTiles(tif) != ((w + tw - 1) / tw) * ((h + th - 1) / th))
        return false;
    uint32_t length = 0;
    void *profile = nullptr;
    if (!TIFFGetField(tif, TIFFTAG_ICCPROFILE, &length, &profile)
        || !profile || !length || length > 1024 * 1024)
        return false;
    layout->profile = QByteArray(static_cast<const char *>(profile), length);
    layout->tileWidth = int(tw);
    layout->tileHeight = int(th);

    // 保留 TIFF 分辨率。没有有效物理单位时交给原插件，避免改变导出结果。
    uint16_t unit = 0;
    float x = 0, y = 0;
    if (!TIFFGetField(tif, TIFFTAG_XRESOLUTION, &x) || !TIFFGetField(tif, TIFFTAG_YRESOLUTION, &y)
        || !TIFFGetFieldDefaulted(tif, TIFFTAG_RESOLUTIONUNIT, &unit)
        || (unit != RESUNIT_INCH && unit != RESUNIT_CENTIMETER)
        || !std::isfinite(x) || !std::isfinite(y) || x <= 0 || y <= 0 || x > 1e6 || y > 1e6)
        return false;
    const double scale = unit == RESUNIT_INCH ? 1000.0 / 25.4 : 100.0;
    layout->dpmX = qRound(x * scale);
    layout->dpmY = qRound(y * scale);
    return true;
}

struct Work
{
    const QSize size;
    const Layout &layout;
    const std::atomic_bool &cancel;
    uchar *const bits;
    const qsizetype stride;
    std::atomic_int nextY{0};
    std::atomic_bool failed{false};

    bool stopped() const
    {
        return cancel.load(std::memory_order_relaxed) || failed.load(std::memory_order_relaxed);
    }

    void decode(TIFF *tif)
    {
        const int tw = layout.tileWidth;
        const int th = layout.tileHeight;
        const int across = (size.width() + tw - 1) / tw;
        QByteArray tile(layout.tileBytes(), Qt::Uninitialized);
        // 每次领取一整行瓦片，线程写入的行互不重叠。工作线程不调用 QImage 的
        // 非 const 成员，避免隐式分离。右边和下边只写原图中的有效部分。
        while (!stopped()) {
            const int y = nextY.fetch_add(th, std::memory_order_relaxed);
            if (y >= size.height())
                return;
            const int rows = qMin(th, size.height() - y);
            for (int x = 0; x < size.width(); x += tw) {
                if (stopped())
                    return;
                const int index = (y / th) * across + x / tw;
                if (TIFFReadEncodedTile(tif, uint32_t(index), tile.data(), tile.size()) != tile.size()) {
                    failed = true;
                    return;
                }
                const int cols = qMin(tw, size.width() - x);
                for (int dy = 0; dy < rows; ++dy) {
                    auto *dst = reinterpret_cast<QRgb *>(bits + (y + dy) * stride) + x;
                    const auto *src = reinterpret_cast<const uchar *>(tile.constData()) + dy * tw * 3;
                    for (int dx = 0; dx < cols; ++dx, src += 3)
                        dst[dx] = qRgb(src[0], src[1], src[2]);
                }
            }
        }
    }
};

void decodeRows(Work &work, TIFF *primary, const QString &path, ImageSourceStamp source)
{
    using Lane = DecodeService::Lane;
    auto &service = DecodeService::instance();
    const auto done = std::make_shared<QSemaphore>();
    int started = 0;
    const auto join = qScopeGuard([&]() { done->acquire(started); });
    // 调用者已占用一个 Heavy 名额，并亲自读块。只借用当前空闲的名额，
    // tryStart 不入队。池满时由调用者串行完成，不等待排在自己后面的任务。
    const int maxWorkers = qMin(service.laneQuota(Lane::Heavy),
                                (work.size.height() + work.layout.tileHeight - 1) / work.layout.tileHeight);
    while (started + 1 < maxWorkers && !work.stopped() && service.tryAcquire(Lane::Heavy)) {
        bool launched = false;
        const auto releaseIfUnused = qScopeGuard([&]() {
            if (!launched)
                service.release(Lane::Heavy);
        });
        launched = service.pool()->tryStart([&work, &service, done, path, source]() {
            const auto finish = qScopeGuard([&]() {
                service.release(Lane::Heavy);
                done->release();
            });
            try {
                Handle input(path);
                Layout local;
                if (!source.matches(ImageSourceStamp::read(QFileInfo(path)))
                    || !inspect(input.tif, work.size, &local) || !work.layout.matches(local)) {
                    work.failed = true;
                    return;
                }
                work.decode(input.tif);
            } catch (const std::bad_alloc &) {
                work.failed = true;
            }
        });
        if (!launched)
            break;
        ++started;
    }
    work.decode(primary);
}

} // namespace

QImage read(const QString &path, QSize expectedSize, const std::atomic_bool &cancel)
{
    if (expectedSize.isEmpty() || DecodeLimits::exceeds(expectedSize) || cancel.load())
        return {};
    const auto source = ImageSourceStamp::read(QFileInfo(path));
    Handle primary(path);
    Layout layout;
    if (source.bytes < 0 || !inspect(primary.tif, expectedSize, &layout))
        return {};
    const auto space = QColorSpace::fromIccProfile(layout.profile);
    if (!space.isValid() || space.colorModel() != QColorSpace::ColorModel::Rgb)
        return {};

    auto &service = DecodeService::instance();
    const qint64 scratch = qint64(layout.tileBytes()) * service.laneQuota(DecodeService::Lane::Heavy);
    if (cancel.load() || !service.ledger().reserveInFlight(scratch))
        return {};
    const auto freeScratch = qScopeGuard([&]() { service.ledger().releaseInFlight(scratch); });

    QImage image(expectedSize, QImage::Format_RGB32);
    if (image.isNull())
        return {};
    Work work{expectedSize, layout, cancel, image.bits(), image.bytesPerLine()};
    try {
        decodeRows(work, primary.tif, path, source);
    } catch (const std::bad_alloc &) {
        return {};
    }
    if (work.stopped() || !source.matches(ImageSourceStamp::read(QFileInfo(path))))
        return {};
    image.setColorSpace(space);
    image.setDotsPerMeterX(layout.dpmX);
    image.setDotsPerMeterY(layout.dpmY);
    return image;
}

} // namespace TiffFullFrame
