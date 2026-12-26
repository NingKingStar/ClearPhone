#pragma once

#include <QSize>
#include <d3d11.h>
#include <dxgi1_5.h>
#include <wrl/client.h>

struct AVFrame;

namespace clearphone::native {

class Renderer {
    template<class T> using Ptr = Microsoft::WRL::ComPtr<T>;
public:
    bool initialize(HWND window);
    ID3D11Device *device() const { return m_device.Get(); }
    bool draw(const AVFrame &frame, QSize area, bool upload);
private:
    bool resize(QSize area);
    bool prepare(QSize size, bool nv12);
    Ptr<ID3D11Device> m_device;
    Ptr<ID3D11DeviceContext> m_context;
    Ptr<IDXGISwapChain1> m_swap;
    Ptr<ID3D11RenderTargetView> m_target;
    Ptr<ID3D11VertexShader> m_vertex;
    Ptr<ID3D11PixelShader> m_pixel;
    Ptr<ID3D11SamplerState> m_sampler;
    Ptr<ID3D11Buffer> m_color;
    Ptr<ID3D11Texture2D> m_planes[3];
    Ptr<ID3D11Texture2D> m_upload[3];
    Ptr<ID3D11ShaderResourceView> m_views[3];
    QSize m_area, m_size;
    bool m_nv12 = false;
    UINT m_swapFlags = 0;
};

} // namespace clearphone::native
