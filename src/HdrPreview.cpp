#include "HdrPreview.h"

#include <algorithm>
#include <cmath>

namespace HdrPreview {

namespace {

// 亮度下限：低于它的视作纯黑。3D 渲染天空穹顶下半球常是精确 0，
// 不排除会把这些像素算进统计，把曝光锚点整体拉低、暗部炸亮。
constexpr float kBlackLuma = 1e-6f;
// 白点夹取：全黑图/坏数据兜底，避免除小数。
constexpr float kMinWhite = 1e-3f;
constexpr float kMaxWhite = 1e9f;

inline float lumaOf(float r, float g, float b)
{
    // rec709：Y = 0.2126R + 0.7152G + 0.0722B
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

inline double srgbEncode(double v)
{
    v = std::clamp(v, 0.0, 1.0);
    return (v <= 0.0031308) ? (v * 12.92) : (1.055 * std::pow(v, 1.0 / 2.4) - 0.055);
}

// Interleaved Gradient Noise（Jorge Jimenez）：确定性、逐像素的抖动图案。
// 同一 (x, y) 恒得同一值，所以并行分块与单线程结果逐像素一致。
inline float ign(int x, int y)
{
    const double d = 0.06711056 * double(x) + 0.00583715 * double(y);
    const double v = 52.9829189 * (d - std::floor(d));
    return float(v - std::floor(v));
}

// ---- ACES Fitted（Stephen Hill，MIT）-------------------------------------
void acesFitted(float c[3])
{
    // sRGB => XYZ => D65_2_D60 => AP1 => RRT_SAT
    static const float in[3][3] = {
        {0.59719f, 0.35458f, 0.04823f},
        {0.07600f, 0.90834f, 0.01566f},
        {0.02840f, 0.13383f, 0.83777f},
    };
    // ODT_SAT => XYZ => D60_2_D65 => sRGB
    static const float out[3][3] = {
        {1.60475f, -0.53108f, -0.07367f},
        {-0.10208f, 1.10813f, -0.00605f},
        {-0.00327f, -0.07276f, 1.07602f},
    };
    float v[3];
    for (int i = 0; i < 3; ++i) {
        v[i] = c[0] * in[0][i] + c[1] * in[1][i] + c[2] * in[2][i];
    }
    for (int i = 0; i < 3; ++i) {
        const float x = std::max(v[i], 0.0f);
        const float a = x * (x + 0.0245786f) - 0.000090537f;
        const float b = x * (0.983729f * x + 0.4329510f) + 0.238081f;
        v[i] = a / b;
    }
    for (int i = 0; i < 3; ++i) {
        c[i] = v[0] * out[0][i] + v[1] * out[1][i] + v[2] * out[2][i];
    }
}

// ---- AgX 最小实现（Benjamin Wrensch，MIT）-------------------------------
// 默认 look（无 ASC CDL 调整）；sigmoid 用 6 阶多项式近似。
void agx(float c[3])
{
    static const float inset[3][3] = {
        {0.842479062253094f, 0.0423282422610123f, 0.0423756549057051f},
        {0.0784335999999992f, 0.878468636469772f, 0.0784336f},
        {0.0792237451477643f, 0.0791661274605434f, 0.879142973793104f},
    };
    static const float outset[3][3] = {
        {1.19687900512017f, -0.0528968517574562f, -0.0529716355144438f},
        {-0.0980208811401368f, 1.15190312990417f, -0.0980434501171241f},
        {-0.0990297440797205f, -0.0989611768448433f, 1.15107367264116f},
    };
    const float minEv = -12.47393f;
    const float maxEv = 4.026069f;

    float v[3];
    for (int i = 0; i < 3; ++i) {
        v[i] = c[0] * inset[0][i] + c[1] * inset[1][i] + c[2] * inset[2][i];
    }
    for (int i = 0; i < 3; ++i) {
        // log2 编码（先夹到正数，避免 -inf），再归一化到 [0,1]
        const float lg = std::log2(std::max(v[i], 1e-10f));
        const float t = (std::clamp(lg, minEv, maxEv) - minEv) / (maxEv - minEv);
        const float t2 = t * t;
        const float t4 = t2 * t2;
        // 6 阶对比曲线近似（MSE ≈ 3.67e-06）
        v[i] = 15.5f * t4 * t2 - 40.14f * t4 * t + 31.96f * t4
               - 6.868f * t2 * t + 0.4298f * t2 + 0.1191f * t - 0.00232f;
    }
    for (int i = 0; i < 3; ++i) {
        const float lin = v[0] * outset[0][i] + v[1] * outset[1][i] + v[2] * outset[2][i];
        // 参考实现的 EOTF：线性化（目标为 sRGB 帧缓冲），之后由调用方做 sRGB 编码
        c[i] = std::pow(std::max(lin, 0.0f), 2.2f);
    }
}

// ---- Khronos PBR Neutral（Apache-2.0）-----------------------------------
void pbrNeutral(float c[3])
{
    const float startCompression = 0.8f - 0.04f;   // K_s
    const float desaturation = 0.15f;              // K_d

    const float minChannel = std::min(c[0], std::min(c[1], c[2]));
    const float offset = (minChannel < 0.08f) ? (minChannel - 6.25f * minChannel * minChannel)
                                              : 0.04f;
    float o[3] = {c[0] - offset, c[1] - offset, c[2] - offset};
    const float maxChannel = std::max(o[0], std::max(o[1], o[2]));
    if (maxChannel < startCompression) {
        c[0] = o[0];
        c[1] = o[1];
        c[2] = o[2];
        return;
    }
    const float d = 1.0f - startCompression;
    const float newMax = 1.0f - d * d / (maxChannel + d - startCompression);
    const float scale = newMax / maxChannel;
    const float g = 1.0f - 1.0f / (desaturation * (maxChannel - newMax) + 1.0f);
    for (int i = 0; i < 3; ++i) {
        const float full = o[i] * scale;
        c[i] = full + (newMax - full) * g;   // 向白点混合 = 去饱和
    }
}

// ---- 亮度域 Reinhard -----------------------------------------------------
void reinhardLuma(float c[3])
{
    const float l = lumaOf(c[0], c[1], c[2]);
    if (!(l > kBlackLuma)) {
        c[0] = c[1] = c[2] = 0.0f;
        return;
    }
    const float k = (l / (1.0f + l)) / l;
    c[0] *= k;
    c[1] *= k;
    c[2] *= k;
}

} // namespace

void Meter::addLuma(float luma)
{
    if (!std::isfinite(luma) || luma <= kBlackLuma) {
        return;
    }
    if (int(m_luma.size()) >= kCapacity) {
        // 隔一丢一：保留一半样本继续累积，等价于均匀稀疏化，内存恒定。
        for (size_t i = 0, w = 0; i < m_luma.size(); i += 2, ++w) {
            m_luma[w] = m_luma[i];
        }
        m_luma.resize(size_t((m_luma.size() + 1) / 2));
    }
    m_luma.push_back(luma);
}

void Meter::add(float r, float g, float b)
{
    if (!std::isfinite(r) || !std::isfinite(g) || !std::isfinite(b)) {
        return;
    }
    addLuma(lumaOf(r, g, b));
}

void Meter::merge(const Meter &other)
{
    // 顺序回放 other 的 luma 样本，复用 addLuma 的过滤与恒定内存稀疏化逻辑。
    // 调用方按行序合并各分块，得到的样本序列与单线程顺序解码逐样本一致。
    for (float luma : other.m_luma) {
        addLuma(luma);
    }
}

float Meter::whitePoint() const
{
    if (m_luma.empty()) {
        return 1.0f;
    }
    std::vector<float> sorted = m_luma;
    std::sort(sorted.begin(), sorted.end());
    int idx = int(std::ceil(sorted.size() * 0.995)) - 1;
    idx = std::clamp(idx, 0, int(sorted.size()) - 1);
    const float white = sorted[size_t(idx)];
    if (!std::isfinite(white) || white <= kBlackLuma) {
        return 1.0f;
    }
    return std::clamp(white, kMinWhite, kMaxWhite);
}

float Meter::logAverage() const
{
    if (m_luma.empty()) {
        return kMidGreyKey;
    }
    double sum = 0.0;
    for (float luma : m_luma) {
        sum += std::log(double(luma));
    }
    const double avg = std::exp(sum / double(m_luma.size()));
    if (!std::isfinite(avg) || avg <= kBlackLuma) {
        return kMidGreyKey;
    }
    return float(std::clamp(avg, double(kMinWhite), double(kMaxWhite)));
}

Curve::Curve(const Meter &meter, float ev, CurveKind kind)
    : Curve(meter.logAverage(), ev, kind)
{
}

Curve::Curve(float logAverage, float ev, CurveKind kind)
    : m_kind(kind)
{
    const float avg = (std::isfinite(logAverage) && logAverage > kBlackLuma)
                          ? std::clamp(logAverage, kMinWhite, kMaxWhite)
                          : kMidGreyKey;
    // 自动曝光：把几何平均亮度拉到中灰 key。
    m_scale = kMidGreyKey / avg;
    m_evGain = std::isfinite(ev) ? std::exp2(std::clamp(ev, -8.0f, 8.0f)) : 1.0f;
}

void Curve::map(const float rgb[3], unsigned char out[3], int x, int y) const
{
    float c[3];
    const float gain = m_scale * m_evGain;
    for (int i = 0; i < 3; ++i) {
        const float v = rgb[i];
        c[i] = (std::isfinite(v) && v > 0.0f) ? v * gain : 0.0f;
    }

    switch (m_kind) {
    case CurveKind::AcesFitted:
        acesFitted(c);
        break;
    case CurveKind::AgX:
        agx(c);
        break;
    case CurveKind::PbrNeutral:
        pbrNeutral(c);
        break;
    case CurveKind::Reinhard:
        reinhardLuma(c);
        break;
    }

    const float noise = ign(x, y);   // [0,1)
    for (int i = 0; i < 3; ++i) {
        const double v = srgbEncode(double(c[i])) * 255.0 + double(noise) - 0.5;
        out[i] = static_cast<unsigned char>(std::clamp(int(std::lround(v)), 0, 255));
    }
}

} // namespace HdrPreview
