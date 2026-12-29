#pragma once

#include <QImage>
#include <QtCore/qfloat16.h>

#include <algorithm>
#include <cmath>

// 识别结果始终伴随主帧。只有当前屏幕可用 HDR 且通过内存预检时才另存线性像素。
struct HdrFrame
{
    enum class Kind { None, Radiance, OpenExr, UltraJpeg };
    Kind kind = Kind::None;
    QImage linear;   // RGBA16F，线性 Rec.709 基色，1.0 为参考白，允许负色和高于白点的高光
    float appliedEv = 0.0f;

    // 大幅增益图合成时间长。复用测光的稀疏采样，在滑块拖动中先更新视口。
    struct ExposureSample {
        QImage pixels;  // 未加 EV 的线性 RGB，随主帧计入缓存成本
        float average = 0;
    } sample;

    static bool fits(const QSize &size)
    {
        return !size.isEmpty() && size.width() <= 16384 && size.height() <= 16384
            && qint64(size.width()) * size.height() <= 64LL * 1024 * 1024;
    }

    // 输出由调用方按已预留的尺寸提供。尺寸不匹配时保留原来的 SDR 解码。
    static qfloat16 *pixels(QImage *target, int width, int height)
    {
        if (!target)
            return nullptr;
        if (target->format() != QImage::Format_RGBA16FPx4
            || target->size() != QSize(width, height) || target->bytesPerLine() != width * 8LL) {
            *target = QImage();
            return nullptr;
        }
        return reinterpret_cast<qfloat16 *>(target->bits());
    }

    static void write(qfloat16 *out, const float rgb[3], float exposure, float alpha = 1.0f)
    {
        for (int i = 0; i < 3; ++i) {
            const float v = rgb[i] * exposure;
            out[i] = qfloat16(std::isfinite(v) ? std::clamp(v, -65504.0f, 65504.0f) : 0.0f);
        }
        out[3] = qfloat16(std::isfinite(alpha) ? std::clamp(alpha, 0.0f, 1.0f) : 1.0f);
    }
};

struct HdrPolicy
{
    int mode = 0;   // 0 自动、1 开启、2 关闭
    bool autoMetadata = true;
    bool screenHdr = false;

    bool gainMaps() const { return mode == 1 || (mode == 0 && autoMetadata); }
    bool native() const { return mode != 2 && screenHdr; }
};
