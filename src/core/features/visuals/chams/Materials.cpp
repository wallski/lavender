#include "pch.h"
#include "Materials.h"
#include "../../../memory/PatternScan.h"
#include "../../../diagnostics/Log.h"

namespace Materials {

    struct KeyValues3 {
        uint8_t data[0x50];
    };

    struct KV3ID_t {
        const char* name;
        uint64_t version_lo;
        uint64_t version_hi;
    };

    struct StrongHandle {
        uintptr_t binding;
        uintptr_t pad[7];
    };

    static uintptr_t g_setType = 0;
    static uintptr_t g_destroy = 0;
    static uintptr_t g_loadKV3 = 0;
    static uintptr_t g_createMaterial = 0;
    static uintptr_t g_materials[(int)Id::Count] = {};
    static StrongHandle g_handles[(int)Id::Count] = {};

    static const char* g_paths[(int)Id::Count] = {
        "",
        "materials/dev/lavender_matte.vmat",
        "materials/dev/lavender_flat.vmat",
        "materials/dev/lavender_glow.vmat",
        "materials/dev/lavender_outlines.vmat",
        "materials/dev/lavender_bloom.vmat",
        "materials/dev/lavender_matte_ignorez.vmat",
        "materials/dev/lavender_flat_ignorez.vmat",
        "materials/dev/lavender_glow_ignorez.vmat",
        "materials/dev/lavender_outlines_ignorez.vmat",
        "materials/dev/lavender_bloom_ignorez.vmat",
        "materials/dev/lavender_liquid.vmat",
        "materials/dev/lavender_metallic.vmat",
        "materials/dev/lavender_electric.vmat",
        "materials/dev/lavender_distortion.vmat",
        "materials/dev/lavender_hologram.vmat",
        "materials/dev/lavender_pearl.vmat",
        "materials/dev/lavender_liquid_ignorez.vmat",
        "materials/dev/lavender_distortion_ignorez.vmat",
        "materials/dev/lavender_hologram_ignorez.vmat",
        "materials/dev/lavender_metallic_ignorez.vmat",
        "materials/dev/lavender_electric_ignorez.vmat",
        "materials/dev/lavender_pearl_ignorez.vmat"
    };

    static const char* kMatteKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "generic.vfx"
    g_vColorTint = [1.0, 1.0, 1.0, 1.0]
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
})KV";

    static const char* kMatteIgnoreZKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "generic.vfx"
    F_DISABLE_Z_BUFFERING = 1
    F_DISABLE_Z_WRITE = 1
    g_vColorTint = [1.0, 1.0, 1.0, 1.0]
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
})KV";

    static const char* kFlatKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_unlitgeneric.vfx"
    F_RENDER_BACKFACES = 0
    F_DISABLE_Z_BUFFERING = 0
    F_PAINT_VERTEX_COLORS = 1
    F_TRANSLUCENT = 1
    F_BLEND_MODE = 1
    g_vColorTint = [1.0, 1.0, 1.0, 1.0]
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
})KV";

    static const char* kFlatIgnoreZKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_unlitgeneric.vfx"
    F_RENDER_BACKFACES = 0
    F_DISABLE_Z_BUFFERING = 1
    F_DISABLE_Z_WRITE = 1
    F_PAINT_VERTEX_COLORS = 1
    F_TRANSLUCENT = 1
    F_BLEND_MODE = 1
    g_vColorTint = [1.0, 1.0, 1.0, 1.0]
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
})KV";

    static const char* kGlowKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_effects.vfx"
    F_ADDITIVE_BLEND = 1
    F_BLEND_MODE = 1
    F_TRANSLUCENT = 1
    F_IGNOREZ = 0
    F_DISABLE_Z_BUFFERING = 0
    F_RENDER_BACKFACES = 0
    g_vColorTint = [1.0, 1.0, 1.0, 1.0]
    g_flFresnelExponent = 1.5
    g_flFresnelFalloff = 5.0
    g_flFresnelMax = 0.0
    g_flFresnelMin = 1.0
    g_flColorBoost = 20.0
    g_flOpacityScale = 0.6
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tMask1 = resource:"materials/default/default_mask_tga_344101f8.vtex"
    g_tMask2 = resource:"materials/default/default_mask_tga_344101f8.vtex"
    g_tMask3 = resource:"materials/default/default_mask_tga_344101f8.vtex"
})KV";

    static const char* kGlowIgnoreZKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_effects.vfx"
    F_ADDITIVE_BLEND = 1
    F_BLEND_MODE = 1
    F_TRANSLUCENT = 1
    F_IGNOREZ = 1
    F_DISABLE_Z_BUFFERING = 1
    F_DISABLE_Z_WRITE = 1
    F_RENDER_BACKFACES = 0
    g_vColorTint = [1.0, 1.0, 1.0, 1.0]
    g_flFresnelExponent = 1.5
    g_flFresnelFalloff = 5.0
    g_flFresnelMax = 0.0
    g_flFresnelMin = 1.0
    g_flColorBoost = 20.0
    g_flOpacityScale = 0.6
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tMask1 = resource:"materials/default/default_mask_tga_344101f8.vtex"
    g_tMask2 = resource:"materials/default/default_mask_tga_344101f8.vtex"
    g_tMask3 = resource:"materials/default/default_mask_tga_344101f8.vtex"
})KV";

    static const char* kOutlinesKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_effects.vfx"
    F_ADDITIVE_BLEND = 1
    F_BLEND_MODE = 1
    F_TRANSLUCENT = 1
    g_vColorTint = [1.0, 1.0, 1.0, 0.0]
    g_flOpacityScale = 0.45
    g_flFresnelExponent = 0.75
    g_flFresnelFalloff = 1.0
    g_flFresnelMax = 0.0
    g_flFresnelMin = 1.0
    g_flColorBoost = 2.25
    g_flToolsVisCubemapReflectionRoughness = 1.0
    g_flBeginMixingRoughness = 1.0
    g_tColor = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tMask1 = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tMask2 = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tMask3 = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tSceneDepth = resource:"materials/default/default_mask_tga_fde710a5.vtex"
})KV";

    static const char* kOutlinesIgnoreZKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_effects.vfx"
    F_ADDITIVE_BLEND = 1
    F_BLEND_MODE = 1
    F_TRANSLUCENT = 1
    F_DISABLE_Z_BUFFERING = 1
    F_DISABLE_Z_WRITE = 1
    g_vColorTint = [1.0, 1.0, 1.0, 0.0]
    g_flOpacityScale = 0.45
    g_flFresnelExponent = 0.75
    g_flFresnelFalloff = 1.0
    g_flFresnelMax = 0.0
    g_flFresnelMin = 1.0
    g_flColorBoost = 2.25
    g_flToolsVisCubemapReflectionRoughness = 1.0
    g_flBeginMixingRoughness = 1.0
    g_tColor = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tMask1 = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tMask2 = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tMask3 = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tSceneDepth = resource:"materials/default/default_mask_tga_fde710a5.vtex"
})KV";

    static const char* kBloomKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "solidcolor.vfx"
    F_DISABLE_Z_WRITE = 0
    g_vColorTint = [8.0, 8.0, 8.0]
})KV";

    static const char* kBloomIgnoreZKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "solidcolor.vfx"
    F_IGNOREZ = 1
    F_DISABLE_Z_WRITE = 1
    g_vColorTint = [5.0, 5.0, 5.0]
})KV";

    static const char* kLiquidKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_complex.vfx"
    F_SELF_ILLUM = 1
    F_RENDER_BACKFACES = 1
    F_TRANSLUCENT = 1
    g_vColorTint = [0.0, 0.0, 0.0]
    g_flModelTintAmount = 1.0
    g_flOpacityScale = 0.8
    g_flSelfIllumBrightness = 3.0
    g_flSelfIllumScale = 1.5
    g_vSelfIllumTint = [0.4, 0.7, 1.0]
    g_flSelfIllumAlbedoFactor = 0.3
    g_vSelfIllumScrollSpeed = [0.05, 0.03]
    g_vTexCoordScrollSpeed = [0.01, 0.005]
    g_bFogEnabled = 0
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
    g_tSelfIllumMask = resource:"materials/dev/water_waves.vtex"
    g_tAmbientOcclusion = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tTintMask = resource:"materials/default/default_mask_tga_fde710a5.vtex"
})KV";

    static const char* kLiquidIgnoreZKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_complex.vfx"
    F_SELF_ILLUM = 1
    F_RENDER_BACKFACES = 1
    F_TRANSLUCENT = 1
    F_DISABLE_Z_BUFFERING = 1
    g_vColorTint = [1.0, 1.0, 1.0]
    g_flModelTintAmount = 1.0
    g_flOpacityScale = 0.8
    g_flSelfIllumBrightness = 3.0
    g_flSelfIllumScale = 1.5
    g_vSelfIllumTint = [0.4, 0.7, 1.0]
    g_flSelfIllumAlbedoFactor = 0.3
    g_vSelfIllumScrollSpeed = [0.05, 0.03]
    g_vTexCoordScrollSpeed = [0.01, 0.005]
    g_bFogEnabled = 0
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
    g_tSelfIllumMask = resource:"materials/dev/water_waves.vtex"
    g_tAmbientOcclusion = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tTintMask = resource:"materials/default/default_mask_tga_fde710a5.vtex"
})KV";

    static const char* kMetallicKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_character.vfx"
    F_IRIDESCENCE = 1
    F_CLOTH_SHADING = 1
    F_RENDER_BACKFACES = 1
    F_DISABLE_Z_PREPASS = 1
    F_TRANSLUCENT = 1
    F_ADDITIVE_BLEND = 1
    g_vColorTint = [1.0, 1.0, 1.0]
    g_flModelTintAmount = 1.0
    g_flOpacityScale = 1.0
    g_vTexCoordScrollSpeed = [0.05, 0.02]
    g_vTexCoordScale = [1.2, 1.2]
    g_flIridescentStrength = 2.0
    g_flIridescentFresnelStrength = 15.0
    g_flIridescentHueShift = 0.5
    g_flSheenScale = 10.0
    g_flSheenTintColor = [1.0, 1.0, 1.0]
    g_fContrast = 0.5
    g_fBrightness = 1.5
    g_fSaturation = 1.5
    g_flAmbientOcclusionMasking = 0.0
    g_bFogEnabled = 0
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/dev/water_waves.vtex"
    g_tMetalness = resource:"materials/dev/water_waves.vtex"
    g_tAmbientOcclusion = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tIridescentThickness_Mask = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
})KV";

    static const char* kElectricKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_complex.vfx"
    F_SELF_ILLUM = 1
    F_RENDER_BACKFACES = 1
    F_TRANSLUCENT = 1
    g_vColorTint = [0.0, 0.0, 0.0]
    g_flModelTintAmount = 1.0
    g_flOpacityScale = 0.8
    g_flSelfIllumBrightness = 3.0
    g_flSelfIllumScale = 1.5
    g_vSelfIllumTint = [0.4, 0.7, 1.0]
    g_flSelfIllumAlbedoFactor = 0.3
    g_vSelfIllumScrollSpeed = [0.15, 0.1]
    g_vTexCoordScrollSpeed = [0.03, 0.02]
    g_vTexCoordScale = [2.0, 2.0]
    g_bFogEnabled = 0
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
    g_tSelfIllumMask = resource:"materials/particle/electrical/electrical_cracks.vtex"
    g_tAmbientOcclusion = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tTintMask = resource:"materials/default/default_mask_tga_fde710a5.vtex"
})KV";

    static const char* kDistortionKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_effects.vfx"
    F_ADDITIVE_BLEND = 1
    F_BLEND_MODE = 1
    F_TRANSLUCENT = 1
    F_RENDER_BACKFACES = 1
    g_vColorTint = [1.0, 1.0, 1.0, 1.0]
    g_flOpacityScale = 0.85
    g_flFresnelExponent = 1.25
    g_flFresnelFalloff = 2.25
    g_flFresnelMax = 0.32
    g_flFresnelMin = 1.0
    g_flColorBoost = 14.0
    g_vTexCoordScrollSpeed = [0.24, 0.17]
    g_vTexCoordScale = [2.75, 2.75]
    g_flToolsVisCubemapReflectionRoughness = 1.0
    g_flBeginMixingRoughness = 1.0
    g_tColor = resource:"materials/dev/water_waves.vtex"
    g_tMask1 = resource:"materials/dev/water_waves.vtex"
    g_tMask2 = resource:"materials/default/default_mask_tga_344101f8.vtex"
    g_tMask3 = resource:"materials/default/default_mask_tga_344101f8.vtex"
    g_tSceneDepth = resource:"materials/default/default_mask_tga_fde710a5.vtex"
})KV";

    static const char* kDistortionIgnoreZKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_effects.vfx"
    F_ADDITIVE_BLEND = 1
    F_BLEND_MODE = 1
    F_TRANSLUCENT = 1
    F_RENDER_BACKFACES = 1
    F_DISABLE_Z_BUFFERING = 1
    F_DISABLE_Z_WRITE = 1
    g_vColorTint = [1.0, 1.0, 1.0, 1.0]
    g_flOpacityScale = 0.85
    g_flFresnelExponent = 1.25
    g_flFresnelFalloff = 2.25
    g_flFresnelMax = 0.32
    g_flFresnelMin = 1.0
    g_flColorBoost = 14.0
    g_vTexCoordScrollSpeed = [0.24, 0.17]
    g_vTexCoordScale = [2.75, 2.75]
    g_flToolsVisCubemapReflectionRoughness = 1.0
    g_flBeginMixingRoughness = 1.0
    g_tColor = resource:"materials/dev/water_waves.vtex"
    g_tMask1 = resource:"materials/dev/water_waves.vtex"
    g_tMask2 = resource:"materials/default/default_mask_tga_344101f8.vtex"
    g_tMask3 = resource:"materials/default/default_mask_tga_344101f8.vtex"
    g_tSceneDepth = resource:"materials/default/default_mask_tga_fde710a5.vtex"
})KV";

    static const char* kHologramKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_complex.vfx"
    F_SELF_ILLUM = 1
    F_RENDER_BACKFACES = 1
    F_TRANSLUCENT = 1
    g_vColorTint = [0.0, 0.0, 0.0]
    g_flModelTintAmount = 1.0
    g_flOpacityScale = 0.6
    g_flSelfIllumBrightness = 4.5
    g_flSelfIllumScale = 2.0
    g_vSelfIllumTint = [0.45, 0.85, 1.0]
    g_flSelfIllumAlbedoFactor = 0.55
    g_vSelfIllumScrollSpeed = [0.0, 0.35]
    g_vTexCoordScale = [0.75, 9.0]
    g_bFogEnabled = 0
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
    g_tSelfIllumMask = resource:"materials/dev/water_waves.vtex"
    g_tAmbientOcclusion = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tTintMask = resource:"materials/default/default_mask_tga_fde710a5.vtex"
})KV";

    static const char* kHologramIgnoreZKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_complex.vfx"
    F_SELF_ILLUM = 1
    F_RENDER_BACKFACES = 1
    F_TRANSLUCENT = 1
    F_DISABLE_Z_BUFFERING = 1
    g_vColorTint = [0.0, 0.0, 0.0]
    g_flModelTintAmount = 1.0
    g_flOpacityScale = 0.6
    g_flSelfIllumBrightness = 4.5
    g_flSelfIllumScale = 2.0
    g_vSelfIllumTint = [0.45, 0.85, 1.0]
    g_flSelfIllumAlbedoFactor = 0.55
    g_vSelfIllumScrollSpeed = [0.0, 0.35]
    g_vTexCoordScale = [0.75, 9.0]
    g_bFogEnabled = 0
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
    g_tSelfIllumMask = resource:"materials/dev/water_waves.vtex"
    g_tAmbientOcclusion = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tTintMask = resource:"materials/default/default_mask_tga_fde710a5.vtex"
})KV";

    static const char* kPearlKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_character.vfx"
    F_IRIDESCENCE = 1
    F_CLOTH_SHADING = 1
    F_RENDER_BACKFACES = 1
    F_DISABLE_Z_PREPASS = 1
    g_vColorTint = [1.0, 1.0, 1.0]
    g_flModelTintAmount = 1.0
    g_flOpacityScale = 1.0
    g_vTexCoordScale = [1.0, 1.0]
    g_flIridescentStrength = 3.5
    g_flIridescentFresnelStrength = 4.0
    g_flIridescentHueShift = 1.0
    g_flSheenScale = 6.0
    g_flSheenTintColor = [1.0, 1.0, 1.0]
    g_fContrast = 0.35
    g_fBrightness = 1.25
    g_fSaturation = 1.6
    g_flAmbientOcclusionMasking = 0.0
    g_bFogEnabled = 0
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
    g_tMetalness = resource:"materials/default/default_mask_tga_344101f8.vtex"
    g_tAmbientOcclusion = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tIridescentThickness_Mask = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
})KV";

    static const char* kMetallicIgnoreZKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_character.vfx"
    F_IRIDESCENCE = 1
    F_CLOTH_SHADING = 1
    F_RENDER_BACKFACES = 1
    F_DISABLE_Z_PREPASS = 1
    F_DISABLE_Z_BUFFERING = 1
    F_DISABLE_Z_WRITE = 1
    F_TRANSLUCENT = 1
    F_ADDITIVE_BLEND = 1
    g_vColorTint = [1.0, 1.0, 1.0]
    g_flModelTintAmount = 1.0
    g_flOpacityScale = 1.0
    g_vTexCoordScrollSpeed = [0.05, 0.02]
    g_vTexCoordScale = [1.2, 1.2]
    g_flIridescentStrength = 2.0
    g_flIridescentFresnelStrength = 15.0
    g_flIridescentHueShift = 0.5
    g_flSheenScale = 10.0
    g_flSheenTintColor = [1.0, 1.0, 1.0]
    g_fContrast = 0.5
    g_fBrightness = 1.5
    g_fSaturation = 1.5
    g_flAmbientOcclusionMasking = 0.0
    g_bFogEnabled = 0
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/dev/water_waves.vtex"
    g_tMetalness = resource:"materials/dev/water_waves.vtex"
    g_tAmbientOcclusion = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tIridescentThickness_Mask = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
})KV";

    static const char* kElectricIgnoreZKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_complex.vfx"
    F_SELF_ILLUM = 1
    F_RENDER_BACKFACES = 1
    F_TRANSLUCENT = 1
    F_DISABLE_Z_BUFFERING = 1
    g_vColorTint = [0.0, 0.0, 0.0]
    g_flModelTintAmount = 1.0
    g_flOpacityScale = 0.8
    g_flSelfIllumBrightness = 3.0
    g_flSelfIllumScale = 1.5
    g_vSelfIllumTint = [0.4, 0.7, 1.0]
    g_flSelfIllumAlbedoFactor = 0.3
    g_vSelfIllumScrollSpeed = [0.15, 0.1]
    g_vTexCoordScrollSpeed = [0.03, 0.02]
    g_vTexCoordScale = [2.0, 2.0]
    g_bFogEnabled = 0
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
    g_tSelfIllumMask = resource:"materials/particle/electrical/electrical_cracks.vtex"
    g_tAmbientOcclusion = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tTintMask = resource:"materials/default/default_mask_tga_fde710a5.vtex"
})KV";

    static const char* kPearlIgnoreZKV = R"KV(<!-- kv3 encoding:text:version{e21c7f3c-8a33-41c5-9977-a76d3a32aa0d} format:generic:version{7412167c-06e9-4698-aff2-e63eb59037e7} -->
{
    shader = "csgo_character.vfx"
    F_IRIDESCENCE = 1
    F_CLOTH_SHADING = 1
    F_RENDER_BACKFACES = 1
    F_DISABLE_Z_PREPASS = 1
    F_DISABLE_Z_BUFFERING = 1
    F_DISABLE_Z_WRITE = 1
    g_vColorTint = [1.0, 1.0, 1.0]
    g_flModelTintAmount = 1.0
    g_flOpacityScale = 1.0
    g_vTexCoordScale = [1.0, 1.0]
    g_flIridescentStrength = 3.5
    g_flIridescentFresnelStrength = 4.0
    g_flIridescentHueShift = 1.0
    g_flSheenScale = 6.0
    g_flSheenTintColor = [1.0, 1.0, 1.0]
    g_fContrast = 0.35
    g_fBrightness = 1.25
    g_fSaturation = 1.6
    g_flAmbientOcclusionMasking = 0.0
    g_bFogEnabled = 0
    g_tColor = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
    g_tNormal = resource:"materials/default/default_normal_tga_7652cb.vtex"
    g_tMetalness = resource:"materials/default/default_mask_tga_344101f8.vtex"
    g_tAmbientOcclusion = resource:"materials/default/default_mask_tga_fde710a5.vtex"
    g_tIridescentThickness_Mask = resource:"materials/dev/primary_white_color_tga_21186c76.vtex"
})KV";

    static const char* GetKV(Id id) {
        switch (id) {
        case Id::Matte:           return kMatteKV;
        case Id::Flat:            return kFlatKV;
        case Id::Glow:            return kGlowKV;
        case Id::Outlines:        return kOutlinesKV;
        case Id::Bloom:           return kBloomKV;
        case Id::MatteIgnoreZ:    return kMatteIgnoreZKV;
        case Id::FlatIgnoreZ:     return kFlatIgnoreZKV;
        case Id::GlowIgnoreZ:     return kGlowIgnoreZKV;
        case Id::OutlinesIgnoreZ: return kOutlinesIgnoreZKV;
        case Id::BloomIgnoreZ:    return kBloomIgnoreZKV;
        case Id::Liquid:          return kLiquidKV;
        case Id::Metallic:        return kMetallicKV;
        case Id::Electric:        return kElectricKV;
        case Id::Distortion:      return kDistortionKV;
        case Id::Hologram:        return kHologramKV;
        case Id::Pearl:           return kPearlKV;
        case Id::LiquidIgnoreZ:   return kLiquidIgnoreZKV;
        case Id::DistortionIgnoreZ: return kDistortionIgnoreZKV;
        case Id::HologramIgnoreZ: return kHologramIgnoreZKV;
        case Id::MetallicIgnoreZ: return kMetallicIgnoreZKV;
        case Id::ElectricIgnoreZ: return kElectricIgnoreZKV;
        case Id::PearlIgnoreZ:    return kPearlIgnoreZKV;
        default:                  return nullptr;
        }
    }

    static uintptr_t LoadMaterial(const char* kv, const char* name, int index) {
        if (!g_setType || !g_loadKV3 || !g_destroy || !g_createMaterial) return 0;
        if (index < 0 || index >= (int)Id::Count) return 0;

        KeyValues3 kv3{};
        auto setResult = Memory::Call<KeyValues3*>(g_setType, &kv3, 1u, 6u);
        if (setResult != &kv3) return 0;

        KV3ID_t id{ "generic", 0x41B818518343427E, 0xB5F447C23C0CDF8C };
        const bool loaded = Memory::Call<bool>(g_loadKV3, &kv3, nullptr, kv, &id, nullptr, 0u);
        if (!loaded) {
            Memory::Call<void>(g_destroy, &kv3, 0u);
            return 0;
        }

        StrongHandle& handle = g_handles[index];
        handle.binding = 0;
        for (auto& p : handle.pad) p = 0;

        Memory::Call<void*>(g_createMaterial,
            (void*)nullptr,
            (void*)&handle,
            (void*)name,
            (void*)&kv3,
            (uint64_t)0,
            (uint64_t)1);
        Memory::Call<void>(g_destroy, &kv3, 0u);

        if (!handle.binding) return 0;

        auto material = *reinterpret_cast<uintptr_t*>(handle.binding);
        if (!material) return 0;

        return material;
    }

    bool Initialize() {
        g_setType = Memory::FindPattern("tier0.dll",
            "40 53 48 83 EC 30 80 FA 06 0F B6 C2 41 B9 16");
        g_destroy = Memory::FindPattern("tier0.dll",
            "40 57 41 57 48 83 EC 38 4C 8B 01 44 8B FA 49 8B C0 48 8B F9 48 C1 E8 02");
        g_loadKV3 = Memory::GetExport("tier0.dll",
            "?LoadKV3@@YA_NPEAVKeyValues3@@PEAVCUtlString@@PEBDAEBUKV3ID_t@@2I@Z");
        g_createMaterial = Memory::FindPattern("materialsystem2.dll",
            "48 89 5C 24 ?? 48 89 6C 24 ?? 48 89 74 24 ?? 48 89 7C 24 ?? 41 56 48 81 EC ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ?? 48 8B F2");

        if (!g_setType || !g_destroy || !g_loadKV3 || !g_createMaterial) return false;

        int loaded = 0;
        for (int i = 1; i < (int)Id::Count; i++) {
            const auto kv = GetKV((Id)i);
            if (!kv) continue;
            g_materials[i] = LoadMaterial(kv, g_paths[i], i);
            if (g_materials[i]) loaded++;
        }

        if (loaded > 0) Log("[Lavender] Materials: %d/%d loaded\n", loaded, (int)Id::Count - 1);
        else           Log("[Lavender] Materials: none loaded\n");

        return loaded > 0;
    }

    void Shutdown() {
        for (auto& m : g_materials) m = 0;
        for (auto& h : g_handles) {
            h.binding = 0;
            for (auto& p : h.pad) p = 0;
        }
    }

    void Reinitialize() {
        bool loaded = true;
        for (int i = 1; i < (int)Id::Count; i++) {
            if (!g_materials[i]) {
                loaded = false;
                break;
            }
        }
        if (loaded) return;

        Shutdown();
        Initialize();
    }

    void Reset() {
        for (auto& m : g_materials) m = 0;
    }

    uintptr_t Compile(const char* kv, const char* name) {
        return LoadMaterial(kv, name, 0);
    }

    uintptr_t Get(Id id) {
        const int i = (int)id;
        if (i < 0 || i >= (int)Id::Count) return 0;
        return g_materials[i];
    }

    const char* GetName(Id id) {
        const int i = (int)id;
        if (i < 0 || i >= (int)Id::Count) return "Unknown";
        return g_paths[i];
    }

    int GetCount() {
        return (int)Id::Count;
    }

    Id IgnoreZ(Id id) {
        switch (id) {
        case Id::Matte:      return Id::MatteIgnoreZ;
        case Id::Flat:       return Id::FlatIgnoreZ;
        case Id::Glow:       return Id::GlowIgnoreZ;
        case Id::Outlines:   return Id::OutlinesIgnoreZ;
        case Id::Bloom:      return Id::BloomIgnoreZ;
        case Id::Liquid:     return Id::LiquidIgnoreZ;
        case Id::Distortion: return Id::DistortionIgnoreZ;
        case Id::Hologram:   return Id::HologramIgnoreZ;
        case Id::Metallic:   return Id::MetallicIgnoreZ;
        case Id::Electric:   return Id::ElectricIgnoreZ;
        case Id::Pearl:      return Id::PearlIgnoreZ;
        default:             return id;
        }
    }

    bool HasIgnoreZ(Id id) {
        return IgnoreZ(id) != id;
    }
}