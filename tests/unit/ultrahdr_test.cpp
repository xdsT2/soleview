// Ultra HDR JPEG（增益图）解码单测。
//
// 默认用同一套编码器生成带高光的渐变图。可额外用 SOLEVIEW_UHDR_SAMPLE 和
// SOLEVIEW_UHDR_PLAIN 指定相机原片和普通 JPEG，原片始终只读。
#include "UltraHdrLoader.h"
#include "HdrFrame.h"
#ifdef HAS_LIBULTRAHDR
#include <ultrahdr_api.h>
#endif

#include <QByteArray>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>

#include <cstdio>

static int g_failures = 0;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            ++g_failures; \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

static QByteArray readAll(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return QByteArray();
    }
    const QByteArray data = f.readAll();
    f.close();
    return data;
}

#ifdef HAS_LIBULTRAHDR
static QByteArray gradient(int width = 96, int height = 64)
{
    QImage pixels(width, height, QImage::Format_RGBA16FPx4);
    for (int y = 0; y < pixels.height(); ++y) {
        auto *row = reinterpret_cast<qfloat16 *>(pixels.scanLine(y));
        for (int x = 0; x < pixels.width(); ++x) {
            const float value = 0.1f + 7.0f * x / (pixels.width() - 1);
            const float rgb[] = {value, value, value};
            HdrFrame::write(row + x * 4, rgb, 1.0f);
        }
    }
    auto *encoder = uhdr_create_encoder();
    if (!encoder)
        return {};
    uhdr_raw_image_t input{};
    input.fmt = UHDR_IMG_FMT_64bppRGBAHalfFloat;
    input.cg = UHDR_CG_BT_709;
    input.ct = UHDR_CT_LINEAR;
    input.range = UHDR_CR_FULL_RANGE;
    input.w = pixels.width();
    input.h = pixels.height();
    input.planes[UHDR_PLANE_PACKED] = pixels.bits();
    input.stride[UHDR_PLANE_PACKED] = input.w;
    auto error = uhdr_enc_set_raw_image(encoder, &input, UHDR_HDR_IMG);
    if (error.error_code == UHDR_CODEC_OK)
        error = uhdr_encode(encoder);
    QByteArray bytes;
    if (error.error_code == UHDR_CODEC_OK) {
        if (auto *stream = uhdr_get_encoded_stream(encoder))
            bytes = QByteArray(static_cast<const char *>(stream->data), qsizetype(stream->data_sz));
    } else {
        std::fprintf(stderr, "Encoder failure: %s\n", error.detail);
    }
    uhdr_release_encoder(encoder);
    return bytes;
}
#endif

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
#ifdef HAS_LIBULTRAHDR
    const auto bytes = gradient();
    CHECK(!bytes.isEmpty());
    if (bytes.isEmpty())
        return 1;
    CHECK(UltraHdrLoader::probe(bytes));
    if (app.arguments().size() == 3 && app.arguments().at(1) == QStringLiteral("--fixture")) {
        // 超过大图分流的 8000 像素及 libultrahdr 原来的 8192 上限，仍只有约 1.3 MP。
        const auto wide = gradient(8320, 160);
        CHECK(!wide.isEmpty());
        QFile file(app.arguments().at(2));
        CHECK(file.open(QIODevice::WriteOnly));
        CHECK(file.write(wide) == wide.size());
        file.close();
        CHECK(UltraHdrLoader::probeFile(file.fileName()));
    }
    QImage full(96, 64, QImage::Format_RGBA16FPx4);
    QImage brighter(full.size(), full.format());
    const auto preview = UltraHdrLoader::decode(bytes, nullptr, nullptr, 0.0f, &full);
    const auto raised = UltraHdrLoader::decode(bytes, nullptr, nullptr, 1.0f, &brighter);
    CHECK(preview.size() == QSize(96, 64) && raised.size() == preview.size());
    CHECK(full.size() == preview.size() && brighter.size() == full.size());
    if (full.size() == QSize(96, 64) && brighter.size() == full.size() && !preview.isNull()) {
        const float peak = reinterpret_cast<const qfloat16 *>(full.constScanLine(32))[88 * 4];
        const float high = reinterpret_cast<const qfloat16 *>(brighter.constScanLine(32))[88 * 4];
        CHECK(peak > 1.0f && high > peak * 1.98f && high < peak * 2.02f);
        CHECK(qGray(raised.pixel(20, 32)) > qGray(preview.pixel(20, 32)));
    }
#endif
    // 1. 扩展名判定：只有 .jpg/.jpeg 是候选。
    CHECK(UltraHdrLoader::isCandidatePath(QStringLiteral("a.jpg")));
    CHECK(UltraHdrLoader::isCandidatePath(QStringLiteral("a.JPEG")));
    CHECK(!UltraHdrLoader::isCandidatePath(QStringLiteral("a.png")));
    CHECK(!UltraHdrLoader::isCandidatePath(QStringLiteral("a.hdr")));

    // 2. 垃圾数据不得误判为 Ultra HDR，也不得崩。
    {
        const QByteArray junk = QByteArray(64, '\0');
        CHECK(!UltraHdrLoader::probe(junk));
        CHECK(!UltraHdrLoader::probe(QByteArray()));
        QString err;
        LoadErrorCategory cat = LoadErrorCategory::None;
        CHECK(UltraHdrLoader::decode(junk, &err, &cat).isNull());
    }

    const QByteArray samplePath = qgetenv("SOLEVIEW_UHDR_SAMPLE");
    const QByteArray plainPath = qgetenv("SOLEVIEW_UHDR_PLAIN");

    // 3. 普通 JPEG 不得被当成 Ultra HDR（否则会绕开原路径）。
    if (!plainPath.isEmpty() && QFileInfo::exists(QString::fromLocal8Bit(plainPath))) {
        const QString p = QString::fromLocal8Bit(plainPath);
        CHECK(UltraHdrLoader::isCandidatePath(p));
        CHECK(!UltraHdrLoader::probeFile(p));
        CHECK(!UltraHdrLoader::probe(readAll(p)));
    }

    // 4. 真增益图样本：探测命中 + 解码出与主图同尺寸的非空图。
    if (!samplePath.isEmpty() && QFileInfo::exists(QString::fromLocal8Bit(samplePath))) {
        const QString p = QString::fromLocal8Bit(samplePath);
        const QByteArray data = readAll(p);
        CHECK(!data.isEmpty());
        CHECK(UltraHdrLoader::probeFile(p));
        CHECK(UltraHdrLoader::probe(data));

        QString err;
        LoadErrorCategory cat = LoadErrorCategory::None;
        const QImage img = UltraHdrLoader::decode(data, &err, &cat, 0.0f);
        if (img.isNull())
            std::fprintf(stderr, "Sample failed: %s\n", qPrintable(err));
        CHECK(!img.isNull());
        if (!img.isNull()) {
            QImageReader reader(p);
            QSize baseSize = reader.size();
            if (reader.transformation().testFlag(QImageIOHandler::TransformationRotate90))
                baseSize.transpose();
            if (baseSize.isValid()) {
                CHECK(img.size() == baseSize);
            }
            // 不能整幅死黑：解码 + 自动曝光后必须有内容。
            const QRgb px = img.pixel(img.width() / 2, img.height() / 2);
            const QRgb px2 = img.pixel(img.width() / 4, img.height() / 4);
            const bool anyContent = qRed(px) + qGreen(px) + qBlue(px) > 0
                                    || qRed(px2) + qGreen(px2) + qBlue(px2) > 0;
            CHECK(anyContent);
        }
        std::printf("ultrahdr.pure: sample=%s size=%dx%d\n",
                    qPrintable(QFileInfo(p).fileName()),
                    img.width(), img.height());
    } else {
        std::printf("ultrahdr.pure: no additional camera sample\n");
    }

    if (g_failures == 0) {
        std::printf("ultrahdr.pure: PASS\n");
        return 0;
    }
    std::fprintf(stderr, "ultrahdr.pure: %d failure(s)\n", g_failures);
    return 1;
}
