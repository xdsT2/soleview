// #86 / #97 回归单测：底栏显隐时胶片栏锚点与鸟瞰图避让的纯几何口径。
//
// 三处调用点（applyChromeLayout / relocateBrowser / updateStatusBottomInset）现在
// 共用 ChromeLayoutMath，本用例把公式钉死：
//   - 胶片栏：底栏可见避让 8；收起距下缘 16；播放栏可见优先贴播放栏上缘 8。
//   - 鸟瞰图：默认 32；底栏可见且（窄窗 <920 或贴边）立刻抬高；收起回 32；
//     播放栏/胶片栏可见时叠加。
#include "ChromeLayoutMath.h"
#include "SettingsWindowGeometry.h"

#include <cstdio>

static int g_failures = 0;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            ++g_failures; \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        } \
    } while (0)

int main()
{
    // #110 设置窗口：圆角可斜拖，直边不侵入导航、页头与页脚按钮。
    {
        using SettingsWindowGeometry::verticalTarget;
        const QRect work(-2560, 52, 2560, 1388);
        const QRect normal(-1920, 156, 1335, 980);
        const QRect full(-1920, 52, 1335, 1388);
        CHECK(verticalTarget(normal, work, {}, 980) == full);
        CHECK(verticalTarget(full, work, normal, 980) == normal);
        // 纵向铺满后水平调宽，恢复不应把横向调整也撤回。
        CHECK(verticalTarget(full.adjusted(15, 0, 140, 0), work, normal, 980)
              == normal.adjusted(15, 0, 140, 0));
        CHECK(verticalTarget(full, work, {}, 980) == QRect(-1920, 256, 1335, 980));
        CHECK(verticalTarget(full, work, normal.translated(0, -150), 980).top() == work.top());
        CHECK(verticalTarget(full, work, normal.translated(0, 950), 980).bottom() == work.bottom());
    }

    for (const QSize size : {QSize(900, 660), QSize(1068, 784)}) {
        const auto edges = [size](qreal x, qreal y) {
            return SettingsWindowGeometry::resizeEdges(size, {x, y});
        };
        const int w = size.width(), h = size.height();
        CHECK(edges(8, 8) == (Qt::TopEdge | Qt::LeftEdge));
        CHECK(edges(w - 8, 8) == (Qt::TopEdge | Qt::RightEdge));
        CHECK(edges(8, h - 8) == (Qt::BottomEdge | Qt::LeftEdge));
        CHECK(edges(w - 3, h - 3) == (Qt::BottomEdge | Qt::RightEdge));
        CHECK(edges(w - 8, h - 8) == (Qt::BottomEdge | Qt::RightEdge));
        CHECK(edges(w - 10, h - 4) == (Qt::BottomEdge | Qt::RightEdge));
        CHECK(edges(w - 4, h - 10) == (Qt::BottomEdge | Qt::RightEdge));
        CHECK(edges(5.6, 100) == Qt::LeftEdge);
        CHECK(edges(w - 6, 100) == Qt::RightEdge);
        CHECK(edges(200, 5.6) == Qt::TopEdge);
        CHECK(edges(200, h - 6) == Qt::BottomEdge);
        CHECK(!edges(6, 100) && !edges(w - 6.4, 100));
        CHECK(!edges(200, 6) && !edges(200, h - 6.4));
        CHECK(!edges(18, h - 10) && !edges(w - 19, h - 10));
        CHECK(!edges(w - 23, 12) && !edges(w / 2, h / 2));
    }
    // —— 胶片栏下缘锚点 ——
    {
        // 底栏可见：避让胶囊 8px（胶囊 y=800）
        CHECK(ChromeLayoutMath::filmstripBottom(true, 800, false, 0, 1, 900 - 2) == 792);
        // 底栏收起：距内容区下缘 16（contentY=1, contentH=898 → bottom=883）
        CHECK(ChromeLayoutMath::filmstripBottom(false, 800, false, 0, 1, 898) == 883);
        // 播放栏优先：忽略底栏状态
        CHECK(ChromeLayoutMath::filmstripBottom(true, 800, true, 700, 1, 898) == 692);
        CHECK(ChromeLayoutMath::filmstripBottom(false, 800, true, 700, 1, 898) == 692);
        // 无底栏控件（-1）时按收起处理
        CHECK(ChromeLayoutMath::filmstripBottom(true, -1, false, 0, 1, 898) == 883);
    }

    // —— 鸟瞰图底部留白 ——
    {
        // 底栏隐藏：默认 32
        CHECK(ChromeLayoutMath::minimapBottomInset(false, true, 1000, 800, 900,
                                                   false, 0, false, 0) == 32);
        // 窄窗 + 底栏可见：立即抬高（900-800+10=110），与相位无关
        CHECK(ChromeLayoutMath::minimapBottomInset(true, false, 800, 800, 900,
                                                   false, 0, false, 0) == 110);
        // 宽窗但贴边：同样抬高
        CHECK(ChromeLayoutMath::minimapBottomInset(true, true, 1600, 800, 900,
                                                   false, 0, false, 0) == 110);
        // 宽窗 + 悬浮底栏：不需要避让，保持 32
        CHECK(ChromeLayoutMath::minimapBottomInset(true, false, 1600, 800, 900,
                                                   false, 0, false, 0) == 32);
        // 播放栏（窄窗）叠加
        CHECK(ChromeLayoutMath::minimapBottomInset(false, false, 700, 800, 900,
                                                   true, 700, false, 0) == 210);
        // 胶片栏可见时叠加取大
        CHECK(ChromeLayoutMath::minimapBottomInset(false, false, 1600, 800, 900,
                                                   false, 0, true, 650) == 260);
        // 底栏由显到隐：inset 从抬高态回落到默认 32
        CHECK(ChromeLayoutMath::minimapBottomInset(false, false, 800, 800, 900,
                                                   false, 0, false, 0) == 32);
    }

    // —— #115 主界面 Apple HIG 错层常量与纯函数 ——
    {
        CHECK(ChromeLayoutMath::kTopBarHeight == 38);
        CHECK(ChromeLayoutMath::kDockHeight == 44);
        CHECK(ChromeLayoutMath::kDockBottomFloating == 25);
        CHECK(ChromeLayoutMath::kDockBottomEdge == 0);
        CHECK(ChromeLayoutMath::kStatusBottomFloating == 5);
        CHECK(ChromeLayoutMath::kStatusBottomEdge == 50);
        CHECK(ChromeLayoutMath::kStatusBottomHidden == 8);
        // 悬浮 / 长胶囊：底栏抬 25px，底角文字沉到 5px（两者互不遮挡）。
        CHECK(ChromeLayoutMath::dockBottomOffset(false) == 25);
        CHECK(ChromeLayoutMath::dockBottomOffset(true) == 0);
        CHECK(ChromeLayoutMath::dockTopY(1, 900, 44, false) == 1 + 900 - 44 - 25);
        CHECK(ChromeLayoutMath::dockTopY(1, 900, 44, true) == 1 + 900 - 44);
        CHECK(ChromeLayoutMath::statusBottomGap(true, false) == 5);
        CHECK(ChromeLayoutMath::statusBottomGap(true, true) == 50);
        CHECK(ChromeLayoutMath::statusBottomGap(false, false) == 8);
        CHECK(ChromeLayoutMath::statusBottomGap(false, true) == 8);
        // 底栏可见且为悬浮/胶囊时：底栏顶边 y=900-44-25=831，文字下缘 y=900-5=895
        // 位于底栏下方（y 更大），互不遮挡；Edge 文字在 y=850，位于底栏顶边 856 之上。
        CHECK(ChromeLayoutMath::statusBottomGap(true, false) < 25);
        CHECK(ChromeLayoutMath::statusBottomGap(true, true) > 44);
        // 同一位置兼容悬浮/长胶囊/贴边，底栏显隐不改变锚点。
        for (const int top : {817, 835, 856}) {
            CHECK(ChromeLayoutMath::mediaBottom(top, 0, 0) == top - 8);
            CHECK(ChromeLayoutMath::mediaBottom(top, 90, 0) == top - 106);
            CHECK(ChromeLayoutMath::mediaBottom(top, 90, 40) == top - 154);
        }
    }

    if (g_failures == 0) {
        std::printf("chromelayout.pure: PASS\n");
        return 0;
    }
    std::printf("chromelayout.pure: FAIL (%d)\n", g_failures);
    return 1;
}
