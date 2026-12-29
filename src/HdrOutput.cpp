#include "HdrOutput.h"
#include "HdrFrame.h"

#ifdef Q_OS_WIN
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dcomp.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace {
using Microsoft::WRL::ComPtr;
constexpr DXGI_FORMAT kFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

// 参考白以下保留线性值。高光按最大通道等比压入屏幕可用区间，避免逐通道截断造成偏色。
// 只有持有真正线性帧并已进入高级颜色模式的输出才执行这条路径。
constexpr char kShader[] = R"(
cbuffer Scene : register(b0) {
    float4 imageRect;
    float2 viewport;
    float white;
    float peak;
    float exposure;
};
Texture2D<float4> source : register(t0);
SamplerState sampleMode : register(s0);
struct Vertex { float4 position : SV_Position; float2 uv : TEXCOORD0; };
Vertex vertexMain(uint index : SV_VertexID)
{
    Vertex v;
    v.uv = float2(index & 1, index >> 1);
    float2 pos = (imageRect.xy + v.uv * imageRect.zw) / viewport;
    v.position = float4(pos.x * 2 - 1, 1 - pos.y * 2, 0, 1);
    return v;
}
float4 pixelMain(Vertex v) : SV_Target
{
    float4 c = source.Sample(sampleMode, v.uv);
    c.rgb *= exposure;
    float m = max(c.r, max(c.g, c.b));
    float knee = 0.8;
    if (m > knee) {
        float range = max(peak / white - knee, 0.01);
        float x = (m - knee) / range;
        c.rgb *= (knee + range * (x / (1.0 + x))) / m;
    }
    // 异常负值不应在乘参考白后溢出半浮点。透明区域沿用 Qt 画布合成的底色。
    return float4(clamp(c.rgb * white, -peak, peak) * c.a, c.a);
}
)";

struct ShaderLibrary {
    HMODULE handle = LoadLibraryExW(L"d3dcompiler_47.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ~ShaderLibrary() { if (handle) FreeLibrary(handle); }
};

struct Pipeline {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> params;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11SamplerState> nearest, linear;
    ComPtr<ID3D11ShaderResourceView> source;
    qint64 sourceKey = 0;

    bool create(D3D_DRIVER_TYPE type)
    {
        if (FAILED(D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                     nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)))
            return false;
        ShaderLibrary library;
        if (!library.handle)
            return false;
        auto compile = reinterpret_cast<decltype(&D3DCompile)>(GetProcAddress(library.handle, "D3DCompile"));
        if (!compile)
            return false;
        ComPtr<ID3DBlob> vertex, pixel;
        if (FAILED(compile(kShader, sizeof(kShader)-1, nullptr, nullptr, nullptr, "vertexMain",
                           "vs_4_0", 0, 0, &vertex, nullptr))
            || FAILED(compile(kShader, sizeof(kShader)-1, nullptr, nullptr, nullptr, "pixelMain",
                              "ps_4_0", 0, 0, &pixel, nullptr))
            || FAILED(device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(),
                                                  nullptr, &vs))
            || FAILED(device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(),
                                                 nullptr, &ps)))
            return false;
        D3D11_BUFFER_DESC buffer{};
        buffer.ByteWidth = 12 * sizeof(float);
        buffer.Usage = D3D11_USAGE_DEFAULT;
        buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_RASTERIZER_DESC rs{};
        rs.FillMode = D3D11_FILL_SOLID;
        rs.CullMode = D3D11_CULL_NONE;
        rs.DepthClipEnable = TRUE;
        rs.ScissorEnable = TRUE;
        D3D11_SAMPLER_DESC sampler{};
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sampler.MaxAnisotropy = 1;
        if (FAILED(device->CreateBuffer(&buffer, nullptr, &params))
            || FAILED(device->CreateRasterizerState(&rs, &raster))
            || FAILED(device->CreateSamplerState(&sampler, &nearest)))
            return false;
        sampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        return SUCCEEDED(device->CreateSamplerState(&sampler, &linear));
    }

    bool upload(const QImage &img)
    {
        if (source && sourceKey == img.cacheKey())
            return true;
        if (img.format() != QImage::Format_RGBA16FPx4 || !HdrFrame::fits(img.size()))
            return false;
        D3D11_TEXTURE2D_DESC td{};
        td.Width = UINT(img.width());
        td.Height = UINT(img.height());
        td.MipLevels = td.ArraySize = td.SampleDesc.Count = 1;
        td.Format = kFormat;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA pixels{img.constBits(), UINT(img.bytesPerLine()), 0};
        ComPtr<ID3D11Texture2D> tex;
        source.Reset();
        if (FAILED(device->CreateTexture2D(&td, &pixels, &tex))
            || FAILED(device->CreateShaderResourceView(tex.Get(), nullptr, &source)))
            return false;
        sourceKey = img.cacheKey();
        return true;
    }

    bool draw(ID3D11Texture2D *dest, const HdrScreen &screen, const HdrOutput::Layout &layout)
    {
        ComPtr<ID3D11RenderTargetView> rtv;
        if (FAILED(device->CreateRenderTargetView(dest, nullptr, &rtv)))
            return false;
        const QRectF &r = layout.image;
        const float vars[] = {float(r.x()), float(r.y()), float(r.width()), float(r.height()),
                              float(layout.size.width()), float(layout.size.height()),
                              screen.white, screen.peak, layout.exposure, 0, 0, 0};
        const D3D11_VIEWPORT vp{0, 0, vars[4], vars[5], 0, 1};
        context->UpdateSubresource(params.Get(), 0, nullptr, vars, 0, 0);
        context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
        const float empty[4] = {};
        context->ClearRenderTargetView(rtv.Get(), empty);
        context->RSSetViewports(1, &vp);
        context->RSSetState(raster.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        context->VSSetShader(vs.Get(), nullptr, 0);
        context->VSSetConstantBuffers(0, 1, params.GetAddressOf());
        context->PSSetShader(ps.Get(), nullptr, 0);
        context->PSSetConstantBuffers(0, 1, params.GetAddressOf());
        context->PSSetShaderResources(0, 1, source.GetAddressOf());
        context->PSSetSamplers(0, 1, (layout.nearest ? nearest : linear).GetAddressOf());
        for (const QRect &area : layout.visible) {
            const RECT scissor{area.x(), area.y(), area.right() + 1, area.bottom() + 1};
            context->RSSetScissorRects(1, &scissor);
            context->Draw(4, 0);
        }
        context->OMSetRenderTargets(0, nullptr, nullptr);
        ID3D11ShaderResourceView *none = nullptr;
        context->PSSetShaderResources(0, 1, &none);
        return SUCCEEDED(device->GetDeviceRemovedReason());
    }
};
} // namespace

struct HdrOutput::State {
    Pipeline gpu;
    ComPtr<IDCompositionDevice> comp;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<IDXGISwapChain1> swap;
    quintptr window = 0;
    HdrScreen screen;
    Layout layout;
    QSize bufferSize;
    bool occluded = false;
#ifdef SOLEVIEW_HDR_TEST
    bool occludeNext = false;
#endif

    ~State()
    {
        if (target && comp) {
            target->SetRoot(nullptr);
            comp->Commit();
        }
    }

    bool init(quintptr hwnd, const QSize &size)
    {
        if (!gpu.create(D3D_DRIVER_TYPE_HARDWARE))
            return false;
        ComPtr<IDXGIDevice> dxgi;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        if (FAILED(gpu.device.As(&dxgi)) || FAILED(dxgi->GetAdapter(&adapter))
            || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
            return false;
        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.Width = UINT(size.width());
        desc.Height = UINT(size.height());
        desc.Format = kFormat;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.Scaling = DXGI_SCALING_STRETCH;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        if (FAILED(factory->CreateSwapChainForComposition(gpu.device.Get(), &desc, nullptr, &swap)))
            return false;
        ComPtr<IDXGISwapChain3> swap3;
        constexpr auto color = DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709;
        UINT support = 0;
        if (FAILED(swap.As(&swap3)) || FAILED(swap3->CheckColorSpaceSupport(color, &support))
            || !(support & DXGI_SWAP_CHAIN_COLOR_SPACE_SUPPORT_FLAG_PRESENT)
            || FAILED(swap3->SetColorSpace1(color)))
            return false;
        window = hwnd;
        bufferSize = size;
        return SUCCEEDED(DCompositionCreateDevice(dxgi.Get(), IID_PPV_ARGS(&comp)))
            && SUCCEEDED(comp->CreateTargetForHwnd(reinterpret_cast<HWND>(hwnd), FALSE, &target))
            && SUCCEEDED(comp->CreateVisual(&visual))
            && SUCCEEDED(visual->SetContent(swap.Get()))
            && SUCCEEDED(target->SetRoot(visual.Get()));
    }

    bool render(const HdrScreen &output, const QImage &img, const Layout &next)
    {
        screen.monitor = output.monitor;
        // 锁屏或切桌面时驱动可能暂时拒绝呈现。只探测可见性，不上传或重画；
        // 恢复后即使内容未变也要再提交一次，不能被相同布局的快路径拦下。
        if (occluded) {
            const HRESULT result = swap->Present(0, DXGI_PRESENT_TEST);
            occluded = result == DXGI_STATUS_OCCLUDED;
            if (result != S_OK)
                return false;
        } else if (gpu.sourceKey == img.cacheKey() && layout == next && screen.white == output.white
            && screen.peak == output.peak && SUCCEEDED(gpu.device->GetDeviceRemovedReason()))
            return true;
        if (bufferSize != next.size
            && FAILED(swap->ResizeBuffers(0, UINT(next.size.width()), UINT(next.size.height()),
                                          DXGI_FORMAT_UNKNOWN, 0)))
            return false;
        bufferSize = next.size;
        ComPtr<ID3D11Texture2D> buffer;
        if (!gpu.upload(img) || FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&buffer)))
            || !gpu.draw(buffer.Get(), output, next))
            return false;
#ifdef SOLEVIEW_HDR_TEST
        const HRESULT result = occludeNext ? DXGI_STATUS_OCCLUDED : swap->Present(1, 0);
        occludeNext = false;
#else
        const HRESULT result = swap->Present(1, 0);
#endif
        occluded = result == DXGI_STATUS_OCCLUDED;
        if (result != S_OK || FAILED(comp->Commit()))
            return false;
        layout = next;
        screen = output;
        return true;
    }
};
#else
struct HdrOutput::State {};
#endif

bool HdrOutput::Layout::operator==(const Layout &other) const
{
    return size == other.size && image == other.image && visible == other.visible
        && nearest == other.nearest && exposure == other.exposure;
}

HdrOutput::HdrOutput() = default;
HdrOutput::~HdrOutput() = default;

void HdrOutput::reset()
{
    m_state.reset();
}

bool HdrOutput::active() const
{
    return m_state && !occluded();
}

bool HdrOutput::occluded() const
{
#ifdef Q_OS_WIN
    return m_state && m_state->occluded;
#else
    return false;
#endif
}

bool HdrOutput::present(quintptr window, const HdrScreen &screen,
                        const QImage &linear, const Layout &layout)
{
#ifdef Q_OS_WIN
    if (window && screen.active && screen.peak > screen.white && screen.white > 0
        && !linear.isNull() && !layout.size.isEmpty() && !layout.image.isEmpty()
        && !layout.visible.isEmpty()) {
        if (m_state && (m_state->window != window || m_state->screen.monitor != screen.monitor))
            reset();
        if (!m_state) {
            m_state = std::make_unique<State>();
            if (!m_state->init(window, layout.size))
                reset();
        }
        if (m_state && m_state->render(screen, linear, layout))
            return true;
        if (occluded())
            return false;
    }
#else
    Q_UNUSED(window);
    Q_UNUSED(screen);
    Q_UNUSED(linear);
    Q_UNUSED(layout);
#endif
    reset();
    return false;
}

#ifdef SOLEVIEW_HDR_TEST
void HdrOutput::testOccludeNextPresent()
{
#ifdef Q_OS_WIN
    if (m_state)
        m_state->occludeNext = true;
#endif
}

bool HdrOutput::testRenderer(QString *detail)
{
#ifdef Q_OS_WIN
    Pipeline gpu;
    const bool hardware = gpu.create(D3D_DRIVER_TYPE_HARDWARE);
    if (!hardware) {
        gpu = {};
        if (!gpu.create(D3D_DRIVER_TYPE_WARP)) {
            *detail = QStringLiteral("D3D11 pipeline unavailable");
            return false;
        }
    }
    QImage input(4, 1, QImage::Format_RGBA16FPx4);
    for (int i = 0; i < 4; ++i) {
        const float v = i == 0 ? 0.18f : (i == 1 ? 1.0f : 8.0f);
        const float rgb[] = {v, v, v};
        HdrFrame::write(reinterpret_cast<qfloat16 *>(input.bits()) + 4 * i, rgb, 1);
    }
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = 4;
    desc.Height = desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = kFormat;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    ComPtr<ID3D11Texture2D> target, readback;
    const HdrScreen screen{1, true, 2.0f, 10.0f};
    Layout layout{input.size(), QRectF(input.rect()), QRegion(0, 0, 3, 1), true};
    if (!gpu.upload(input) || FAILED(gpu.device->CreateTexture2D(&desc, nullptr, &target))
        || !gpu.draw(target.Get(), screen, layout))
        return false;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(gpu.device->CreateTexture2D(&desc, nullptr, &readback)))
        return false;
    gpu.context->CopyResource(readback.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(gpu.context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
        return false;
    const auto *p = static_cast<const qfloat16 *>(mapped.pData);
    const float gray = p[0], white = p[4], highlight = p[8], masked = p[15];
    gpu.context->Unmap(readback.Get(), 0);
    layout.exposure = 2.0f;
    if (!gpu.draw(target.Get(), screen, layout))
        return false;
    gpu.context->CopyResource(readback.Get(), target.Get());
    if (FAILED(gpu.context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
        return false;
    const float evGray = static_cast<const qfloat16 *>(mapped.pData)[0];
    gpu.context->Unmap(readback.Get(), 0);
    *detail = QStringLiteral("%1 FP16 gray=%2 white=%3 highlight=%4 maskedAlpha=%5 gray+1EV=%6")
        .arg(hardware ? QStringLiteral("hardware") : QStringLiteral("WARP"))
        .arg(gray).arg(white).arg(highlight).arg(masked).arg(evGray);
    return std::abs(gray - 0.36f) < 0.001f && white > 1.9f && white <= 2.0f
        && highlight > white * 2 && highlight < screen.peak && masked == 0
        && std::abs(evGray - 2.0f * gray) < 0.001f;
#else
    Q_UNUSED(detail);
    return true;
#endif
}
#endif
