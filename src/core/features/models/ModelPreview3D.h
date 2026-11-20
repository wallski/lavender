#pragma once

namespace ModelPreview3D {

    void Initialize();
    void Shutdown();
    void BeginFrame();

    void* TextureFor(const char* modelPath);
}