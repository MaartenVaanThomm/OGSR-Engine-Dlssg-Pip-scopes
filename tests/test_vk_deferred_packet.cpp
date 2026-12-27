#include "mini_test.h"

#include "../ogsr_engine/Include/vk_deferred_packet.h"
#include "../ogsr_engine/Include/level_view.h"

// Shared portable contracts arrive from ogsr_engine/Include; no shared
// header is mirrored into this deliverable.
#include "../ogsr_engine/Include/level_catalog.h"
#include "../ogsr_engine/Include/level_geometry.h"
#include "../ogsr_engine/Include/level_hemi.h"
#include "../ogsr_engine/Include/level_surface.h"
#include "../ogsr_engine/Include/level_texture.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// N7 M1 deferred packet ABI 12 layout and packing tests by GLM 5.3 Flash
// (Z.ai, T3 Code), 14 December 2026. CPU-only: the PacketStorage marshal and
// validation rules of vk_deferred_packet.h over the stock level_lighting.h,
// level_gloss.h, level_weather.h and level_model_surface.h contracts and the
// vk_game_api.h ABI 12 mirror. No engine build, no D3D/Vulkan, no game state.
// ABI 12 correction tests (per-stream vertex counts, null streams, material
// range, sampled weather hash, non-copyable owner, owned N6 fixture records)
// by Claude Sonnet 5.5 (Anthropic, model ID claude-sonnet-5-5, T3 Code),
// 14 December 2026, to the brief by GPT-6.3 Astra (Codex).
// ABI 12 static hemisphere tests (staticHemi stream guards and publish
// rules, and the vk_deferred::resolveHemi resolver over real fixture
// catalogs) by GLM 5.3 Flash (Z.ai, model ID glm-5.3-flash, T3 Code),
// 14 December 2026, to the brief by GPT-6.3 Astra (Codex).
// Updated by Gemini 4 Hydrogen (Medium), 14 December 2026: portable
// ../ogsr_engine/Include/... paths and exact catalog count agreement tests
// for resolveHemi.

namespace
{

constexpr uint32_t kUnused = vk_game::deferredImageUnused;
constexpr uint32_t kGeneration = 7u;
constexpr uint32_t kTextureCount = 8u;

// C4127 keeps literal constant conditions out of CHECK, so frozen layout
// words are pulled through a runtime value before they are compared.
template <typename T>
T frozen(T value)
{
    return value;
}

const float kVp[16] = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f,
    0.f, 0.f, 1.f, 0.f, 3.f, -2.f, 7.f, 1.f};

std::vector<level_view::Draw> makeDraws(std::size_t count)
{
    std::vector<level_view::Draw> draws(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        draws[i].ordinal = static_cast<uint32_t>(i);
        draws[i].vertexCount = static_cast<uint32_t>(3u * (i + 1u));
        draws[i].indexCount = draws[i].vertexCount;
    }
    return draws;
}

level_lighting::Light makePoint()
{
    level_lighting::Light light{};
    light.kind = level_lighting::Kind::Point;
    light.position[0] = 1.f; light.position[1] = 2.f; light.position[2] = 3.f;
    light.range = 10.f;
    light.invRange2 = 1.f / ((0.95f * 10.f) * (0.95f * 10.f));
    light.color[0] = 1.f; light.color[1] = 0.5f; light.color[2] = 0.25f;
    light.specular = 0.5f;
    light.lod = 1.f;
    return light;
}

level_lighting::Light makeSpot()
{
    level_lighting::Light light{};
    light.kind = level_lighting::Kind::Spot;
    light.position[0] = -1.f; light.position[1] = 4.f; light.position[2] = 0.f;
    light.direction[2] = -1.f;
    light.cosHalf = 0.9f;
    light.range = 20.f;
    light.invRange2 = 1.f / ((0.95f * 20.f) * (0.95f * 20.f));
    light.color[0] = 0.8f; light.color[1] = 0.8f; light.color[2] = 0.8f;
    light.specular = 0.4f;
    light.lod = 0.5f;
    return light;
}

level_lighting::Stream makeLighting()
{
    level_lighting::Stream s{};
    s.active = true;
    s.generation = kGeneration;
    s.view[0] = 1.f; s.view[5] = 1.f; s.view[10] = 1.f; s.view[15] = 1.f;
    s.view[12] = 3.f; s.view[13] = -2.f; s.view[14] = 7.f;
    s.projection[0] = 1.5f; s.projection[5] = 2.f;
    s.projection[10] = -1.f; s.projection[11] = 1.f; s.projection[14] = -0.2f;
    s.ambient[0] = 0.01f; s.ambient[1] = 0.02f; s.ambient[2] = 0.03f;
    s.environment[0] = 0.5f; s.environment[1] = 0.6f; s.environment[2] = 0.7f; s.environment[3] = 1.f;
    s.sunColor[0] = 1.f; s.sunColor[1] = 0.9f; s.sunColor[2] = 0.8f; s.sunColor[3] = 0.5f;
    s.sunDirection[1] = -1.f;
    s.fog[0] = 0.4f; s.fog[1] = 0.5f; s.fog[2] = 0.6f; s.fog[3] = 0.7f;
    s.rain = 0.25f; s.wetness = 0.1f; s.fogDensity = 0.02f;
    s.sunActive = 1;
    s.lights.push_back(makePoint());
    s.lights.push_back(makeSpot());
    return s;
}

level_weather::Image makeCube(const char* name)
{
    level_weather::Image image{};
    image.name = name;
    image.format = level_weather::Format::RGBA8;
    image.size = 4u;
    image.cube = true;
    image.bytes.resize(384u);
    for (std::size_t i = 0; i < image.bytes.size(); ++i)
        image.bytes[i] = static_cast<uint8_t>(i & 0xFFu);
    image.hash = level_weather::hashBytes(image.bytes.data(), image.bytes.size());
    return image;
}

level_weather::Image makeFlat(const char* name)
{
    level_weather::Image image{};
    image.name = name;
    image.format = level_weather::Format::BGRA8;
    image.size = 4u;
    image.cube = false;
    image.bytes.resize(64u);
    for (std::size_t i = 0; i < image.bytes.size(); ++i)
        image.bytes[i] = static_cast<uint8_t>(255u - (i & 0xFFu));
    image.hash = level_weather::hashBytes(image.bytes.data(), image.bytes.size());
    return image;
}

level_weather::Stream makeWeather(bool clouds)
{
    level_weather::Stream w{};
    w.active = true;
    w.clouds = clouds;
    w.generation = kGeneration;
    w.time = 12.5f;
    w.wind = clouds ? 0x00300040u : 0u;
    w.sky.wvp[0] = 1.f; w.sky.wvp[5] = 1.f; w.sky.wvp[10] = 1.f; w.sky.wvp[15] = 1.f;
    w.dome.wvp[0] = 2.f; w.dome.wvp[5] = 2.f; w.dome.wvp[10] = 2.f; w.dome.wvp[15] = 1.f;
    w.sky.color = 0x01020304u;
    w.dome.color = 0x05060708u;
    for (uint32_t i = 0; i < 12u; ++i)
    {
        level_weather::Vertex v{};
        v.position[0] = static_cast<float>(i % 3u) - 1.f;
        v.position[1] = static_cast<float>(i / 3u);
        v.position[2] = static_cast<float>(i % 5u) - 2.f;
        v.direction[0] = static_cast<float>(i % 3u) + 0.5f;
        v.direction[1] = static_cast<float>(i / 3u) + 0.5f;
        v.direction[2] = 0.25f;
        w.sky.vertices.push_back(v);
    }
    for (uint32_t i = 0; i < 60u; ++i)
        w.sky.indices.push_back(static_cast<uint16_t>(i % 12u));
    w.sky.images[0] = std::make_shared<const level_weather::Image>(makeCube("sky\\morning"));
    w.sky.images[1] = std::make_shared<const level_weather::Image>(makeCube("sky\\evening"));
    w.environment[0] = w.sky.images[0];
    w.environment[1] = w.sky.images[1];
    if (clouds)
    {
        for (uint32_t i = 0; i < 3u; ++i)
        {
            level_weather::Vertex v{};
            v.position[0] = static_cast<float>(i) - 1.f;
            v.position[1] = static_cast<float>(i) + 1.f;
            w.dome.vertices.push_back(v);
        }
        const uint16_t domeIndices[3] = {0, 1, 2};
        w.dome.indices.assign(domeIndices, domeIndices + 3u);
        w.dome.images[0] = std::make_shared<const level_weather::Image>(makeFlat("sky\\cloud_a"));
        w.dome.images[1] = std::make_shared<const level_weather::Image>(makeFlat("sky\\cloud_b"));
    }
    return w;
}

level_lighting::Direct makeDirect()
{
    level_lighting::Direct d{};
    d.active = true;
    d.response[0] = 0.5f; d.response[1] = 0.75f; d.response[2] = 1.5f; d.response[3] = 0.25f;
    d.sun[0] = 1.f; d.sun[1] = 0.9f; d.sun[2] = 0.8f;
    return d;
}

constexpr uint32_t kGeometryRows = 4u;

level_model_surface::Geometry makeGeometry(uint32_t rows = kGeometryRows)
{
    level_model_surface::Geometry g{};
    g.vertices.resize(rows);
    for (uint32_t i = 0; i < rows; ++i)
    {
        level_model_surface::Vertex& v = g.vertices[i];
        v.uv[0] = 0.25f * static_cast<float>(i);
        v.uv[1] = 1.f - 0.25f * static_cast<float>(i);
        v.tangent[0] = 1.f;
        v.binormal[2] = 1.f;
    }
    g.hash = level_model_surface::detail::hashVerticesLe(g.vertices.data(), g.vertices.size());
    return g;
}

level_model_surface::Image makeModelImage(const char* name)
{
    level_model_surface::Image image{};
    image.name = name;
    image.width = 4u;
    image.height = 4u;
    image.levels = 1u;
    image.format = level_texture::Format::RGBA8;
    image.bytes.resize(64u);
    for (std::size_t i = 0; i < image.bytes.size(); ++i)
        image.bytes[i] = static_cast<uint8_t>((i * 7u) & 0xFFu);
    image.hash = level_model_surface::hashBytes(image.bytes.data(), image.bytes.size());
    return image;
}

level_model_surface::Binding makeModelBinding(level_model_surface::Mode mode, const char* tag,
    uint32_t rows = kGeometryRows)
{
    level_model_surface::Binding b{};
    b.mode = mode;
    b.material = 0.75f;
    if (mode == level_model_surface::Mode::DetailClassic || mode == level_model_surface::Mode::DetailPN)
        b.scale = 0.5f;
    if (mode == level_model_surface::Mode::Classic || mode == level_model_surface::Mode::DetailClassic)
        b.parallax = 0.25f;
    if (mode == level_model_surface::Mode::Aref)
        b.alphaRef = 0.5f;
    b.positive[0] = 1.f; b.positive[1] = 0.5f; b.positive[2] = 0.25f;
    b.negative[0] = 0.5f; b.negative[1] = 0.25f; b.negative[2] = 0.125f;
    if (level_model_surface::isPN(mode))
    {
        b.tessLod = 0.5f;
        b.tessProjection[0] = 1.5f; b.tessProjection[5] = 2.f;
        b.tessProjection[10] = -1.f; b.tessProjection[11] = 1.f; b.tessProjection[14] = -0.2f;
    }
    b.geometry = std::make_shared<const level_model_surface::Geometry>(makeGeometry(rows));
    const uint32_t stages = level_model_surface::stageCount(mode);
    for (uint32_t i = 0; i < stages; ++i)
    {
        const std::string name = std::string(tag) + "_stage" + static_cast<char>('0' + i);
        b.images[i] = std::make_shared<const level_model_surface::Image>(makeModelImage(name.c_str()));
    }
    return b;
}

std::vector<level_gloss::Binding> makeGloss(std::size_t count)
{
    std::vector<level_gloss::Binding> bindings(count);
    for (std::size_t i = 0; i < count; ++i)
    {
        level_gloss::Binding b{};
        switch (i % 3u)
        {
        case 0:
            b.mode = level_gloss::Mode::Flat;
            break;
        case 1:
            b.mode = level_gloss::Mode::Foliage;
            b.dry = 0.25f;
            b.wet = 0.75f;
            b.foliageNormal = 2u;
            break;
        case 2:
            b.mode = level_gloss::Mode::Detail;
            b.images[0] = 1u;
            b.images[1] = 3u;
            b.scale = 0.5f;
            break;
        }
        bindings[i] = b;
    }
    return bindings;
}

// Owns the per-draw N6 records the packer cross-checks (RigidDraw, SkinDraw
// and hands SkinDraw records) next to the static draw list, and keeps the
// FlatScene pointers on its own vectors. Copy and move rebind every pointer
// that referenced the source's own storage, so the fixture never leaves a
// pointer into a dead or foreign vector; a pointer a test nulled on purpose
// stays null. The records carry only the vertexCount the packer reads: their
// word arrays and borrowed VB/IB pointers stay zero placeholders because the
// packer never dereferences them.
struct SceneBundle
{
    std::vector<level_view::Draw> draws;
    std::vector<vk_game::RigidDraw> rigid;
    std::vector<vk_game::SkinDraw> skin;
    std::vector<vk_game::SkinDraw> hands;
    vk_game::FlatScene scene{};

    SceneBundle() = default;
    SceneBundle(const SceneBundle& other)
        : draws(other.draws), rigid(other.rigid), skin(other.skin), hands(other.hands), scene(other.scene)
    {
        rebind(owned(other));
    }
    SceneBundle(SceneBundle&& other) noexcept
        : scene(other.scene)
    {
        const Owned was = owned(other);
        draws = std::move(other.draws);
        rigid = std::move(other.rigid);
        skin = std::move(other.skin);
        hands = std::move(other.hands);
        rebind(was);
        other.bind();
    }
    SceneBundle& operator=(const SceneBundle& other)
    {
        if (this != &other)
        {
            draws = other.draws;
            rigid = other.rigid;
            skin = other.skin;
            hands = other.hands;
            scene = other.scene;
            rebind(owned(other));
        }
        return *this;
    }
    SceneBundle& operator=(SceneBundle&& other) noexcept
    {
        if (this != &other)
        {
            const Owned was = owned(other);
            draws = std::move(other.draws);
            rigid = std::move(other.rigid);
            skin = std::move(other.skin);
            hands = std::move(other.hands);
            scene = other.scene;
            rebind(was);
            other.bind();
        }
        return *this;
    }

    // Points every scene array at the current vector storage; call after
    // growing any vector (a push_back may reallocate).
    void bind()
    {
        scene.draws = draws.data();
        scene.rigid = rigid.data();
        scene.skin = skin.data();
        scene.hands = hands.data();
    }

private:
    struct Owned
    {
        bool draws, rigid, skin, hands;
    };
    static Owned owned(const SceneBundle& b)
    {
        return {b.scene.draws == b.draws.data(), b.scene.rigid == b.rigid.data(),
            b.scene.skin == b.skin.data(), b.scene.hands == b.hands.data()};
    }
    void rebind(const Owned& was)
    {
        if (was.draws)
            scene.draws = draws.data();
        if (was.rigid)
            scene.rigid = rigid.data();
        if (was.skin)
            scene.skin = skin.data();
        if (was.hands)
            scene.hands = hands.data();
    }
};

SceneBundle makeScene(uint32_t drawCount, uint32_t rigid, uint32_t skin, uint32_t hands)
{
    SceneBundle bundle;
    bundle.draws = makeDraws(drawCount);
    // Records default to the fixture geometry row count; makeInput syncs them
    // to the real binding geometry.
    bundle.rigid.assign(rigid, vk_game::RigidDraw{});
    bundle.skin.assign(skin, vk_game::SkinDraw{});
    bundle.hands.assign(hands, vk_game::SkinDraw{});
    for (auto& r : bundle.rigid)
        r.vertexCount = kGeometryRows;
    for (auto& r : bundle.skin)
        r.vertexCount = kGeometryRows;
    for (auto& r : bundle.hands)
        r.vertexCount = kGeometryRows;
    bundle.scene.generation = kGeneration;
    bundle.scene.vp = kVp;
    bundle.scene.count = drawCount;
    bundle.scene.capturePlay = -1;
    bundle.scene.rigidCount = rigid;
    bundle.scene.skinCount = skin;
    bundle.scene.handCount = hands;
    bundle.scene.handsProjection = kVp;
    bundle.bind();
    return bundle;
}

struct PackInput
{
    level_lighting::Stream lighting;
    std::vector<float> staticMaterial;
    std::vector<level_gloss::Binding> staticGloss;
    std::vector<level_hemi::Binding> staticHemi;
    level_weather::Stream weather;
    level_lighting::Direct direct;
    level_model_surface::Stream modelSurface;
    SceneBundle scene;
    uint32_t textureCount = kTextureCount;
};

// Sets every N6 record's vertexCount to its same-ordinal binding's actual
// geometry row count.
void syncDraws(PackInput& in)
{
    for (std::size_t i = 0; i < in.modelSurface.rigid.size() && i < in.scene.rigid.size(); ++i)
        in.scene.rigid[i].vertexCount = static_cast<uint32_t>(in.modelSurface.rigid[i].geometry->vertices.size());
    for (std::size_t i = 0; i < in.modelSurface.skin.size() && i < in.scene.skin.size(); ++i)
        in.scene.skin[i].vertexCount = static_cast<uint32_t>(in.modelSurface.skin[i].geometry->vertices.size());
    for (std::size_t i = 0; i < in.modelSurface.hands.size() && i < in.scene.hands.size(); ++i)
        in.scene.hands[i].vertexCount = static_cast<uint32_t>(in.modelSurface.hands[i].geometry->vertices.size());
}

PackInput makeInput(bool clouds = false, uint32_t draws = 3u,
    uint32_t rigid = 1u, uint32_t skin = 1u, uint32_t hands = 1u)
{
    PackInput in;
    in.lighting = makeLighting();
    for (uint32_t i = 0; i < draws; ++i)
        in.staticMaterial.push_back(0.1f + 0.1f * static_cast<float>(i));
    in.staticGloss = makeGloss(draws);
    // Legitimate synthetic hemisphere bindings: defined source words and
    // image ids below the default resolved texture count, dense in ordinal
    // order (entry i belongs to scene draw i).
    in.staticHemi.reserve(draws);
    for (uint32_t i = 0; i < draws; ++i)
    {
        level_hemi::Binding binding{};
        binding.source = (i % 2u == 0u) ? level_hemi::Source::Vertex
                                        : level_hemi::Source::Lightmap;
        binding.image = i % kTextureCount;
        in.staticHemi.push_back(binding);
    }
    in.weather = makeWeather(clouds);
    in.direct = makeDirect();
    for (uint32_t i = 0; i < rigid; ++i)
        in.modelSurface.rigid.push_back(makeModelBinding(level_model_surface::Mode::Bump, "rigid"));
    for (uint32_t i = 0; i < skin; ++i)
        in.modelSurface.skin.push_back(makeModelBinding(level_model_surface::Mode::DetailPN, "skin"));
    for (uint32_t i = 0; i < hands; ++i)
        in.modelSurface.hands.push_back(makeModelBinding(level_model_surface::Mode::Hud, "hands"));
    in.scene = makeScene(draws, rigid, skin, hands);
    syncDraws(in);
    return in;
}

const vk_game::DeferredPacket* packInput(
    vk_deferred::PacketStorage& storage, const PackInput& in, std::string& error)
{
    return storage.pack(in.lighting, in.staticMaterial, in.staticGloss, in.staticHemi,
        in.weather, in.direct, in.modelSurface, in.scene.scene, in.textureCount, error);
}

} // namespace

TEST(VkDeferredPacket, LayoutOffsets)
{
    using namespace vk_game;
    CHECK(frozen(std::is_standard_layout_v<DeferredWeatherImage>));
    CHECK(frozen(std::is_standard_layout_v<DeferredModelImage>));
    CHECK(frozen(std::is_standard_layout_v<DeferredWeatherLayer>));
    CHECK(frozen(std::is_standard_layout_v<DeferredModelBinding>));
    CHECK(frozen(std::is_standard_layout_v<DeferredPacket>));

    CHECK_EQ(frozen(std::size_t(sizeof(DeferredWeatherImage))), std::size_t(64));
    CHECK_EQ(frozen(offsetof(DeferredWeatherImage, name)), std::size_t(0));
    CHECK_EQ(frozen(offsetof(DeferredWeatherImage, nameBytes)), std::size_t(8));
    CHECK_EQ(frozen(offsetof(DeferredWeatherImage, format)), std::size_t(12));
    CHECK_EQ(frozen(offsetof(DeferredWeatherImage, edge)), std::size_t(16));
    CHECK_EQ(frozen(offsetof(DeferredWeatherImage, cube)), std::size_t(20));
    CHECK_EQ(frozen(offsetof(DeferredWeatherImage, hash)), std::size_t(24));
    CHECK_EQ(frozen(offsetof(DeferredWeatherImage, bytes)), std::size_t(32));
    CHECK_EQ(frozen(offsetof(DeferredWeatherImage, byteCount)), std::size_t(40));
    CHECK_EQ(frozen(offsetof(DeferredWeatherImage, mips)), std::size_t(48));
    CHECK_EQ(frozen(offsetof(DeferredWeatherImage, mipByteCount)), std::size_t(56));
    CHECK_EQ(frozen(offsetof(DeferredWeatherImage, extraLevels)), std::size_t(60));

    CHECK_EQ(frozen(std::size_t(sizeof(DeferredModelImage))), std::size_t(56));
    CHECK_EQ(frozen(offsetof(DeferredModelImage, name)), std::size_t(0));
    CHECK_EQ(frozen(offsetof(DeferredModelImage, nameBytes)), std::size_t(8));
    CHECK_EQ(frozen(offsetof(DeferredModelImage, width)), std::size_t(12));
    CHECK_EQ(frozen(offsetof(DeferredModelImage, height)), std::size_t(16));
    CHECK_EQ(frozen(offsetof(DeferredModelImage, levels)), std::size_t(20));
    CHECK_EQ(frozen(offsetof(DeferredModelImage, format)), std::size_t(24));
    CHECK_EQ(frozen(offsetof(DeferredModelImage, hash)), std::size_t(32));
    CHECK_EQ(frozen(offsetof(DeferredModelImage, bytes)), std::size_t(40));
    CHECK_EQ(frozen(offsetof(DeferredModelImage, byteCount)), std::size_t(48));

    CHECK_EQ(frozen(std::size_t(sizeof(DeferredWeatherLayer))), std::size_t(112));
    CHECK_EQ(frozen(offsetof(DeferredWeatherLayer, wvp)), std::size_t(0));
    CHECK_EQ(frozen(offsetof(DeferredWeatherLayer, color)), std::size_t(64));
    CHECK_EQ(frozen(offsetof(DeferredWeatherLayer, vertices)), std::size_t(72));
    CHECK_EQ(frozen(offsetof(DeferredWeatherLayer, vertexCount)), std::size_t(80));
    CHECK_EQ(frozen(offsetof(DeferredWeatherLayer, indices)), std::size_t(88));
    CHECK_EQ(frozen(offsetof(DeferredWeatherLayer, indexCount)), std::size_t(96));
    CHECK_EQ(frozen(offsetof(DeferredWeatherLayer, images)), std::size_t(100));

    CHECK_EQ(frozen(std::size_t(sizeof(DeferredModelBinding))), std::size_t(168));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, mode)), std::size_t(0));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, material)), std::size_t(4));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, scale)), std::size_t(8));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, parallax)), std::size_t(12));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, positive)), std::size_t(16));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, negative)), std::size_t(28));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, alphaRef)), std::size_t(40));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, tessLod)), std::size_t(44));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, tessProjection)), std::size_t(48));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, geometryHash)), std::size_t(112));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, geometryVertices)), std::size_t(120));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, geometryVertexCount)), std::size_t(128));
    CHECK_EQ(frozen(offsetof(DeferredModelBinding, images)), std::size_t(132));

    CHECK_EQ(frozen(std::size_t(sizeof(DeferredPacket))), std::size_t(656));
    CHECK_EQ(frozen(offsetof(DeferredPacket, generation)), std::size_t(0));
    CHECK_EQ(frozen(offsetof(DeferredPacket, lights)), std::size_t(8));
    CHECK_EQ(frozen(offsetof(DeferredPacket, lightCount)), std::size_t(16));
    CHECK_EQ(frozen(offsetof(DeferredPacket, view)), std::size_t(20));
    CHECK_EQ(frozen(offsetof(DeferredPacket, projection)), std::size_t(84));
    CHECK_EQ(frozen(offsetof(DeferredPacket, ambient)), std::size_t(148));
    CHECK_EQ(frozen(offsetof(DeferredPacket, environment)), std::size_t(164));
    CHECK_EQ(frozen(offsetof(DeferredPacket, sunColor)), std::size_t(180));
    CHECK_EQ(frozen(offsetof(DeferredPacket, sunDirection)), std::size_t(196));
    CHECK_EQ(frozen(offsetof(DeferredPacket, fog)), std::size_t(212));
    CHECK_EQ(frozen(offsetof(DeferredPacket, rain)), std::size_t(228));
    CHECK_EQ(frozen(offsetof(DeferredPacket, wetness)), std::size_t(232));
    CHECK_EQ(frozen(offsetof(DeferredPacket, fogDensity)), std::size_t(236));
    CHECK_EQ(frozen(offsetof(DeferredPacket, sunActive)), std::size_t(240));
    CHECK_EQ(frozen(offsetof(DeferredPacket, staticMaterial)), std::size_t(248));
    CHECK_EQ(frozen(offsetof(DeferredPacket, staticMaterialCount)), std::size_t(256));
    CHECK_EQ(frozen(offsetof(DeferredPacket, staticGloss)), std::size_t(264));
    CHECK_EQ(frozen(offsetof(DeferredPacket, staticGlossCount)), std::size_t(272));
    CHECK_EQ(frozen(offsetof(DeferredPacket, directActive)), std::size_t(276));
    CHECK_EQ(frozen(offsetof(DeferredPacket, directResponse)), std::size_t(280));
    CHECK_EQ(frozen(offsetof(DeferredPacket, directSun)), std::size_t(296));
    CHECK_EQ(frozen(offsetof(DeferredPacket, weatherActive)), std::size_t(312));
    CHECK_EQ(frozen(offsetof(DeferredPacket, weatherClouds)), std::size_t(313));
    CHECK_EQ(frozen(offsetof(DeferredPacket, weatherGeneration)), std::size_t(316));
    CHECK_EQ(frozen(offsetof(DeferredPacket, weatherTime)), std::size_t(320));
    CHECK_EQ(frozen(offsetof(DeferredPacket, weatherWind)), std::size_t(324));
    CHECK_EQ(frozen(offsetof(DeferredPacket, weatherSky)), std::size_t(328));
    CHECK_EQ(frozen(offsetof(DeferredPacket, weatherDome)), std::size_t(440));
    CHECK_EQ(frozen(offsetof(DeferredPacket, weatherEnvironment)), std::size_t(552));
    CHECK_EQ(frozen(offsetof(DeferredPacket, weatherImages)), std::size_t(560));
    CHECK_EQ(frozen(offsetof(DeferredPacket, weatherImageCount)), std::size_t(568));
    CHECK_EQ(frozen(offsetof(DeferredPacket, rigid)), std::size_t(576));
    CHECK_EQ(frozen(offsetof(DeferredPacket, rigidCount)), std::size_t(584));
    CHECK_EQ(frozen(offsetof(DeferredPacket, skin)), std::size_t(592));
    CHECK_EQ(frozen(offsetof(DeferredPacket, skinCount)), std::size_t(600));
    CHECK_EQ(frozen(offsetof(DeferredPacket, hands)), std::size_t(608));
    CHECK_EQ(frozen(offsetof(DeferredPacket, handCount)), std::size_t(616));
    CHECK_EQ(frozen(offsetof(DeferredPacket, modelImages)), std::size_t(624));
    CHECK_EQ(frozen(offsetof(DeferredPacket, modelImageCount)), std::size_t(632));
    CHECK_EQ(frozen(offsetof(DeferredPacket, staticHemi)), std::size_t(640));
    CHECK_EQ(frozen(offsetof(DeferredPacket, staticHemiCount)), std::size_t(648));

    CHECK_EQ(frozen(std::size_t(sizeof(level_lighting::Light))), std::size_t(64));
    CHECK_EQ(frozen(std::size_t(sizeof(level_weather::Vertex))), std::size_t(24));
    CHECK_EQ(frozen(std::size_t(sizeof(level_model_surface::Vertex))), std::size_t(32));
}

TEST(VkDeferredPacket, PopulatedRoundtrip)
{
    PackInput in = makeInput(false);
    vk_deferred::PacketStorage storage;
    std::string error;
    const vk_game::DeferredPacket* p = packInput(storage, in, error);
    CHECK(p != nullptr);
    if (!p)
        return;
    CHECK(error.empty());
    CHECK(&storage.packet() == p);

    CHECK_EQ(p->generation, kGeneration);
    CHECK_EQ(p->lightCount, 2u);
    CHECK_EQ(p->lights, in.lighting.lights.data());
    CHECK(std::memcmp(p->lights, in.lighting.lights.data(), 2u * sizeof(level_lighting::Light)) == 0);
    CHECK(std::memcmp(p->view, in.lighting.view, sizeof(p->view)) == 0);
    CHECK(std::memcmp(p->projection, in.lighting.projection, sizeof(p->projection)) == 0);
    CHECK(std::memcmp(p->ambient, in.lighting.ambient, sizeof(p->ambient)) == 0);
    CHECK(std::memcmp(p->environment, in.lighting.environment, sizeof(p->environment)) == 0);
    CHECK(std::memcmp(p->sunColor, in.lighting.sunColor, sizeof(p->sunColor)) == 0);
    CHECK(std::memcmp(p->sunDirection, in.lighting.sunDirection, sizeof(p->sunDirection)) == 0);
    CHECK(std::memcmp(p->fog, in.lighting.fog, sizeof(p->fog)) == 0);
    CHECK_EQ(p->rain, in.lighting.rain);
    CHECK_EQ(p->wetness, in.lighting.wetness);
    CHECK_EQ(p->fogDensity, in.lighting.fogDensity);
    CHECK_EQ(p->sunActive, 1u);

    CHECK_EQ(p->staticMaterialCount, 3u);
    CHECK_EQ(p->staticMaterial, in.staticMaterial.data());
    CHECK_EQ(p->staticMaterial[2], in.staticMaterial[2]);
    CHECK_EQ(p->staticGlossCount, 3u);
    CHECK_EQ(p->staticGloss, in.staticGloss.data());
    CHECK(std::memcmp(p->staticGloss, in.staticGloss.data(), 3u * sizeof(level_gloss::Binding)) == 0);
    CHECK_EQ(p->staticHemiCount, 3u);
    CHECK_EQ(p->staticHemi, in.staticHemi.data());
    for (uint32_t i = 0; i < 3u; ++i)
    {
        CHECK_EQ(static_cast<uint32_t>(p->staticHemi[i].source),
            static_cast<uint32_t>(in.staticHemi[i].source));
        CHECK_EQ(p->staticHemi[i].image, in.staticHemi[i].image);
    }

    CHECK(p->directActive);
    CHECK(std::memcmp(p->directResponse, in.direct.response, sizeof(p->directResponse)) == 0);
    CHECK(std::memcmp(p->directSun, in.direct.sun, sizeof(p->directSun)) == 0);

    CHECK(p->weatherActive);
    CHECK(!p->weatherClouds);
    CHECK_EQ(p->weatherGeneration, kGeneration);
    CHECK_EQ(p->weatherTime, 12.5f);
    CHECK_EQ(p->weatherWind, 0u);
    CHECK(std::memcmp(p->weatherSky.wvp, in.weather.sky.wvp, sizeof(p->weatherSky.wvp)) == 0);
    CHECK_EQ(p->weatherSky.color, in.weather.sky.color);
    CHECK_EQ(p->weatherSky.vertices, in.weather.sky.vertices.data());
    CHECK_EQ(p->weatherSky.vertexCount, 12u);
    CHECK_EQ(p->weatherSky.indices, in.weather.sky.indices.data());
    CHECK_EQ(p->weatherSky.indexCount, 60u);
    CHECK_EQ(p->weatherSky.images[0], 0u);
    CHECK_EQ(p->weatherSky.images[1], 1u);
    CHECK_EQ(p->weatherEnvironment[0], 0u);
    CHECK_EQ(p->weatherEnvironment[1], 1u);
    CHECK_EQ(p->weatherImageCount, 2u);
    CHECK_EQ(p->weatherDome.vertexCount, 0u);
    CHECK_EQ(p->weatherDome.indexCount, 0u);
    CHECK_EQ(p->weatherDome.images[0], kUnused);
    CHECK_EQ(p->weatherDome.images[1], kUnused);
    for (uint32_t i = 0; i < 2u; ++i)
    {
        const level_weather::Image& source = *in.weather.sky.images[i];
        const vk_game::DeferredWeatherImage& image = p->weatherImages[i];
        CHECK_EQ(image.name, source.name.c_str());
        CHECK_EQ(image.nameBytes, source.name.size());
        CHECK_EQ(image.format, static_cast<uint32_t>(level_weather::Format::RGBA8));
        CHECK_EQ(image.edge, 4u);
        CHECK(image.cube);
        CHECK_EQ(image.hash, source.hash);
        CHECK_EQ(image.bytes, source.bytes.data());
        CHECK_EQ(image.byteCount, 384u);
    }

    CHECK_EQ(p->rigidCount, 1u);
    CHECK_EQ(p->skinCount, 1u);
    CHECK_EQ(p->handCount, 1u);
    CHECK_EQ(p->modelImageCount, 9u);
    const vk_game::DeferredModelBinding* streams[3] = {p->rigid, p->skin, p->hands};
    const std::vector<level_model_surface::Binding>* sources[3] =
        {&in.modelSurface.rigid, &in.modelSurface.skin, &in.modelSurface.hands};
    const uint32_t stages[3] = {2u, 5u, 2u};
    for (uint32_t s = 0; s < 3u; ++s)
    {
        const level_model_surface::Binding& source = (*sources[s])[0];
        const vk_game::DeferredModelBinding& record = streams[s][0];
        CHECK_EQ(record.mode, static_cast<uint32_t>(source.mode));
        CHECK_EQ(record.material, source.material);
        CHECK_EQ(record.scale, source.scale);
        CHECK_EQ(record.parallax, source.parallax);
        CHECK(std::memcmp(record.positive, source.positive, sizeof(record.positive)) == 0);
        CHECK(std::memcmp(record.negative, source.negative, sizeof(record.negative)) == 0);
        CHECK_EQ(record.alphaRef, source.alphaRef);
        CHECK_EQ(record.tessLod, source.tessLod);
        CHECK(std::memcmp(record.tessProjection, source.tessProjection, sizeof(record.tessProjection)) == 0);
        CHECK_EQ(record.geometryHash, source.geometry->hash);
        CHECK_EQ(record.geometryVertices, source.geometry->vertices.data());
        CHECK_EQ(record.geometryVertexCount, 4u);
        for (uint32_t i = 0; i < 6u; ++i)
        {
            if (i >= stages[s])
            {
                CHECK_EQ(record.images[i], kUnused);
                continue;
            }
            CHECK(record.images[i] < p->modelImageCount);
            const level_model_surface::Image& image = *source.images[i];
            const vk_game::DeferredModelImage& packed = p->modelImages[record.images[i]];
            CHECK_EQ(packed.bytes, image.bytes.data());
            CHECK_EQ(packed.hash, image.hash);
            CHECK_EQ(packed.width, 4u);
            CHECK_EQ(packed.height, 4u);
            CHECK_EQ(packed.levels, 1u);
            CHECK_EQ(packed.format, static_cast<uint32_t>(level_texture::Format::RGBA8));
            CHECK_EQ(packed.byteCount, 64u);
            CHECK_EQ(packed.nameBytes, image.name.size());
            CHECK_EQ(packed.name, image.name.c_str());
        }
    }
    CHECK_EQ(p->rigid[0].tessLod, 0.f);
    CHECK_EQ(p->skin[0].tessLod, 0.5f);
    CHECK_EQ(p->hands[0].mode, static_cast<uint32_t>(level_model_surface::Mode::Hud));
    CHECK_EQ(p->skin[0].mode, static_cast<uint32_t>(level_model_surface::Mode::DetailPN));
}

TEST(VkDeferredPacket, WeatherIdentityReuse)
{
    PackInput in = makeInput(false);
    in.weather.environment[1] = std::make_shared<const level_weather::Image>(makeCube("sky\\morning"));
    vk_deferred::PacketStorage storage;
    std::string error;
    const vk_game::DeferredPacket* p = packInput(storage, in, error);
    CHECK(p != nullptr);
    if (!p)
        return;
    // Slots: sky {0,1} environment {0,2} -> three entries from four slots.
    CHECK_EQ(p->weatherImageCount, 3u);
    CHECK_EQ(p->weatherEnvironment[0], 0u);
    CHECK_EQ(p->weatherEnvironment[1], 2u);
    CHECK(p->weatherImages[0].bytes != p->weatherImages[2].bytes);
    CHECK(std::memcmp(p->weatherImages[0].bytes, p->weatherImages[2].bytes, 384u) == 0);
    CHECK_EQ(p->weatherImages[0].bytes, in.weather.sky.images[0]->bytes.data());
    CHECK_EQ(p->weatherImages[2].bytes, in.weather.environment[1]->bytes.data());
}

TEST(VkDeferredPacket, ModelIdentityReuse)
{
    PackInput in = makeInput(false, 3, 2, 1, 1);
    auto shared = in.modelSurface.rigid[0].images[0];
    in.modelSurface.rigid[1].images[0] = shared;
    auto twin = std::make_shared<const level_model_surface::Image>(makeModelImage("rigid_stage0"));
    in.modelSurface.rigid[1].images[1] = twin;
    vk_deferred::PacketStorage storage;
    std::string error;
    const vk_game::DeferredPacket* p = packInput(storage, in, error);
    CHECK(p != nullptr);
    if (!p)
        return;
    // rigid {A,B} + {A,C(twin)} skin 5 hands 2 -> 10 entries from 14 slots.
    CHECK_EQ(p->modelImageCount, 10u);
    CHECK_EQ(p->rigid[0].images[0], p->rigid[1].images[0]);
    CHECK(p->rigid[0].images[1] != p->rigid[1].images[1]);
    CHECK_EQ(p->modelImages[p->rigid[1].images[0]].bytes, shared->bytes.data());
    CHECK_EQ(p->modelImages[p->rigid[1].images[1]].bytes, twin->bytes.data());
    CHECK(std::memcmp(p->modelImages[p->rigid[0].images[1]].bytes,
        p->modelImages[p->rigid[1].images[1]].bytes, 64u) == 0);
}

TEST(VkDeferredPacket, MetadataGrowthRoundtrip)
{
    PackInput in = makeInput(false, 3, 200, 200, 40);
    std::vector<std::shared_ptr<const level_model_surface::Image>> pool;
    for (uint32_t i = 0; i < 64u; ++i)
    {
        const std::string name = "pool\\tex_" + std::to_string(i);
        pool.push_back(std::make_shared<const level_model_surface::Image>(makeModelImage(name.c_str())));
    }
    for (uint32_t i = 0; i < 200u; ++i)
    {
        in.modelSurface.rigid[i].images[0] = pool[(i * 7u) % pool.size()];
        in.modelSurface.rigid[i].images[1] = pool[(i * 11u + 3u) % pool.size()];
        for (uint32_t j = 0; j < 5u; ++j)
            in.modelSurface.skin[i].images[j] = pool[(i * 5u + j * 13u) % pool.size()];
    }
    for (uint32_t i = 0; i < 40u; ++i)
    {
        in.modelSurface.hands[i].images[0] = pool[(i * 3u) % pool.size()];
        in.modelSurface.hands[i].images[1] = pool[(i * 17u + 1u) % pool.size()];
    }
    vk_deferred::PacketStorage storage;
    std::string error;
    const vk_game::DeferredPacket* p = packInput(storage, in, error);
    CHECK(p != nullptr);
    if (!p)
        return;
    CHECK_EQ(p->rigidCount, 200u);
    CHECK_EQ(p->skinCount, 200u);
    CHECK_EQ(p->handCount, 40u);
    CHECK(p->modelImageCount > 0u);
    CHECK(p->modelImageCount <= 64u);
    // Full roundtrip of every binding: the identity mapping stayed correct
    // while the metadata arrays grew during the pack.
    const vk_game::DeferredModelBinding* streams[3] = {p->rigid, p->skin, p->hands};
    const std::vector<level_model_surface::Binding>* sources[3] =
        {&in.modelSurface.rigid, &in.modelSurface.skin, &in.modelSurface.hands};
    const uint32_t stages[3] = {2u, 5u, 2u};
    for (uint32_t s = 0; s < 3u; ++s)
    {
        for (std::size_t i = 0; i < sources[s]->size(); ++i)
        {
            const level_model_surface::Binding& source = (*sources[s])[i];
            const vk_game::DeferredModelBinding& record = streams[s][i];
            CHECK_EQ(record.geometryVertices, source.geometry->vertices.data());
            CHECK_EQ(record.geometryHash, source.geometry->hash);
            CHECK_EQ(record.material, source.material);
            for (uint32_t j = 0; j < stages[s]; ++j)
            {
                if (record.images[j] >= p->modelImageCount)
                {
                    CHECK(false);
                    continue;
                }
                CHECK_EQ(p->modelImages[record.images[j]].bytes, source.images[j]->bytes.data());
            }
        }
    }
    CHECK(p->modelImages == storage.packet().modelImages);
    CHECK_EQ(storage.packet().rigidCount, 200u);
}

TEST(VkDeferredPacket, DefaultStreamsFailClosed)
{
    vk_deferred::PacketStorage storage;
    std::string error;
    PackInput in{};
    CHECK(packInput(storage, in, error) == nullptr);
    CHECK_EQ(error, "lighting_inactive");
    CHECK_EQ(storage.packet().generation, 0u);
    CHECK_EQ(storage.packet().modelImageCount, 0u);
    CHECK(storage.packet().rigid == nullptr);

    PackInput in2 = makeInput(false);
    in2.weather = level_weather::Stream{};
    CHECK(packInput(storage, in2, error) == nullptr);
    CHECK_EQ(error, "weather_inactive");

    PackInput in3 = makeInput(false);
    in3.direct = level_lighting::Direct{};
    CHECK(packInput(storage, in3, error) == nullptr);
    CHECK_EQ(error, "direct_inactive");
}

TEST(VkDeferredPacket, ValidatorTokensPassThrough)
{
    vk_deferred::PacketStorage storage;
    std::string error;
    PackInput in = makeInput(false);
    in.lighting.generation = 0u;
    CHECK(packInput(storage, in, error) == nullptr);
    CHECK_EQ(error, "active_generation_zero");

    PackInput in2 = makeInput(false);
    in2.lighting.lights[0].invRange2 = 1.f;
    CHECK(packInput(storage, in2, error) == nullptr);
    CHECK_EQ(error, "inv_range2_formula_mismatch");

    PackInput in3 = makeInput(false);
    in3.scene.scene.generation = 8u;
    CHECK(packInput(storage, in3, error) == nullptr);
    CHECK_EQ(error, "generation_mismatch");

    PackInput in4 = makeInput(false);
    in4.weather.generation = 9u;
    CHECK(packInput(storage, in4, error) == nullptr);
    CHECK_EQ(error, "generation_mismatch");

    PackInput in5 = makeInput(false);
    in5.weather.clouds = true;
    CHECK(packInput(storage, in5, error) == nullptr);
    CHECK_EQ(error, "weather_invalid");

    PackInput in6 = makeInput(false);
    in6.direct.sun[3] = 0.5f;
    CHECK(packInput(storage, in6, error) == nullptr);
    CHECK_EQ(error, "direct_invalid");
}

TEST(VkDeferredPacket, CountAndBindingGuards)
{
    vk_deferred::PacketStorage storage;
    std::string error;
    PackInput in = makeInput(false);
    in.staticMaterial.pop_back();
    CHECK(packInput(storage, in, error) == nullptr);
    CHECK_EQ(error, "static_material_count");

    PackInput in2 = makeInput(false);
    in2.staticGloss.pop_back();
    CHECK(packInput(storage, in2, error) == nullptr);
    CHECK_EQ(error, "static_gloss_count");

    PackInput in3 = makeInput(false);
    in3.scene.scene.rigidCount = 0u;
    CHECK(packInput(storage, in3, error) == nullptr);
    CHECK_EQ(error, "model_rigid_count");

    PackInput in4 = makeInput(false);
    in4.scene.scene.skinCount = 2u;
    CHECK(packInput(storage, in4, error) == nullptr);
    CHECK_EQ(error, "model_skin_count");

    PackInput in5 = makeInput(false);
    in5.scene.scene.handCount = 0u;
    CHECK(packInput(storage, in5, error) == nullptr);
    CHECK_EQ(error, "model_hands_count");

    PackInput in6 = makeInput(false);
    in6.staticGloss[0].images[0] = 99u;
    CHECK(packInput(storage, in6, error) == nullptr);
    CHECK_EQ(error, "static_gloss_binding");

    PackInput in7 = makeInput(false);
    in7.staticGloss[0].scale = 2.f;
    CHECK(packInput(storage, in7, error) == nullptr);
    CHECK_EQ(error, "static_gloss_binding");

    PackInput in8 = makeInput(false);
    in8.staticMaterial[1] = std::numeric_limits<float>::quiet_NaN();
    CHECK(packInput(storage, in8, error) == nullptr);
    CHECK_EQ(error, "static_material_finite");

    PackInput in9 = makeInput(false);
    in9.modelSurface.rigid[0].alphaRef = 2.f;
    CHECK(packInput(storage, in9, error) == nullptr);
    CHECK_EQ(error, "model_binding_invalid");

    PackInput in10 = makeInput(false);
    in10.modelSurface.skin[0].tessLod = 0.05f;
    CHECK(packInput(storage, in10, error) == nullptr);
    CHECK_EQ(error, "model_binding_invalid");

    PackInput in11 = makeInput(false);
    in11.modelSurface.hands[0].images[1] = nullptr;
    CHECK(packInput(storage, in11, error) == nullptr);
    CHECK_EQ(error, "model_binding_invalid");
}

TEST(VkDeferredPacket, FailureLeavesCleanState)
{
    vk_deferred::PacketStorage storage;
    std::string error;
    PackInput in = makeInput(false);
    in.scene.scene.generation = 8u;
    CHECK(packInput(storage, in, error) == nullptr);
    CHECK_EQ(error, "generation_mismatch");
    CHECK_EQ(storage.packet().generation, 0u);
    CHECK_EQ(storage.packet().weatherImageCount, 0u);
    in.scene.scene.generation = kGeneration;
    CHECK(packInput(storage, in, error) != nullptr);
    CHECK(error.empty());
    CHECK_EQ(storage.packet().generation, kGeneration);
}

TEST(VkDeferredPacket, ActiveEmpty)
{
    PackInput in = makeInput(false, 0u, 0u, 0u, 0u);
    in.lighting.lights.clear();
    vk_deferred::PacketStorage storage;
    std::string error;
    const vk_game::DeferredPacket* p = packInput(storage, in, error);
    CHECK(p != nullptr);
    if (!p)
        return;
    CHECK_EQ(p->lightCount, 0u);
    CHECK_EQ(p->staticMaterialCount, 0u);
    CHECK_EQ(p->staticGlossCount, 0u);
    CHECK_EQ(p->staticHemiCount, 0u);
    CHECK(p->staticHemi == nullptr);
    CHECK_EQ(p->rigidCount, 0u);
    CHECK_EQ(p->skinCount, 0u);
    CHECK_EQ(p->handCount, 0u);
    CHECK_EQ(p->modelImageCount, 0u);
    CHECK_EQ(p->generation, kGeneration);
    CHECK_EQ(p->weatherImageCount, 2u);
    CHECK(p->weatherActive);
    CHECK(p->directActive);
    CHECK_EQ(p->staticGloss, in.staticGloss.data());
    CHECK_EQ(p->rigid, nullptr);
}

TEST(VkDeferredPacket, WeatherCloudsRoundtrip)
{
    PackInput in = makeInput(true);
    vk_deferred::PacketStorage storage;
    std::string error;
    const vk_game::DeferredPacket* p = packInput(storage, in, error);
    CHECK(p != nullptr);
    if (!p)
        return;
    CHECK(p->weatherClouds);
    CHECK_EQ(p->weatherWind, 0x00300040u);
    CHECK_EQ(p->weatherDome.vertexCount, 3u);
    CHECK_EQ(p->weatherDome.indexCount, 3u);
    CHECK_EQ(p->weatherDome.vertices, in.weather.dome.vertices.data());
    CHECK_EQ(p->weatherDome.indices, in.weather.dome.indices.data());
    CHECK_EQ(p->weatherDome.color, in.weather.dome.color);
    CHECK(std::memcmp(p->weatherDome.wvp, in.weather.dome.wvp, sizeof(p->weatherDome.wvp)) == 0);
    // sky {0,1} dome {2,3} environment {0,1}: four entries from eight slots.
    CHECK_EQ(p->weatherImageCount, 4u);
    CHECK_EQ(p->weatherDome.images[0], 2u);
    CHECK_EQ(p->weatherDome.images[1], 3u);
    CHECK(!p->weatherImages[2].cube);
    CHECK(std::strcmp(p->weatherImages[2].name, "sky\\cloud_a") == 0);
    CHECK_EQ(p->weatherImages[2].format, static_cast<uint32_t>(level_weather::Format::BGRA8));
    CHECK_EQ(p->weatherImages[2].byteCount, 64u);
}

TEST(VkDeferredPacket, ResetAndRepack)
{
    vk_deferred::PacketStorage storage;
    std::string error;
    PackInput in = makeInput(false);
    CHECK(packInput(storage, in, error) != nullptr);
    const uint32_t firstImages = storage.packet().modelImageCount;
    storage.reset();
    CHECK_EQ(storage.packet().generation, 0u);
    CHECK_EQ(storage.packet().weatherImageCount, 0u);
    const vk_game::DeferredPacket* p = packInput(storage, in, error);
    CHECK(p != nullptr);
    CHECK(error.empty());
    CHECK_EQ(storage.packet().modelImageCount, firstImages);
    CHECK_EQ(storage.packet().staticGlossCount, 3u);
    CHECK(&storage.packet() == p);
    CHECK_EQ(storage.packet().rigidCount, 1u);
}

TEST(VkDeferredPacket, AbiTwelveMirror)
{
    CHECK_EQ(frozen(vk_game::version), 17u); // 17: V6 HUD (15) and the sun disc (16)
    CHECK(frozen(offsetof(vk_game::Api, createDeferred)) > frozen(offsetof(vk_game::Api, flatFrame)));
    CHECK(frozen(offsetof(vk_game::Api, deferredFrame)) > frozen(offsetof(vk_game::Api, createDeferred)));
    CHECK_EQ(frozen(offsetof(vk_game::Api, deferredFrame)),
        frozen(offsetof(vk_game::Api, createDeferred)) + sizeof(void (__cdecl*)()));
    CHECK_EQ(frozen(vk_game::deferredImageUnused), 0xffffffffu);
}

// ---------------------------------------------------------------------------
// ABI 12 correction tests: Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5).
// ---------------------------------------------------------------------------

namespace
{

bool layerIsEmpty(const vk_game::DeferredWeatherLayer& layer)
{
    return layer.vertices == nullptr && layer.vertexCount == 0u && layer.indices == nullptr &&
        layer.indexCount == 0u && layer.color == 0u && layer.images[0] == 0u && layer.images[1] == 0u;
}

// True when the storage holds the all-zero packet a failed pack or a reset
// leaves behind.
bool storageIsEmpty(const vk_deferred::PacketStorage& storage)
{
    const vk_game::DeferredPacket& p = storage.packet();
    return p.generation == 0u && p.lights == nullptr && p.lightCount == 0u &&
        p.staticMaterial == nullptr && p.staticMaterialCount == 0u &&
        p.staticGloss == nullptr && p.staticGlossCount == 0u &&
        p.staticHemi == nullptr && p.staticHemiCount == 0u && !p.directActive &&
        !p.weatherActive && p.weatherImages == nullptr && p.weatherImageCount == 0u &&
        p.rigid == nullptr && p.rigidCount == 0u && p.skin == nullptr && p.skinCount == 0u &&
        p.hands == nullptr && p.handCount == 0u && p.modelImages == nullptr &&
        p.modelImageCount == 0u && layerIsEmpty(p.weatherSky) && layerIsEmpty(p.weatherDome) &&
        p.weatherEnvironment[0] == 0u && p.weatherEnvironment[1] == 0u;
}

bool accepts(vk_deferred::PacketStorage& storage, const PackInput& in)
{
    std::string error = "stale";
    const vk_game::DeferredPacket* p = packInput(storage, in, error);
    return p != nullptr && p == &storage.packet() && error.empty();
}

// Rejected with exactly this token and the storage left empty.
bool rejects(vk_deferred::PacketStorage& storage, const PackInput& in, const char* token)
{
    std::string error;
    const vk_game::DeferredPacket* p = packInput(storage, in, error);
    return p == nullptr && error == token && storageIsEmpty(storage);
}

// A stale copy of a weather image: same bytes, hash flipped. Structure-only
// validation still passes, rehash validation fails.
std::shared_ptr<const level_weather::Image> staleWeather(const level_weather::Image& source)
{
    auto copy = std::make_shared<level_weather::Image>(source);
    copy->hash ^= 1u;
    return copy;
}

uint32_t& rowsOf(PackInput& in, uint32_t stream, std::size_t ordinal)
{
    if (stream == 0u)
        return in.scene.rigid[ordinal].vertexCount;
    if (stream == 1u)
        return in.scene.skin[ordinal].vertexCount;
    return in.scene.hands[ordinal].vertexCount;
}

// Three bindings per stream with distinct geometry row counts, so a record
// paired with the wrong ordinal or the wrong stream cannot match by accident.
PackInput makeDistinctRows()
{
    PackInput in = makeInput(false, 2u, 0u, 0u, 0u);
    const uint32_t rows[3][3] = {{4u, 6u, 9u}, {5u, 7u, 10u}, {8u, 11u, 12u}};
    for (uint32_t i = 0; i < 3u; ++i)
    {
        in.modelSurface.rigid.push_back(
            makeModelBinding(level_model_surface::Mode::Bump, "rigid", rows[0][i]));
        in.modelSurface.skin.push_back(
            makeModelBinding(level_model_surface::Mode::DetailPN, "skin", rows[1][i]));
        in.modelSurface.hands.push_back(
            makeModelBinding(level_model_surface::Mode::Hud, "hands", rows[2][i]));
    }
    in.scene = makeScene(2u, 3u, 3u, 3u);
    syncDraws(in);
    return in;
}

} // namespace

TEST(VkDeferredPacket, StorageIsNotCopyableOrMovable)
{
    using vk_deferred::PacketStorage;
    CHECK(frozen(std::is_default_constructible_v<PacketStorage>));
    CHECK(frozen(std::is_destructible_v<PacketStorage>));
    CHECK(!frozen(std::is_copy_constructible_v<PacketStorage>));
    CHECK(!frozen(std::is_copy_assignable_v<PacketStorage>));
    CHECK(!frozen(std::is_move_constructible_v<PacketStorage>));
    CHECK(!frozen(std::is_move_assignable_v<PacketStorage>));
    // The ABI records stay plain data.
    CHECK(frozen(std::is_trivially_copyable_v<vk_game::DeferredPacket>));
    CHECK(frozen(std::is_trivially_copyable_v<vk_game::DeferredModelBinding>));
    CHECK(frozen(std::is_trivially_copyable_v<vk_game::DeferredModelImage>));
    CHECK(frozen(std::is_trivially_copyable_v<vk_game::DeferredWeatherImage>));
    CHECK(frozen(std::is_trivially_copyable_v<vk_game::DeferredWeatherLayer>));
    CHECK_EQ(frozen(std::size_t(sizeof(vk_game::DeferredPacket))), std::size_t(656));
}

TEST(VkDeferredPacket, IndependentStoragesDoNotAlias)
{
    PackInput in = makeInput(true, 3u, 2u, 2u, 2u);
    vk_deferred::PacketStorage a;
    vk_deferred::PacketStorage b;
    CHECK(accepts(a, in));
    CHECK(accepts(b, in));
    const vk_game::DeferredPacket& pa = a.packet();
    const vk_game::DeferredPacket& pb = b.packet();
    CHECK(pa.rigid != pb.rigid);
    CHECK(pa.skin != pb.skin);
    CHECK(pa.hands != pb.hands);
    CHECK(pa.modelImages != pb.modelImages);
    CHECK(pa.weatherImages != pb.weatherImages);
    // Borrowed source arrays are shared by design.
    CHECK_EQ(pa.lights, pb.lights);
    CHECK_EQ(pa.staticMaterial, pb.staticMaterial);
    CHECK_EQ(pa.staticHemi, pb.staticHemi);
    const uint32_t keep = pb.modelImageCount;
    a.reset();
    CHECK(storageIsEmpty(a));
    CHECK_EQ(b.packet().rigidCount, 2u);
    CHECK_EQ(b.packet().modelImageCount, keep);
    CHECK(b.packet().rigid != nullptr);
    CHECK_EQ(b.packet().rigid[1].geometryVertexCount, kGeometryRows);
    CHECK_EQ(b.packet().modelImages[b.packet().rigid[0].images[0]].byteCount, 64u);
}

TEST(VkDeferredPacket, BorrowsCallerData)
{
    PackInput in = makeInput(false);
    vk_deferred::PacketStorage storage;
    CHECK(accepts(storage, in));
    const vk_game::DeferredPacket& p = storage.packet();
    CHECK_EQ(p.staticMaterial, in.staticMaterial.data());
    CHECK_EQ(p.staticGloss, in.staticGloss.data());
    CHECK_EQ(p.staticHemi, in.staticHemi.data());
    CHECK_EQ(p.lights, in.lighting.lights.data());
    in.staticMaterial[1] = 1.25f;
    CHECK_EQ(p.staticMaterial[1], 1.25f);
    in.staticHemi[1].image = 5u;
    CHECK_EQ(p.staticHemi[1].image, 5u);
}

TEST(VkDeferredPacket, FixtureRecordsStayBoundAcrossGrowthCopyAndMove)
{
    PackInput in = makeInput(false, 3u, 2u, 2u, 2u);
    CHECK_EQ(in.scene.scene.draws, in.scene.draws.data());
    CHECK_EQ(in.scene.scene.rigid, in.scene.rigid.data());
    CHECK_EQ(in.scene.scene.skin, in.scene.skin.data());
    CHECK_EQ(in.scene.scene.hands, in.scene.hands.data());
    for (std::size_t i = 0; i < 2u; ++i)
    {
        CHECK_EQ(in.scene.rigid[i].vertexCount, in.modelSurface.rigid[i].geometry->vertices.size());
        CHECK_EQ(in.scene.skin[i].vertexCount, in.modelSurface.skin[i].geometry->vertices.size());
        CHECK_EQ(in.scene.hands[i].vertexCount, in.modelSurface.hands[i].geometry->vertices.size());
    }

    // Copy: pointers point into the copy, not the original.
    PackInput copy = in;
    CHECK(copy.scene.scene.rigid != in.scene.scene.rigid);
    CHECK_EQ(copy.scene.scene.rigid, copy.scene.rigid.data());
    CHECK_EQ(copy.scene.scene.skin, copy.scene.skin.data());
    CHECK_EQ(copy.scene.scene.hands, copy.scene.hands.data());
    CHECK_EQ(copy.scene.scene.draws, copy.scene.draws.data());

    // The copy stays valid after the original is gone.
    {
        PackInput temp = makeInput(false, 3u, 2u, 2u, 2u);
        PackInput survivor = temp;
        temp = makeInput(false, 0u, 0u, 0u, 0u);
        vk_deferred::PacketStorage storage;
        CHECK(accepts(storage, survivor));
    }

    // Move: pointers follow the moved-to vectors.
    PackInput moved = std::move(copy);
    CHECK_EQ(moved.scene.scene.rigid, moved.scene.rigid.data());
    CHECK_EQ(moved.scene.scene.skin, moved.scene.skin.data());
    CHECK_EQ(moved.scene.scene.hands, moved.scene.hands.data());
    CHECK_EQ(moved.scene.scene.draws, moved.scene.draws.data());
    PackInput assigned;
    assigned = std::move(moved);
    CHECK_EQ(assigned.scene.scene.rigid, assigned.scene.rigid.data());
    vk_deferred::PacketStorage storage;
    CHECK(accepts(storage, assigned));
    CHECK_EQ(storage.packet().rigidCount, 2u);
    CHECK_EQ(storage.packet().skinCount, 2u);
    CHECK_EQ(storage.packet().handCount, 2u);

    // A pointer a test nulled on purpose stays null across a copy.
    PackInput nulled = in;
    nulled.scene.scene.skin = nullptr;
    PackInput nulledCopy = nulled;
    CHECK(nulledCopy.scene.scene.skin == nullptr);
    CHECK_EQ(nulledCopy.scene.scene.rigid, nulledCopy.scene.rigid.data());
}

TEST(VkDeferredPacket, NativeRecordGrowthKeepsPairing)
{
    PackInput in = makeInput(false, 3u, 1u, 1u, 1u);
    const vk_game::RigidDraw* before = in.scene.rigid.data();
    const std::size_t grown = 1000u;
    for (std::size_t i = 1; i < grown; ++i)
    {
        in.modelSurface.rigid.push_back(makeModelBinding(level_model_surface::Mode::Bump, "rigid",
            kGeometryRows + static_cast<uint32_t>(i % 5u)));
        in.scene.rigid.push_back(vk_game::RigidDraw{});
        in.scene.rigid.back().vertexCount =
            static_cast<uint32_t>(in.modelSurface.rigid.back().geometry->vertices.size());
    }
    CHECK(in.scene.rigid.data() != before); // the vector really reallocated
    in.scene.scene.rigidCount = static_cast<uint32_t>(grown);
    in.scene.bind();
    vk_deferred::PacketStorage storage;
    CHECK(accepts(storage, in));
    const vk_game::DeferredPacket& p = storage.packet();
    CHECK_EQ(p.rigidCount, static_cast<uint32_t>(grown));
    for (std::size_t i = 0; i < grown; ++i)
        CHECK_EQ(p.rigid[i].geometryVertexCount, in.scene.rigid[i].vertexCount);

    // One wrong record deep in the grown stream is found.
    in.scene.rigid[grown - 1u].vertexCount += 1u;
    CHECK(rejects(storage, in, "model_binding_invalid"));
    in.scene.rigid[grown - 1u].vertexCount -= 1u;
    CHECK(accepts(storage, in));
}

TEST(VkDeferredPacket, PerStreamVertexCountsMatchSameOrdinal)
{
    vk_deferred::PacketStorage storage;
    PackInput in = makeDistinctRows();
    CHECK(accepts(storage, in));
    CHECK_EQ(storage.packet().rigid[2].geometryVertexCount, 9u);
    CHECK_EQ(storage.packet().skin[1].geometryVertexCount, 7u);
    CHECK_EQ(storage.packet().hands[0].geometryVertexCount, 8u);

    for (uint32_t stream = 0; stream < 3u; ++stream)
    {
        for (std::size_t ordinal = 0; ordinal < 3u; ++ordinal)
        {
            uint32_t& rows = rowsOf(in, stream, ordinal);
            const uint32_t good = rows;
            rows = good + 1u;
            CHECK(rejects(storage, in, "model_binding_invalid"));
            rows = good - 1u;
            CHECK(rejects(storage, in, "model_binding_invalid"));
            rows = 0u;
            CHECK(rejects(storage, in, "model_binding_invalid"));
            rows = std::numeric_limits<uint32_t>::max();
            CHECK(rejects(storage, in, "model_binding_invalid"));
            rows = good;
            CHECK(accepts(storage, in));
        }
        // Swapped records between two ordinals of the same stream.
        std::swap(rowsOf(in, stream, 0u), rowsOf(in, stream, 1u));
        CHECK(rejects(storage, in, "model_binding_invalid"));
        std::swap(rowsOf(in, stream, 0u), rowsOf(in, stream, 1u));
        CHECK(accepts(storage, in));
    }

    // Streams do not borrow each other's records: hands must match
    // scene.hands, not scene.skin or scene.rigid.
    in.scene.hands[0].vertexCount = in.scene.skin[0].vertexCount;
    CHECK(rejects(storage, in, "model_binding_invalid"));
    in.scene.hands[0].vertexCount = in.scene.rigid[0].vertexCount;
    CHECK(rejects(storage, in, "model_binding_invalid"));
    in.scene.hands[0].vertexCount = 8u;
    CHECK(accepts(storage, in));

    // The scene count control still precedes the per-record check.
    in.scene.scene.rigidCount = 2u;
    CHECK(rejects(storage, in, "model_rigid_count"));
    in.scene.scene.rigidCount = 3u;
    CHECK(accepts(storage, in));
}

TEST(VkDeferredPacket, GeometryRowsFollowRealBinding)
{
    // The packer validates the binding's own geometry against the scene
    // record, so a binding whose replica really has a different size than its
    // N6 draw is rejected even when the scene record is internally plausible.
    vk_deferred::PacketStorage storage;
    PackInput in = makeInput(false);
    in.modelSurface.skin[0].geometry = std::make_shared<const level_model_surface::Geometry>(makeGeometry(5u));
    CHECK(rejects(storage, in, "model_binding_invalid"));
    in.scene.skin[0].vertexCount = 5u;
    CHECK(accepts(storage, in));
    CHECK_EQ(storage.packet().skin[0].geometryVertexCount, 5u);
    CHECK_EQ(storage.packet().rigid[0].geometryVertexCount, kGeometryRows);
}

TEST(VkDeferredPacket, NullSceneStreamsFailWhenCountIsNonzero)
{
    vk_deferred::PacketStorage storage;
    PackInput in = makeInput(false, 3u, 1u, 1u, 1u);
    const level_view::Draw* draws = in.scene.scene.draws;
    const vk_game::RigidDraw* rigid = in.scene.scene.rigid;
    const vk_game::SkinDraw* skin = in.scene.scene.skin;
    const vk_game::SkinDraw* hands = in.scene.scene.hands;
    CHECK(accepts(storage, in));

    in.scene.scene.draws = nullptr;
    CHECK(rejects(storage, in, "scene_draws_missing"));
    in.scene.scene.draws = draws;
    CHECK(accepts(storage, in));

    in.scene.scene.rigid = nullptr;
    CHECK(rejects(storage, in, "scene_rigid_missing"));
    in.scene.scene.rigid = rigid;
    CHECK(accepts(storage, in));

    in.scene.scene.skin = nullptr;
    CHECK(rejects(storage, in, "scene_skin_missing"));
    in.scene.scene.skin = skin;
    CHECK(accepts(storage, in));

    in.scene.scene.hands = nullptr;
    CHECK(rejects(storage, in, "scene_hands_missing"));
    in.scene.scene.hands = hands;
    CHECK(accepts(storage, in));

    // A missing array never masks a count disagreement.
    in.scene.scene.rigid = nullptr;
    in.scene.scene.rigidCount = 0u;
    CHECK(rejects(storage, in, "model_rigid_count"));
}

TEST(VkDeferredPacket, SceneArrayPresenceMatrix)
{
    // Every combination of which scene counts are nonzero and which scene
    // arrays are null: rejected exactly when a nonzero count lost its array
    // (first violation in draws, rigid, skin, hands order); zero counts never
    // require an array (active-empty forms, with or without a stray pointer).
    vk_deferred::PacketStorage storage;
    static const level_view::Draw strayDraw{};
    static const vk_game::RigidDraw strayRigid{};
    static const vk_game::SkinDraw straySkin{};
    for (uint32_t used = 0; used < 16u; ++used)
    {
        for (uint32_t nulled = 0; nulled < 16u; ++nulled)
        {
            PackInput in = makeInput(false, (used & 1u) ? 2u : 0u, (used & 2u) ? 1u : 0u,
                (used & 4u) ? 1u : 0u, (used & 8u) ? 1u : 0u);
            if (nulled & 1u)
                in.scene.scene.draws = nullptr;
            if (nulled & 2u)
                in.scene.scene.rigid = nullptr;
            if (nulled & 4u)
                in.scene.scene.skin = nullptr;
            if (nulled & 8u)
                in.scene.scene.hands = nullptr;
            const uint32_t broken = used & nulled;
            if (broken == 0u)
            {
                CHECK(accepts(storage, in));
                continue;
            }
            const char* token = (broken & 1u) ? "scene_draws_missing"
                : (broken & 2u) ? "scene_rigid_missing"
                : (broken & 4u) ? "scene_skin_missing"
                                : "scene_hands_missing";
            CHECK(rejects(storage, in, token));
        }
    }
    // Zero counts with stray non-null pointers are equally fine.
    PackInput empty = makeInput(false, 0u, 0u, 0u, 0u);
    empty.scene.scene.draws = &strayDraw;
    empty.scene.scene.rigid = &strayRigid;
    empty.scene.scene.skin = &straySkin;
    empty.scene.scene.hands = &straySkin;
    CHECK(accepts(storage, empty));
    CHECK_EQ(storage.packet().rigidCount, 0u);
    CHECK_EQ(storage.packet().staticMaterialCount, 0u);
}

TEST(VkDeferredPacket, StaticMaterialRange)
{
    vk_deferred::PacketStorage storage;
    const float maxWord = 4.0f / 3.0f;
    const float accepted[] = {0.f, 0.1f, 1.f, maxWord};
    for (float word : accepted)
    {
        PackInput in = makeInput(false);
        in.staticMaterial.back() = word;
        CHECK(accepts(storage, in));
        CHECK_EQ(storage.packet().staticMaterial[2], word);
    }
    const float outOfRange[] = {-0.1f, -std::numeric_limits<float>::min(), 1.5f, 2.f,
        std::nextafter(maxWord, 2.f), 1.0e9f, -1.0e9f};
    for (float word : outOfRange)
    {
        for (std::size_t slot = 0; slot < 3u; ++slot)
        {
            PackInput in = makeInput(false);
            in.staticMaterial[slot] = word;
            CHECK(rejects(storage, in, "static_material_range"));
        }
    }
    const float nonFinite[] = {std::numeric_limits<float>::quiet_NaN(),
        std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
    for (float word : nonFinite)
    {
        PackInput in = makeInput(false);
        in.staticMaterial[0] = word;
        CHECK(rejects(storage, in, "static_material_finite"));
    }
    // Recovery after a rejected material word.
    PackInput good = makeInput(false);
    CHECK(accepts(storage, good));
}

// Claude Sonnet 5.6: a weather image's further mip levels travel with it.
TEST(VkDeferredPacket, WeatherMipLevelsArePacked)
{
    PackInput in = makeInput(true);
    level_weather::Image cloud = makeFlat("sky\\cloud_mips");
    cloud.extraLevels = 1;
    cloud.mips.assign(level_weather::detail::extraByteCount(cloud.format, cloud.size, cloud.cube, 1), 7);
    in.weather.dome.images[0] = std::make_shared<const level_weather::Image>(cloud);
    vk_deferred::PacketStorage storage;
    CHECK(accepts(storage, in));
    const vk_game::DeferredPacket& packet = storage.packet();
    const vk_game::DeferredWeatherImage& packed = packet.weatherImages[packet.weatherDome.images[0]];
    CHECK(packed.extraLevels == 1u);
    CHECK(packed.mipByteCount == cloud.mips.size());
    CHECK(packed.mips == in.weather.dome.images[0]->mips.data());
    CHECK(packet.weatherImages[packet.weatherDome.images[1]].mips == nullptr);
}

TEST(VkDeferredPacket, SampledWeatherRehash)
{
    vk_deferred::PacketStorage storage;
    const int32_t sampled[] = {0, 1, 80, std::numeric_limits<int32_t>::max()};
    const int32_t unsampled[] = {-1, -2, std::numeric_limits<int32_t>::min()};

    // Controls: valid hashes pass on every view kind.
    for (int32_t play : sampled)
    {
        PackInput in = makeInput(true);
        in.scene.scene.capturePlay = play;
        CHECK(level_weather::validate(in.weather, true));
        CHECK(accepts(storage, in));
    }
    for (int32_t play : unsampled)
    {
        PackInput in = makeInput(true);
        in.scene.scene.capturePlay = play;
        CHECK(accepts(storage, in));
    }

    // One stale image at a time: sky, environment-only, dome 2D layer.
    enum Slot
    {
        SkyFirst,
        SkySecond,
        EnvironmentOnly,
        DomeFirst,
        DomeSecond,
        SlotCount
    };
    for (uint32_t slot = 0; slot < SlotCount; ++slot)
    {
        const auto stale = [&](PackInput& in) {
            switch (slot)
            {
            case SkyFirst:
                in.weather.sky.images[0] = staleWeather(*in.weather.sky.images[0]);
                in.weather.environment[0] = in.weather.sky.images[0];
                break;
            case SkySecond:
                in.weather.sky.images[1] = staleWeather(*in.weather.sky.images[1]);
                in.weather.environment[1] = in.weather.sky.images[1];
                break;
            case EnvironmentOnly:
                in.weather.environment[1] = staleWeather(makeCube("sky\\environment_only"));
                break;
            case DomeFirst:
                in.weather.dome.images[0] = staleWeather(*in.weather.dome.images[0]);
                break;
            default:
                in.weather.dome.images[1] = staleWeather(*in.weather.dome.images[1]);
                break;
            }
        };
        for (int32_t play : unsampled)
        {
            PackInput in = makeInput(true);
            stale(in);
            in.scene.scene.capturePlay = play;
            CHECK(level_weather::validate(in.weather, false));
            CHECK(!level_weather::validate(in.weather, true));
            CHECK(accepts(storage, in)); // structure-only on unsampled views
        }
        for (int32_t play : sampled)
        {
            PackInput in = makeInput(true);
            stale(in);
            in.scene.scene.capturePlay = play;
            CHECK(rejects(storage, in, "weather_sample_invalid"));
        }
    }

    // Structural problems keep their original token on sampled views.
    PackInput structural = makeInput(false);
    structural.weather.clouds = true;
    structural.scene.scene.capturePlay = 0;
    CHECK(rejects(storage, structural, "weather_invalid"));

    // Recovery after a rejected sampled frame.
    PackInput good = makeInput(true);
    good.scene.scene.capturePlay = 0;
    CHECK(accepts(storage, good));
}

TEST(VkDeferredPacket, ModelImageHashesAreNotRehashed)
{
    // The model hash rules are unchanged: validateBinding runs with
    // rehash=false on every view kind, sampled or not.
    vk_deferred::PacketStorage storage;
    for (int32_t play : {-1, 0, 80})
    {
        PackInput in = makeInput(false);
        in.scene.scene.capturePlay = play;
        auto stale = std::make_shared<level_model_surface::Image>(*in.modelSurface.rigid[0].images[0]);
        stale->hash ^= 1u;
        in.modelSurface.rigid[0].images[0] = stale;
        CHECK(accepts(storage, in));
        CHECK_EQ(storage.packet().modelImages[storage.packet().rigid[0].images[0]].hash, stale->hash);
    }
}

TEST(VkDeferredPacket, ActiveEmptyStaysAcceptedOnEveryViewKind)
{
    vk_deferred::PacketStorage storage;
    for (int32_t play : {-1, 0, 80})
    {
        PackInput in = makeInput(false, 0u, 0u, 0u, 0u);
        in.lighting.lights.clear();
        in.scene.scene.capturePlay = play;
        CHECK(accepts(storage, in));
        const vk_game::DeferredPacket& p = storage.packet();
        CHECK_EQ(p.generation, kGeneration);
        CHECK_EQ(p.lightCount, 0u);
        CHECK_EQ(p.staticMaterialCount, 0u);
        CHECK_EQ(p.staticGlossCount, 0u);
        CHECK_EQ(p.staticHemiCount, 0u);
        CHECK(p.staticHemi == nullptr);
        CHECK_EQ(p.rigidCount, 0u);
        CHECK_EQ(p.skinCount, 0u);
        CHECK_EQ(p.handCount, 0u);
        CHECK_EQ(p.modelImageCount, 0u);
        CHECK(p.weatherActive && p.directActive);
        CHECK_EQ(p.weatherImageCount, 2u);
    }
    // Draws without any animated stream, and animated streams without draws.
    PackInput drawsOnly = makeInput(false, 3u, 0u, 0u, 0u);
    CHECK(accepts(storage, drawsOnly));
    CHECK_EQ(storage.packet().staticMaterialCount, 3u);
    CHECK(storage.packet().rigid == nullptr || storage.packet().rigidCount == 0u);
    PackInput modelsOnly = makeInput(false, 0u, 1u, 1u, 1u);
    CHECK(accepts(storage, modelsOnly));
    CHECK_EQ(storage.packet().rigidCount, 1u);
    CHECK_EQ(storage.packet().staticMaterialCount, 0u);
}

TEST(VkDeferredPacket, ResetKeepsCapacityAndRecoversFromEveryFailure)
{
    vk_deferred::PacketStorage storage;
    PackInput in = makeInput(false, 3u, 200u, 200u, 40u);
    CHECK(accepts(storage, in));
    const vk_game::DeferredPacket first = storage.packet();
    CHECK_EQ(first.rigidCount, 200u);
    CHECK(first.modelImageCount > 0u);

    // reset() clears the packet but keeps the metadata capacity: a repack of
    // the same input reuses the same arrays (no reallocation was needed).
    storage.reset();
    CHECK(storageIsEmpty(storage));
    // Decoy allocations of exactly the metadata block sizes: if reset() had
    // released a block, a decoy would take it and the repack below could not
    // land on the same address by allocator luck.
    std::vector<std::vector<vk_game::DeferredModelBinding>> decoyBindings;
    std::vector<std::vector<vk_game::DeferredModelImage>> decoyImages;
    for (uint32_t i = 0; i < 6u; ++i)
    {
        decoyBindings.emplace_back(200u);
        decoyBindings.emplace_back(40u);
        decoyImages.emplace_back(first.modelImageCount);
    }
    CHECK(accepts(storage, in));
    CHECK_EQ(storage.packet().rigid, first.rigid);
    CHECK_EQ(storage.packet().skin, first.skin);
    CHECK_EQ(storage.packet().hands, first.hands);
    CHECK_EQ(storage.packet().modelImages, first.modelImages);
    CHECK_EQ(storage.packet().weatherImages, first.weatherImages);
    CHECK_EQ(storage.packet().modelImageCount, first.modelImageCount);

    // Each failure kind leaves the storage empty, keeps capacity, and the
    // next valid pack recovers into the same arrays.
    const auto failAndRecover = [&](PackInput bad, const char* token) {
        CHECK(rejects(storage, bad, token));
        CHECK(accepts(storage, in));
        CHECK_EQ(storage.packet().rigid, first.rigid);
        CHECK_EQ(storage.packet().skin, first.skin);
        CHECK_EQ(storage.packet().hands, first.hands);
        CHECK_EQ(storage.packet().modelImages, first.modelImages);
        CHECK_EQ(storage.packet().rigidCount, 200u);
        CHECK_EQ(storage.packet().modelImageCount, first.modelImageCount);
    };
    PackInput lastRows = in;
    lastRows.scene.hands[39].vertexCount += 1u;
    failAndRecover(lastRows, "model_binding_invalid");
    PackInput nulled = in;
    nulled.scene.scene.skin = nullptr;
    failAndRecover(nulled, "scene_skin_missing");
    PackInput material = in;
    material.staticMaterial[2] = 1.5f;
    failAndRecover(material, "static_material_range");
    PackInput sampled = in;
    sampled.scene.scene.capturePlay = 0;
    sampled.weather.sky.images[1] = staleWeather(*sampled.weather.sky.images[1]);
    failAndRecover(sampled, "weather_sample_invalid");
    PackInput generation = in;
    generation.scene.scene.generation = kGeneration + 1u;
    failAndRecover(generation, "generation_mismatch");

    // A smaller frame after a larger one, then the large one again.
    PackInput small = makeInput(false, 1u, 1u, 1u, 1u);
    CHECK(accepts(storage, small));
    CHECK_EQ(storage.packet().rigidCount, 1u);
    CHECK(accepts(storage, in));
    CHECK_EQ(storage.packet().rigid, first.rigid);
    CHECK_EQ(storage.packet().rigidCount, 200u);

    // Alternating frames never leak state between packs.
    PackInput bad = in;
    bad.scene.rigid[0].vertexCount = 1u;
    for (uint32_t i = 0; i < 20u; ++i)
    {
        CHECK(rejects(storage, bad, "model_binding_invalid"));
        CHECK(accepts(storage, in));
    }
}

// ---------------------------------------------------------------------------
// ABI 12 static hemisphere tests: the pack-side staticHemi guards and
// publish rules plus the vk_deferred::resolveHemi resolver over real fixture
// catalogs built through the level_catalog / level_texture / level_surface
// public APIs (the same shape as tests/test_level_hemi.cpp). Pack-side
// fixtures feed legitimate synthetic bindings; catalog classification always
// goes through the unchanged level_hemi::resolve exactly as the engine will
// call it before packing. By GLM 5.3 Flash (Z.ai, model ID glm-5.3-flash,
// T3 Code), 14 December 2026, to the brief by GPT-6.3 Astra (Codex). The
// shared level_*.h contracts arrive over the include path and are never
// copied into this deliverable. CPU only.
// ---------------------------------------------------------------------------

namespace
{

constexpr uint32_t kHemiBase = 0u;
constexpr uint32_t kHemiMask = 1u;
constexpr uint32_t kHemiLmap = 2u;
constexpr uint32_t kHemiNames = 5u; // base, mask, lmap, detail_a, detail_b

uint32_t asUint(level_hemi::Source source)
{
    return static_cast<uint32_t>(source);
}

bool sameBindings(const std::vector<level_hemi::Binding>& a,
    const std::vector<level_hemi::Binding>& b)
{
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if (a[i].source != b[i].source || a[i].image != b[i].image)
            return false;
    }
    return true;
}

// resolveHemi must reject with exactly `token` and leave the caller's
// vector equal to `before`.
bool hemiRejects(const vk_game::FlatScene& scene, uint32_t textureCount,
    const std::vector<level_hemi::Binding>& before, const char* token)
{
    std::vector<level_hemi::Binding> out = before;
    const char* error = "stale";
    const bool ok = vk_deferred::resolveHemi(scene, textureCount, out, error);
    return !ok && error != nullptr && std::strcmp(error, token) == 0 &&
        sameBindings(out, before);
}

// resolveHemi must succeed with a null error token.
bool hemiResolves(const vk_game::FlatScene& scene, uint32_t textureCount,
    std::vector<level_hemi::Binding>& out)
{
    const char* error = "stale";
    const bool ok = vk_deferred::resolveHemi(scene, textureCount, out, error);
    return ok && error == nullptr;
}

void resetHemiCatalogs()
{
    level_surface::instance() = level_surface::Catalog{};
    level_catalog::instance() = level_catalog::Catalog{};
    level_texture::instance() = level_texture::Catalog{};
}

using level_geometry::Color4x8;
using level_geometry::ElementUsage;
using level_geometry::ElementType;
using level_geometry::Float3;
using level_geometry::Short2;
using level_geometry::Short4;
using level_geometry::TexCoord;
using level_geometry::VertexLayout;

uint32_t addLayoutElement(VertexLayout& layout, ElementType type, ElementUsage usage,
    uint8_t usageIndex, uint16_t offset)
{
    const uint32_t index = layout.elementCount++;
    layout.elements[index] = {0, type, usage, usageIndex, 0, offset};
    return index;
}

// Static 32-byte layout: position, packed basis, UV0 Short2 at uv0Offset.
VertexLayout hemiStaticLayout(uint16_t uv0Offset = 24)
{
    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    addLayoutElement(layout, ElementType::Float3, ElementUsage::Position, 0, 0);
    addLayoutElement(layout, ElementType::Color4x8, ElementUsage::Normal, 0, 12);
    addLayoutElement(layout, ElementType::Color4x8, ElementUsage::Tangent, 0, 16);
    addLayoutElement(layout, ElementType::Color4x8, ElementUsage::Binormal, 0, 20);
    addLayoutElement(layout, ElementType::Short2, ElementUsage::TexCoord, 0, uv0Offset);
    return layout;
}

// Static layout plus exactly one UV1 element: the real lightmap layout.
VertexLayout hemiLightmapLayout(ElementType uv1Type = ElementType::Short2,
    uint16_t uv1Offset = 28)
{
    VertexLayout layout = hemiStaticLayout();
    addLayoutElement(layout, uv1Type, ElementUsage::TexCoord, 1, uv1Offset);
    return layout;
}

VertexLayout hemiLightmapLayoutWithSecondUv1()
{
    VertexLayout layout = hemiLightmapLayout();
    addLayoutElement(layout, ElementType::Short2, ElementUsage::TexCoord, 1, 28);
    return layout;
}

// Foliage tree layout: Short4 TEXCOORD0 at 24.
VertexLayout hemiTreeLayout()
{
    VertexLayout layout{};
    layout.stride = 32;
    layout.vertexCount = 8;
    addLayoutElement(layout, ElementType::Float3, ElementUsage::Position, 0, 0);
    addLayoutElement(layout, ElementType::Color4x8, ElementUsage::Normal, 0, 12);
    addLayoutElement(layout, ElementType::Color4x8, ElementUsage::Tangent, 0, 16);
    addLayoutElement(layout, ElementType::Color4x8, ElementUsage::Binormal, 0, 20);
    addLayoutElement(layout, ElementType::Short4, ElementUsage::TexCoord, 0, 24);
    return layout;
}

void makeHemiTextureCatalog(
    const std::vector<std::string>& names, const std::vector<std::vector<uint32_t>>& shaderSlots)
{
    auto& tex = level_texture::instance();
    tex = level_texture::Catalog{};
    tex.names = names;
    tex.materials.reserve(shaderSlots.size());
    for (const std::vector<uint32_t>& slots : shaderSlots)
    {
        level_texture::Material material{};
        material.family = "default";
        material.textures = slots;
        tex.materials.push_back(material);
    }
    tex.ready = true;
}

// One normal-set VB/IB pair with `layout` and one visual of `visualType`
// bound to shader id 1, covering the full 8-vertex / 12-index range.
void makeHemiSingleVisualCatalog(const VertexLayout& layout, uint32_t visualType)
{
    auto& cat = level_catalog::instance();
    cat.clear();

    const std::vector<unsigned char> vbData(8u * 32u, 0);
    const std::vector<unsigned char> ibData(12u * 2u, 0);

    if (!cat.begin(false) || !cat.beginShaders(2u) || !cat.addShader(0u, "") ||
        !cat.addShader(1u, "default/zone") || !cat.beginVertexBuffers(false, 1u) ||
        !cat.beginVertexBuffers(true, 0u) ||
        !cat.addVertexBuffer(false, 0u, layout, vbData.data(),
            static_cast<uint32_t>(vbData.size()), false, 0u) ||
        !cat.beginIndexBuffers(false, 1u) || !cat.beginIndexBuffers(true, 0u) ||
        !cat.addIndexBuffer(false, 0u, 12u, ibData.data(),
            static_cast<uint32_t>(ibData.size()), false, 0u) ||
        !cat.beginGlobalSWIs(0u))
        return;

    level_catalog::VisualEntry v{};
    v.levelIndex = 0u;
    v.type = visualType;
    v.shaderId = 1u;
    v.normal.ref.valid = true;
    v.normal.ref.vbId = 0u;
    v.normal.ref.ibId = 0u;
    v.normal.ref.vBase = 0u;
    v.normal.ref.vCount = 8u;
    v.normal.ref.iBase = 0u;
    v.normal.ref.iCount = 12u;
    v.normal.ref.lodCount = 0u;
    cat.addVisual(v, nullptr, 0u, nullptr, 0u);
    cat.finalize();
}

// Surface bindings for shader ids 1..kinds.size(), each with the base image
// in all six slots (only images[0] is read by the hemisphere seam).
void makeHemiSurfaceCatalog(const std::vector<level_surface::Kind>& kinds)
{
    auto& surf = level_surface::instance();
    surf = level_surface::Catalog{};
    surf.materials.push_back(level_surface::Binding{}); // shader id 0 reserved
    for (level_surface::Kind kind : kinds)
    {
        level_surface::Binding b{};
        b.kind = kind;
        for (uint32_t i = 0; i < 6u; ++i)
            b.images[i] = kHemiBase;
        b.scale = 1.0f;
        b.alphaRef = kind == level_surface::Kind::Cutout ? 0.5f : 0.0f;
        surf.materials.push_back(b);
    }
    surf.ready = true;
}

level_view::Draw makeHemiDraw(uint32_t ordinal, uint32_t visual, uint32_t material, uint32_t vb)
{
    level_view::Draw d{};
    d.ordinal = ordinal;
    d.visual = visual;
    d.material = material;
    d.vb = vb;
    d.ib = vb;
    d.stride = 32u;
    d.baseVertex = 0u;
    d.vertexCount = 8u;
    d.firstIndex = 0u;
    d.indexCount = 12u;
    return d;
}

// The one-draw scene used by the negative resolver cases: material 1, the
// single visual, normal-set VB 0. The draw lives at static storage so the
// borrowed scene pointer stays valid for the whole run.
vk_game::FlatScene makeHemiScene1()
{
    static const level_view::Draw draw = makeHemiDraw(0u, 0u, 1u, 0u);
    vk_game::FlatScene scene{};
    scene.generation = kGeneration;
    scene.capturePlay = -1;
    scene.draws = &draw;
    scene.count = 1u;
    return scene;
}

// The whole valid fixture: real tiny catalogs with four draw classes.
// Shader 1 carries the third-slot 'lmap' trigger, shader 2 is a plain
// terrain material and shader 3 a plain base material. Normal-set VB 0
// carries the lightmap layout (UV0 at 24, UV1 at 28) and VB 1 the tree
// layout. Ordinal i of the scene names draw class i, so the resolved
// entries prove the ordinal==index mapping.
struct HemiFixture
{
    std::vector<level_view::Draw> draws;
    vk_game::FlatScene scene{};
};

HemiFixture makeHemiFixture()
{
    resetHemiCatalogs();
    makeHemiTextureCatalog({"base", "mask", "lmap", "detail_a", "detail_b"},
        {{}, {kHemiBase, kHemiMask, kHemiLmap}, {kHemiBase, kHemiMask},
            {kHemiBase, kHemiMask}});
    makeHemiSurfaceCatalog(
        {level_surface::Kind::Base, level_surface::Kind::Terrain, level_surface::Kind::Base});

    auto& cat = level_catalog::instance();
    cat.clear();
    const std::vector<unsigned char> vbData(8u * 32u, 0);
    const std::vector<unsigned char> ibData(12u * 2u, 0);
    if (!cat.begin(false) || !cat.beginShaders(4u) || !cat.addShader(0u, "") ||
        !cat.addShader(1u, "default/zone") || !cat.addShader(2u, "default/terrain") ||
        !cat.addShader(3u, "default/plain") || !cat.beginVertexBuffers(false, 2u) ||
        !cat.beginVertexBuffers(true, 0u) ||
        !cat.addVertexBuffer(false, 0u, hemiLightmapLayout(), vbData.data(),
            static_cast<uint32_t>(vbData.size()), false, 0u) ||
        !cat.addVertexBuffer(false, 1u, hemiTreeLayout(), vbData.data(),
            static_cast<uint32_t>(vbData.size()), false, 0u) ||
        !cat.beginIndexBuffers(false, 2u) || !cat.beginIndexBuffers(true, 0u) ||
        !cat.addIndexBuffer(false, 0u, 12u, ibData.data(),
            static_cast<uint32_t>(ibData.size()), false, 0u) ||
        !cat.addIndexBuffer(false, 1u, 12u, ibData.data(),
            static_cast<uint32_t>(ibData.size()), false, 0u) ||
        !cat.beginGlobalSWIs(0u))
        return HemiFixture{};

    struct Spec
    {
        uint32_t shader;
        uint32_t type;
        uint32_t vb;
    };
    constexpr Spec specs[4] = {
        {1u, 0u, 0u},                         // lightmapped base draw
        {3u, level_surface::kTreeTypeST, 1u}, // plain tree draw (foliage mode)
        {2u, 0u, 0u},                         // terrain draw
        {3u, 0u, 0u},                         // plain vertex-lit draw
    };
    HemiFixture fixture;
    for (uint32_t i = 0; i < 4u; ++i)
    {
        level_catalog::VisualEntry v{};
        v.levelIndex = i;
        v.type = specs[i].type;
        v.shaderId = specs[i].shader;
        v.normal.ref.valid = true;
        v.normal.ref.vbId = specs[i].vb;
        v.normal.ref.ibId = specs[i].vb;
        v.normal.ref.vBase = 0u;
        v.normal.ref.vCount = 8u;
        v.normal.ref.iBase = 0u;
        v.normal.ref.iCount = 12u;
        v.normal.ref.lodCount = 0u;
        cat.addVisual(v, nullptr, 0u, nullptr, 0u);
        fixture.draws.push_back(makeHemiDraw(i, i, specs[i].shader, specs[i].vb));
    }
    cat.finalize();
    level_surface::instance().foliage = true;

    fixture.scene.generation = kGeneration;
    fixture.scene.capturePlay = -1;
    fixture.scene.draws = fixture.draws.data();
    fixture.scene.count = static_cast<uint32_t>(fixture.draws.size());
    return fixture;
}

} // namespace

TEST(VkDeferredPacket, StaticHemiRoundtrip)
{
    PackInput in = makeInput(false);
    CHECK_EQ(in.staticHemi.size(), std::size_t(3u));
    vk_deferred::PacketStorage storage;
    std::string error;
    const vk_game::DeferredPacket* p = packInput(storage, in, error);
    CHECK(p != nullptr);
    if (!p)
        return;
    CHECK(error.empty());
    CHECK_EQ(p->staticHemiCount, 3u);
    CHECK_EQ(p->staticHemi, in.staticHemi.data());
    for (uint32_t i = 0; i < 3u; ++i)
    {
        // Entry i is the binding the fixture built for draw ordinal i.
        CHECK_EQ(asUint(in.staticHemi[i].source),
            asUint(i % 2u == 0u ? level_hemi::Source::Vertex : level_hemi::Source::Lightmap));
        CHECK_EQ(in.staticHemi[i].image, i % kTextureCount);
        CHECK_EQ(asUint(p->staticHemi[i].source), asUint(in.staticHemi[i].source));
        CHECK_EQ(p->staticHemi[i].image, in.staticHemi[i].image);
    }
}

TEST(VkDeferredPacket, StaticHemiCountDense)
{
    vk_deferred::PacketStorage storage;
    // The stream is ordinal-dense over exactly the scene draw list: any
    // other extent fails closed.
    PackInput longStream = makeInput(false);
    longStream.staticHemi.push_back(longStream.staticHemi.back());
    CHECK(rejects(storage, longStream, "static_hemi_count"));
    PackInput shortStream = makeInput(false);
    shortStream.staticHemi.pop_back();
    CHECK(rejects(storage, shortStream, "static_hemi_count"));
    // An empty scene with a stray nonempty stream keeps failing.
    PackInput stray = makeInput(false, 0u, 0u, 0u, 0u);
    stray.staticHemi.push_back(level_hemi::Binding{});
    CHECK(rejects(storage, stray, "static_hemi_count"));
    // The dense stream follows scene.count changes.
    PackInput one = makeInput(false, 1u, 0u, 0u, 0u);
    CHECK_EQ(one.staticHemi.size(), std::size_t(1u));
    CHECK(accepts(storage, one));
    CHECK_EQ(storage.packet().staticHemiCount, 1u);
}

TEST(VkDeferredPacket, StaticHemiSourceEnum)
{
    vk_deferred::PacketStorage storage;
    // Only the four defined level_hemi::Source words pass.
    for (uint32_t word : {4u, 5u, 99u, 0x80000000u, 0xffffffffu})
    {
        PackInput in = makeInput(false);
        in.staticHemi[1].source = static_cast<level_hemi::Source>(word);
        CHECK(rejects(storage, in, "static_hemi_source"));
    }
    for (uint32_t word : {0u, 1u, 2u, 3u})
    {
        PackInput in = makeInput(false);
        for (level_hemi::Binding& binding : in.staticHemi)
            binding.source = static_cast<level_hemi::Source>(word);
        CHECK(accepts(storage, in));
        CHECK_EQ(asUint(storage.packet().staticHemi[2].source), word);
    }
}

TEST(VkDeferredPacket, StaticHemiImageRange)
{
    vk_deferred::PacketStorage storage;
    // Every texture id must fall below the resolved level texture count.
    PackInput atCount = makeInput(false);
    atCount.staticHemi[2].image = kTextureCount;
    CHECK(rejects(storage, atCount, "static_hemi_image"));
    PackInput beyond = makeInput(false);
    beyond.staticHemi[2].image = kTextureCount + 40u;
    CHECK(rejects(storage, beyond, "static_hemi_image"));
    PackInput sentinel = makeInput(false);
    sentinel.staticHemi[2].image = 0xffffffffu;
    CHECK(rejects(storage, sentinel, "static_hemi_image"));
    PackInput last = makeInput(false);
    last.staticHemi[2].image = kTextureCount - 1u;
    CHECK(accepts(storage, last));
    CHECK_EQ(storage.packet().staticHemi[2].image, kTextureCount - 1u);

    // textureCount is consumed only when a stream is used: an empty draw
    // list packs fine against a zero texture catalog.
    PackInput empty = makeInput(false, 0u, 0u, 0u, 0u);
    empty.textureCount = 0u;
    CHECK(accepts(storage, empty));
    CHECK(storage.packet().staticHemi == nullptr);
    CHECK_EQ(storage.packet().staticHemiCount, 0u);
    // But a nonzero stream with a zero texture count fails closed. The flat
    // gloss stream keeps the gloss guard out of the way.
    PackInput zero = makeInput(false);
    zero.textureCount = 0u;
    std::vector<level_gloss::Binding> flatGloss(3u);
    for (level_gloss::Binding& binding : flatGloss)
        binding.mode = level_gloss::Mode::Flat;
    zero.staticGloss = std::move(flatGloss);
    CHECK(rejects(storage, zero, "static_hemi_image"));
}

TEST(VkDeferredPacket, StaticHemiNullOnlyWhenEmpty)
{
    vk_deferred::PacketStorage storage;
    PackInput in = makeInput(false, 1u, 0u, 0u, 0u);
    CHECK(accepts(storage, in));
    CHECK(storage.packet().staticHemi != nullptr);
    CHECK_EQ(storage.packet().staticHemiCount, 1u);
    // Even a vector whose data() would be non-null publishes the null
    // active-empty form: no dereferenceable pointer at count zero.
    PackInput empty = makeInput(false, 0u, 0u, 0u, 0u);
    empty.staticHemi.reserve(4u);
    CHECK(empty.staticHemi.empty());
    CHECK(accepts(storage, empty));
    CHECK(storage.packet().staticHemi == nullptr);
    CHECK_EQ(storage.packet().staticHemiCount, 0u);
}

TEST(VkDeferredPacket, ResolveHemiWholeValidFixture)
{
    const HemiFixture fixture = makeHemiFixture();
    CHECK_EQ(fixture.scene.count, 4u);
    CHECK(level_catalog::instance().ready);
    CHECK(level_texture::instance().ready);
    CHECK(level_surface::instance().ready);
    std::vector<level_hemi::Binding> out{{level_hemi::Source::Tree, 0x7fu}};
    CHECK(hemiResolves(fixture.scene, kHemiNames, out));
    // Exactly scene.count entries, in ordinal order: lightmap, tree,
    // terrain, vertex - the four classes in draw order.
    CHECK_EQ(out.size(), std::size_t(4u));
    CHECK_EQ(asUint(out[0].source), asUint(level_hemi::Source::Lightmap));
    CHECK_EQ(out[0].image, kHemiLmap);
    CHECK_EQ(asUint(out[1].source), asUint(level_hemi::Source::Tree));
    CHECK_EQ(out[1].image, kHemiBase);
    CHECK_EQ(asUint(out[2].source), asUint(level_hemi::Source::Terrain));
    CHECK_EQ(out[2].image, kHemiBase);
    CHECK_EQ(asUint(out[3].source), asUint(level_hemi::Source::Vertex));
    CHECK_EQ(out[3].image, kHemiBase);
    // Ordinal==index: the fixture draws carry their own dense ordinals.
    for (uint32_t i = 0; i < 4u; ++i)
    {
        CHECK_EQ(fixture.draws[i].ordinal, i);
        CHECK_EQ(fixture.scene.draws[i].ordinal, i);
    }
    // Re-running over the same scene is stable.
    std::vector<level_hemi::Binding> again;
    CHECK(hemiResolves(fixture.scene, kHemiNames, again));
    CHECK(sameBindings(again, out));
}

TEST(VkDeferredPacket, ResolveHemiEmptyScene)
{
    resetHemiCatalogs();
    // The empty draw list is legal regardless of catalog or texture count
    // state, even with a null draws pointer: success with an empty vector.
    vk_game::FlatScene scene{};
    scene.count = 0u;
    scene.draws = nullptr;
    std::vector<level_hemi::Binding> out{{level_hemi::Source::Tree, 9u}};
    CHECK(hemiResolves(scene, 0u, out));
    CHECK(out.empty());
    out.push_back({level_hemi::Source::Terrain, 3u});
    CHECK(hemiResolves(scene, 8u, out));
    CHECK(out.empty());
}

TEST(VkDeferredPacket, ResolveHemiSceneGuards)
{
    resetHemiCatalogs();
    const std::vector<level_hemi::Binding> before{{level_hemi::Source::Tree, 0x7fu}};
    // A nonzero draw list without a draws array fails closed untouched.
    vk_game::FlatScene scene{};
    scene.count = 2u;
    scene.draws = nullptr;
    CHECK(hemiRejects(scene, 8u, before, "hemi_draws_missing"));
    // The zero-count form never requires the pointer.
    scene.count = 0u;
    std::vector<level_hemi::Binding> out = before;
    CHECK(hemiResolves(scene, 8u, out));
    CHECK(out.empty());
    // The draws array stays ordinal-dense: entry i carries ordinal i, so a
    // scene whose first entry claims another ordinal is rejected untouched.
    level_view::Draw wrong = makeHemiDraw(0u, 0u, 1u, 0u);
    wrong.ordinal = 3u;
    vk_game::FlatScene misordered{};
    misordered.count = 1u;
    misordered.draws = &wrong;
    CHECK(hemiRejects(misordered, 8u, before, "hemi_ordinal_mismatch"));
}

TEST(VkDeferredPacket, ResolveHemiRejectsLeaveOutputUntouched)
{
    const std::vector<level_hemi::Binding> before{{level_hemi::Source::Tree, 0x7fu},
        {level_hemi::Source::Terrain, 0x2au}};

    // Control: the plain lightmapped scene resolves before the battery.
    resetHemiCatalogs();
    makeHemiTextureCatalog({"base", "mask", "lmap"}, {{}, {kHemiBase, kHemiMask, kHemiLmap}});
    makeHemiSingleVisualCatalog(hemiLightmapLayout(), 0u);
    makeHemiSurfaceCatalog({level_surface::Kind::Base});
    std::vector<level_hemi::Binding> control = before;
    CHECK(hemiResolves(makeHemiScene1(), 3u, control));
    CHECK_EQ(control.size(), std::size_t(1u));
    CHECK_EQ(asUint(control[0].source), asUint(level_hemi::Source::Lightmap));
    CHECK_EQ(control[0].image, kHemiLmap);

    // Every unchanged level_hemi::resolve rejection propagates as one token
    // with the caller's vector untouched: duplicate, misplaced and mistyped
    // UV1, missing UV1, UV0 at 28, lightmap conflicts with trees and
    // terrain, and texture-catalog disagreement.
    const auto caseRejects = [&](const VertexLayout& layout, uint32_t visualType,
        level_surface::Kind kind, bool foliage, bool dropTextureMaterial)
    {
        resetHemiCatalogs();
        if (dropTextureMaterial)
            makeHemiTextureCatalog({"base", "mask", "lmap"}, {{}});
        else
            makeHemiTextureCatalog({"base", "mask", "lmap"},
                {{}, {kHemiBase, kHemiMask, kHemiLmap}});
        makeHemiSingleVisualCatalog(layout, visualType);
        makeHemiSurfaceCatalog({kind});
        level_surface::instance().foliage = foliage;
        CHECK(hemiRejects(makeHemiScene1(), 3u, before, "hemi_resolve_rejected"));
    };
    caseRejects(hemiLightmapLayoutWithSecondUv1(), 0u, level_surface::Kind::Base, false, false);
    caseRejects(hemiLightmapLayout(ElementType::Short4, 28u), 0u, level_surface::Kind::Base,
        false, false);
    caseRejects(hemiLightmapLayout(ElementType::Short2, 24u), 0u, level_surface::Kind::Base,
        false, false);
    caseRejects(hemiStaticLayout(), 0u, level_surface::Kind::Base, false, false);
    VertexLayout uv0At28 = hemiStaticLayout(28u);
    addLayoutElement(uv0At28, ElementType::Short2, ElementUsage::TexCoord, 1, 28);
    caseRejects(uv0At28, 0u, level_surface::Kind::Base, false, false);
    caseRejects(hemiTreeLayout(), level_surface::kTreeTypeST, level_surface::Kind::Base, true,
        false);
    caseRejects(hemiTreeLayout(), level_surface::kTreeTypePM, level_surface::Kind::Base, true,
        false);
    caseRejects(hemiStaticLayout(), 0u, level_surface::Kind::Terrain, false, false);
    caseRejects(hemiLightmapLayout(), 0u, level_surface::Kind::Base, false, true);

    // Unready shared catalogs fail closed through the same token.
    resetHemiCatalogs();
    makeHemiTextureCatalog({"base", "mask", "lmap"}, {{}, {kHemiBase, kHemiMask, kHemiLmap}});
    makeHemiSingleVisualCatalog(hemiLightmapLayout(), 0u);
    makeHemiSurfaceCatalog({level_surface::Kind::Base});
    level_surface::instance().ready = false;
    CHECK(hemiRejects(makeHemiScene1(), 3u, before, "hemi_resolve_rejected"));
    level_surface::instance().ready = true;
    level_texture::instance().ready = false;
    CHECK(hemiRejects(makeHemiScene1(), 3u, before, "hemi_resolve_rejected"));
}

TEST(VkDeferredPacket, ResolveHemiTextureCountAgreement)
{
    // The resolver output must agree with the exact level texture catalog
    // size for non-empty scenes: a 3-entry catalog accepts only textureCount == 3.
    resetHemiCatalogs();
    makeHemiTextureCatalog({"base", "mask", "lmap"}, {{}, {kHemiBase, kHemiMask, kHemiLmap}});
    makeHemiSingleVisualCatalog(hemiLightmapLayout(), 0u);
    makeHemiSurfaceCatalog({level_surface::Kind::Base});
    CHECK(level_catalog::instance().ready);
    const vk_game::FlatScene scene = makeHemiScene1();
    const std::vector<level_hemi::Binding> before{{level_hemi::Source::Tree, 0x7fu}};
    CHECK(hemiRejects(scene, 0u, before, "hemi_texture_count"));
    CHECK(hemiRejects(scene, 1u, before, "hemi_image_range"));
    CHECK(hemiRejects(scene, 2u, before, "hemi_image_range"));
    std::vector<level_hemi::Binding> out = before;
    CHECK(hemiResolves(scene, 3u, out));
    CHECK_EQ(out.size(), std::size_t(1u));
    CHECK_EQ(asUint(out[0].source), asUint(level_hemi::Source::Lightmap));
    CHECK_EQ(out[0].image, kHemiLmap);
    // Larger counts that still fit the resolved image id must fail closed
    // with hemi_texture_count_mismatch and leave out untouched.
    CHECK(hemiRejects(scene, 4u, before, "hemi_texture_count_mismatch"));
    CHECK(hemiRejects(scene, kHemiNames, before, "hemi_texture_count_mismatch"));
    CHECK(hemiRejects(scene, std::numeric_limits<uint32_t>::max(), before,
        "hemi_texture_count_mismatch"));

    // Smaller count that still fits the resolved image id (image 2 < 4) in a
    // 5-entry catalog also fails closed with hemi_texture_count_mismatch.
    resetHemiCatalogs();
    makeHemiTextureCatalog({"base", "mask", "lmap", "extra", "bark"},
        {{}, {kHemiBase, kHemiMask, kHemiLmap}});
    makeHemiSingleVisualCatalog(hemiLightmapLayout(), 0u);
    makeHemiSurfaceCatalog({level_surface::Kind::Base});
    CHECK(hemiRejects(scene, 4u, before, "hemi_texture_count_mismatch"));
    CHECK(hemiRejects(scene, 6u, before, "hemi_texture_count_mismatch"));
    CHECK(hemiResolves(scene, 5u, out));
    CHECK_EQ(out.size(), std::size_t(1u));
    CHECK_EQ(out[0].image, kHemiLmap);
}

TEST(VkDeferredPacket, PackConsumesResolvedHemi)
{
    // Engine-shaped end to end: resolve over the real fixture catalogs, then
    // pack the resolver output; the pack keeps the same texture count rule.
    const HemiFixture fixture = makeHemiFixture();
    CHECK_EQ(fixture.scene.count, 4u);
    std::vector<level_hemi::Binding> hemi{{level_hemi::Source::Tree, 0x7fu}};
    CHECK(hemiResolves(fixture.scene, kHemiNames, hemi));
    CHECK_EQ(hemi.size(), std::size_t(4u));

    PackInput in = makeInput(false, 4u, 0u, 0u, 0u);
    in.staticHemi = hemi;
    in.textureCount = kHemiNames;
    vk_deferred::PacketStorage storage;
    CHECK(accepts(storage, in));
    CHECK_EQ(storage.packet().staticHemiCount, 4u);
    CHECK_EQ(storage.packet().staticHemi, in.staticHemi.data());
    CHECK_EQ(asUint(storage.packet().staticHemi[0].source), asUint(level_hemi::Source::Lightmap));
    CHECK_EQ(storage.packet().staticHemi[0].image, kHemiLmap);
    CHECK_EQ(asUint(storage.packet().staticHemi[1].source), asUint(level_hemi::Source::Tree));

    // The same stream against a smaller resolved texture count fails closed
    // at pack time. A flat gloss stream keeps the gloss guard out of the
    // way so the hemisphere token is the one observed.
    PackInput narrow = in;
    narrow.textureCount = 2u;
    std::vector<level_gloss::Binding> flatGloss(4u);
    for (level_gloss::Binding& binding : flatGloss)
        binding.mode = level_gloss::Mode::Flat;
    narrow.staticGloss = std::move(flatGloss);
    CHECK(rejects(storage, narrow, "static_hemi_image"));
}
