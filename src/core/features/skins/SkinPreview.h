#pragma once

namespace SkinPreview {

    void BeginFrame();
    void Shutdown();

    const char* PathFor(int weaponDef, int paintKit);

    void* TextureFor(int weaponDef, int paintKit);
    void* BaseTextureFor(int weaponDef);
    void* TextureByPath(const char* path);
    void* TextureFromFile(const char* path);
}
