#include "HdrOutput.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <vector>

namespace {
using Microsoft::WRL::ComPtr;

// Windows 以千分之一 scRGB 单位给出“SDR 内容亮度”，按显示路径匹配，而非取第一台屏幕。
float sdrWhite(const WCHAR *deviceName)
{
    UINT32 count = 0, modes = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &count, &modes) != ERROR_SUCCESS
        || !count || count > 128 || modes > 512)
        return 1.0f;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(count);
    std::vector<DISPLAYCONFIG_MODE_INFO> info(modes);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &count, paths.data(), &modes, info.data(),
                           nullptr) != ERROR_SUCCESS)
        return 1.0f;
    for (UINT32 i = 0; i < count; ++i) {
        const auto &p = paths[i];
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source),
                         p.sourceInfo.adapterId, p.sourceInfo.id};
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS
            || lstrcmpiW(deviceName, source.viewGdiDeviceName) != 0)
            continue;
        DISPLAYCONFIG_SDR_WHITE_LEVEL level{};
        level.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof(level),
                        p.targetInfo.adapterId, p.targetInfo.id};
        if (DisplayConfigGetDeviceInfo(&level.header) == ERROR_SUCCESS && level.SDRWhiteLevel)
            return std::clamp(level.SDRWhiteLevel / 1000.0f, 1.0f, 12.5f);
    }
    return 1.0f;
}
} // namespace
#endif

HdrScreen HdrScreen::forWindow(quintptr window)
{
#ifdef Q_OS_WIN
    if (window && IsWindow(reinterpret_cast<HWND>(window))) {
        const auto monitor = MonitorFromWindow(reinterpret_cast<HWND>(window), MONITOR_DEFAULTTONULL);
        return forMonitor(reinterpret_cast<quintptr>(monitor));
    }
#else
    Q_UNUSED(window);
#endif
    return {};
}

HdrScreen HdrScreen::forMonitor(quintptr monitor)
{
    HdrScreen result;
    result.monitor = monitor;
#ifdef Q_OS_WIN
    ComPtr<IDXGIFactory1> factory;
    if (!monitor || FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        return result;
    for (UINT i = 0; ; ++i) {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(i, &adapter)))
            break;
        for (UINT j = 0; ; ++j) {
            ComPtr<IDXGIOutput> output;
            if (FAILED(adapter->EnumOutputs(j, &output)))
                break;
            DXGI_OUTPUT_DESC desc{};
            if (FAILED(output->GetDesc(&desc)) || !desc.AttachedToDesktop
                || reinterpret_cast<quintptr>(desc.Monitor) != monitor)
                continue;
            ComPtr<IDXGIOutput6> advanced;
            DXGI_OUTPUT_DESC1 detail{};
            if (FAILED(output.As(&advanced)) || FAILED(advanced->GetDesc1(&detail))
                || detail.ColorSpace != DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020)
                return result;
            result.white = sdrWhite(detail.DeviceName);
            const float peak = std::isfinite(detail.MaxLuminance) && detail.MaxLuminance > 0
                ? detail.MaxLuminance : 400.0f;
            result.peak = std::clamp(peak, 80.0f, 10000.0f) / 80.0f;
            result.active = result.peak > result.white;
            return result;
        }
    }
#endif
    return result;
}
