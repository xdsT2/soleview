#pragma once

#include <QImage>
#include <QRegion>
#include <memory>

// 只依据当前窗口所在的输出。位深、ACM 开关与 HDR 文件格式均不能证明屏幕已进入 HDR。
struct HdrScreen {
    quintptr monitor = 0;
    bool active = false;
    float white = 1.0f;   // scRGB，1.0 = 80 cd/m²
    float peak = 1.0f;

    static HdrScreen forWindow(quintptr window);
    static HdrScreen forMonitor(quintptr monitor);
};

// 与 Qt 共用窗口和视口坐标。Windows 合成器只覆盖实际图片区域，控件沿用 Qt 的 SDR 绘制。
class HdrOutput {
public:
    struct Layout {
        QSize size;          // 窗口客户区，物理像素
        QRectF image;
        QRegion visible;     // 控件、边框、缩略图等之外的区域
        bool nearest = false;
        float exposure = 1.0f;  // 滑条与上次完整解码之间的临时曝光比
        bool operator==(const Layout &other) const;
    };

    HdrOutput();
    ~HdrOutput();
    HdrOutput(const HdrOutput &) = delete;
    HdrOutput &operator=(const HdrOutput &) = delete;

    bool present(quintptr window, const HdrScreen &screen, const QImage &linear, const Layout &layout);
    void reset();
    bool active() const;
    bool occluded() const;
#ifdef SOLEVIEW_HDR_TEST
    static bool testRenderer(QString *detail);
    void testOccludeNextPresent();
#endif

private:
    struct State;
    std::unique_ptr<State> m_state;
};
