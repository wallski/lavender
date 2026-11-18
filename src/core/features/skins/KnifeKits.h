#pragma once
#include <cstdint>

namespace KnifeKits {

    struct Set {
        int defIndex;
        int firstKit;
        int kitCount;
    };

    int        SetCount();
    const Set& SetAt(int index);
    const Set* FindSet(int defIndex);

    int        KitCount(int defIndex);
    int        KitIdAt(int defIndex, int kitIndex);
    int        FindKit(int defIndex, int paintKit);

    const char* ClassName(int defIndex);
}
