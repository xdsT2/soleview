#pragma once

#include <vector>

// HDR（Radiance .hdr / OpenEXR .exr / Ultra HDR JPEG）线性场景光的 SDR 预览。
//
// 曝光口径（2026-12-12 起）：
//   · 曝光锚点 = 有效非黑像素亮度的对数平均（几何平均），中灰 key 锚在 0.18；
//     旧口径把「99.5% 分位当白点」，画面里有太阳就整幅发暗、没有极端高光就过曝，
//     亮度基准会随图漂（用户反馈的过曝/发暗根因）。
//   · 99.5% 分位仍然保留为高光参考（whitePoint()），但不再参与曝光归一化。
//
// 曲线在 RGB 域压缩（不再逐通道独立套曲线），因此饱和色的高光会自然去饱和、
// 不会逐通道偏色。输出为 sRGB 编码的 8bit，并叠加确定性抖动消色带。
//
// 曲线来源与许可（均为公开公式，按公式自行实现，未复制 GPL 代码）：
//   · AcesFitted —— Stephen Hill 的 ACES 拟合（TheRealMJP/BakingLab，MIT）
//   · AgX        —— Troy Sobotka AgX 的最小实现（Benjamin Wrensch，MIT）
//   · PbrNeutral —— Khronos PBR Neutral 规范（KhronosGroup/ToneMapping，Apache-2.0）
//   · Reinhard   —— 亮度域 Reinhard（公开论文公式）
namespace HdrPreview {

enum class CurveKind {
    AcesFitted,   // 电影感对比，高光去饱和
    AgX,          // 对数域，默认：宽动态范围最稳
    PbrNeutral,   // 基色 1:1，不动颜色只压高光
    Reinhard,     // 最保守的兜底
};

// 线性亮度计量。只收「有限且亮度 > 0」的样本，样本数超上限后隔一丢一，
// 因此内存占用与图片尺寸无关（上限约 26 万个 float）。
class Meter
{
public:
    static constexpr int kCapacity = 262144;

    // r/g/b 为线性场景光；非有限值与非正亮度一律忽略。
    void add(float r, float g, float b);
    void addLuma(float luma);

    // 并行解码时每个分块用自己的 Meter 统计，按行序合并回主 Meter。
    // 按 other 的样本顺序逐个 addLuma，等价于单线程按扫描序 add 的结果：
    // 分位数、隔一丢一的稀疏化行为与单线程路径完全一致（逐像素可比）。
    void merge(const Meter &other);

    int count() const { return int(m_luma.size()); }

    // 99.5% 分位亮度；样本不足或全黑时回退 1.0。仅作高光参考，不参与曝光。
    float whitePoint() const;

    // 对数平均（几何平均）亮度；无有效样本时回退 key（0.18）。
    float logAverage() const;

private:
    std::vector<float> m_luma;
};

// 中灰 key：曝光把几何平均亮度锚到这个线性值。
constexpr float kMidGreyKey = 0.18f;

class Curve
{
public:
    // meter：整幅图的亮度统计（决定自动曝光）；ev：曝光补偿（每档 ×2 / ×0.5）。
    explicit Curve(const Meter &meter, float ev = 0.0f, CurveKind kind = CurveKind::AgX);

    // 显式曝光锚点（单测 / 已知平均亮度时用）。
    Curve(float logAverage, float ev, CurveKind kind);

    // 线性 RGB → 8bit sRGB。x/y 只用于确定性抖动图案（同一像素坐标结果恒定，
    // 因此分块并行与单线程逐像素一致）。
    void map(const float rgb[3], unsigned char out[3], int x = 0, int y = 0) const;

    // 实际生效的线性增益（自动曝光 × EV 补偿）。
    float gain() const { return m_scale * m_evGain; }
    CurveKind kind() const { return m_kind; }

private:
    CurveKind m_kind = CurveKind::AgX;
    float m_scale = 1.0f;     // key / logAverage
    float m_evGain = 1.0f;    // 2^ev
};

} // namespace HdrPreview
