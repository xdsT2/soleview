#include "UltraHdrLoader.h"

#include "DecodeLimits.h"
#include "HdrPreview.h"
#include "HdrFrame.h"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QThreadPool>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <cstring>

#ifdef HAS_LIBULTRAHDR
#include <ultrahdr_api.h>
#endif

namespace UltraHdrLoader {

namespace {

void setFail(const QString &msg, LoadErrorCategory cat, QString *errOut, LoadErrorCategory *catOut)
{
    if (errOut) {
        *errOut = msg;
    }
    if (catOut) {
        *catOut = cat;
    }
}

#ifdef HAS_LIBULTRAHDR
bool gainMapHint(const QByteArray &head)
{
    return head.startsWith("\xff\xd8") && hasGainMapMarker(head);
}

// libultrahdr 返回的是编码方向的线性像素。两幅输出必须与普通 JPEG 自动转正一致。
void orient(QImage &image, QImageIOHandler::Transformations transform)
{
    if (image.isNull() || !transform)
        return;
    const bool mirror = transform.testFlag(QImageIOHandler::TransformationMirror);
    const bool flip = transform.testFlag(QImageIOHandler::TransformationFlip);
    if (mirror || flip)
        image = image.mirrored(mirror, flip);
    if (transform.testFlag(QImageIOHandler::TransformationRotate90))
        image = image.transformed(QTransform().rotate(90));
}

void toRec709(float rgb[3], uhdr_color_gamut_t gamut)
{
    const float r = rgb[0], g = rgb[1], b = rgb[2];
    if (gamut == UHDR_CG_DISPLAY_P3) {
        rgb[0] = 1.224940f * r - 0.224940f * g;
        rgb[1] = -0.042057f * r + 1.042057f * g;
        rgb[2] = -0.019638f * r - 0.078636f * g + 1.098274f * b;
    } else if (gamut == UHDR_CG_BT_2100) {
        rgb[0] = 1.660491f * r - 0.587641f * g - 0.072850f * b;
        rgb[1] = -0.124550f * r + 1.132900f * g - 0.008350f * b;
        rgb[2] = -0.018151f * r - 0.100579f * g + 1.118730f * b;
    }
}

float halfToFloat(quint16 h)
{
    const quint32 sign = quint32(h & 0x8000u) << 16;
    const quint32 exp = (h >> 10) & 0x1Fu;
    const quint32 man = h & 0x3FFu;
    quint32 bits = 0;
    if (exp == 0) {
        if (man == 0) {
            bits = sign;                       // ±0
        } else {
            // 次正规数：归一化
            int e = 0;
            quint32 m = man;
            do {
                ++e;
                m <<= 1;
            } while ((m & 0x400u) == 0);
            bits = sign | (quint32(127 - 14 - e) << 23) | ((m & 0x3FFu) << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (man << 13);   // inf / nan
    } else {
        bits = sign | ((exp + (127 - 15)) << 23) | (man << 13);
    }
    float f = 0.0f;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}
#endif

} // namespace

bool isCandidatePath(const QString &path)
{
    const QString s = QFileInfo(path).suffix().toLower();
    return s == QLatin1String("jpg") || s == QLatin1String("jpeg")
        || s == QLatin1String("jpe") || s == QLatin1String("jfif");
}

bool probe(const QByteArray &data)
{
#ifdef HAS_LIBULTRAHDR
    if (data.size() < 4 || data.size() > INT_MAX) {
        return false;
    }
    return is_uhdr_image(const_cast<char *>(data.constData()), int(data.size())) != 0;
#else
    Q_UNUSED(data);
    return false;
#endif
}

bool hasGainMapHint(const QString &path)
{
#ifdef HAS_LIBULTRAHDR
    if (!isCandidatePath(path))
        return false;
    QFile f(path);
    return f.open(QIODevice::ReadOnly) && gainMapHint(f.read(256 * 1024));
#else
    Q_UNUSED(path);
    return false;
#endif
}

QByteArray readCandidate(const QString &path)
{
#ifdef HAS_LIBULTRAHDR
    QFile f(path);
    if (isCandidatePath(path) && f.open(QIODevice::ReadOnly) && f.size() <= 256LL * 1024 * 1024) {
        QByteArray data = f.read(256 * 1024);
        if (gainMapHint(data)) {
            data.append(f.readAll());
            return data;
        }
    }
#else
    Q_UNUSED(path);
#endif
    return {};
}

bool probeFile(const QString &path)
{
    return probe(readCandidate(path));
}

QImage decode(const QByteArray &data, QString *errOut, LoadErrorCategory *catOut,
              float exposureEv, QImage *linear, HdrFrame::ExposureSample *sample,
              const std::atomic<bool> *cancel)
{
    if (sample)
        *sample = {};
#ifdef HAS_LIBULTRAHDR
    uhdr_codec_private_t *dec = uhdr_create_decoder();
    if (!dec) {
        setFail(QStringLiteral("ultrahdr decoder alloc failed"), LoadErrorCategory::Corrupt,
                errOut, catOut);
        return QImage();
    }

    QImage result;
    uhdr_compressed_image_t in{};
    in.data = const_cast<char *>(data.constData());
    in.data_sz = size_t(data.size());
    in.capacity = size_t(data.size());
    in.cg = UHDR_CG_UNSPECIFIED;
    in.ct = UHDR_CT_UNSPECIFIED;
    in.range = UHDR_CR_UNSPECIFIED;

    uhdr_error_info_t err = uhdr_dec_set_image(dec, &in);
    // probe 会冻结解码参数，必须先指定线性半浮点输出。
    if (err.error_code == UHDR_CODEC_OK)
        err = uhdr_dec_set_out_img_format(dec, UHDR_IMG_FMT_64bppRGBAHalfFloat);
    if (err.error_code == UHDR_CODEC_OK)
        err = uhdr_dec_set_out_color_transfer(dec, UHDR_CT_LINEAR);
    if (err.error_code == UHDR_CODEC_OK)
        err = uhdr_dec_probe(dec);
    if (err.error_code == UHDR_CODEC_OK) {
        const QSize size(uhdr_dec_get_image_width(dec), uhdr_dec_get_image_height(dec));
        // 单次合成包括解码器的底图、增益图、半浮点结果和 SDR 输出。
        if (!supportsSize(size) || DecodeLimits::exceeds(size)
            || DecodeLimits::estimateMemory(size, 20).short_) {
            setFail(QStringLiteral("ultrahdr invalid dimensions"), LoadErrorCategory::TooLarge,
                    errOut, catOut);
            uhdr_release_decoder(dec);
            return {};
        }
    }
    if (err.error_code == UHDR_CODEC_OK) {
        err = uhdr_decode(dec);
    }
    if (err.error_code != UHDR_CODEC_OK) {
        setFail(QStringLiteral("ultrahdr decode failed: %1")
                    .arg(QString::fromUtf8(err.detail)),
                LoadErrorCategory::Corrupt, errOut, catOut);
        uhdr_release_decoder(dec);
        return QImage();
    }

    if (cancel && cancel->load()) {
        uhdr_release_decoder(dec);
        return {};
    }
    uhdr_raw_image_t *out = uhdr_get_decoded_image(dec);
    if (!out || !out->planes[UHDR_PLANE_PACKED] || out->fmt != UHDR_IMG_FMT_64bppRGBAHalfFloat) {
        setFail(QStringLiteral("ultrahdr unexpected output format"), LoadErrorCategory::Corrupt,
                errOut, catOut);
        uhdr_release_decoder(dec);
        return QImage();
    }

    const int w = int(out->w);
    const int h = int(out->h);
    if (w <= 0 || h <= 0 || DecodeLimits::exceeds(QSize(w, h))) {
        setFail(QStringLiteral("ultrahdr invalid size"), LoadErrorCategory::TooLarge,
                errOut, catOut);
        uhdr_release_decoder(dec);
        return QImage();
    }

    const uchar *base = static_cast<const uchar *>(out->planes[UHDR_PLANE_PACKED]);
    const size_t stride = size_t(out->stride[UHDR_PLANE_PACKED]);   // 以像素为单位

    // 第一遍：亮度统计（与 .hdr/.exr 同口径的采样密度）。
    const double target = 200000.0;
    const int step = std::max(1, int(std::sqrt(double(w) * double(h) / target)));
    // 采样间距向上取到 step 的倍数，任一边不超过 960，通常约 20 万像素。
    const int stridePx = step * ((std::max(w, h) + 960 * step - 1) / (960 * step));
    if (sample && !linear && qint64(w) * h > 1000000) {
        sample->pixels = QImage((w + stridePx - 1) / stridePx, (h + stridePx - 1) / stridePx,
                                QImage::Format_RGBA16FPx4);
        if (!sample->pixels.isNull())
            sample->pixels.fill(Qt::black);
    }
    const bool sampling = sample && !sample->pixels.isNull();
    HdrPreview::Meter meter;
    for (int y = 0; y < h; y += step) {
        const uchar *row = base + size_t(y) * stride * 8;   // 8 字节/像素
        auto *sampleRow = sampling && y % stridePx == 0
            ? reinterpret_cast<qfloat16 *>(sample->pixels.scanLine(y / stridePx)) : nullptr;
        for (int x = 0; x < w; x += step) {
            const quint16 *px = reinterpret_cast<const quint16 *>(row + size_t(x) * 8);
            const float r = halfToFloat(px[0]);
            const float g = halfToFloat(px[1]);
            const float b = halfToFloat(px[2]);
            const float a = halfToFloat(px[3]);
            if (!std::isfinite(a) || a <= 0.0f) {
                continue;
            }
            float rgb[3] = {r, g, b};
            toRec709(rgb, out->cg);
            meter.add(rgb[0], rgb[1], rgb[2]);
            if (sampleRow && x % stridePx == 0)
                HdrFrame::write(sampleRow + 4 * (x / stridePx), rgb, 1.0f);
        }
    }

    const float average = meter.logAverage();
    if (sampling)
        sample->average = average;
    const HdrPreview::Curve curve(average, exposureEv, HdrPreview::CurveKind::AgX);

    result = QImage(w, h, QImage::Format_RGBA8888);
    if (result.isNull()) {
        setFail(QStringLiteral("ultrahdr alloc failed"), LoadErrorCategory::Corrupt,
                errOut, catOut);
        uhdr_release_decoder(dec);
        return QImage();
    }

    uchar *dstBase = result.bits();
    const int bpl = result.bytesPerLine();
    auto *const linearBase = HdrFrame::pixels(linear, w, h);
    // 增益图已用 SDR 参考白归一化。原生输出保留原曝光，场景自动曝光仅用于 SDR 预览。
    const float nativeGain = std::exp2(std::clamp(exposureEv, -8.0f, 8.0f));
    const auto renderRows = [&](int begin, int end) {
        for (int y = begin; y < end; ++y) {
            if (cancel && cancel->load())
                return;
            const uchar *row = base + size_t(y) * stride * 8;
            uchar *dst = dstBase + size_t(y) * size_t(bpl);
            for (int x = 0; x < w; ++x) {
                const quint16 *px = reinterpret_cast<const quint16 *>(row + size_t(x) * 8);
                float rgb[3] = {halfToFloat(px[0]), halfToFloat(px[1]), halfToFloat(px[2])};
                toRec709(rgb, out->cg);
                const float a = halfToFloat(px[3]);
                if (linearBase)
                    HdrFrame::write(linearBase + (qsizetype(y) * w + x) * 4, rgb, nativeGain, a);
                uchar rgb8[3];
                curve.map(rgb, rgb8, x, y);
                dst[x * 4 + 0] = rgb8[0];
                dst[x * 4 + 1] = rgb8[1];
                dst[x * 4 + 2] = rgb8[2];
                dst[x * 4 + 3] = std::isfinite(a)
                    ? uchar(std::clamp(int(std::lround(std::clamp(a, 0.0f, 1.0f) * 255.0f)), 0, 255))
                    : 255;
            }
        }
    };
    // 直接写入不重叠的扫描线。小图不建线程，避免后台任务等待自身所在的全局池。
    const int workers = std::clamp(std::min(QThread::idealThreadCount(), h / 256), 1, 8);
    if (workers == 1) {
        renderRows(0, h);
    } else {
        QThreadPool pool;
        pool.setMaxThreadCount(workers - 1);
        for (int i = 1; i < workers; ++i)
            pool.start([&, i] { renderRows(h * i / workers, h * (i + 1) / workers); });
        renderRows(0, h / workers);
        pool.waitForDone();
    }

    uhdr_release_decoder(dec);
    if (cancel && cancel->load())
        return {};
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);
    const auto transform = QImageReader(&buffer, "jpeg").transformation();
    orient(result, transform);
    if (linear)
        orient(*linear, transform);
    if (sampling)
        orient(sample->pixels, transform);
    return result;
#else
    Q_UNUSED(cancel);
    Q_UNUSED(linear);
    Q_UNUSED(data);
    Q_UNUSED(exposureEv);
    setFail(QStringLiteral("ultrahdr unsupported build"), LoadErrorCategory::Unsupported,
            errOut, catOut);
    return QImage();
#endif
}

QImage previewExposure(const HdrFrame::ExposureSample &sample, float ev)
{
    if (sample.pixels.format() != QImage::Format_RGBA16FPx4)
        return {};
    const HdrPreview::Curve curve(sample.average, ev, HdrPreview::CurveKind::AgX);
    QImage result(sample.pixels.size(), QImage::Format_RGB32);
    for (int y = 0; y < result.height(); ++y) {
        const auto *src = reinterpret_cast<const qfloat16 *>(sample.pixels.constScanLine(y));
        auto *dst = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            const float rgb[3] = {src[4*x], src[4*x+1], src[4*x+2]};
            uchar out[3];
            curve.map(rgb, out, x, y);
            dst[x] = qRgb(out[0], out[1], out[2]);
        }
    }
    return result;
}

} // namespace UltraHdrLoader
