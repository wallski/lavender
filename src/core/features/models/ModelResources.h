#pragma once

namespace ModelResources {

    bool Initialize();
    bool Load(const char* vmdlPath, unsigned long long* outBinding);

}