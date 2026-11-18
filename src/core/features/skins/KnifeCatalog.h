#pragma once
#include <cstdint>

namespace KnifeCatalog {

    struct Model {
        int         defIndex;
        const char* name;
        const char* className;
    };

    inline const Model* Models() {
        static const Model kModels[] = {
            { 500, "Bayonet", "weapon_bayonet" },
            { 503, "Classic Knife", "weapon_knife_css" },
            { 505, "Flip Knife", "weapon_knife_flip" },
            { 506, "Gut Knife", "weapon_knife_gut" },
            { 507, "Karambit", "weapon_knife_karambit" },
            { 508, "M9 Bayonet", "weapon_knife_m9_bayonet" },
            { 509, "Huntsman Knife", "weapon_knife_tactical" },
            { 512, "Falchion Knife", "weapon_knife_falchion" },
            { 514, "Bowie Knife", "weapon_knife_survival_bowie" },
            { 515, "Butterfly Knife", "weapon_knife_butterfly" },
            { 516, "Shadow Daggers", "weapon_knife_push" },
            { 517, "Paracord Knife", "weapon_knife_cord" },
            { 518, "Survival Knife", "weapon_knife_canis" },
            { 519, "Ursus Knife", "weapon_knife_ursus" },
            { 520, "Navaja Knife", "weapon_knife_gypsy_jackknife" },
            { 521, "Nomad Knife", "weapon_knife_outdoor" },
            { 522, "Stiletto Knife", "weapon_knife_stiletto" },
            { 523, "Talon Knife", "weapon_knife_widowmaker" },
            { 525, "Skeleton Knife", "weapon_knife_skeleton" },
            { 526, "Kukri Knife", "weapon_knife_kukri" },
        };
        return kModels;
    }

    constexpr int Count() {
        return 20;
    }

    inline const Model& At(int index) {
        if (index < 0 || index >= Count()) return Models()[0];
        return Models()[index];
    }

    inline const Model* Find(int defIndex) {
        for (int i = 0; i < Count(); i++) {
            if (Models()[i].defIndex == defIndex) return &Models()[i];
        }
        return nullptr;
    }
}