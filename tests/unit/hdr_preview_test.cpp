// HdrPreview 纯逻辑单测（需求池 I3-2 / BUG-20261128-03，2026-12-12 改为中灰锚定曝光）：
// 曝光锚点用对数平均亮度（中灰 0.18），曲线在 RGB 域压缩，输出带确定性抖动。
#include "HdrPreview.h"

#include <cmath>
#include <cstdio>
#include <vector>

static int g_failures = 0;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            ++g_failures; \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

static void mapOne(const HdrPreview::Curve &c, float r, float g, float b,
                   unsigned char out[3], int x = 0, int y = 0)
{
    const float rgb[3] = {r, g, b};
    c.map(rgb, out, x, y);
}

int main()
{
    // 1. 全黑 / NaN 不进统计：无样本时曝光锚点回退中灰，曲线不炸亮暗部。
    {
        HdrPreview::Meter m;
        m.add(0.0f, 0.0f, 0.0f);
        m.add(-1.0f, -1.0f, -1.0f);       // 负亮度（超出色域）同样不计入
        m.add(std::nanf(""), 1.0f, 1.0f);
        CHECK(m.count() == 0);
        CHECK(std::fabs(m.whitePoint() - 1.0f) < 1e-6f);
        CHECK(std::fabs(m.logAverage() - HdrPreview::kMidGreyKey) < 1e-6f);

        const HdrPreview::Curve c(m);
        unsigned char px[3];
        mapOne(c, 0.0f, 0.0f, 0.0f, px);
        CHECK(px[0] <= 1 && px[1] <= 1 && px[2] <= 1);
        mapOne(c, -5.0f, -5.0f, -5.0f, px);
        CHECK(px[0] <= 1 && px[1] <= 1 && px[2] <= 1);
    }

    // 2. 白点仍是有效非黑亮的 99.5% 分位；纯黑像素不参与。
    {
        HdrPreview::Meter m;
        for (int i = 0; i < 950; ++i) m.add(0.5f, 0.5f, 0.5f);
        for (int i = 0; i < 40; ++i) m.add(4.0f, 4.0f, 4.0f);
        for (int i = 0; i < 10; ++i) m.add(40.0f, 40.0f, 40.0f);
        for (int i = 0; i < 1000; ++i) m.add(0.0f, 0.0f, 0.0f);
        CHECK(m.count() == 1000);
        CHECK(m.whitePoint() > 3.9f);
        CHECK(m.whitePoint() <= 40.0f);
    }

    // 3. 对数平均 = 几何平均（1000 个 0.5 与 1000 个 2.0 的几何平均是 1.0）。
    {
        HdrPreview::Meter m;
        for (int i = 0; i < 1000; ++i) m.addLuma(0.5f);
        for (int i = 0; i < 1000; ++i) m.addLuma(2.0f);
        CHECK(std::fabs(m.logAverage() - 1.0f) < 1e-3f);
    }

    // 4. 天空样本回归：中位 3.2、p99 26.6、p99.9 200。
    //    旧口径（白点 1.0）会把 3.2 直接压成死白；中灰锚定后中位回到中间调。
    {
        HdrPreview::Meter m;
        for (int i = 0; i < 880; ++i) m.addLuma(3.203f);
        for (int i = 0; i < 90; ++i) m.addLuma(7.449f);
        for (int i = 0; i < 29; ++i) m.addLuma(26.594f);
        for (int i = 0; i < 1; ++i) m.addLuma(200.0f);

        const HdrPreview::Curve c(m);
        unsigned char mid[3], hi[3], top[3];
        mapOne(c, 3.203f, 3.203f, 3.203f, mid);
        mapOne(c, 26.594f, 26.594f, 26.594f, hi);
        mapOne(c, 200.0f, 200.0f, 200.0f, top);
        CHECK(mid[1] > 60);          // 不再整片死白
        CHECK(mid[1] < 220);
        CHECK(hi[1] >= mid[1]);      // 单调
        CHECK(top[1] >= hi[1]);
        CHECK(top[1] > 200);         // 极端高光仍然很亮
    }

    // 5. 四条曲线在灰阶上单调、黑点接近 0、输出不越界。
    {
        const HdrPreview::CurveKind kinds[] = {
            HdrPreview::CurveKind::AcesFitted,
            HdrPreview::CurveKind::AgX,
            HdrPreview::CurveKind::PbrNeutral,
            HdrPreview::CurveKind::Reinhard,
        };
        for (HdrPreview::CurveKind kind : kinds) {
            const HdrPreview::Curve c(1.0f, 0.0f, kind);   // 曝光锚点 = 1.0
            unsigned char prev[3] = {0, 0, 0};
            for (int i = 0; i <= 400; ++i) {
                const float lin = float(i) * 0.05f;        // 0 ~ 20
                unsigned char px[3];
                // 固定抖动坐标：逐像素抖动会让相邻样本差 ±1，单调性要按同一坐标判。
                mapOne(c, lin, lin, lin, px, 0, 0);
                CHECK(px[1] >= prev[1]);
                prev[1] = px[1];
            }
            unsigned char black[3];
            mapOne(c, 0.0f, 0.0f, 0.0f, black);
            CHECK(black[1] <= 1);
        }
    }

    // 6. 曝光 EV：+1 档线性值 ×2，画面必须更亮；增益严格翻倍。
    {
        const HdrPreview::Curve base(1.0f, 0.0f, HdrPreview::CurveKind::AgX);
        const HdrPreview::Curve plus(1.0f, 1.0f, HdrPreview::CurveKind::AgX);
        const HdrPreview::Curve minus(1.0f, -1.0f, HdrPreview::CurveKind::AgX);
        CHECK(std::fabs(plus.gain() / base.gain() - 2.0f) < 1e-4f);
        CHECK(std::fabs(minus.gain() / base.gain() - 0.5f) < 1e-4f);
        unsigned char a[3], b[3], d[3];
        mapOne(base, 0.5f, 0.5f, 0.5f, a);
        mapOne(plus, 0.5f, 0.5f, 0.5f, b);
        mapOne(minus, 0.5f, 0.5f, 0.5f, d);
        CHECK(b[1] > a[1]);
        CHECK(d[1] < a[1]);
    }

    // 7. 自动曝光把几何平均锚到中灰：同一张图换个亮度量纲，输出基本不变。
    {
        HdrPreview::Meter m1, m2;
        for (int i = 0; i < 100; ++i) m1.addLuma(0.2f);
        for (int i = 0; i < 100; ++i) m2.addLuma(0.2f * 64.0f);
        const HdrPreview::Curve c1(m1), c2(m2);
        unsigned char p1[3], p2[3];
        mapOne(c1, 0.2f, 0.2f, 0.2f, p1);
        mapOne(c2, 0.2f * 64.0f, 0.2f * 64.0f, 0.2f * 64.0f, p2);
        CHECK(std::abs(int(p1[1]) - int(p2[1])) <= 2);
    }

    // 8. 抖动确定性：同一坐标两次结果完全一致（并行分块逐像素可比的保证）。
    {
        const HdrPreview::Curve c(1.0f, 0.0f, HdrPreview::CurveKind::AgX);
        unsigned char p1[3], p2[3];
        mapOne(c, 0.18f, 0.18f, 0.18f, p1, 37, 91);
        mapOne(c, 0.18f, 0.18f, 0.18f, p2, 37, 91);
        CHECK(p1[0] == p2[0] && p1[1] == p2[1] && p1[2] == p2[2]);
    }

    if (g_failures == 0) {
        std::printf("hdrpreview.pure: PASS\n");
        return 0;
    }
    std::fprintf(stderr, "hdrpreview.pure: %d failure(s)\n", g_failures);
    return 1;
}
