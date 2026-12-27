#pragma once
// ABI 14 Vulkan frame format: the flat plain-data frame between the engine and
// the Vulkan module, its device-free checks and the engine-side packer.
// Specification: docs/renderer/vulkan/N7_FRAME_FORMAT.md (ABI 13) and
// N7_DISPLAY_FORMAT.md (ABI 14: display section and corrections) (Claude Opus 5.6).
// Structs, limits and failure rules change only there. Standard C++20 and the
// portable level_*.h contracts only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "level_equipment.h"
#include "level_hemi.h"
#include "level_ui.h"
#include "level_view.h"
#include "vk_deferred_packet.h"
#include "vk_skin.h"

namespace vk_frame
{
constexpr uint32_t unused = 0xffffffffu; // empty index into any table

// Level geometry. sets[0] is level.geom, sets[1] is level.geomx.
struct LevelSet
{
    const vk_game::VertexSource* vertices;
    const vk_game::IndexSource* indices;
    uint32_t vbCount, ibCount;
};
struct LevelBuffers
{
    uint32_t bytes, worldGeneration;
    LevelSet sets[2];
};

enum class ItemKind : uint32_t { Level = 1, Tree = 2, Model = 3, Transparent = 4, Particle = 5 };
enum class MeshKind : uint32_t { ShadowModel = 1, Normals = 2, Grass = 3 };
enum class ViewKind : uint32_t { Main = 0, Pip = 1 };
enum class Status : uint32_t { Submitted = 1, Skipped = 2, Rejected = 3, Failed = 4 };
namespace Section
{
constexpr uint32_t wind = 1u << 0, sun = 1u << 1, local = 1u << 2, wallmarks = 1u << 3, meadow = 1u << 4,
                   equipment = 1u << 5, emissive = 1u << 6, forward = 1u << 7, blended = 1u << 8, display = 1u << 9,
                   all = 0x3ffu;
}

// One entry of a flattened pass list.
struct PassItem { uint32_t ordinal, kind, index; }; // kind: ItemKind
struct PassList { const PassItem* items; uint32_t count, skipped; };

// One range of uploaded level geometry. 16 words.
struct LevelDraw
{
    uint32_t ordinal, visual, material, set;
    uint32_t vb, ib, stride, baseVertex;
    uint32_t vertexCount, firstIndex, indexCount;
    int32_t lod;                 // -1 or the selected slide window
    uint32_t uvOffset, image;    // image: level texture ID or unused
    float alphaRef;
    uint32_t mode;               // meaning depends on the section
};
struct TreeDraw
{
    LevelDraw level;
    const float* instances;      // 16 floats per instance
    uint32_t instanceCount, kind;
};

// Shared immutable mesh. vertices has vertexCount * stride bytes.
struct Mesh
{
    uint64_t hash;
    const void* vertices;
    const uint16_t* indices;
    uint32_t kind, stride, vertexCount, indexCount, influences, maxJoint;
};
struct ModelDraw
{
    float objectWorld[16], world[16], wvp[16];
    uint64_t model;
    const float* palette;        // 12 floats per bone, null when boneCount is 0
    uint32_t ordinal, type, object, child;
    uint32_t mesh, firstIndex, indexCount, vertexCount;
    uint32_t boneCount, image;   // image: Frame::images or unused
    float lod, alphaRef;
};

// Shadow casters of one sun cascade or one local light.
struct CasterGraph
{
    float transform[16];         // world to light clip
    PassList order;
    const LevelDraw* statics;
    const TreeDraw* trees;
    const ModelDraw* models;
    uint32_t staticCount, treeCount, modelCount, treeInstances;
};
struct Wind
{
    uint32_t image;              // level texture ID
    float direction, velocity, anim[3], setup[4];
};
struct SunShadows
{
    CasterGraph cascades[3];
    float volume[3][16];         // view to cascade clip
    float shadow[3][16];         // view to shadow UVZ
    uint32_t nearEdge, farEdge, quality, twoSided; // r_smap_2side
};
struct LocalVolume
{
    CasterGraph graph;
    float shadow[16], lmap[16];
    uint32_t light, edge, cookie, reserved; // cookie: Frame::images or unused
};
struct LocalShadows
{
    const LocalVolume* volumes;
    uint32_t count, atlasEdge, arrayEdge, minimumEdge;
    uint32_t twoSided, reserved; // r_smap_lights_2side
};

struct WallmarkBatch // one R4 flush of the wallmark engine: a triangle list
{
    const level_particles::Vertex* vertices;
    uint32_t vertexCount, image, mode, cull; // image: Frame::images; mode 2 or 4; cull 1 none, 2 back
    float blood[2];                          // ssfx_blood_decals x, y; mode 4 only
};
struct Wallmarks // runtime batches draw before the level draws
{
    const LevelDraw* draws;
    uint32_t count, reserved;
    float eye[3], direction[3], viewProjection[16];
    const WallmarkBatch* runtime;
    uint32_t runtimeCount, runtimeReserved;
};
struct TracerBatch { const level_particles::Vertex* vertices; uint32_t vertexCount, image; };
struct GrassBatch { const float* instances; uint32_t count, mesh, image, object; }; // 20 floats each
struct LodGroup { const level_meadow::LodVertex* vertices; uint32_t count, baseImage, hemiImage, reserved; };
struct Meadow
{
    const GrassBatch* grass;
    const LodGroup* lods;
    uint32_t grassCount, lodCount;
    float alphaRef, gloss, align, reserved;
    float params[4], setup[4], benders[32][4];
};
struct Equipment
{
    const vk_game::SkinDraw* draws;
    const vk_game::DeferredModelBinding* bindings;
    uint32_t count, reserved;
};
struct EmissiveDraw { ModelDraw model; uint32_t mode, image; };
// The last hudCount draws are the HUD's, in R4's order; their wvp is world *
// FlatScene::handsProjection.
struct Emissive { const EmissiveDraw* draws; uint32_t count; float affects; uint32_t hudCount, reserved; };
struct ForwardDraw { LevelDraw level; uint32_t water[4]; }; // Frame::images: normal, noise, rain, caustics
struct Forward
{
    const ForwardDraw* draws;
    uint32_t count, heightFog, underground;
    float skyRotation, ambient[3], hemi[3], sunDirection[3], reserved;
};
inline constexpr uint32_t kHudState = 1u << 9; // TransparentDraw::state
struct TransparentDraw
{
    ModelDraw model;             // zero for the Lightmap family
    LevelDraw level;             // zero for every other family
    uint32_t family, normals, image, cube; // normals: Frame::meshes, cube: Frame::cubes
    uint32_t hemiImage, lightImage;        // level texture IDs
    float hemi, sun, lod;
    // bits 0-7 blend (1 alpha, 2 additive, 3 source-alpha additive), bit 8 depth
    // write, bit 9 HUD projection: wvp is world * FlatScene::handsProjection.
    // HUD entries (this bit, particle bit 3) end Blended::sorted; no HUD here
    // in distort or in the lightmap family.
    uint32_t state;
};
struct ParticleDraw
{
    const level_particles::Vertex* vertices;
    // state: bits 0-1 cull (1 none, 2 back, 3 front), bit 2 clamped sprite, bit 3 HUD projection.
    uint32_t vertexCount, image, phase, blend, ordinal, state;
};
struct Blended
{
    const TransparentDraw* transparent;
    const ParticleDraw* particles;
    PassList additive, sorted, distort;
    uint32_t transparentCount, particleCount;
    float affects, fogPlane[4];
    uint32_t reserved;
    const float* hudViewProjection; // 16 floats, null exactly when no particle has the HUD bit
};

struct SunShafts // OGSE mode
{
    float intensity, length, radius; // intensity includes R4's factor 3.3
};
struct FlareQuad // sun gradient sprite
{
    float corners[4][4]; // world xyz, w = 1; a strip with UVs (0,0) (0,1) (1,0) (1,1)
    float color[4];
    uint32_t image; // Frame::images
    uint32_t blend; // level_display::SourceBlend; 0 for the gradient
};
struct FinalPass // phase_pp
{
    uint32_t color, gray; // vertex colours, alpha: noise and grey amount
    float brightness[3];
    float base0[4], base1[4], noise[4]; // u0 v0 u1 v1
    uint32_t noiseImage;                // Frame::images
};
struct Display
{
    const SunShafts* shafts; // null: R4 draws none this frame
    const FlareQuad* flare;  // null: R4 draws none this frame
    const FlareQuad* sunDisc; // R4's sun disc, drawn in the sky; null: none this frame
    FinalPass final;
    float middleGray[4]; // phase_luminance: x, y, z and the adaptation factor of this frame
    float bloom[4];      // ssfx_bloom_1 after presets: threshold, exposure, unused (0), sky
    float blur[4];       // ssfx_bloom_2: radius, vibrance, lens, dirt
    float exposure, gamma, saturation, flareBlend; // flareBlend 0: no screen-space sun flare
    float grading[3];                              // pp_img_cg
    float sunDirection[3];                         // world space, the way the light travels
    float sunColor[3];                             // L_sun_color
    uint32_t reserved;                             // 0
    uint32_t blueNoise;                            // Frame::images
    uint32_t flags; // bit 0: USE_ACES. Bit 1: the final combine adds the bloom and flares
    const TracerBatch* tracers; // null: no tracer this frame
};

// Static draw data that v12 has no field for. One per scene draw.
struct StaticExtra { float alphaRef; uint32_t cutout, wind, reserved; };

struct View
{
    uint32_t kind, width, height, sections; // sections: armed Section bits
    const vk_game::FlatScene* scene;
    const vk_game::DeferredPacket* deferred;
    const StaticExtra* staticExtra;
    uint32_t staticExtraCount, heightFog; // heightFog: ssfx_height_fog, 0 or 1
    const Wind* wind;            // null means the section is inactive
    const SunShadows* sun;
    const LocalShadows* local;
    const Wallmarks* wallmarks;
    const Meadow* meadow;
    const Equipment* equipment;
    const Emissive* emissive;
    const Forward* forward;
    const Blended* blended;
    const Display* display;
};

struct Frame
{
    uint32_t version, bytes;
    uint64_t layout;
    uint32_t worldGeneration, sceneGeneration, deviceFrame, viewCount;
    const View* views;
    const vk_game::DeferredModelImage* images; // 2D images of all views
    const vk_game::DeferredModelImage* cubes;  // six faces, +X -X +Y -Y +Z -Z
    const Mesh* meshes;
    uint32_t imageCount, cubeCount, meshCount, reserved;
    const vk_game::FlatFrame* ui;  // null when the frame has no UI
};

struct Result
{
    uint32_t bytes, status;        // status: Status
    uint32_t view, section, ordinal, reserved; // unused where not applicable
    char token[64];                // terminated ASCII failure token
};

#define VK_FRAME_POD(type, size) \
    static_assert(sizeof(type) == size && std::is_standard_layout_v<type> && std::is_trivially_copyable_v<type>, #type)
VK_FRAME_POD(LevelSet, 24);
VK_FRAME_POD(LevelBuffers, 56);
VK_FRAME_POD(PassItem, 12);
VK_FRAME_POD(PassList, 16);
VK_FRAME_POD(LevelDraw, 64);
VK_FRAME_POD(TreeDraw, 80);
VK_FRAME_POD(Mesh, 48);
VK_FRAME_POD(ModelDraw, 256);
VK_FRAME_POD(CasterGraph, 120);
VK_FRAME_POD(Wind, 40);
VK_FRAME_POD(SunShadows, 760);
VK_FRAME_POD(LocalVolume, 264);
VK_FRAME_POD(LocalShadows, 32);
VK_FRAME_POD(WallmarkBatch, 32);
VK_FRAME_POD(Wallmarks, 120);
VK_FRAME_POD(TracerBatch, 16);
VK_FRAME_POD(GrassBatch, 24);
VK_FRAME_POD(LodGroup, 24);
VK_FRAME_POD(Meadow, 584);
VK_FRAME_POD(Equipment, 24);
VK_FRAME_POD(EmissiveDraw, 264);
VK_FRAME_POD(Emissive, 24);
VK_FRAME_POD(ForwardDraw, 80);
VK_FRAME_POD(Forward, 64);
VK_FRAME_POD(TransparentDraw, 360);
VK_FRAME_POD(ParticleDraw, 32);
VK_FRAME_POD(Blended, 104);
VK_FRAME_POD(SunShafts, 12);
VK_FRAME_POD(FlareQuad, 88);
VK_FRAME_POD(FinalPass, 72);
VK_FRAME_POD(Display, 216);
VK_FRAME_POD(StaticExtra, 16);
VK_FRAME_POD(View, 128);
VK_FRAME_POD(Frame, 88);
VK_FRAME_POD(Result, 88);
#undef VK_FRAME_POD
static_assert(sizeof(level_shadow_model::Vertex) == 44 && sizeof(level_transparent::Normal) == 12 &&
    sizeof(level_meadow::Vertex) == 24 && sizeof(level_shadow::Instance) == 64 &&
    sizeof(level_meadow::Instance) == 80 && sizeof(level_skin::Bone) == 48, "borrowed row sizes");

// FNV-1a 64 over size, alignment and every field offset of every struct that
// crosses the boundary.
namespace detail
{
constexpr uint64_t hashWord(uint64_t state, uint64_t value) noexcept
{
    for (int i = 0; i < 8; ++i)
    {
        state ^= (value >> (8 * i)) & 0xffu;
        state *= 1099511628211ULL;
    }
    return state;
}

template <class... Offsets>
constexpr uint64_t hashStruct(uint64_t state, std::size_t size, std::size_t align, Offsets... offsets) noexcept
{
    state = hashWord(hashWord(state, size), align);
    ((state = hashWord(state, static_cast<uint64_t>(offsets))), ...);
    return state;
}

constexpr uint64_t computeLayout() noexcept
{
    uint64_t h = 14695981039346656037ULL;
#define AT(f) offsetof(T, f)
#define HASH(type, ...) \
    { \
        using T = type; \
        h = hashStruct(h, sizeof(T), alignof(T), __VA_ARGS__); \
    }
    HASH(LevelSet, AT(vertices), AT(indices), AT(vbCount), AT(ibCount))
    HASH(LevelBuffers, AT(bytes), AT(worldGeneration), AT(sets))
    HASH(PassItem, AT(ordinal), AT(kind), AT(index))
    HASH(PassList, AT(items), AT(count), AT(skipped))
    HASH(LevelDraw, AT(ordinal), AT(visual), AT(material), AT(set), AT(vb), AT(ib), AT(stride), AT(baseVertex),
        AT(vertexCount), AT(firstIndex), AT(indexCount), AT(lod), AT(uvOffset), AT(image), AT(alphaRef), AT(mode))
    HASH(TreeDraw, AT(level), AT(instances), AT(instanceCount), AT(kind))
    HASH(Mesh, AT(hash), AT(vertices), AT(indices), AT(kind), AT(stride), AT(vertexCount), AT(indexCount),
        AT(influences), AT(maxJoint))
    HASH(ModelDraw, AT(objectWorld), AT(world), AT(wvp), AT(model), AT(palette), AT(ordinal), AT(type), AT(object),
        AT(child), AT(mesh), AT(firstIndex), AT(indexCount), AT(vertexCount), AT(boneCount), AT(image), AT(lod),
        AT(alphaRef))
    HASH(CasterGraph, AT(transform), AT(order), AT(statics), AT(trees), AT(models), AT(staticCount), AT(treeCount),
        AT(modelCount), AT(treeInstances))
    HASH(Wind, AT(image), AT(direction), AT(velocity), AT(anim), AT(setup))
    HASH(SunShadows, AT(cascades), AT(volume), AT(shadow), AT(nearEdge), AT(farEdge), AT(quality), AT(twoSided))
    HASH(LocalVolume, AT(graph), AT(shadow), AT(lmap), AT(light), AT(edge), AT(cookie), AT(reserved))
    HASH(LocalShadows, AT(volumes), AT(count), AT(atlasEdge), AT(arrayEdge), AT(minimumEdge),
        AT(twoSided), AT(reserved))
    HASH(WallmarkBatch, AT(vertices), AT(vertexCount), AT(image), AT(mode), AT(cull), AT(blood))
    HASH(Wallmarks, AT(draws), AT(count), AT(reserved), AT(eye), AT(direction), AT(viewProjection), AT(runtime),
        AT(runtimeCount), AT(runtimeReserved))
    HASH(TracerBatch, AT(vertices), AT(vertexCount), AT(image))
    HASH(GrassBatch, AT(instances), AT(count), AT(mesh), AT(image), AT(object))
    HASH(LodGroup, AT(vertices), AT(count), AT(baseImage), AT(hemiImage), AT(reserved))
    HASH(Meadow, AT(grass), AT(lods), AT(grassCount), AT(lodCount), AT(alphaRef), AT(gloss), AT(align),
        AT(reserved), AT(params), AT(setup), AT(benders))
    HASH(Equipment, AT(draws), AT(bindings), AT(count), AT(reserved))
    HASH(EmissiveDraw, AT(model), AT(mode), AT(image))
    HASH(Emissive, AT(draws), AT(count), AT(affects), AT(hudCount), AT(reserved))
    HASH(ForwardDraw, AT(level), AT(water))
    HASH(Forward, AT(draws), AT(count), AT(heightFog), AT(underground), AT(skyRotation), AT(ambient), AT(hemi),
        AT(sunDirection), AT(reserved))
    HASH(TransparentDraw, AT(model), AT(level), AT(family), AT(normals), AT(image), AT(cube), AT(hemiImage),
        AT(lightImage), AT(hemi), AT(sun), AT(lod), AT(state))
    HASH(ParticleDraw, AT(vertices), AT(vertexCount), AT(image), AT(phase), AT(blend), AT(ordinal), AT(state))
    HASH(Blended, AT(transparent), AT(particles), AT(additive), AT(sorted), AT(distort), AT(transparentCount),
        AT(particleCount), AT(affects), AT(fogPlane), AT(reserved), AT(hudViewProjection))
    HASH(SunShafts, AT(intensity), AT(length), AT(radius))
    HASH(FlareQuad, AT(corners), AT(color), AT(image), AT(blend))
    HASH(FinalPass, AT(color), AT(gray), AT(brightness), AT(base0), AT(base1), AT(noise), AT(noiseImage))
    HASH(Display, AT(shafts), AT(flare), AT(sunDisc), AT(final), AT(middleGray), AT(bloom), AT(blur), AT(exposure), AT(gamma),
        AT(saturation), AT(flareBlend), AT(grading), AT(sunDirection), AT(sunColor), AT(reserved), AT(blueNoise),
        AT(flags))
    HASH(StaticExtra, AT(alphaRef), AT(cutout), AT(wind), AT(reserved))
    HASH(View, AT(kind), AT(width), AT(height), AT(sections), AT(scene), AT(deferred), AT(staticExtra),
        AT(staticExtraCount), AT(heightFog), AT(wind), AT(sun), AT(local), AT(wallmarks), AT(meadow), AT(equipment),
        AT(emissive), AT(forward), AT(blended), AT(display))
    HASH(Frame, AT(version), AT(bytes), AT(layout), AT(worldGeneration), AT(sceneGeneration), AT(deviceFrame),
        AT(viewCount), AT(views), AT(images), AT(cubes), AT(meshes), AT(imageCount), AT(cubeCount), AT(meshCount),
        AT(reserved), AT(ui))
    HASH(Result, AT(bytes), AT(status), AT(view), AT(section), AT(ordinal), AT(reserved), AT(token))
    // ABI 12 records reached through FlatScene, DeferredPacket and the above.
    HASH(vk_game::VertexSource, AT(data), AT(count), AT(stride))
    HASH(vk_game::IndexSource, AT(data), AT(count))
    HASH(vk_game::TreeBatch, AT(ordinal), AT(lod), AT(instances), AT(count))
    HASH(vk_game::RigidDraw, AT(words), AT(vertices), AT(vertexCount), AT(indices), AT(indexCount))
    HASH(vk_game::SkinDraw, AT(words), AT(palette), AT(previousPalette), AT(vertices), AT(vertexCount), AT(indices),
        AT(indexCount))
    HASH(vk_game::FlatImage, AT(width), AT(height), AT(hash), AT(rgba), AT(bytes))
    HASH(vk_game::FlatDraw, AT(role), AT(shadow), AT(clip), AT(name), AT(nameBytes), AT(image), AT(vertices),
        AT(vertexCount))
    HASH(vk_game::FlatFrame, AT(deviceFrame), AT(width), AT(height), AT(menu), AT(sample), AT(draws), AT(count))
    HASH(vk_game::FlatScene, AT(generation), AT(vp), AT(draws), AT(count), AT(capturePlay), AT(batches),
        AT(batchCount), AT(atmosphere), AT(rigid), AT(rigidCount), AT(skin), AT(skinCount), AT(hands), AT(handCount),
        AT(handsProjection))
    HASH(vk_game::DeferredWeatherImage, AT(name), AT(nameBytes), AT(format), AT(edge), AT(cube), AT(hash), AT(bytes),
        AT(byteCount), AT(mips), AT(mipByteCount), AT(extraLevels))
    HASH(vk_game::DeferredModelImage, AT(name), AT(nameBytes), AT(width), AT(height), AT(levels), AT(format),
        AT(hash), AT(bytes), AT(byteCount))
    HASH(vk_game::DeferredWeatherLayer, AT(wvp), AT(color), AT(vertices), AT(vertexCount), AT(indices),
        AT(indexCount), AT(images))
    HASH(vk_game::DeferredModelBinding, AT(mode), AT(material), AT(scale), AT(parallax), AT(positive), AT(negative),
        AT(alphaRef), AT(tessLod), AT(tessProjection), AT(geometryHash), AT(geometryVertices), AT(geometryVertexCount),
        AT(images), AT(foliageGloss), AT(wetness))
    HASH(vk_game::DeferredPacket, AT(generation), AT(lights), AT(lightCount), AT(view), AT(projection), AT(ambient),
        AT(environment), AT(sunColor), AT(sunDirection), AT(fog), AT(rain), AT(wetness), AT(fogDensity),
        AT(sunActive), AT(staticMaterial), AT(staticMaterialCount), AT(staticGloss), AT(staticGlossCount),
        AT(directActive), AT(directResponse), AT(directSun), AT(weatherActive), AT(weatherClouds),
        AT(weatherGeneration), AT(weatherTime), AT(weatherWind), AT(weatherSky), AT(weatherDome),
        AT(weatherEnvironment), AT(weatherImages), AT(weatherImageCount), AT(rigid), AT(rigidCount), AT(skin),
        AT(skinCount), AT(hands), AT(handCount), AT(modelImages), AT(modelImageCount), AT(staticHemi),
        AT(staticHemiCount))
    HASH(level_view::Draw, AT(ordinal), AT(visual), AT(material), AT(vb), AT(ib), AT(stride), AT(baseVertex),
        AT(vertexCount), AT(firstIndex), AT(indexCount))
    HASH(level_view::TreeInstance, AT(data))
    HASH(level_view::Atmosphere, AT(sky), AT(fogNear), AT(fog), AT(fogFar), AT(sun), AT(padSun), AT(direction),
        AT(padDirection), AT(ambient), AT(padAmbient))
    HASH(level_skin::Vertex, AT(position), AT(normal), AT(joints), AT(weights))
    HASH(level_ui::Vertex, AT(x), AT(y), AT(color), AT(u), AT(v))
    HASH(level_lighting::Light, AT(position), AT(invRange2), AT(direction), AT(cosHalf), AT(color), AT(specular),
        AT(kind), AT(shadow), AT(range), AT(lod))
    HASH(level_gloss::Binding, AT(mode), AT(images), AT(scale), AT(dry), AT(wet), AT(foliageNormal), AT(detailImage),
        AT(detailCorrection), AT(flatDetailScale), AT(parallax), AT(heightImage), AT(parallaxHeight), AT(pom))
    HASH(level_hemi::Binding, AT(source), AT(image))
    HASH(level_weather::Vertex, AT(position), AT(direction))
    HASH(level_model_surface::Vertex, AT(uv), AT(tangent), AT(binormal))
    HASH(level_particles::Vertex, AT(position), AT(color), AT(uv))
    HASH(level_meadow::LodVertex, AT(p0), AT(p1), AT(n0), AT(n1), AT(sunAf), AT(t0), AT(t1), AT(rgbh0), AT(rgbh1))
#undef HASH
#undef AT
    return h;
}
} // namespace detail

constexpr uint64_t layout = detail::computeLayout();

struct Resident // what the module has uploaded
{
    uint32_t worldGeneration, textureCount, width, height;
    const LevelBuffers* level; // counts and strides only; data is not read
};

namespace detail
{
// The device-free module checks. Cost is linear in draws, instances and bones;
// indices, vertices and texels are not scanned here.
struct Checker
{
    const Frame& frame;
    const Resident& resident;
    Result& result;
    uint32_t viewIndex = unused, section = unused, ordinal = unused;

    bool fail(const char* prefix, const char* what) noexcept
    {
        result.status = static_cast<uint32_t>(Status::Rejected);
        result.view = viewIndex;
        result.section = section;
        result.ordinal = ordinal;
        std::size_t n = 0;
        const auto append = [&](const char* text) {
            while (*text && n + 1 < sizeof(result.token))
                result.token[n++] = *text++;
        };
        append(prefix);
        if (*prefix && *what)
            append("_");
        append(what);
        result.token[n] = 0;
        return false;
    }

    static bool finite(const float* values, std::size_t count) noexcept
    {
        for (std::size_t i = 0; i < count; ++i)
            if (!std::isfinite(values[i]))
                return false;
        return true;
    }
    static bool finiteWords(const uint32_t* words, std::size_t count) noexcept
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            float value;
            std::memcpy(&value, words + i, sizeof value);
            if (!std::isfinite(value))
                return false;
        }
        return true;
    }
    template <class T> static bool zero(const T& value) noexcept
    {
        static constexpr T none{};
        return std::memcmp(&value, &none, sizeof(T)) == 0;
    }
    bool pointer(const void* data, uint64_t count, const char* prefix, const char* what) noexcept
    {
        return data || count == 0 || fail(prefix, what);
    }
    bool levelImage(uint32_t id, bool required, const char* prefix) noexcept
    {
        return id < resident.textureCount || (!required && id == unused) || fail(prefix, "level_image_index");
    }
    bool frameImage(uint32_t id, bool required, const char* prefix) noexcept
    {
        return id < frame.imageCount || (!required && id == unused) || fail(prefix, "frame_image_index");
    }
    // Position in a list whose ordinals are exactly 0..count-1.
    bool dense(uint32_t value, uint32_t expected, const char* prefix) noexcept
    {
        if (value == expected)
            return true;
        ordinal = expected;
        if (value > expected)
            return fail(prefix, "ordinal_missing");
        return fail(prefix, value + 1u == expected ? "ordinal_duplicate" : "ordinal_reversed");
    }

    bool imageRecord(const vk_game::DeferredModelImage& image, bool cube, uint64_t& total) noexcept
    {
        const char* prefix = cube ? "cube" : "image";
        if (!image.name || !image.bytes)
            return fail(prefix, "pointer");
        if (image.nameBytes > level_model_surface::detail::kMaxNameBytes ||
            !level_model_surface::validName({image.name, image.nameBytes}))
            return fail(prefix, "name");
        const uint32_t edge = cube ? level_reflection::maxEdge : level_model_surface::detail::kMaxDimension;
        const uint32_t levels = cube ? level_reflection::maxLevels : level_model_surface::detail::kMaxLevels;
        const auto format = static_cast<level_texture::Format>(image.format);
        const bool blocks = format == level_texture::Format::BC1 || format == level_texture::Format::BC2 ||
            format == level_texture::Format::BC3;
        if (image.width == 0 || image.height == 0 || image.width > edge || image.height > edge ||
            (cube && (image.width != image.height || (blocks && image.width % 4u))) || image.levels == 0 ||
            image.levels > levels || !level_model_surface::detail::allowedFormat(format))
            return fail(prefix, "shape");
        uint64_t chain = 0;
        if (!level_model_surface::detail::tightChainBytes(format, image.width, image.height, image.levels, chain) ||
            image.byteCount != chain * (cube ? level_reflection::kFaceCount : 1u) ||
            image.byteCount > level_model_surface::maxImageBytes)
            return fail(prefix, "bytes");
        if (image.hash == 0)
            return fail(prefix, "hash");
        total += image.byteCount;
        return total <= level_model_surface::maxTextureBytes || fail(prefix, "total_bytes");
    }

    bool mesh(const Mesh& m, uint64_t& total) noexcept
    {
        const bool grass = m.kind == static_cast<uint32_t>(MeshKind::Grass);
        const bool normals = m.kind == static_cast<uint32_t>(MeshKind::Normals);
        const bool shadow = m.kind == static_cast<uint32_t>(MeshKind::ShadowModel);
        if (!grass && !normals && !shadow)
            return fail("mesh", "kind");
        if (m.stride != (shadow ? 44u : normals ? 12u : 24u))
            return fail("mesh", "stride");
        if (!m.vertices || m.hash == 0)
            return fail("mesh", "pointer");
        const uint64_t maxVertices = grass ? level_meadow::kMaxMeshVertices : level_shadow_model::detail::kMaxVertices;
        if (m.vertexCount == 0 || m.vertexCount > maxVertices)
            return fail("mesh", "vertex_count");
        if (normals)
        {
            if (m.indices || m.indexCount)
                return fail("mesh", "indices");
        }
        else
        {
            const uint64_t maxIndices = grass ? level_meadow::kMaxMeshIndices : level_shadow_model::detail::kMaxIndices;
            if (!m.indices || m.indexCount == 0 || m.indexCount > maxIndices || m.indexCount % 3u)
                return fail("mesh", "indices");
        }
        if (shadow ? (m.influences > 4u || m.maxJoint >= level_shadow_model::detail::kMaxJointId)
                   : (m.influences || m.maxJoint))
            return fail("mesh", "influences");
        total += static_cast<uint64_t>(m.vertexCount) * m.stride + static_cast<uint64_t>(m.indexCount) * 2u;
        return total <= level_model_surface::maxGeometryBytes || fail("mesh", "total_bytes");
    }

    // Set, buffer, stride and both ranges of one level draw.
    bool range(uint32_t set, uint32_t vb, uint32_t ib, uint32_t stride, uint32_t baseVertex, uint32_t vertexCount,
        uint32_t firstIndex, uint32_t indexCount, const char* prefix) noexcept
    {
        if (set > 1u)
            return fail(prefix, "set");
        if (!resident.level)
            return fail(prefix, "level_not_uploaded");
        const LevelSet& buffers = resident.level->sets[set];
        if (set == 1u && buffers.vbCount == 0 && buffers.ibCount == 0)
            return fail(prefix, "alternate_set_empty");
        if (vb >= buffers.vbCount || ib >= buffers.ibCount || !buffers.vertices || !buffers.indices)
            return fail(prefix, "buffer");
        if (stride != buffers.vertices[vb].stride)
            return fail(prefix, "stride");
        if (vertexCount == 0 || static_cast<uint64_t>(baseVertex) + vertexCount > buffers.vertices[vb].count)
            return fail(prefix, "vertex_range");
        if (indexCount == 0 || indexCount % 3u ||
            static_cast<uint64_t>(firstIndex) + indexCount > buffers.indices[ib].count)
            return fail(prefix, "index_range");
        return true;
    }

    enum class Use { Opaque, Cutout, TreePlain, TreeBranch, Wallmark, Forward, Lightmap };

    bool level(const LevelDraw& d, Use use, const char* prefix) noexcept
    {
        if (use != Use::Opaque && d.set != 0u)
            return fail(prefix, "set");
        if (!range(d.set, d.vb, d.ib, d.stride, d.baseVertex, d.vertexCount, d.firstIndex, d.indexCount, prefix))
            return false;
        const uint32_t stride = use == Use::Opaque && d.set == 1u ? 12u : 32u;
        if (d.stride != stride)
            return fail(prefix, "stride");
        bool uv = false;
        switch (use)
        {
        case Use::Opaque:
        case Use::TreePlain: uv = d.uvOffset == 0; break;
        case Use::Cutout:
        case Use::Wallmark: uv = d.uvOffset == 24u || d.uvOffset == 28u; break;
        case Use::TreeBranch:
        case Use::Lightmap: uv = d.uvOffset == 24u; break;
        case Use::Forward: uv = d.uvOffset == 28u; break;
        }
        if (!uv)
            return fail(prefix, "uv_offset");
        if (d.lod < -1)
            return fail(prefix, "lod");
        if (!std::isfinite(d.alphaRef))
            return fail(prefix, "alpha_nonfinite");
        const bool plain = use == Use::Opaque || use == Use::TreePlain;
        if (plain ? d.image != unused : false)
            return fail(prefix, "level_image_index");
        if (plain && d.alphaRef != 0.f)
            return fail(prefix, "alpha_ref");
        return plain || levelImage(d.image, true, prefix);
    }

    // wvp is world * projection, row major, within the producers' tolerance.
    static bool projects(const ModelDraw& d, const float* projection) noexcept
    {
        for (uint32_t e = 0; e < 16u; ++e)
        {
            double value = 0, magnitude = 0;
            for (uint32_t k = 0; k < 4u; ++k)
            {
                const double term = double{d.world[e / 4u * 4u + k]} * double{projection[k * 4u + e % 4u]};
                value += term, magnitude += std::fabs(term);
            }
            if (!(std::fabs(d.wvp[e] - value) <=
                    level_shadow_model::detail::kWvpTolerance * (magnitude + std::fabs(value)) +
                        level_shadow_model::detail::kWvpUnderflow))
                return false;
        }
        return true;
    }

    bool model(const ModelDraw& d, const char* prefix) noexcept
    {
        if (!finite(d.objectWorld, 16) || !finite(d.world, 16) || !finite(d.wvp, 16))
            return fail(prefix, "matrix_nonfinite");
        if (!std::isfinite(d.lod) || !std::isfinite(d.alphaRef))
            return fail(prefix, "model_nonfinite");
        if (d.mesh >= frame.meshCount)
            return fail(prefix, "mesh_index");
        const Mesh& m = frame.meshes[d.mesh];
        if (m.kind != static_cast<uint32_t>(MeshKind::ShadowModel))
            return fail(prefix, "mesh_kind");
        if (d.boneCount > level_skin::detail::kMaxBones || (m.influences == 0) != (d.boneCount == 0))
            return fail(prefix, "bone_count");
        if ((d.boneCount != 0) != (d.palette != nullptr))
            return fail(prefix, "palette_missing");
        if (d.boneCount && m.maxJoint >= d.boneCount)
            return fail(prefix, "mesh_joint");
        if (d.boneCount && !finite(d.palette, std::size_t{d.boneCount} * 12u))
            return fail(prefix, "palette_nonfinite");
        if (d.indexCount == 0 || d.indexCount % 3u || static_cast<uint64_t>(d.firstIndex) + d.indexCount > m.indexCount)
            return fail(prefix, "model_index_range");
        if (d.vertexCount == 0 || d.vertexCount > m.vertexCount)
            return fail(prefix, "model_vertex_range");
        if (d.image == unused && d.alphaRef != 0.f)
            return fail(prefix, "alpha_ref");
        return frameImage(d.image, false, prefix);
    }

    bool graph(const CasterGraph& g, const char* prefix, uint64_t& casters) noexcept
    {
        ordinal = unused;
        if (!finite(g.transform, 16))
            return fail(prefix, "matrix_nonfinite");
        const uint64_t total = static_cast<uint64_t>(g.staticCount) + g.treeCount + g.modelCount;
        casters += total;
        if (total > level_shadow::kMaxDrawsPerCascade)
            return fail(prefix, "count_limit");
        if (!pointer(g.statics, g.staticCount, prefix, "statics_null") ||
            !pointer(g.trees, g.treeCount, prefix, "trees_null") ||
            !pointer(g.models, g.modelCount, prefix, "models_null") ||
            !pointer(g.order.items, g.order.count, prefix, "items_null"))
            return false;
        if (g.order.skipped != 0)
            return fail(prefix, "skipped");
        if (g.order.count < total)
            return fail(prefix, "unused_entry");
        if (g.order.count > total)
            return fail(prefix, "extra_item");
        uint64_t instances = 0;
        bool models = false;
        for (uint32_t i = 0; i < g.order.count; ++i)
        {
            const PassItem& item = g.order.items[i];
            if (!dense(item.ordinal, i, prefix))
                return false;
            ordinal = i;
            const auto kind = static_cast<ItemKind>(item.kind);
            if (kind != ItemKind::Level && kind != ItemKind::Tree && kind != ItemKind::Model)
                return fail(prefix, "item_kind");
            if (models && kind != ItemKind::Model)
                return fail(prefix, "model_order");
            models = kind == ItemKind::Model;
            const uint32_t size = kind == ItemKind::Level ? g.staticCount : kind == ItemKind::Tree ? g.treeCount
                                                                                                  : g.modelCount;
            if (item.index >= size)
                return fail(prefix, "item_index");
            // Ordinals are dense and every entry must carry its item's
            // ordinal, so no entry can be named twice.
            if (kind == ItemKind::Level)
            {
                const LevelDraw& d = g.statics[item.index];
                if (d.ordinal != item.ordinal)
                    return fail(prefix, "entry_ordinal");
                const bool cutout = d.mode == static_cast<uint32_t>(level_shadow::Mode::Cutout);
                if (!cutout && d.mode != static_cast<uint32_t>(level_shadow::Mode::Opaque))
                    return fail(prefix, "mode");
                if (cutout && d.set != 0u)
                    return fail(prefix, "cutout_alternate");
                if (!level(d, cutout ? Use::Cutout : Use::Opaque, prefix))
                    return false;
            }
            else if (kind == ItemKind::Tree)
            {
                const TreeDraw& t = g.trees[item.index];
                if (t.level.ordinal != item.ordinal)
                    return fail(prefix, "entry_ordinal");
                const bool branch = t.kind == static_cast<uint32_t>(level_shadow::TreeMode::Branch);
                if (t.kind < static_cast<uint32_t>(level_shadow::TreeMode::Trunk) ||
                    t.kind > static_cast<uint32_t>(level_shadow::TreeMode::Branch))
                    return fail(prefix, "tree_kind");
                if (t.level.mode != static_cast<uint32_t>(branch ? level_shadow::Mode::Cutout : level_shadow::Mode::Opaque))
                    return fail(prefix, "mode");
                if (!level(t.level, branch ? Use::TreeBranch : Use::TreePlain, prefix))
                    return false;
                if (!t.instances || t.instanceCount == 0)
                    return fail(prefix, "instances_null");
                instances += t.instanceCount;
                if (instances > level_shadow::kMaxTreeInstances)
                    return fail(prefix, "instance_limit");
                if (!finite(t.instances, std::size_t{t.instanceCount} * 16u))
                    return fail(prefix, "instance_nonfinite");
            }
            else
            {
                const ModelDraw& d = g.models[item.index];
                if (d.ordinal != item.ordinal)
                    return fail(prefix, "entry_ordinal");
                if (!model(d, prefix))
                    return false;
            }
        }
        ordinal = unused;
        return instances == g.treeInstances || fail(prefix, "instance_count");
    }

    // Words: rigid receipt (46) or skin receipt prefix (47).
    bool words(const uint32_t* w, uint32_t index, bool skin, uint32_t indexCount, uint32_t vertexCount,
        const char* prefix) noexcept
    {
        ordinal = index;
        const uint32_t first = skin ? 8u : 9u;
        const uint32_t generation = skin ? 14u : 13u;
        if (!dense(w[0], index, prefix))
            return false;
        if (w[generation] != frame.sceneGeneration)
            return fail(prefix, "generation");
        if (!finiteWords(w + generation + 1u, 32u))
            return fail(prefix, "matrix_nonfinite");
        if (static_cast<uint64_t>(w[first]) + w[first + 1u] > indexCount || w[first + 2u] > vertexCount)
            return fail(prefix, "index_range");
        return true;
    }
    bool skinned(const vk_game::SkinDraw* draws, uint32_t count, const char* prefix) noexcept
    {
        if (count > level_skin::detail::kMaxDraws)
            return fail(prefix, "count_limit");
        if (!pointer(draws, count, prefix, "null"))
            return false;
        for (uint32_t i = 0; i < count; ++i)
        {
            const vk_game::SkinDraw& d = draws[i];
            if (!d.vertices || !d.indices)
                return fail(prefix, "geometry_null");
            if (!words(d.words, i, true, d.indexCount, d.vertexCount, prefix))
                return false;
            const uint32_t bones = d.words[12];
            if (bones == 0 || bones > level_skin::detail::kMaxBones || !d.palette || !d.previousPalette)
                return fail(prefix, "palette_missing");
            if (!finite(d.palette, std::size_t{bones} * 12u) || !finite(d.previousPalette, std::size_t{bones} * 12u))
                return fail(prefix, "palette_nonfinite");
        }
        ordinal = unused;
        return true;
    }

    bool scene(const vk_game::FlatScene& s) noexcept
    {
        if (s.generation != frame.sceneGeneration)
            return fail("scene", "generation");
        if (!s.vp || !finite(s.vp, 16))
            return fail("scene", "matrix_nonfinite");
        if (!s.atmosphere ||
            !finite(reinterpret_cast<const float*>(s.atmosphere), sizeof(level_view::Atmosphere) / sizeof(float)))
            return fail("scene", "atmosphere");
        if (!pointer(s.draws, s.count, "scene", "draws_null") ||
            !pointer(s.batches, s.batchCount, "scene", "batches_null"))
            return false;
        for (uint32_t i = 0; i < s.count; ++i)
        {
            const level_view::Draw& d = s.draws[i];
            ordinal = i;
            if (!dense(d.ordinal, i, "scene_draw") ||
                !range(0, d.vb, d.ib, d.stride, d.baseVertex, d.vertexCount, d.firstIndex, d.indexCount, "scene_draw"))
                return false;
        }
        ordinal = unused;
        for (uint32_t i = 0; i < s.batchCount; ++i)
        {
            const vk_game::TreeBatch& b = s.batches[i];
            if (b.ordinal >= s.count || !b.instances || b.count == 0 || b.count > level_shadow::kMaxTreeInstances ||
                !finite(b.instances[0].data, std::size_t{b.count} * 16u))
                return fail("scene", "batch");
        }
        if (s.rigidCount > level_rigid::detail::kMaxDraws)
            return fail("rigid", "count_limit");
        if (!pointer(s.rigid, s.rigidCount, "rigid", "null"))
            return false;
        for (uint32_t i = 0; i < s.rigidCount; ++i)
        {
            const vk_game::RigidDraw& d = s.rigid[i];
            if (!d.vertices || !d.indices)
                return fail("rigid", "geometry_null");
            if (!words(d.words, i, false, d.indexCount, d.vertexCount, "rigid"))
                return false;
        }
        ordinal = unused;
        if (!skinned(s.skin, s.skinCount, "skin") || !skinned(s.hands, s.handCount, "hands"))
            return false;
        if (s.hands && (!s.handsProjection || !finite(s.handsProjection, 16)))
            return fail("hands", "matrix_nonfinite");
        return true;
    }

    bool binding(const vk_game::DeferredModelBinding& b, const char* prefix) noexcept
    {
        const float scalars[] = {b.material, b.scale, b.parallax, b.alphaRef, b.tessLod, b.foliageGloss, b.wetness};
        if (!finite(scalars, std::size(scalars)) || !finite(b.positive, 3) || !finite(b.negative, 3) ||
            !finite(b.tessProjection, 16))
            return fail(prefix, "binding_nonfinite");
        if (level_model_surface::stageCount(static_cast<level_model_surface::Mode>(b.mode)) == 0)
            return fail(prefix, "binding_mode");
        if (!b.geometryVertices || b.geometryVertexCount == 0)
            return fail(prefix, "geometry_null");
        const uint32_t stages = level_model_surface::stageCount(static_cast<level_model_surface::Mode>(b.mode));
        for (uint32_t i = 0; i < std::size(b.images); ++i)
        {
            const uint32_t image = b.images[i];
            if (i >= stages && image != unused)
                return fail(prefix, "binding_image_unexpected");
            if (i < stages && image == unused)
                return fail(prefix, "binding_image_missing");
            if (!frameImage(image, false, prefix))
                return false;
        }
        return true;
    }
    template <class Draw>
    bool bindings(const vk_game::DeferredModelBinding* data, uint32_t count, const Draw* records, uint32_t draws,
        const char* prefix) noexcept
    {
        if (count != draws)
            return fail(prefix, "binding_count");
        if (!pointer(data, count, prefix, "bindings_null"))
            return false;
        for (uint32_t i = 0; i < count; ++i)
        {
            ordinal = i;
            if (!binding(data[i], prefix))
                return false;
            if (data[i].geometryVertexCount != records[i].vertexCount)
                return fail(prefix, "binding_geometry_rows");
        }
        ordinal = unused;
        return true;
    }

    bool weatherImage(const vk_game::DeferredWeatherImage& image) noexcept
    {
        if (!image.name || !image.bytes)
            return fail("weather_image", "pointer");
        if (image.nameBytes == 0 || image.nameBytes > level_weather::detail::kMaxNameBytes ||
            std::memchr(image.name, 0, image.nameBytes))
            return fail("weather_image", "name");
        const std::size_t bytes = level_weather::detail::tightByteCount(
            static_cast<level_weather::Format>(image.format), image.edge, image.cube);
        if (bytes == 0)
            return fail("weather_image", "shape");
        if (image.byteCount != bytes || bytes > level_weather::detail::kMaxImageBytes)
            return fail("weather_image", "bytes");
        const std::size_t extra = level_weather::detail::extraByteCount(
            static_cast<level_weather::Format>(image.format), image.edge, image.cube, image.extraLevels);
        if (extra == SIZE_MAX || image.mipByteCount != extra || (extra && !image.mips) ||
            bytes + extra > level_weather::detail::kMaxImageBytes)
            return fail("weather_image", "mips");
        return image.hash != 0 || fail("weather_image", "hash");
    }
    // An image one active layer needs.
    bool weatherRef(const vk_game::DeferredPacket& p, uint32_t image, bool cube) noexcept
    {
        if (image == unused)
            return fail("weather", "image_missing");
        if (image >= p.weatherImageCount)
            return fail("weather", "weather_image_index");
        return p.weatherImages[image].cube == cube || fail("weather", "image_cube");
    }
    bool weather(const vk_game::DeferredPacket& p) noexcept
    {
        if (!p.weatherActive)
            return fail("weather", "inactive");
        if (p.weatherTime < 0.f)
            return fail("weather", "time");
        if (!p.weatherImages)
            return fail("weather", "images_null");
        if (p.weatherImageCount == 0 || p.weatherImageCount > (p.weatherClouds ? 6u : 4u))
            return fail("weather", "image_count");
        for (uint32_t i = 0; i < p.weatherImageCount; ++i)
            if (ordinal = i, !weatherImage(p.weatherImages[i]))
                return false;
        ordinal = unused;

        const vk_game::DeferredWeatherLayer& sky = p.weatherSky;
        const vk_game::DeferredWeatherLayer& dome = p.weatherDome;
        if (!finite(sky.wvp, 16) || !finite(dome.wvp, 16))
            return fail("weather", "matrix_nonfinite");
        if (sky.vertexCount != 12u || sky.indexCount != 60u)
            return fail("weather", "sky_geometry");
        if (!sky.vertices || !sky.indices)
            return fail("weather", "sky_null");
        for (uint32_t image : sky.images)
            if (!weatherRef(p, image, true))
                return false;
        if (!p.weatherClouds)
        {
            if (p.weatherWind)
                return fail("weather", "wind");
            if (dome.vertexCount || dome.indexCount)
                return fail("weather", "dome_geometry");
            for (uint32_t image : dome.images)
                if (image != unused)
                    return fail("weather", "dome_image_unexpected");
        }
        else
        {
            if (dome.vertexCount < 3u || dome.vertexCount > 65535u || dome.indexCount < 3u ||
                dome.indexCount > 393216u || dome.indexCount % 3u)
                return fail("weather", "dome_geometry");
            if (!dome.vertices || !dome.indices)
                return fail("weather", "dome_null");
            for (uint32_t image : dome.images)
                if (!weatherRef(p, image, false))
                    return false;
        }
        for (uint32_t image : p.weatherEnvironment)
            if (!weatherRef(p, image, true))
                return false;
        return true;
    }

    bool packet(const vk_game::DeferredPacket& p, const vk_game::FlatScene& s) noexcept
    {
        if (p.generation != frame.sceneGeneration)
            return fail("packet", "generation");
        if (p.weatherGeneration != frame.sceneGeneration)
            return fail("weather", "generation");
        if (p.modelImages != frame.images || p.modelImageCount != frame.imageCount)
            return fail("packet", "model_images");
        if (!finite(p.view, 16) || !finite(p.projection, 16))
            return fail("packet", "matrix_nonfinite");
        const float scalars[] = {p.rain, p.wetness, p.fogDensity, p.weatherTime};
        if (!finite(p.ambient, 4) || !finite(p.environment, 4) || !finite(p.sunColor, 4) ||
            !finite(p.sunDirection, 4) || !finite(p.fog, 4) || !finite(p.directResponse, 4) ||
            !finite(p.directSun, 4) || !finite(scalars, std::size(scalars)))
            return fail("packet", "nonfinite");
        if (p.lightCount > level_lighting::detail::kMaxLights)
            return fail("light", "count_limit");
        if (!pointer(p.lights, p.lightCount, "light", "null"))
            return false;
        for (uint32_t i = 0; i < p.lightCount; ++i)
        {
            const level_lighting::Light& l = p.lights[i];
            const float values[] = {l.invRange2, l.cosHalf, l.specular, l.range, l.lod};
            ordinal = i;
            if (!finite(l.position, 3) || !finite(l.direction, 3) || !finite(l.color, 3) ||
                !finite(values, std::size(values)))
                return fail("light", "nonfinite");
            if (l.kind != level_lighting::Kind::Point && l.kind != level_lighting::Kind::Spot &&
                l.kind != level_lighting::Kind::OmniFace)
                return fail("light", "kind");
            if (l.shadow > 1u)
                return fail("light", "shadow");
        }
        ordinal = unused;
        if (p.staticMaterialCount != s.count || p.staticGlossCount != s.count || p.staticHemiCount != s.count)
            return fail("packet", "static_count");
        if (!pointer(p.staticMaterial, s.count, "packet", "static_null") ||
            !pointer(p.staticGloss, s.count, "packet", "static_null") ||
            !pointer(p.staticHemi, s.count, "packet", "static_null"))
            return false;
        if (!finite(p.staticMaterial, s.count))
            return fail("packet", "static_nonfinite");
        for (uint32_t i = 0; i < s.count; ++i)
        {
            const level_gloss::Binding& g = p.staticGloss[i];
            ordinal = i;
            for (uint32_t image : g.images)
                if (!levelImage(image, false, "gloss"))
                    return false;
            if (!levelImage(g.foliageNormal, false, "gloss") || !levelImage(g.detailImage, false, "gloss") ||
                !levelImage(g.detailCorrection, false, "gloss") || !levelImage(g.heightImage, false, "gloss") ||
                !levelImage(p.staticHemi[i].image, true, "hemi"))
                return false;
            if (static_cast<uint32_t>(p.staticHemi[i].source) > static_cast<uint32_t>(level_hemi::Source::Tree))
                return fail("hemi", "source");
            const float values[] = {g.scale, g.dry, g.wet, g.flatDetailScale, g.parallaxHeight};
            if (!finite(values, std::size(values)) || !finite(g.pom, 4))
                return fail("gloss", "nonfinite");
            if (!level_gloss::validateParallax(g, resident.textureCount))
                return fail("gloss", "binding");
        }
        ordinal = unused;
        if (!weather(p))
            return false;
        return bindings(p.rigid, p.rigidCount, s.rigid, s.rigidCount, "rigid") &&
            bindings(p.skin, p.skinCount, s.skin, s.skinCount, "skin") &&
            bindings(p.hands, p.handCount, s.hands, s.handCount, "hands");
    }

    bool wind(const Wind& w) noexcept
    {
        const float values[] = {w.direction, w.velocity};
        if (!finite(values, 2) || !finite(w.anim, 3) || !finite(w.setup, 4))
            return fail("wind", "nonfinite");
        return levelImage(w.image, true, "wind");
    }

    bool sun(const SunShadows& s) noexcept
    {
        if (s.twoSided > 1u)
            return fail("sun", "two_sided");
        if (!level_shadow::SunSizes::supported(s.nearEdge) || !level_shadow::SunSizes::supported(s.farEdge))
            return fail("sun", "edge");
        if (s.quality > 4u)
            return fail("sun", "quality");
        uint64_t casters = 0;
        for (uint32_t c = 0; c < 3u; ++c)
        {
            if (!finite(s.volume[c], 16) || !finite(s.shadow[c], 16))
                return fail("sun", "matrix_nonfinite");
            if (!graph(s.cascades[c], "sun_caster", casters))
                return false;
        }
        return true;
    }

    bool local(const LocalShadows& l, const vk_game::DeferredPacket& p) noexcept
    {
        if (l.count > level_local::kMaxVolumes)
            return fail("local", "count_limit");
        if (!pointer(l.volumes, l.count, "local", "volumes_null"))
            return false;
        if (l.twoSided > 1u)
            return fail("local", "two_sided");
        if (l.reserved)
            return fail("local", "reserved");
        const level_local::Sizes sizes{l.atlasEdge, l.arrayEdge, l.minimumEdge};
        if (!sizes.valid())
            return fail("local", "sizes");
        uint32_t prefix = 0;
        while (prefix < p.lightCount && p.lights[prefix].shadow == 1u)
            ++prefix;
        for (uint32_t i = prefix; i < p.lightCount; ++i)
        {
            ordinal = i;
            if (p.lights[i].shadow != 0u)
                return fail("local", "shadow_prefix");
        }
        ordinal = unused;
        if (l.count != prefix)
            return fail("local", "volume_count");
        uint64_t casters = 0;
        for (uint32_t i = 0; i < l.count; ++i)
        {
            const LocalVolume& v = l.volumes[i];
            ordinal = i;
            if (v.reserved)
                return fail("local", "reserved");
            if (v.light != i)
                return fail("local", "volume_light");
            if (!sizes.accepts(v.edge))
                return fail("local", "edge");
            if (!finite(v.shadow, 16) || !finite(v.lmap, 16))
                return fail("local", "matrix_nonfinite");
            if (p.lights[i].kind == level_lighting::Kind::Spot)
            {
                if (v.cookie == unused)
                    return fail("local", "cookie_missing");
                if (!frameImage(v.cookie, true, "local"))
                    return false;
            }
            else if (p.lights[i].kind != level_lighting::Kind::OmniFace)
                return fail("local", "light_kind");
            else if (v.cookie != unused)
                return fail("local", "cookie_unexpected");
            if (!graph(v.graph, "local_caster", casters))
                return false;
            if (casters > level_local::kMaxTotalDraws)
                return fail("local", "total_casters");
        }
        return true;
    }

    // A triangle list in world space with finite positions and UVs.
    bool triangles(const level_particles::Vertex* v, uint32_t count, const char* prefix) noexcept
    {
        if (!v || !count || count % 3u || count > level_wallmark::kRuntimeVertices)
            return fail(prefix, "vertex_count");
        for (uint32_t i = 0; i < count; ++i)
            if (!finite(v[i].position, 3) || !finite(v[i].uv, 2))
                return fail(prefix, "vertex_nonfinite");
        return true;
    }

    bool wallmarks(const Wallmarks& w) noexcept
    {
        if (w.runtimeReserved)
            return fail("wallmark", "reserved");
        if (w.runtimeCount > level_wallmark::kMaxRuntimeBatches)
            return fail("wallmark", "runtime_limit");
        if (!pointer(w.runtime, w.runtimeCount, "wallmark", "runtime_null"))
            return false;
        for (uint32_t i = 0; i < w.runtimeCount; ++i)
        {
            const WallmarkBatch& b = w.runtime[i];
            ordinal = i;
            if (b.mode != 2u && b.mode != 4u)
                return fail("wallmark", "runtime_mode");
            if (b.cull != 1u && b.cull != 2u)
                return fail("wallmark", "runtime_cull");
            if (!finite(b.blood, 2) || b.blood[0] < 0.f || b.blood[1] < 0.f ||
                (b.mode != 4u && (b.blood[0] != 0.f || b.blood[1] != 0.f)))
                return fail("wallmark", "runtime_blood");
            if (!triangles(b.vertices, b.vertexCount, "wallmark") || !frameImage(b.image, true, "wallmark"))
                return false;
        }
        ordinal = unused;
        if (w.reserved)
            return fail("wallmark", "reserved");
        if (w.count > level_wallmark::kMaxDraws)
            return fail("wallmark", "count_limit");
        if (!pointer(w.draws, w.count, "wallmark", "null"))
            return false;
        if (!finite(w.eye, 3) || !finite(w.direction, 3) || !finite(w.viewProjection, 16))
            return fail("wallmark", "matrix_nonfinite");
        for (uint32_t i = 0; i < w.count; ++i)
        {
            ordinal = i;
            if (!dense(w.draws[i].ordinal, i, "wallmark"))
                return false;
            if (w.draws[i].mode < 1u || w.draws[i].mode > 3u) // alpha, multiply, opaque with depth write
                return fail("wallmark", "mode");
            if (!level(w.draws[i], Use::Wallmark, "wallmark"))
                return false;
        }
        return true;
    }

    bool meadow(const Meadow& m) noexcept
    {
        if (m.reserved != 0.f)
            return fail("meadow", "reserved");
        if (m.grassCount > level_meadow::kMaxBatches || m.lodCount > level_meadow::kMaxLods)
            return fail("meadow", "count_limit");
        if (!pointer(m.grass, m.grassCount, "meadow", "grass_null") ||
            !pointer(m.lods, m.lodCount, "meadow", "lods_null"))
            return false;
        const float values[] = {m.alphaRef, m.gloss, m.align};
        if (!finite(values, 3) || !finite(m.params, 4) || !finite(m.setup, 4) || !finite(&m.benders[0][0], 128))
            return fail("meadow", "nonfinite");
        uint64_t instances = 0, quads = 0;
        for (uint32_t i = 0; i < m.grassCount; ++i)
        {
            const GrassBatch& b = m.grass[i];
            ordinal = i;
            if (!b.instances || b.count == 0 || b.count > level_meadow::kMaxBatchInstances)
                return fail("meadow", "batch");
            instances += b.count;
            if (instances > level_meadow::kMaxTotalInstances)
                return fail("meadow", "instance_limit");
            if (b.object >= level_meadow::kMaxObjects)
                return fail("meadow", "object");
            if (b.mesh >= frame.meshCount)
                return fail("meadow", "mesh_index");
            if (frame.meshes[b.mesh].kind != static_cast<uint32_t>(MeshKind::Grass))
                return fail("meadow", "mesh_kind");
            if (!frameImage(b.image, true, "meadow"))
                return false;
            if (!finite(b.instances, std::size_t{b.count} * 20u))
                return fail("meadow", "instance_nonfinite");
        }
        for (uint32_t i = 0; i < m.lodCount; ++i)
        {
            const LodGroup& g = m.lods[i];
            ordinal = i;
            if (g.reserved)
                return fail("meadow", "reserved");
            if (!g.vertices || g.count == 0 || g.count % 4u || g.count / 4u > level_meadow::kMaxLodQuads)
                return fail("meadow", "lod_quads");
            quads += g.count / 4u;
            if (quads > level_meadow::kMaxTotalQuads)
                return fail("meadow", "quad_limit");
            if (!frameImage(g.baseImage, true, "meadow") || !frameImage(g.hemiImage, true, "meadow"))
                return false;
        }
        return true;
    }

    bool equipment(const Equipment& e) noexcept
    {
        if (e.reserved)
            return fail("equipment", "reserved");
        if (!skinned(e.draws, e.count, "equipment") || !pointer(e.bindings, e.count, "equipment", "bindings_null"))
            return false;
        for (uint32_t i = 0; i < e.count; ++i)
        {
            ordinal = i;
            if (!level_equipment::supports(static_cast<level_model_surface::Mode>(e.bindings[i].mode), true))
                return fail("equipment", "binding_mode");
            const auto mode = static_cast<level_model_surface::Mode>(e.bindings[i].mode);
            // words[11]: 1 to 4 bones, HUD materials one or two.
            if (e.draws[i].words[11] < 1u || e.draws[i].words[11] > 4u)
                return fail("equipment", "influences");
            if ((mode == level_model_surface::Mode::Hud || mode == level_model_surface::Mode::HudFlat ||
                    mode == level_model_surface::Mode::Aref) &&
                e.draws[i].words[11] > 2u)
                return fail("equipment", "influences");
            if (!binding(e.bindings[i], "equipment"))
                return false;
            if (e.bindings[i].geometryVertexCount != e.draws[i].vertexCount)
                return fail("equipment", "binding_geometry_rows");
        }
        return true;
    }

    bool emissive(const Emissive& e, const float* handsProjection = nullptr) noexcept
    {
        if (e.reserved)
            return fail("emissive", "reserved");
        if (e.hudCount > e.count)
            return fail("emissive", "hud_count");
        if (e.hudCount && (!handsProjection || !finite(handsProjection, 16)))
            return fail("emissive", "hud_projection");
        if (e.count > level_emissive::kMaxDraws)
            return fail("emissive", "count_limit");
        if (!pointer(e.draws, e.count, "emissive", "null"))
            return false;
        if (!std::isfinite(e.affects))
            return fail("emissive", "nonfinite");
        for (uint32_t i = 0; i < e.count; ++i)
        {
            const EmissiveDraw& d = e.draws[i];
            ordinal = i;
            if (!dense(d.model.ordinal, i, "emissive"))
                return false;
            const auto mode = static_cast<level_emissive::Mode>(d.mode);
            const bool flat = level_emissive::flat(mode);
            if (mode != level_emissive::Mode::Lamp && mode != level_emissive::Mode::Emissive && !flat)
                return fail("emissive", "mode");
            if (!model(d.model, "emissive"))
                return false;
            // The emissive pipelines take up to two bones; model() has checked the mesh index.
            if (frame.meshes[d.model.mesh].influences > 2u)
                return fail("emissive", "influences");
            if (flat ? d.image != unused : !frameImage(d.image, true, "emissive"))
                return flat ? fail("emissive", "flat_image") : false;
            if (i >= e.count - e.hudCount && !projects(d.model, handsProjection))
                return fail("emissive", "hud_wvp");
        }
        return true;
    }

    bool forward(const Forward& f) noexcept
    {
        if (f.reserved != 0.f)
            return fail("forward", "reserved");
        if (f.count > level_forward::kMaxDraws)
            return fail("forward", "count_limit");
        if (!pointer(f.draws, f.count, "forward", "null"))
            return false;
        if (f.heightFog > 1u || f.underground > 1u)
            return fail("forward", "flag");
        if (!std::isfinite(f.skyRotation) || !finite(f.ambient, 3) || !finite(f.hemi, 3) || !finite(f.sunDirection, 3))
            return fail("forward", "nonfinite");
        for (uint32_t i = 0; i < f.count; ++i)
        {
            const ForwardDraw& d = f.draws[i];
            ordinal = i;
            if (!dense(d.level.ordinal, i, "forward"))
                return false;
            if (d.level.mode < static_cast<uint32_t>(level_forward::Kind::Vertex) ||
                d.level.mode > static_cast<uint32_t>(level_forward::Kind::SelfLight))
                return fail("forward", "mode");
            if (!level(d.level, Use::Forward, "forward"))
                return false;
            const bool water = d.level.mode == static_cast<uint32_t>(level_forward::Kind::Water);
            for (uint32_t image : d.water)
                if (water ? !frameImage(image, true, "forward") : image != unused && !fail("forward", "water_unexpected"))
                    return false;
        }
        return true;
    }

    bool transparent(const TransparentDraw& d, const float* handsProjection) noexcept
    {
        using Family = level_transparent::Family;
        if ((d.state & 0xffu) < 1u || (d.state & 0xffu) > 3u || (d.state >> 10))
            return fail("transparent", "state");
        if (d.state & kHudState)
        {
            if (d.family == static_cast<uint32_t>(Family::Lightmap))
                return fail("transparent", "hud_lightmap");
            if (!handsProjection || !finite(handsProjection, 16))
                return fail("transparent", "hud_projection");
        }
        const float values[] = {d.hemi, d.sun, d.lod};
        if (!finite(values, 3))
            return fail("transparent", "nonfinite");
        const auto family = static_cast<Family>(d.family);
        if (family == Family::Lightmap)
        {
            if (!zero(d.model))
                return fail("transparent", "lightmap_model");
            if (d.normals != unused || d.image != unused || d.cube != unused)
                return fail("transparent", "lightmap_resources");
            if (d.level.mode != 0u)
                return fail("transparent", "mode");
            return level(d.level, Use::Lightmap, "transparent") && levelImage(d.hemiImage, true, "transparent") &&
                levelImage(d.lightImage, true, "transparent");
        }
        if (d.family < static_cast<uint32_t>(Family::Planes) || d.family > static_cast<uint32_t>(Family::Glass))
            return fail("transparent", "family");
        if (!zero(d.level))
            return fail("transparent", "level_unexpected");
        if (d.hemiImage != unused || d.lightImage != unused)
            return fail("transparent", "level_image_index");
        if (!model(d.model, "transparent") || !frameImage(d.image, true, "transparent"))
            return false;
        if (d.normals >= frame.meshCount)
            return fail("transparent", "mesh_index");
        const Mesh& normals = frame.meshes[d.normals];
        if (normals.kind != static_cast<uint32_t>(MeshKind::Normals) ||
            normals.vertexCount != frame.meshes[d.model.mesh].vertexCount)
            return fail("transparent", "normals_mismatch");
        if ((d.state & kHudState) && !projects(d.model, handsProjection))
            return fail("transparent", "hud_wvp");
        if (family == Family::Environment)
            return d.cube < frame.cubeCount || fail("transparent", "cube_image_index");
        return d.cube == unused || fail("transparent", "cube_image_index");
    }

    bool blended(const Blended& b, const float* handsProjection = nullptr) noexcept
    {
        constexpr uint32_t kTransparent = 2u * level_transparent::kMaxDraws;
        constexpr uint32_t kParticles = 4096u; // level_particles::validate
        if (b.reserved)
            return fail("blended", "reserved");
        if (b.transparentCount > kTransparent || b.particleCount > kParticles)
            return fail("blended", "count_limit");
        if (!pointer(b.transparent, b.transparentCount, "blended", "transparent_null") ||
            !pointer(b.particles, b.particleCount, "blended", "particles_null"))
            return false;
        if (!std::isfinite(b.affects) || !finite(b.fogPlane, 4))
            return fail("blended", "nonfinite");
        std::bitset<kTransparent> usedTransparent;
        std::bitset<kParticles> usedParticles;
        uint64_t quads = 0;
        bool hud = false;
        const PassList* lists[3] = {&b.additive, &b.sorted, &b.distort};
        const char* names[3] = {"additive", "sorted", "distort"};
        const level_particles::Phase phases[3] = {level_particles::Phase::Additive, level_particles::Phase::Sorted,
            level_particles::Phase::Distortion};
        for (uint32_t l = 0; l < 3u; ++l)
        {
            const PassList& list = *lists[l];
            const char* name = names[l];
            ordinal = unused;
            if (!pointer(list.items, list.count, name, "items_null"))
                return false;
            if (list.count > level_transparent::kMaxDraws + kParticles)
                return fail(name, "count_limit");
            uint32_t meshes = 0;
            bool hudSeen = false; // sorted: nothing of the world follows the HUD
            for (uint32_t i = 0; i < list.count; ++i)
            {
                const PassItem& item = list.items[i];
                ordinal = item.ordinal;
                if (i && item.ordinal <= list.items[i - 1].ordinal)
                    return fail(name, item.ordinal == list.items[i - 1].ordinal ? "ordinal_duplicate"
                                                                               : "ordinal_reversed");
                if (item.kind == static_cast<uint32_t>(ItemKind::Transparent) && l != 0u)
                {
                    if (item.index >= b.transparentCount)
                        return fail(name, "item_index");
                    if (usedTransparent.test(item.index))
                        return fail(name, "entry_reused");
                    usedTransparent.set(item.index);
                    if (++meshes > level_transparent::kMaxDraws)
                        return fail(name, "count_limit");
                    const TransparentDraw& d = b.transparent[item.index];
                    const bool glass = d.family == static_cast<uint32_t>(level_transparent::Family::Glass);
                    if (glass != (l == 2u))
                        return fail(name, "family");
                    if (!transparent(d, handsProjection))
                        return false;
                    const bool hudMesh = (d.state & kHudState) != 0u;
                    if (hudMesh && l != 1u)
                        return fail(name, "hud_list");
                    if (l == 1u && hudSeen && !hudMesh)
                        return fail(name, "hud_order");
                    hudSeen |= hudMesh;
                    const uint32_t entry = d.family == static_cast<uint32_t>(level_transparent::Family::Lightmap)
                        ? d.level.ordinal : d.model.ordinal;
                    if (entry != item.ordinal)
                        return fail(name, "entry_ordinal");
                }
                else if (item.kind == static_cast<uint32_t>(ItemKind::Particle))
                {
                    if (item.index >= b.particleCount)
                        return fail(name, "item_index");
                    if (usedParticles.test(item.index))
                        return fail(name, "entry_reused");
                    usedParticles.set(item.index);
                    const ParticleDraw& d = b.particles[item.index];
                    if ((d.state & 3u) == 0u || (d.state >> 4))
                        return fail("particle", "state");
                    hud |= (d.state & 8u) != 0u;
                    if (l == 1u && hudSeen && !(d.state & 8u))
                        return fail(name, "hud_order");
                    hudSeen |= (d.state & 8u) != 0u;
                    if (d.ordinal != item.ordinal)
                        return fail(name, "entry_ordinal");
                    if (d.phase != static_cast<uint32_t>(phases[l]))
                        return fail("particle", "phase");
                    const bool alpha = d.blend == static_cast<uint32_t>(level_particles::Blend::Alpha);
                    const bool additive = d.blend == static_cast<uint32_t>(level_particles::Blend::Add) ||
                        d.blend == static_cast<uint32_t>(level_particles::Blend::AlphaAdd);
                    if (l == 0u ? !additive : !alpha)
                        return fail("particle", "blend");
                    if (!d.vertices || d.vertexCount == 0 || d.vertexCount % 4u || d.vertexCount > 65536u)
                        return fail("particle", "vertex_count");
                    quads += d.vertexCount / 4u;
                    if (quads > 65536u)
                        return fail("particle", "quad_limit");
                    if (!frameImage(d.image, true, "particle"))
                        return false;
                }
                else
                    return fail(name, "item_kind");
            }
            ordinal = unused;
            const uint64_t expected = list.count ? list.items[list.count - 1].ordinal + uint64_t{1} - list.count : 0u;
            if (list.skipped != expected)
                return fail(name, "skipped");
        }
        if (usedTransparent.count() != b.transparentCount || usedParticles.count() != b.particleCount)
            return fail("blended", "unused_entry");
        ordinal = unused;
        if (hud != (b.hudViewProjection != nullptr) || (hud && !finite(b.hudViewProjection, 16)))
            return fail("blended", "hud_matrix");
        return true;
    }

    bool display(const Display& d) noexcept
    {
        const auto in = [](float value, float low, float high) { return value >= low && value <= high; };
        const float scalars[] = {d.exposure, d.gamma, d.saturation, d.flareBlend};
        if (!finite(d.middleGray, 4) || !finite(d.bloom, 4) || !finite(d.blur, 4) || !finite(scalars, 4) ||
            !finite(d.grading, 3) || !finite(d.sunDirection, 3) || !finite(d.sunColor, 3) ||
            !finite(d.final.brightness, 3) || !finite(d.final.base0, 4) || !finite(d.final.base1, 4) ||
            !finite(d.final.noise, 4))
            return fail("display", "nonfinite");
        if (d.reserved)
            return fail("display", "reserved");
        if (d.flags & ~3u)
            return fail("display", "flags");
        if (!in(d.exposure, 0.5f, 1.5f) || !in(d.gamma, 0.5f, 1.5f) || !in(d.saturation, 0.5f, 1.5f))
            return fail("display", "exposure_range");
        for (float value : d.grading)
            if (!in(value, 0.f, 1.f))
                return fail("display", "grading_range");
        // With bloom presets the values come from the weather, and the frame does
        // not say which source was used: only the sign is checked.
        for (float value : d.bloom)
            if (value < 0.f)
                return fail("display", "bloom_range");
        if (d.bloom[2] != 0.f) // no shader reads it
            return fail("display", "bloom_range");
        // ssfx_bloom_2's console range.
        if (!in(d.blur[0], 1.f, 5.f) || !in(d.blur[1], 0.f, 10.f) || !in(d.blur[2], 0.f, 10.f) ||
            !in(d.blur[3], 0.f, 10.f))
            return fail("display", "blur_range");
        if (!(d.middleGray[0] > 0.f) || d.middleGray[1] < 0.f || !(d.middleGray[2] > 0.f) || d.middleGray[3] < 0.f)
            return fail("display", "middle_gray");
        const float length = std::sqrt(d.sunDirection[0] * d.sunDirection[0] +
            d.sunDirection[1] * d.sunDirection[1] + d.sunDirection[2] * d.sunDirection[2]);
        if (!(std::fabs(length - 1.f) <= 1e-3f))
            return fail("display", "sun_direction");
        if (d.shafts)
        {
            const float values[] = {d.shafts->intensity, d.shafts->length, d.shafts->radius};
            if (!finite(values, 3))
                return fail("display", "nonfinite");
            if (!(d.shafts->intensity > 0.f))
                return fail("display", "shafts_intensity");
        }
        const FlareQuad* const quads[2] = {d.flare, d.sunDisc};
        for (uint32_t which = 0; which < 2u; ++which)
        {
            // By slot, not by pointer: both may name one quad.
            const FlareQuad* quad = quads[which];
            if (!quad)
                continue;
            if (!finite(&quad->corners[0][0], 16) || !finite(quad->color, 4))
                return fail("display", "nonfinite");
            if (quad->blend > which)
                return fail("display", "blend");
            if (!frameImage(quad->image, true, "display"))
                return false;
        }
        if (d.tracers && (!triangles(d.tracers->vertices, d.tracers->vertexCount, "tracer") ||
                             !frameImage(d.tracers->image, true, "tracer")))
            return false;
        return frameImage(d.final.noiseImage, true, "display") && frameImage(d.blueNoise, true, "display");
    }

    bool view(const View& v) noexcept
    {
        if (v.kind != static_cast<uint32_t>(ViewKind::Main))
            return fail("view", "kind");
        if (v.heightFog > 1u)
            return fail("view", "height_fog");
        if (v.width == 0 || v.height == 0 || v.width > level_view::kMaxRenderWidth ||
            v.height > level_view::kMaxRenderHeight ||
            (resident.width && resident.height && (v.width != resident.width || v.height != resident.height)))
            return fail("view", "extent");
        if (v.sections & ~Section::all)
            return fail("view", "sections");
        const void* pointers[] = {v.wind, v.sun, v.local, v.wallmarks, v.meadow, v.equipment, v.emissive, v.forward,
            v.blended, v.display};
        for (uint32_t i = 0; i < std::size(pointers); ++i)
        {
            section = i;
            const bool armed = (v.sections >> i) & 1u;
            if (armed && !pointers[i])
                return fail("section", "missing");
            if (!armed && pointers[i])
                return fail("section", "unexpected");
        }
        section = unused;
        if (!v.scene)
            return fail("view", "scene_null");
        if (!v.deferred)
            return fail("view", "deferred_null");
        if (!scene(*v.scene) || !packet(*v.deferred, *v.scene))
            return false;
        if (v.staticExtraCount != v.scene->count)
            return fail("static_extra", "count");
        if (!pointer(v.staticExtra, v.staticExtraCount, "static_extra", "null"))
            return false;
        for (uint32_t i = 0; i < v.staticExtraCount; ++i)
        {
            const StaticExtra& e = v.staticExtra[i];
            ordinal = i;
            if (e.reserved)
                return fail("static_extra", "reserved");
            if (!std::isfinite(e.alphaRef) || e.cutout > 1u || e.wind > 3u || (!e.cutout && e.alphaRef != 0.f))
                return fail("static_extra", "value");
        }
        ordinal = unused;

        // Needs. Result::section is the section's bit index here too.
        const auto needs = [&](uint32_t index, const char* prefix, const char* what) {
            section = index;
            return fail(prefix, what);
        };
        if (v.sun && !v.wind)
            return needs(1, "sun", "needs_wind");
        if (v.sun && !v.deferred->sunActive)
            return needs(1, "sun", "inactive");
        if (v.local && !v.wind)
            return needs(2, "local", "needs_wind");
        if (v.meadow && !v.wind)
            return needs(4, "meadow", "needs_wind");
        if (v.equipment && !v.scene->hands)
            return needs(5, "equipment", "needs_hands");
        if (v.blended && !v.forward)
            return needs(8, "blended", "needs_forward");

        const auto in = [&](uint32_t bit) {
            section = bit;
            ordinal = unused;
            return true;
        };
        if (v.wind && in(0) && !wind(*v.wind))
            return false;
        if (v.sun && in(1) && !sun(*v.sun))
            return false;
        if (v.local && in(2) && !local(*v.local, *v.deferred))
            return false;
        if (v.wallmarks && in(3) && !wallmarks(*v.wallmarks))
            return false;
        if (v.meadow && in(4) && !meadow(*v.meadow))
            return false;
        if (v.equipment && in(5) && !equipment(*v.equipment))
            return false;
        if (v.emissive && in(6) && !emissive(*v.emissive, v.scene->handsProjection))
            return false;
        if (v.forward && in(7) && !forward(*v.forward))
            return false;
        if (v.blended && in(8) && !blended(*v.blended, v.scene ? v.scene->handsProjection : nullptr))
            return false;
        if (v.display && in(9) && !display(*v.display))
            return false;
        return true;
    }

    bool ui(const vk_game::FlatFrame& f) noexcept
    {
        namespace limits = level_ui::detail;
        if (f.deviceFrame == 0 || f.deviceFrame != frame.deviceFrame)
            return fail("ui", "device_frame");
        if (f.menu) // a menu has no scene; this frame always has a view
            return fail("ui", "menu");
        if (f.width == 0 || f.height == 0 || f.width > limits::kMaxExtent || f.height > limits::kMaxExtent)
            return fail("ui", "extent");
        if (f.count > limits::kMaxDraws)
            return fail("ui", "count_limit");
        if (!pointer(f.draws, f.count, "ui", "draws_null"))
            return false;
        std::array<const vk_game::FlatImage*, limits::kMaxDraws> images;
        std::size_t used = 0;
        uint64_t vertices = 0;
        for (uint32_t i = 0; i < f.count; ++i)
        {
            const vk_game::FlatDraw& d = f.draws[i];
            ordinal = i;
            if (d.role < static_cast<uint32_t>(level_ui::Role::Artwork) ||
                d.role > static_cast<uint32_t>(level_ui::Role::TintedGlyph))
                return fail("ui", "draw_role");
            const auto role = static_cast<level_ui::Role>(d.role);
            const bool font = role == level_ui::Role::Glyph || role == level_ui::Role::Inverse ||
                role == level_ui::Role::TintedGlyph;
            if (d.shadow && !font)
                return fail("ui", "draw_shadow");
            if (role == level_ui::Role::Reticle)
            {
                if (d.vertexCount == 0 || d.vertexCount % 2u)
                    return fail("ui", "draw_vertex_count");
                if (d.name || d.nameBytes || d.image)
                    return fail("ui", "reticle_resources");
            }
            else
            {
                if (d.vertexCount == 0 || d.vertexCount % (font ? 6u : 3u))
                    return fail("ui", "draw_vertex_count");
                if (!d.name || d.nameBytes == 0 || d.nameBytes > limits::kMaxNameBytes)
                    return fail("ui", "draw_name");
                for (uint32_t c = 0; c < d.nameBytes; ++c)
                    if (d.name[c] == 0 || d.name[c] == '/' || (d.name[c] >= 'A' && d.name[c] <= 'Z'))
                        return fail("ui", "draw_name");
                if (!d.image)
                    return fail("ui", "image_missing");
                images[used++] = d.image;
            }
            if (!d.vertices)
                return fail("ui", "vertices_null");
            vertices += d.vertexCount;
            if (vertices > limits::kMaxVertices)
                return fail("ui", "vertex_limit");
            const int32_t l = d.clip[0], t = d.clip[1], r = d.clip[2], b = d.clip[3];
            if (l < 0 || t < 0 || l > r || t > b || r > static_cast<int32_t>(f.width) ||
                b > static_cast<int32_t>(f.height))
                return fail("ui", "draw_clip");
        }
        ordinal = unused;
        std::sort(images.begin(), images.begin() + used);
        uint64_t payload = 0;
        for (std::size_t i = 0; i < used; ++i)
        {
            if (i && images[i] == images[i - 1])
                continue;
            const vk_game::FlatImage& image = *images[i];
            if (image.width == 0 || image.height == 0 || image.width > limits::kMaxExtent ||
                image.height > limits::kMaxExtent)
                return fail("ui", "image_extent");
            const uint64_t bytes = uint64_t{image.width} * image.height * 4u;
            if (bytes > limits::kMaxImageBytes || image.bytes != bytes || !image.rgba || image.hash == 0)
                return fail("ui", "image_payload");
            payload += bytes;
            if (payload > limits::kMaxFrameImageBytes)
                return fail("ui", "image_total");
        }
        return true;
    }

    bool run() noexcept
    {
        if (frame.version != vk_game::version)
            return fail("frame", "version");
        if (frame.bytes != sizeof(Frame))
            return fail("frame", "bytes");
        if (frame.layout != layout)
            return fail("frame", "layout");
        if (frame.reserved)
            return fail("frame", "reserved");
        if (frame.worldGeneration == 0 || frame.worldGeneration != resident.worldGeneration)
            return fail("frame", "world_generation");
        if (frame.sceneGeneration == 0)
            return fail("frame", "scene_generation_zero");
        if (frame.viewCount != 1u)
            return fail("view", "count");
        if (!frame.views)
            return fail("frame", "views_null");
        if (!pointer(frame.images, frame.imageCount, "frame", "images_null") ||
            !pointer(frame.cubes, frame.cubeCount, "frame", "cubes_null") ||
            !pointer(frame.meshes, frame.meshCount, "frame", "meshes_null"))
            return false;
        if (frame.imageCount > level_model_surface::maxImages || frame.cubeCount > level_reflection::maxCubes ||
            frame.meshCount > level_model_surface::maxGeometries)
            return fail("frame", "table_limit");
        uint64_t texels = 0, geometry = 0;
        for (uint32_t i = 0; i < frame.imageCount; ++i)
            if (ordinal = i, !imageRecord(frame.images[i], false, texels))
                return false;
        for (uint32_t i = 0; i < frame.cubeCount; ++i)
            if (ordinal = i, !imageRecord(frame.cubes[i], true, texels))
                return false;
        for (uint32_t i = 0; i < frame.meshCount; ++i)
            if (ordinal = i, !mesh(frame.meshes[i], geometry))
                return false;
        ordinal = unused;
        if (frame.ui && !ui(*frame.ui))
            return false;
        viewIndex = 0;
        return view(frame.views[0]);
    }
};
} // namespace detail

// False before anything is read when the result has the wrong size. On success
// status stays 0 and the token is empty.
inline bool validate(const Frame& frame, const Resident& resident, Result& result) noexcept
{
    if (result.bytes != sizeof(Result))
        return false;
    result = Result{sizeof(Result), 0, unused, unused, unused, 0, {}};
    detail::Checker checker{frame, resident, result};
    return checker.run();
}

// ---------------------------------------------------------------------------
// Engine side.

// Portable catalog data the source validators need.
struct Catalogs
{
    const level_catalog::Catalog& level;
    const level_texture::Catalog& textures;
};

struct Input;
bool checkSources(const Input& input, std::string& error);

struct Input
{
    const level_view::View& view;
    const std::vector<level_hemi::Binding>& staticHemi; // vk_deferred::resolveHemi
    const std::vector<StaticExtra>& staticExtra;        // one per scene draw, resolved by the collector
    const vk_game::FlatScene& scene;
    Catalogs catalogs;
    uint32_t sections = 0;                              // armed Section bits
    uint32_t worldGeneration = 0, textureCount = 0, deviceFrame = 0;
    const vk_game::FlatFrame* ui = nullptr;
    // The level_* validators and catalog checks. Replaced only by tests of
    // the packer itself on synthetic views.
    bool (*check)(const Input&, std::string&) = &checkSources;
    uint32_t timeMs = 0; // Device.dwTimeContinual, for .seq textures
};

// The existing level_* validators over every active source stream. Lighting,
// weather, direct light and model surfaces are validated by PacketStorage.
inline bool checkSources(const Input& input, std::string& error)
{
    const level_view::View& v = input.view;
    const level_catalog::Catalog& cat = input.catalogs.level;
    const level_texture::Catalog& textures = input.catalogs.textures;
    const auto fail = [&](const char* token) {
        error = token;
        return false;
    };
    if (v.shadows.active && !level_shadow::validatePublished(v.shadows, cat, input.textureCount))
        return fail("source_shadows_invalid");
    if (v.receiver.active && !level_receiver::validate(v.receiver))
        return fail("source_receiver_invalid");
    if (v.local.active && !level_local::validate(v.local, v.lighting, cat, input.textureCount, false))
        return fail("source_local_invalid");
    if (v.wallmarks.active && !level_wallmark::validate(v.wallmarks, cat, textures))
        return fail("source_wallmarks_invalid");
    if (v.meadow.active && !level_meadow::validate(v.meadow, false))
        return fail("source_meadow_invalid");
    if (v.equipment.active && !level_equipment::validate(v, true))
        return fail("source_equipment_invalid");
    if (v.emissive.active && !level_emissive::validate(v.emissive, v.viewProjection, false, v.handsProjection, true))
        return fail("source_emissive_invalid");
    if (v.forward.active && !level_forward::validateMaterials(v.forward, cat, textures, false))
        return fail("source_forward_invalid");
    if (v.transparent.active && !level_transparent::validate(v.transparent, v.viewProjection, cat, textures, false, v.handsProjection))
        return fail("source_transparent_invalid");
    if (v.particles.active && !level_particles::validate(v.particles, false))
        return fail("source_particles_invalid");
    if (v.rigid.active && !level_rigid::validate(v.rigid))
        return fail("source_rigid_invalid");
    if (v.skin.active && !level_skin::validate(v.skin))
        return fail("source_skin_invalid");
    if (v.hands.active && !level_skin::validate(v.hands))
        return fail("source_hands_invalid");
    return true;
}

// Owns the item lists and converted records of one frame. Borrows vertices,
// indices, instances, palettes, texels and the scene from the source.
class Storage
{
public:
    Storage() = default;
    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;
    Storage(Storage&&) = delete;
    Storage& operator=(Storage&&) = delete;

    const Frame* pack(const Input& input, std::string& error);
    // Keeps allocated capacity.
    void reset();

private:
    struct Graph
    {
        std::vector<LevelDraw> statics;
        std::vector<TreeDraw> trees;
        std::vector<ModelDraw> models;
        std::vector<PassItem> items;
        void clear() { statics.clear(), trees.clear(), models.clear(), items.clear(); }
    };
    static constexpr uint32_t kGraphs = 3u + level_local::kMaxVolumes;

    template <class Image> uint32_t image(const std::shared_ptr<const Image>& source)
    {
        return m_packet.modelImage(source);
    }
    uint32_t cube(const std::shared_ptr<const level_reflection::Cube>& source);
    uint32_t mesh(const void* key, const Mesh& record);
    uint32_t mesh(const std::shared_ptr<const level_shadow_model::Mesh>& source);
    uint32_t mesh(const std::shared_ptr<const level_transparent::Normals>& source);
    uint32_t mesh(const std::shared_ptr<const level_meadow::Mesh>& source);
    ModelDraw model(const level_shadow_model::Draw& source);
    void graph(const level_shadow::Cascade& source, Graph& store, CasterGraph& out);

    vk_deferred::PacketStorage m_packet;
    Frame m_frame{};
    View m_view{};
    std::array<Graph, kGraphs> m_graphs;
    std::vector<Mesh> m_meshes;
    std::vector<vk_game::DeferredModelImage> m_cubes;
    std::unordered_map<const void*, uint32_t> m_meshIds, m_cubeIds;
    Wind m_wind{};
    SunShadows m_sun{};
    LocalShadows m_local{};
    std::vector<LocalVolume> m_volumes;
    Wallmarks m_wallmarks{};
    std::vector<LevelDraw> m_wallmarkDraws;
    std::vector<WallmarkBatch> m_wallmarkBatches;
    TracerBatch m_tracers{};
    Meadow m_meadow{};
    std::vector<GrassBatch> m_grass;
    std::vector<LodGroup> m_lods;
    Equipment m_equipment{};
    std::vector<vk_game::SkinDraw> m_equipmentDraws;
    std::vector<vk_game::DeferredModelBinding> m_equipmentBindings;
    Emissive m_emissive{};
    std::vector<EmissiveDraw> m_emissiveDraws;
    Forward m_forward{};
    std::vector<ForwardDraw> m_forwardDraws;
    Blended m_blended{};
    std::array<float, 16> m_hudViewProjection{};
    Display m_display{};
    SunShafts m_shafts{};
    FlareQuad m_flare{};
    FlareQuad m_sunDisc{};
    std::vector<TransparentDraw> m_transparent;
    std::vector<ParticleDraw> m_particles;
    std::vector<PassItem> m_additive, m_sorted, m_distort;
    std::vector<StaticExtra> m_staticExtra;
};

inline void Storage::reset()
{
    m_packet.reset();
    m_frame = {};
    m_view = {};
    for (Graph& g : m_graphs)
        g.clear();
    m_meshes.clear(), m_cubes.clear(), m_meshIds.clear(), m_cubeIds.clear();
    m_wind = {}, m_sun = {}, m_local = {}, m_wallmarks = {}, m_meadow = {}, m_equipment = {}, m_emissive = {};
    m_forward = {}, m_blended = {}, m_display = {}, m_shafts = {}, m_flare = {}, m_sunDisc = {};
    m_volumes.clear(), m_wallmarkDraws.clear(), m_grass.clear(), m_lods.clear();
    m_wallmarkBatches.clear(), m_tracers = {};
    m_equipmentDraws.clear(), m_equipmentBindings.clear(), m_emissiveDraws.clear(), m_forwardDraws.clear();
    m_transparent.clear(), m_particles.clear(), m_additive.clear(), m_sorted.clear(), m_distort.clear();
    m_staticExtra.clear();
}

inline uint32_t Storage::cube(const std::shared_ptr<const level_reflection::Cube>& source)
{
    if (!source)
        return unused;
    const auto [found, added] = m_cubeIds.try_emplace(source.get(), static_cast<uint32_t>(m_cubes.size()));
    if (added)
        m_cubes.push_back({source->name.c_str(), static_cast<uint32_t>(source->name.size()), source->edge,
            source->edge, source->levels, static_cast<uint32_t>(source->format), source->hash, source->bytes.data(),
            static_cast<uint32_t>(source->bytes.size())});
    return found->second;
}
inline uint32_t Storage::mesh(const void* key, const Mesh& record)
{
    const auto [found, added] = m_meshIds.try_emplace(key, static_cast<uint32_t>(m_meshes.size()));
    if (added)
        m_meshes.push_back(record);
    return found->second;
}
inline uint32_t Storage::mesh(const std::shared_ptr<const level_shadow_model::Mesh>& s)
{
    if (!s)
        return unused;
    return mesh(s.get(), {s->hash, s->vb.data(), s->ib.data(), static_cast<uint32_t>(MeshKind::ShadowModel), 44u,
        static_cast<uint32_t>(s->vb.size()), static_cast<uint32_t>(s->ib.size()), s->influences, s->maxJoint});
}
inline uint32_t Storage::mesh(const std::shared_ptr<const level_transparent::Normals>& s)
{
    if (!s)
        return unused;
    return mesh(s.get(), {s->hash, s->rows.data(), nullptr, static_cast<uint32_t>(MeshKind::Normals), 12u,
        static_cast<uint32_t>(s->rows.size()), 0, 0, 0});
}
inline uint32_t Storage::mesh(const std::shared_ptr<const level_meadow::Mesh>& s)
{
    if (!s)
        return unused;
    return mesh(s.get(), {s->hash, s->vertices.data(), s->indices.data(), static_cast<uint32_t>(MeshKind::Grass), 24u,
        static_cast<uint32_t>(s->vertices.size()), static_cast<uint32_t>(s->indices.size()), 0, 0});
}

inline ModelDraw Storage::model(const level_shadow_model::Draw& s)
{
    ModelDraw d{};
    std::memcpy(d.objectWorld, s.objectWorld, sizeof d.objectWorld);
    std::memcpy(d.world, s.world, sizeof d.world);
    std::memcpy(d.wvp, s.wvp, sizeof d.wvp);
    d.model = s.model;
    d.palette = s.palette.empty() ? nullptr : s.palette.front().rows;
    d.ordinal = s.ordinal, d.type = s.type, d.object = s.object, d.child = s.child;
    d.mesh = mesh(s.mesh);
    d.firstIndex = s.first, d.indexCount = s.count, d.vertexCount = s.vertices;
    d.boneCount = static_cast<uint32_t>(s.palette.size());
    d.image = image(s.alpha);
    d.lod = s.lod, d.alphaRef = s.alphaRef;
    return d;
}

namespace detail
{
inline LevelDraw levelDraw(const level_shadow::Static& s) noexcept
{
    return {s.ordinal, s.visual, s.material, s.alternate ? 1u : 0u, s.vb, s.ib, s.stride, s.baseVertex, s.vertexCount,
        s.firstIndex, s.indexCount, s.lod, s.uvOffset, s.image, s.alphaRef, static_cast<uint32_t>(s.mode)};
}
inline LevelDraw levelDraw(const level_wallmark::Draw& s, uint32_t mode) noexcept
{
    return {s.ordinal, s.visual, s.material, 0u, s.vb, s.ib, s.stride, s.baseVertex, s.vertexCount, s.firstIndex,
        s.indexCount, s.lod, s.uvOffset, s.image, 0.f, mode};
}
// Missing ordinals below the last one.
inline PassList list(const std::vector<PassItem>& items) noexcept
{
    const uint64_t end = items.empty() ? 0u : items.back().ordinal + uint64_t{1};
    return {items.data(), static_cast<uint32_t>(items.size()),
        static_cast<uint32_t>(end > items.size() ? end - items.size() : 0u)};
}
inline void merge(std::vector<PassItem>& out, const std::vector<PassItem>& a, const std::vector<PassItem>& b)
{
    out.reserve(a.size() + b.size());
    std::merge(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(out),
        [](const PassItem& x, const PassItem& y) { return x.ordinal < y.ordinal; });
}
} // namespace detail

inline void Storage::graph(const level_shadow::Cascade& source, Graph& store, CasterGraph& out)
{
    std::memcpy(out.transform, source.transform, sizeof out.transform);
    for (const level_shadow::Static& s : source.statics)
        store.statics.push_back(detail::levelDraw(s));
    uint32_t instances = 0;
    for (const level_shadow::Tree& t : source.trees)
    {
        store.trees.push_back({detail::levelDraw(t.draw), t.instances.empty() ? nullptr : t.instances.front().data,
            static_cast<uint32_t>(t.instances.size()), static_cast<uint32_t>(t.kind)});
        instances += static_cast<uint32_t>(t.instances.size());
    }
    for (const level_shadow_model::Draw& m : source.models)
        store.models.push_back(model(m));
    // Level and tree casters interleave by ordinal, models follow.
    std::vector<PassItem> statics, trees;
    for (uint32_t i = 0; i < store.statics.size(); ++i)
        statics.push_back({store.statics[i].ordinal, static_cast<uint32_t>(ItemKind::Level), i});
    for (uint32_t i = 0; i < store.trees.size(); ++i)
        trees.push_back({store.trees[i].level.ordinal, static_cast<uint32_t>(ItemKind::Tree), i});
    detail::merge(store.items, statics, trees);
    for (uint32_t i = 0; i < store.models.size(); ++i)
        store.items.push_back({store.models[i].ordinal, static_cast<uint32_t>(ItemKind::Model), i});
    out.order = {store.items.data(), static_cast<uint32_t>(store.items.size()), 0};
    out.statics = store.statics.data();
    out.trees = store.trees.data();
    out.models = store.models.data();
    out.staticCount = static_cast<uint32_t>(store.statics.size());
    out.treeCount = static_cast<uint32_t>(store.trees.size());
    out.modelCount = static_cast<uint32_t>(store.models.size());
    out.treeInstances = instances;
}

inline const Frame* Storage::pack(const Input& input, std::string& error)
{
    reset();
    m_packet.setTime(input.timeMs);
    error.clear();
    const level_view::View& v = input.view;
    const vk_game::FlatScene& scene = input.scene;
    const auto fail = [&](const char* token) -> const Frame* {
        error = token;
        reset();
        return nullptr;
    };
    if (v.pip)
        return fail("view_pip");
    // ABI 14 values come from the source only: an unset one refuses the frame by name.
    if (!v.heightFog)
        return fail("height_fog_unset");

    const uint32_t generation = scene.generation;
    if (generation == 0 || input.worldGeneration == 0)
        return fail("generation_zero");
    const auto same = [&](bool active, uint32_t value) { return !active || value == generation; };
#define STREAM(name) \
    if (!same(v.name.active, v.name.generation)) \
        return fail("generation_mismatch_" #name);
    STREAM(lighting)
    STREAM(weather)
    STREAM(rigid)
    STREAM(skin)
    STREAM(hands)
    STREAM(shadows)
    STREAM(receiver)
    STREAM(local)
    STREAM(wallmarks)
    STREAM(meadow)
    STREAM(equipment)
    STREAM(emissive)
    STREAM(forward)
    STREAM(transparent)
    STREAM(particles)
#undef STREAM
    if (input.staticExtra.size() != scene.count)
        return fail("static_extra_count");
    if (v.transparent.active != v.particles.active)
        return fail("blended_partial");
    if (v.local.volumes.size() > level_local::kMaxVolumes)
        return fail("local_volume_limit");
    if (!input.check(input, error))
    {
        const std::string token = error;
        return fail(token.c_str());
    }
    if (!m_packet.pack(v.lighting, v.staticMaterial, v.staticGloss, input.staticHemi, v.weather, v.direct,
            v.modelSurface, scene, input.textureCount, error))
    {
        const std::string token = error;
        return fail(token.c_str());
    }

    if (v.shadows.active)
    {
        const level_shadow::Wind& w = v.shadows.wind;
        m_wind.image = w.image, m_wind.direction = w.direction, m_wind.velocity = w.velocity;
        std::memcpy(m_wind.anim, w.anim, sizeof m_wind.anim);
        std::memcpy(m_wind.setup, w.setup, sizeof m_wind.setup);
        m_view.wind = &m_wind;
    }
    if (v.shadows.active && v.receiver.active && v.lighting.sunActive)
    {
        for (uint32_t c = 0; c < 3u; ++c)
            graph(v.shadows.cascades[c], m_graphs[c], m_sun.cascades[c]);
        std::memcpy(m_sun.volume, v.receiver.volume, sizeof m_sun.volume);
        std::memcpy(m_sun.shadow, v.receiver.shadow, sizeof m_sun.shadow);
        m_sun.nearEdge = v.shadows.sizes.nearEdge, m_sun.farEdge = v.shadows.sizes.farEdge;
        m_sun.quality = v.receiver.quality;
        if (!v.shadows.twoSided)
            return fail("sun_two_sided_unset");
        m_sun.twoSided = *v.shadows.twoSided ? 1u : 0u;
        m_view.sun = &m_sun;
    }
    if (v.local.active)
    {
        const level_local::Stream& local = v.local;
        if (!local.twoSided)
            return fail("local_two_sided_unset");
        for (uint32_t i = 0; i < local.volumes.size(); ++i)
        {
            const level_local::Volume& s = local.volumes[i];
            LocalVolume out{};
            graph(s.graph, m_graphs[3u + i], out.graph);
            std::memcpy(out.shadow, s.shadow, sizeof out.shadow);
            std::memcpy(out.lmap, s.lmap, sizeof out.lmap);
            out.light = s.ordinal, out.edge = s.edge;
            const bool spot = s.ordinal < v.lighting.lights.size() &&
                v.lighting.lights[s.ordinal].kind == level_lighting::Kind::Spot;
            const bool second = level_local::secondCookie(local.cookie2Mask, s.ordinal);
            out.cookie = spot ? image(second ? local.cookie2 : local.cookie) : unused;
            m_volumes.push_back(out);
        }
        m_local = {m_volumes.data(), static_cast<uint32_t>(m_volumes.size()), local.sizes.atlas, local.sizes.array,
            local.sizes.minimum, *local.twoSided ? 1u : 0u, 0u};
        m_view.local = &m_local;
    }
    if (v.wallmarks.active || !v.wallmarks.runtime.empty())
    {
        for (const level_wallmark::RuntimeBatch& b : v.wallmarks.runtime)
        {
            if (!b.mode)
                return fail("wallmark_runtime_shader");
            if (!b.image)
                return fail("wallmark_runtime_image_unset");
            m_wallmarkBatches.push_back({b.vertices.data(), static_cast<uint32_t>(b.vertices.size()), image(b.image),
                b.mode, b.cull, {b.blood[0], b.blood[1]}});
        }
        m_wallmarks.runtime = m_wallmarkBatches.empty() ? nullptr : m_wallmarkBatches.data();
        m_wallmarks.runtimeCount = static_cast<uint32_t>(m_wallmarkBatches.size());
        for (const level_wallmark::Draw& d : v.wallmarks.draws)
        {
            if (!d.mode)
                return fail("wallmark_mode_unset");
            m_wallmarkDraws.push_back(detail::levelDraw(d, d.mode));
        }
        m_wallmarks.draws = m_wallmarkDraws.data();
        m_wallmarks.count = static_cast<uint32_t>(m_wallmarkDraws.size());
        const level_wallmark::Stream& s = v.wallmarks;
        std::memcpy(m_wallmarks.eye, s.active ? s.eye : s.runtimeEye, sizeof m_wallmarks.eye);
        std::memcpy(m_wallmarks.direction, s.active ? s.direction : s.runtimeDirection, sizeof m_wallmarks.direction);
        std::memcpy(m_wallmarks.viewProjection, s.active ? s.viewProjection : s.runtimeViewProjection,
            sizeof m_wallmarks.viewProjection);
        m_view.wallmarks = &m_wallmarks;
    }
    if (v.meadow.active)
    {
        const level_meadow::Stream& s = v.meadow;
        for (const level_meadow::Grass& g : s.batches)
            m_grass.push_back({g.instances.empty() ? nullptr : g.instances.front().data,
                static_cast<uint32_t>(g.instances.size()), mesh(g.mesh), image(g.base), g.object});
        for (const level_meadow::Lod& l : s.lods)
            m_lods.push_back({l.vertices.data(), static_cast<uint32_t>(l.vertices.size()), image(l.base),
                image(l.hemi), 0});
        m_meadow.grass = m_grass.data(), m_meadow.lods = m_lods.data();
        m_meadow.grassCount = static_cast<uint32_t>(m_grass.size());
        m_meadow.lodCount = static_cast<uint32_t>(m_lods.size());
        m_meadow.alphaRef = s.alphaRef, m_meadow.gloss = s.gloss, m_meadow.align = s.align;
        std::memcpy(m_meadow.params, s.grass, sizeof m_meadow.params);
        std::memcpy(m_meadow.setup, s.setup, sizeof m_meadow.setup);
        std::memcpy(m_meadow.benders, s.benders, sizeof m_meadow.benders);
        m_view.meadow = &m_meadow;
    }
    if (v.equipment.active)
    {
        if (!vk_skin::marshal(v.equipment, m_equipmentDraws) || v.equipment.draws.size() != v.equipmentBindings.size())
            return fail("equipment_marshal");
        for (std::size_t i = 0; i < v.equipmentBindings.size(); ++i)
        {
            const level_model_surface::Binding& b = v.equipmentBindings[i];
            const bool hud = b.mode == level_model_surface::Mode::Hud || b.mode == level_model_surface::Mode::HudFlat;
            vk_game::DeferredModelBinding record{};
            if (!m_packet.modelBinding(b, hud, m_equipmentDraws[i].vertexCount, record))
                return fail("equipment_binding_invalid");
            m_equipmentBindings.push_back(record);
        }
        m_equipment = {m_equipmentDraws.data(), m_equipmentBindings.data(),
            static_cast<uint32_t>(m_equipmentDraws.size()), 0};
        m_view.equipment = &m_equipment;
    }
    if (v.emissive.active)
    {
        for (const level_emissive::Draw& d : v.emissive.draws)
        {
            EmissiveDraw out{};
            out.model = model(d.geometry);
            out.mode = static_cast<uint32_t>(d.mode);
            out.image = level_emissive::flat(d.mode) ? unused : image(d.base);
            m_emissiveDraws.push_back(out);
        }
        m_emissive = {m_emissiveDraws.data(), static_cast<uint32_t>(m_emissiveDraws.size()), v.emissive.affects,
            v.emissive.hudCount, 0u};
        m_view.emissive = &m_emissive;
    }
    if (v.forward.active)
    {
        const level_forward::Stream& s = v.forward;
        for (const level_forward::Draw& d : s.draws)
        {
            ForwardDraw out{detail::levelDraw(d.geometry, static_cast<uint32_t>(d.kind)), {}};
            for (uint32_t i = 0; i < 4u; ++i)
                out.water[i] = image(d.waterImages[i]);
            m_forwardDraws.push_back(out);
        }
        m_forward.draws = m_forwardDraws.data();
        m_forward.count = static_cast<uint32_t>(m_forwardDraws.size());
        m_forward.heightFog = s.heightFog ? 1u : 0u;
        m_forward.underground = s.underground ? 1u : 0u;
        m_forward.skyRotation = s.skyRotation;
        std::memcpy(m_forward.ambient, s.ambient, sizeof m_forward.ambient);
        std::memcpy(m_forward.hemi, s.hemi, sizeof m_forward.hemi);
        std::memcpy(m_forward.sunDirection, s.sunDirection, sizeof m_forward.sunDirection);
        m_view.forward = &m_forward;
    }
    if (v.transparent.active)
    {
        std::vector<PassItem> sortedMeshes, distortMeshes, sortedParticles, distortParticles;
        const auto mesh_ = [&](const level_transparent::Draw& d, std::vector<PassItem>& items) {
            TransparentDraw out{};
            const bool lightmap = d.family == level_transparent::Family::Lightmap;
            if (lightmap)
            {
                out.level = detail::levelDraw(d.level, 0);
                out.normals = out.image = out.cube = unused;
            }
            else
            {
                out.model = model(d.model);
                out.normals = mesh(d.normals);
                out.image = image(d.base);
                out.cube = cube(d.cube);
            }
            out.family = static_cast<uint32_t>(d.family);
            out.state = d.state;
            out.hemiImage = d.hemiImage, out.lightImage = d.lightImage;
            out.hemi = d.hemi, out.sun = d.sun, out.lod = d.lod;
            items.push_back({d.ordinal, static_cast<uint32_t>(ItemKind::Transparent),
                static_cast<uint32_t>(m_transparent.size())});
            m_transparent.push_back(out);
        };
        for (const std::vector<level_transparent::Draw>* draws : {&v.transparent.sorted, &v.transparent.distort})
            for (const level_transparent::Draw& d : *draws)
                if (!d.state)
                    return fail("transparent_state_unset");
        for (const level_transparent::Draw& d : v.transparent.sorted)
            mesh_(d, sortedMeshes);
        for (const level_transparent::Draw& d : v.transparent.distort)
            mesh_(d, distortMeshes);
        for (const level_particles::Draw& d : v.particles.draws)
        {
            auto& items = d.phase == level_particles::Phase::Additive ? m_additive
                : d.phase == level_particles::Phase::Sorted ? sortedParticles : distortParticles;
            items.push_back({d.ordinal, static_cast<uint32_t>(ItemKind::Particle),
                static_cast<uint32_t>(m_particles.size())});
            if (!d.state)
                return fail("particle_state_unset");
            if (d.state & 8u)
            {
                if (!v.particles.hudViewProjection)
                    return fail("particle_hud_matrix_unset");
                m_hudViewProjection = *v.particles.hudViewProjection;
                m_blended.hudViewProjection = m_hudViewProjection.data();
            }
            m_particles.push_back({d.vertices.data(), static_cast<uint32_t>(d.vertices.size()), image(d.image),
                static_cast<uint32_t>(d.phase), static_cast<uint32_t>(d.blend), d.ordinal,
                d.state});
        }
        detail::merge(m_sorted, sortedMeshes, sortedParticles);
        detail::merge(m_distort, distortMeshes, distortParticles);
        m_blended.transparent = m_transparent.data();
        m_blended.particles = m_particles.data();
        m_blended.additive = detail::list(m_additive);
        m_blended.sorted = detail::list(m_sorted);
        m_blended.distort = detail::list(m_distort);
        m_blended.transparentCount = static_cast<uint32_t>(m_transparent.size());
        m_blended.particleCount = static_cast<uint32_t>(m_particles.size());
        m_blended.affects = v.transparent.affects;
        std::memcpy(m_blended.fogPlane, v.particles.fogPlane, sizeof m_blended.fogPlane);
        m_view.blended = &m_blended;
    }

    if (v.display)
    {
        const level_display::Source& d = *v.display;
#define SOURCE(field) \
    if (!d.field) \
        return fail("display_" #field "_unset");
        SOURCE(drawShafts) SOURCE(drawFlare) SOURCE(drawSunDisc) SOURCE(final) SOURCE(middleGray) SOURCE(bloom) SOURCE(blur)
        SOURCE(exposure) SOURCE(gamma) SOURCE(saturation) SOURCE(flareBlend) SOURCE(grading) SOURCE(sunDirection)
        SOURCE(sunColor) SOURCE(useAces) SOURCE(combineBloom) SOURCE(noiseImage) SOURCE(blueNoise)
        if (*d.drawShafts)
        {
            SOURCE(shafts)
            m_shafts = {d.shafts->intensity, d.shafts->length, d.shafts->radius};
            m_display.shafts = &m_shafts;
        }
        if (*d.drawFlare)
        {
            SOURCE(flare)
            if (!d.flare->image)
                return fail("display_flare_image_unset");
            std::memcpy(m_flare.corners, d.flare->corners.data(), sizeof m_flare.corners);
            std::memcpy(m_flare.color, d.flare->color.data(), sizeof m_flare.color);
            m_flare.image = image(d.flare->image);
            m_display.flare = &m_flare;
        }
        if (*d.drawSunDisc)
        {
            SOURCE(sunDisc)
            if (!d.sunDisc->image)
                return fail("display_sunDisc_image_unset");
            std::memcpy(m_sunDisc.corners, d.sunDisc->corners.data(), sizeof m_sunDisc.corners);
            std::memcpy(m_sunDisc.color, d.sunDisc->color.data(), sizeof m_sunDisc.color);
            m_sunDisc.image = image(d.sunDisc->image);
            m_sunDisc.blend = static_cast<uint32_t>(d.sunDisc->blend);
            m_display.sunDisc = &m_sunDisc;
        }
#undef SOURCE
        FinalPass& f = m_display.final;
        f.color = d.final->color, f.gray = d.final->gray;
        const auto copy = [](const auto& from, float* to) { std::copy(from.begin(), from.end(), to); };
        copy(d.final->brightness, f.brightness), copy(d.final->base0, f.base0), copy(d.final->base1, f.base1);
        copy(d.final->noise, f.noise);
        f.noiseImage = image(d.noiseImage);
        copy(*d.middleGray, m_display.middleGray), copy(*d.bloom, m_display.bloom), copy(*d.blur, m_display.blur);
        m_display.exposure = *d.exposure, m_display.gamma = *d.gamma, m_display.saturation = *d.saturation;
        m_display.flareBlend = *d.flareBlend;
        copy(*d.grading, m_display.grading), copy(*d.sunDirection, m_display.sunDirection);
        copy(*d.sunColor, m_display.sunColor);
        m_display.blueNoise = image(d.blueNoise);
        m_display.flags = (*d.useAces ? 1u : 0u) | (*d.combineBloom ? 2u : 0u);
        if (!d.tracers.empty())
        {
            if (d.tracerShaderUnknown)
                return fail("display_tracer_shader");
            if (!d.tracerImage)
                return fail("display_tracer_image_unset");
            m_tracers = {d.tracers.data(), static_cast<uint32_t>(d.tracers.size()), image(d.tracerImage)};
            m_display.tracers = &m_tracers;
        }
        m_view.display = &m_display;
    }

    // All images are in one table now; the packet names the same one.
    const vk_game::DeferredPacket* packet = m_packet.publishImages();
    m_staticExtra = input.staticExtra;
    m_view.kind = static_cast<uint32_t>(ViewKind::Main);
    m_view.heightFog = *v.heightFog ? 1u : 0u;
    m_view.width = v.width, m_view.height = v.height;
    m_view.sections = input.sections;
    m_view.scene = &scene;
    m_view.deferred = packet;
    m_view.staticExtra = m_staticExtra.data();
    m_view.staticExtraCount = static_cast<uint32_t>(m_staticExtra.size());
    m_frame.version = vk_game::version;
    m_frame.bytes = sizeof(Frame);
    m_frame.layout = layout;
    m_frame.worldGeneration = input.worldGeneration;
    m_frame.sceneGeneration = generation;
    m_frame.deviceFrame = input.deviceFrame;
    m_frame.viewCount = 1;
    m_frame.views = &m_view;
    m_frame.images = packet->modelImages;
    m_frame.imageCount = packet->modelImageCount;
    m_frame.cubes = m_cubes.data();
    m_frame.cubeCount = static_cast<uint32_t>(m_cubes.size());
    m_frame.meshes = m_meshes.data();
    m_frame.meshCount = static_cast<uint32_t>(m_meshes.size());
    m_frame.ui = input.ui;
    return &m_frame;
}
} // namespace vk_frame
