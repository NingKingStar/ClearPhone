#include "Renderer.h"
#include "Wire.h"
#include <d3dcompiler.h>

extern "C" {
#include <libavutil/frame.h>
}

namespace clearphone::native {

static constexpr char shader[] = R"(
struct Vertex { float4 position : SV_POSITION; float2 uv : TEXCOORD; };
Vertex vs(uint id : SV_VertexID) {
    Vertex output;
    output.uv = float2((id << 1) & 2, id & 2);
    output.position = float4(output.uv * float2(2,-2) + float2(-1,1), 0, 1);
    return output;
}
Texture2D Y : register(t0);
Texture2D U : register(t1);
Texture2D V : register(t2);
SamplerState linearClamp : register(s0);
cbuffer Color : register(b0) {
    float offset, gain, chroma, nv12;
    float redV, greenU, greenV, blueU;
    float2 pixel;
    float reduction, reserved;
};
float4 ps(Vertex input) : SV_TARGET {
    float center = Y.Sample(linearClamp, input.uv).r;
    float luma = center;
    if (reduction > 1.05) {
        // Integrate luma across the destination pixel. Each tap bilinearly
        // combines four source pixels. Limit detail gain at high contrast.
        int n = reduction > 4.0 ? 3 : 2;
        float total = 0, lo = 1, hi = 0;
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i < n; ++i) {
                float2 delta = ((float2(i,j)+0.5)/n-0.5)*pixel;
                float tap = Y.SampleLevel(linearClamp, input.uv + delta, 0).r;
                total += tap;
                lo = min(lo, tap);
                hi = max(hi, tap);
            }
        }
        float avg = total / (n*n);
        float detail = clamp((center-avg)*0.16, -0.025, 0.025);
        luma = lerp(center, clamp(avg+detail, lo, hi), saturate(reduction-1));
    }
    float y = (luma - offset) * gain;
    float2 uv = U.Sample(linearClamp, input.uv).rg;
    if (!nv12) uv.y = V.Sample(linearClamp, input.uv).r;
    uv = (uv - 128.0/255.0) * chroma;
    return float4(y + redV * uv.y, y + greenU * uv.x + greenV * uv.y, y + blueU * uv.x, 1);
}
)";

bool Renderer::initialize(HWND window)
{
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                 D3D11_CREATE_DEVICE_BGRA_SUPPORT, &level, 1, D3D11_SDK_VERSION,
                                 &m_device, nullptr, &m_context)))
        return false;
    Ptr<IDXGIDevice1> dxgi;
    Ptr<IDXGIAdapter> adapter;
    Ptr<IDXGIFactory2> factory;
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.BufferCount = 2;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    if (FAILED(m_device.As(&dxgi)) || FAILED(dxgi->SetMaximumFrameLatency(1))
        || FAILED(dxgi->GetAdapter(&adapter))
        || FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
        return false;
    // Match the bundled SDL renderer's interval-zero presentation when the
    // OS supports it. Keep the flag across ResizeBuffers.
    Ptr<IDXGIFactory5> modern;
    BOOL supported = FALSE;
    if (SUCCEEDED(factory.As(&modern))
        && SUCCEEDED(modern->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,
                                                 &supported, sizeof(supported))) && supported)
        desc.Flags = m_swapFlags = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    if (FAILED(factory->CreateSwapChainForHwnd(m_device.Get(), window, &desc, nullptr,
                                                nullptr, &m_swap)))
        return false;
    factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);

    Ptr<ID3DBlob> vs, ps;
    D3D11_SAMPLER_DESC sample{};
    sample.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sample.AddressU = sample.AddressV = sample.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sample.ComparisonFunc = D3D11_COMPARISON_NEVER;
    D3D11_BUFFER_DESC buffer{};
    buffer.ByteWidth = sizeof(float) * 12;
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    return SUCCEEDED(D3DCompile(shader, sizeof(shader)-1, nullptr, nullptr, nullptr, "vs",
                                "vs_5_0", 0, 0, &vs, nullptr))
        && SUCCEEDED(D3DCompile(shader, sizeof(shader)-1, nullptr, nullptr, nullptr, "ps",
                                "ps_5_0", 0, 0, &ps, nullptr))
        && SUCCEEDED(m_device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(),
                                                  nullptr, &m_vertex))
        && SUCCEEDED(m_device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(),
                                                nullptr, &m_pixel))
        && SUCCEEDED(m_device->CreateSamplerState(&sample, &m_sampler))
        && SUCCEEDED(m_device->CreateBuffer(&buffer, nullptr, &m_color));
}

bool Renderer::resize(QSize area)
{
    m_context->OMSetRenderTargets(0, nullptr, nullptr);
    m_target.Reset();
    Ptr<ID3D11Texture2D> back;
    if (FAILED(m_swap->ResizeBuffers(0, area.width(), area.height(), DXGI_FORMAT_UNKNOWN, m_swapFlags))
        || FAILED(m_swap->GetBuffer(0, IID_PPV_ARGS(&back)))
        || FAILED(m_device->CreateRenderTargetView(back.Get(), nullptr, &m_target)))
        return false;
    m_area = area;
    return true;
}

bool Renderer::prepare(QSize size, bool nv12)
{
    for (auto &view : m_views)
        view.Reset();
    for (auto &plane : m_planes)
        plane.Reset();
    for (auto &upload : m_upload)
        upload.Reset();
    D3D11_TEXTURE2D_DESC desc{};
    desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.Format = nv12 ? DXGI_FORMAT_NV12 : DXGI_FORMAT_R8_UNORM;
    for (int i = 0; i < (nv12 ? 2 : 3); ++i) {
        desc.Width = i ? (size.width() + 1) / 2 : size.width();
        desc.Height = i ? (size.height() + 1) / 2 : size.height();
        if ((!i || !nv12) && FAILED(m_device->CreateTexture2D(&desc, nullptr, &m_planes[i])))
            return false;
        if (!nv12) {
            // Keep sampled planes in device-local memory. Sampling a dynamic
            // texture directly was more costly on the discrete test adapter.
            auto upload = desc;
            upload.BindFlags = 0;
            upload.Usage = D3D11_USAGE_STAGING;
            upload.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(m_device->CreateTexture2D(&upload, nullptr, &m_upload[i])))
                return false;
        }
        D3D11_SHADER_RESOURCE_VIEW_DESC view{};
        view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        view.Texture2D.MipLevels = 1;
        view.Format = (i && nv12) ? DXGI_FORMAT_R8G8_UNORM : DXGI_FORMAT_R8_UNORM;
        if (FAILED(m_device->CreateShaderResourceView(m_planes[nv12 ? 0 : i].Get(),
                                                       &view, &m_views[i])))
            return false;
    }
    m_nv12 = nv12;
    m_size = size;
    return true;
}

bool Renderer::draw(const AVFrame &frame, QSize area, bool upload)
{
    const bool nv12 = frame.format == AV_PIX_FMT_D3D11;
    if (!nv12 && frame.format != AV_PIX_FMT_YUV420P && frame.format != AV_PIX_FMT_YUVJ420P)
        return false;
    const QSize size(frame.width, frame.height);
    if (m_area != area && !resize(area))
        return false;
    if (m_size != size || m_nv12 != nv12) {
        if (!prepare(size, nv12))
            return false;
        upload = true;
    }
    if (upload && nv12) {
        // A decoder array may have padded edges and cannot generally be
        // sampled as an SRV. Copy only the visible NV12 slice on this device.
        auto *src = reinterpret_cast<ID3D11Texture2D *>(frame.data[0]);
        D3D11_TEXTURE2D_DESC desc{};
        src->GetDesc(&desc);
        if (desc.Format != DXGI_FORMAT_NV12 || desc.Width < UINT(frame.width)
            || desc.Height < UINT(frame.height))
            return false;
        D3D11_BOX box{0, 0, 0, UINT(frame.width), UINT(frame.height), 1};
        m_context->CopySubresourceRegion(m_planes[0].Get(), 0, 0, 0, 0, src,
                                         UINT(quintptr(frame.data[1])), &box);
    } else if (upload) {
        for (int i = 0; i < 3; ++i) {
            const int width = i ? (frame.width + 1) / 2 : frame.width;
            const int height = i ? (frame.height + 1) / 2 : frame.height;
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (frame.linesize[i] < width || FAILED(m_context->Map(m_upload[i].Get(), 0,
                    D3D11_MAP_WRITE, 0, &mapped)))
                return false;
            for (int y = 0; y < height; ++y)
                memcpy(static_cast<uint8_t *>(mapped.pData) + y * mapped.RowPitch,
                       frame.data[i] + y * frame.linesize[i], width);
            m_context->Unmap(m_upload[i].Get(), 0);
            m_context->CopyResource(m_planes[i].Get(), m_upload[i].Get());
        }
    }
    // Match scrcpy 5.1's default for unspecified streams (limited BT.709).
    float kr = .2126f, kb = .0722f;
    if (frame.colorspace == AVCOL_SPC_BT470BG || frame.colorspace == AVCOL_SPC_SMPTE170M) {
        kr = .299f;
        kb = .114f;
    } else if (frame.colorspace == AVCOL_SPC_BT2020_NCL || frame.colorspace == AVCOL_SPC_BT2020_CL) {
        kr = .2627f;
        kb = .0593f;
    }
    const float kg = 1 - kr - kb;
    const bool full = frame.color_range == AVCOL_RANGE_JPEG || frame.format == AV_PIX_FMT_YUVJ420P;
    const QRect rect = viewport(area, size);
    if (rect.isEmpty())
        return true;
    const float matrix[] = {full ? 0.f : 16.f/255, full ? 1.f : 255.f/219,
                            full ? 1.f : 255.f/224, float(nv12),
                            2*(1-kr), -2*kb*(1-kb)/kg, -2*kr*(1-kr)/kg, 2*(1-kb),
                            1.f/rect.width(), 1.f/rect.height(), float(frame.width)/rect.width(), 0};
    m_context->UpdateSubresource(m_color.Get(), 0, nullptr, matrix, 0, 0);
    const D3D11_VIEWPORT vp{float(rect.x()), float(rect.y()), float(rect.width()),
                            float(rect.height()), 0, 1};
    if (rect.size() != area) {
        constexpr float black[]{0, 0, 0, 1};
        m_context->ClearRenderTargetView(m_target.Get(), black);
    }
    m_context->RSSetViewports(1, &vp);
    m_context->OMSetRenderTargets(1, m_target.GetAddressOf(), nullptr);
    m_context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_context->VSSetShader(m_vertex.Get(), nullptr, 0);
    m_context->PSSetShader(m_pixel.Get(), nullptr, 0);
    m_context->PSSetSamplers(0, 1, m_sampler.GetAddressOf());
    m_context->PSSetConstantBuffers(0, 1, m_color.GetAddressOf());
    ID3D11ShaderResourceView *views[]{m_views[0].Get(), m_views[1].Get(), m_views[2].Get()};
    m_context->PSSetShaderResources(0, 3, views);
    m_context->Draw(3, 0);
    ID3D11ShaderResourceView *empty[3]{};
    m_context->PSSetShaderResources(0, 3, empty);
    return SUCCEEDED(m_swap->Present(0, m_swapFlags ? DXGI_PRESENT_ALLOW_TEARING : 0));
}

} // namespace clearphone::native
