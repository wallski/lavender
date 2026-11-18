#pragma once

namespace SkinPreviewTable {

    struct Entry {
        int         weaponDef;
        int         kitId;
        const char* path;
    };

    struct BaseEntry {
        int         weaponDef;
        const char* path;
    };

    int         Count();
    const Entry& At(int index);
    const char* Find(int weaponDef, int paintKit);
    const char* BasePath(int weaponDef);
}
