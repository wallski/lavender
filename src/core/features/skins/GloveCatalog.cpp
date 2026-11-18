#include "pch.h"
#include "GloveCatalog.h"

namespace GloveCatalog {

    static const Kit kKits[] = {
        { 10008, "Bronzed", 5 },
        { 10006, "Charred", 5 },
        { 10039, "Guerrilla", 5 },
        { 10007, "Snakebite", 5 },
        { 10045, "Amphibious", 5 },
        { 10019, "Arid", 5 },
        { 10074, "Big Game", 5 },
        { 1407, "Blaze", 5 },
        { 10046, "Bronze Morph", 5 },
        { 1408, "Creme Pinstripe", 5 },
        { 1406, "Frosty", 5 },
        { 10038, "Hedge Maze", 5 },
        { 10076, "Nocts", 5 },
        { 1417, "Occult", 5 },
        { 10047, "Omega", 5 },
        { 10037, "Pandora's Box", 5 },
        { 1409, "Red Racer", 5 },
        { 10075, "Scarlet Shamagh", 5 },
        { 10073, "Slingshot", 5 },
        { 10018, "Superconductor", 5 },
        { 1410, "Ultra Violent", 5 },
        { 10048, "Vice", 5 },
        { 1405, "Violet Beadwork", 5 },
        { 10072, "Black Tie", 5 },
        { 1399, "Brocade Crane", 5 },
        { 1400, "Brocade Flowers", 5 },
        { 10015, "Convoy", 5 },
        { 10016, "Crimson Weave", 5 },
        { 10040, "Diamondback", 5 },
        { 1401, "Dragon Fists", 5 },
        { 1402, "Garden", 5 },
        { 1439, "Hand Sweaters", 5 },
        { 10042, "Imperial Plaid", 5 },
        { 10041, "King Snake", 5 },
        { 10013, "Lunar Weave", 5 },
        { 10043, "Overtake", 5 },
        { 1412, "Plum Quill", 5 },
        { 10071, "Queen Jaguar", 5 },
        { 10044, "Racing Green", 5 },
        { 10069, "Rezan the Red", 5 },
        { 1404, "Seigaiha", 5 },
        { 10070, "Snow Leopard", 5 },
        { 1398, "Wave Chaser", 5 },
        { 10056, "Arboreal", 5 },
        { 10036, "Badlands", 5 },
        { 10084, "CAUTION!", 5 },
        { 10053, "Cobalt Skulls", 5 },
        { 10083, "Constrictor", 5 },
        { 10081, "Desert Shamagh", 5 },
        { 10055, "Duct Tape", 5 },
        { 10082, "Giraffe", 5 },
        { 10009, "Leather", 5 },
        { 10054, "Overprint", 5 },
        { 10021, "Slaughter", 5 },
        { 10010, "Spruce DDPAT", 5 },
        { 10080, "3rd Commando Company", 5 },
        { 10079, "Blood Pressure", 5 },
        { 10027, "Boom!", 5 },
        { 10028, "Cool Mint", 5 },
        { 10024, "Eclipse", 5 },
        { 10077, "Finish Line", 5 },
        { 10049, "POW!", 5 },
        { 10052, "Polygon", 5 },
        { 10078, "Smoke Out", 5 },
        { 10026, "Spearmint", 5 },
        { 10051, "Transport", 5 },
        { 10050, "Turtle", 5 },
        { 1437, "Big Swell", 5 },
        { 1414, "Blackbook", 5 },
        { 10062, "Buckshot", 5 },
        { 1415, "Chocolate Chesterfield", 5 },
        { 1440, "Cloud Chaser", 5 },
        { 10033, "Crimson Kimono", 5 },
        { 10061, "Crimson Web", 5 },
        { 10034, "Emerald Web", 5 },
        { 10063, "Fade", 5 },
        { 10068, "Field Agent", 5 },
        { 10030, "Forest DDPAT", 5 },
        { 10035, "Foundation", 5 },
        { 1413, "Lime Polycam", 5 },
        { 10066, "Lt. Commander", 5 },
        { 10065, "Marble Fade", 5 },
        { 10064, "Mogul", 5 },
        { 1438, "Pillow Punchers", 5 },
        { 1416, "Sunburst", 5 },
        { 10067, "Tiger Strike", 5 },
        { 10060, "Case Hardened", 5 },
        { 10057, "Emerald", 5 },
        { 10058, "Mangrove", 5 },
        { 10059, "Rattler", 5 },
        { 10085, "Jade", 5 },
        { 10087, "Needle Point", 5 },
        { 10088, "Unhinged", 5 },
        { 10086, "Yellow-banded", 5 },
    };

    static const Glove kGloves[] = {
        { 5027, "Bloodhound Gloves", "agents/models/shared/arms/glove_bloodhound/glove_bloodhound.vmdl",
          "panorama/images/econ/default_generated/studded_bloodhound_gloves_bloodhound_metallic_light_png.vtex_c", 0, 4, 0 },
        { 5030, "Sport Gloves", "agents/models/shared/arms/glove_sporty/glove_sporty.vmdl",
          "panorama/images/econ/default_generated/sporty_gloves_sporty_poison_frog_blue_white_light_png.vtex_c", 4, 19, 0 },
        { 5031, "Driver Gloves", "agents/models/shared/arms/glove_slick/glove_slick.vmdl",
          "panorama/images/econ/default_generated/slick_gloves_slick_stitched_black_white_light_png.vtex_c", 23, 20, 0 },
        { 5032, "Hand Wraps", "agents/models/shared/arms/glove_handwrap/glove_handwrap.vmdl",
          "panorama/images/econ/default_generated/leather_handwraps_handwrap_leathery_fabric_green_camo_light_png.vtex_c", 43, 12, 0 },
        { 5033, "Moto Gloves", "agents/models/shared/arms/glove_motorcycle/glove_motorcycle.vmdl",
          "panorama/images/econ/default_generated/motorcycle_gloves_motorcycle_commando_ksk_light_png.vtex_c", 55, 12, 0 },
        { 5034, "Specialist Gloves", "agents/models/shared/arms/glove_specialist/glove_specialist.vmdl",
          "panorama/images/econ/default_generated/specialist_gloves_glove_specialist_wave_blue_light_png.vtex_c", 67, 19, 0 },
        { 5035, "Hydra Gloves", "agents/models/shared/arms/glove_hydra/glove_hydra.vmdl",
          "panorama/images/econ/default_generated/studded_hydra_gloves_bloodhound_hydra_case_hardened_light_png.vtex_c", 86, 4, 0 },
        { 4725, "Broken Fang Gloves", "agents/models/shared/arms/glove_brokenfang/glove_brokenfang.vmdl",
          "panorama/images/econ/default_generated/studded_brokenfang_gloves_operation10_metalic_green_light_png.vtex_c", 90, 4, 0 },
    };

    static constexpr int kCount = sizeof(kGloves) / sizeof(kGloves[0]);
    static constexpr int kKitCount = sizeof(kKits) / sizeof(kKits[0]);

    int Count() { return kCount; }

    const Glove& At(int index) {
        if (index < 0 || index >= kCount) return kGloves[0];
        return kGloves[index];
    }

    int Find(int defIndex) {
        for (int i = 0; i < kCount; i++) {
            if (kGloves[i].defIndex == defIndex) return i;
        }
        return -1;
    }

    int KitCount(int gloveIndex) {
        if (gloveIndex < 0 || gloveIndex >= kCount) return 0;
        return kGloves[gloveIndex].kitCount;
    }

    const Kit& KitAt(int gloveIndex, int kitIndex) {
        if (gloveIndex < 0 || gloveIndex >= kCount) return kKits[0];
        const Glove& g = kGloves[gloveIndex];
        if (kitIndex < 0 || kitIndex >= g.kitCount) return kKits[0];
        return kKits[g.firstKit + kitIndex];
    }

    int FindKit(int gloveIndex, int paintKit) {
        if (gloveIndex < 0 || gloveIndex >= kCount) return -1;
        const Glove& g = kGloves[gloveIndex];
        for (int i = 0; i < g.kitCount; i++) {
            if (kKits[g.firstKit + i].id == paintKit) return i;
        }
        return -1;
    }

    const char* Name(int defIndex) {
        const int index = Find(defIndex);
        return index < 0 ? "" : kGloves[index].name;
    }
}
