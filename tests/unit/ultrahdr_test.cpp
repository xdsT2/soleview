// Ultra HDR JPEG（增益图）解码单测。
//
// 样本通过环境变量给（仓库不内置第三方图片）：
//   SOLEVIEW_UHDR_SAMPLE  —— 含增益图的 Ultra HDR JPEG（必填才跑解码段）
//   SOLEVIEW_UHDR_PLAIN   —— 普通 JPEG（必填才跑「不得误判」段）
// 两者都缺时整条用例直接 PASS（与仓库里可选样本目录的既有口径一致）。
#include "UltraHdrLoader.h"

#include <QByteArray>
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

int main()
{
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
        CHECK(!img.isNull());
        if (!img.isNull()) {
            const QSize baseSize = QImageReader(p).size();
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
        std::printf("ultrahdr.pure: no SOLEVIEW_UHDR_SAMPLE, decode section skipped\n");
    }

    if (g_failures == 0) {
        std::printf("ultrahdr.pure: PASS\n");
        return 0;
    }
    std::fprintf(stderr, "ultrahdr.pure: %d failure(s)\n", g_failures);
    return 1;
}
