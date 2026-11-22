#pragma once
#include <d3d11.h>
#include <Windows.h>

namespace Backdrop {

    bool Initialize(ID3D11Device* device);

    void Shutdown();

    void Capture(HWND hwnd, ID3D11Device* device, ID3D11DeviceContext* context);

    ID3D11ShaderResourceView* SRV();

    bool Ready();

}
