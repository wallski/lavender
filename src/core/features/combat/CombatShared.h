#pragma once
#include <cstdint>
#include <vector>
#include <string>

struct Vec3 {
    float x, y, z;
    Vec3() : x(0), y(0), z(0) {}
    Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
    Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
    Vec3 operator*(float s) const { return { x * s, y * s, z * s }; }
    float Dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    float Length() const { return sqrtf(x * x + y * y + z * z); }
    float Length2D() const { return sqrtf(x * x + y * y); }
    Vec3 Normalized() const { float l = Length(); return l > 0.001f ? (*this) * (1.0f / l) : Vec3(); }
};

struct Quat {
    float x, y, z, w;
};

struct BoneData {
    Vec3  position;
    float _pad0;
    Quat  rotation;
};

namespace CombatShared {

    enum class ItemGroup : int {
        None = -1,
        Pistol = 0,
        Smg = 1,
        Rifle = 2,
        Shotgun = 3,
        Sniper = 4,
        Other = 5,
    };

    ItemGroup GetItemGroupFromSchema(uint32_t schemaHash);
    bool      IsWorldItem(uintptr_t entity);

    void  Initialize();
    void  Shutdown();

    bool  WorldToScreen(const Vec3& world, Vec3& screen);

    uintptr_t GetLocalPawn();
    uintptr_t GetLocalController();
    uintptr_t GetEntityByHandle(uint32_t handle);
    uintptr_t GetEntityByIndex(int index);
    const char* GetSchemaName(uintptr_t entity);

    bool  GetEyePosition(uintptr_t pawn, Vec3& out);
    bool  GetBoneCache(uintptr_t entity, uintptr_t& cachePtr, int& count);
    bool  GetBonePosition(uintptr_t entity, int boneId, Vec3& out);

    Vec3  CalculateAngle(const Vec3& from, const Vec3& to);
    float AngleDistance(const Vec3& a, const Vec3& b);
    void  NormalizeAngles(Vec3& angles);

    struct Enemy {
        uintptr_t controller;
        uintptr_t pawn;
        int       health;
        int       team;
        Vec3      origin;
        Vec3      headPos;
        Vec3      neckPos;
        Vec3      chestPos;
        Vec3      stomachPos;
        Vec3      pelvisPos;
        Vec3      leftArmPos;
        Vec3      rightArmPos;
        Vec3      leftLegPos;
        Vec3      rightLegPos;
        Vec3      bones[32];
        bool      visible;
        char      name[64];
        char      weaponName[32];
        int       ammo;
        int       maxAmmo;
        bool      hasWeapon;
        int       armor;
        bool      hasHelmet;
        bool      hasDefuser;
        bool      isScoped;
        bool      isDefusing;
        bool      isFlashed;
        int       money;
        int       ping;
        float     distance;
    };

    std::vector<Enemy> GetEnemies();

    void BeginFrame();
    std::vector<Enemy> GetEnemiesCached();
    const std::vector<Enemy>& EnemiesFrame();

    struct WorldItem {
        uintptr_t entity;
        uint32_t  schemaHash;
        Vec3      origin;
        float     distance;
        char      name[64];
    };

    std::vector<WorldItem> GetWorldItemsCached();

    std::vector<std::string> GetSpectatorsCached();

    bool  IsVisible(const Vec3& start, const Vec3& end, uintptr_t skipEntity, uintptr_t targetEntity);
}