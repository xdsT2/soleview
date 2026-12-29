#include "HdrFrame.h"
#include "HdrOutput.h"

#include <QCoreApplication>
#include <cstdio>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (HdrScreen::forWindow(0).active || HdrFrame::fits(QSize(0, 44))
        || HdrFrame::fits(QSize(16385, 4)) || !HdrFrame::fits(QSize(8160, 6128)))
        return 1;
    if (HdrPolicy{0, true, false}.native() || !HdrPolicy{0, true, true}.native()
        || HdrPolicy{0, false, true}.gainMaps() || !HdrPolicy{1, false, true}.gainMaps()
        || HdrPolicy{2, true, true}.native() || HdrPolicy{2, true, false}.gainMaps())
        return 2;
#ifdef Q_OS_WIN
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR monitor, HDC, LPRECT rect, LPARAM) -> BOOL {
        const HdrScreen screen = HdrScreen::forMonitor(reinterpret_cast<quintptr>(monitor));
        std::printf("Display %ldx%ld active=%d white=%.1f peak=%.1f\n",
                    rect->right - rect->left, rect->bottom - rect->top,
                    screen.active, screen.white * 80.0f, screen.peak * 80.0f);
        return TRUE;
    }, 0);
    QString detail;
    const bool ok = HdrOutput::testRenderer(&detail);
    std::printf("render %s\n", qPrintable(detail));
    if (!ok)
        return 3;
    // 不改系统 HDR。只在独立的不可见窗口上检查浮点交换链能否建立、重排、撤销。
    if (argc == 2 && QByteArray(argv[1]) == "--composition") {
        const auto hwnd = CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"",
            WS_POPUP, 0, 0, 128, 96, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
        if (!hwnd)
            return 4;
        HdrOutput output;
        QImage black(2, 2, QImage::Format_RGBA16FPx4);
        black.fill(Qt::black);
        const HdrScreen testScreen{1, true, 1.0f, 5.0f};
        HdrOutput::Layout layout{QSize(64, 64), QRect(0, 0, 48, 48), QRegion(2, 2, 24, 24)};
        const auto id = reinterpret_cast<quintptr>(hwnd);
        const bool present = output.present(id, testScreen, black, layout);
        output.testOccludeNextPresent();
        layout.exposure = 2.0f;
        const bool paused = !output.present(id, testScreen, black, layout)
            && output.occluded() && !output.active();
        const bool resumed = output.present(id, testScreen, black, layout)
            && !output.occluded() && output.active();
        layout.size = QSize(128, 96);
        const bool resized = output.present(id, testScreen, black, layout);
        const bool reset = !output.present(id, {}, black, layout) && !output.active();
        DestroyWindow(hwnd);
        std::printf("composition present=%d pause=%d resume=%d resize=%d reset=%d\n",
                    present, paused, resumed, resized, reset);
        if (!present || !paused || !resumed || !resized || !reset)
            return 5;
    }
#endif
    return 0;
}
