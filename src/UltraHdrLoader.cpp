#include "UltraHdrLoader.h"

#include "DecodeLimits.h"
#include "HdrPreview.h"

#include <QFile>
#include <QFileInfo>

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
// IEEE-754 半精度 → 单精度。只处理本模块会遇到的常规值（正常数 / 0 / inf / nan）。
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
            int e = -1;
            quint32 m = man;
            do {
                ++e;
                m <<= 1;
            } while ((m & 0x400u) == 0);
            bits = sign | (quint32(127 - 15 - e) << 23) | ((m & 0x3FFu) << 13);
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
    return s == QLatin1String("jpg") || s == QLatin1String("jpeg");
}

bool probe(const QByteArray &data)
{
#ifdef HAS_LIBULTRAHDR
    if (data.size() < 4) {
        return false;
    }
    return is_uhdr_image(const_cast<char *>(data.constData()), int(data.size())) != 0;
#else
    Q_UNUSED(data);
    return false;
#endif
}

bool probeFile(const QString &path)
{
#ifdef HAS_LIBULTRAHDR
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    // 先做便宜的头部嗅探：Ultra HDR 的增益图元数据（XMP 里的 hdrgm: 命名空间）
    // 随主图写在文件前部，普通 JPEG 前 256 KB 里不会有这个标记。
    // 不命中就直接返回，避免为每个普通 JPEG 多读一遍整文件。
    const QByteArray head = f.read(256 * 1024);
    if (!head.contains("hdrgm:") && !head.contains("GainMap")) {
        f.close();
        return false;
    }
    const QByteArray data = head + f.readAll();
    f.close();
    return probe(data);
#else
    Q_UNUSED(path);
    return false;
#endif
}

QImage decode(const QByteArray &data, QString *errOut, LoadErrorCategory *catOut,
              float exposureEv)
{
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
    if (err.error_code == UHDR_CODEC_OK) {
        err = uhdr_dec_set_out_img_format(dec, UHDR_IMG_FMT_64bppRGBAHalfFloat);
    }
    if (err.error_code == UHDR_CODEC_OK) {
        err = uhdr_dec_set_out_color_transfer(dec, UHDR_CT_LINEAR);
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
    HdrPreview::Meter meter;
    for (int y = 0; y < h; y += step) {
        const uchar *row = base + size_t(y) * stride * 8;   // 8 字节/像素
        for (int x = 0; x < w; x += step) {
            const quint16 *px = reinterpret_cast<const quint16 *>(row + size_t(x) * 8);
            const float r = halfToFloat(px[0]);
            const float g = halfToFloat(px[1]);
            const float b = halfToFloat(px[2]);
            const float a = halfToFloat(px[3]);
            if (!std::isfinite(a) || a <= 0.0f) {
                continue;
            }
            meter.add(r, g, b);
        }
    }

    const HdrPreview::Curve curve(meter, exposureEv);

    result = QImage(w, h, QImage::Format_RGBA8888);
    if (result.isNull()) {
        setFail(QStringLiteral("ultrahdr alloc failed"), LoadErrorCategory::Corrupt,
                errOut, catOut);
        uhdr_release_decoder(dec);
        return QImage();
    }

    uchar *dstBase = result.bits();
    const int bpl = result.bytesPerLine();
    for (int y = 0; y < h; ++y) {
        const uchar *row = base + size_t(y) * stride * 8;
        uchar *dst = dstBase + size_t(y) * size_t(bpl);
        for (int x = 0; x < w; ++x) {
            const quint16 *px = reinterpret_cast<const quint16 *>(row + size_t(x) * 8);
            const float rgb[3] = {halfToFloat(px[0]), halfToFloat(px[1]), halfToFloat(px[2])};
            const float a = halfToFloat(px[3]);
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

    uhdr_release_decoder(dec);
    return result;
#else
    Q_UNUSED(data);
    Q_UNUSED(exposureEv);
    setFail(QStringLiteral("ultrahdr unsupported build"), LoadErrorCategory::Unsupported,
            errOut, catOut);
    return QImage();
#endif
}

} // namespace UltraHdrLoader
