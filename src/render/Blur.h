#pragma once
#include <d3d11.h>

namespace Blur {
    bool Initialize(ID3D11Device* device);
    void Shutdown();

    void Capture(ID3D11Device* device, ID3D11DeviceContext* context, IDXGISwapChain* swapChain);

    ID3D11ShaderResourceView* SRV();
    bool Ready();
}
