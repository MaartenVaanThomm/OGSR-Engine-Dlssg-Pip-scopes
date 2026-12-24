#pragma once
// Synthetic level and M1 frame for module_frames.cpp. One static quad per
// static case, one tree, one rigid, one skinned and one hands quad, two lights,
// a sky and four level textures. Screen space is 640x360.
// Model, weather and lighting builders follow tests/test_vk_deferred_packet.cpp.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).

#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "level_atmosphere.h"
#include "level_hands.h"
#include "level_surface.h"
#include "level_ui.h"
#include "level_view.h"
#include "vk_deferred_packet.h"
#include "vk_frame.h"
#include "vk_rigid.h"
#include "vk_skin.h"

namespace scene
{
constexpr uint32_t width = 640, height = 360;
constexpr uint32_t textureCount = 5; // 0 opaque, 1 alpha bands, 2 flat bump gloss, 3 height, 4 foliage normal
// 90 degree vertical field of view, 16:9, near 0.1, far 100; view is identity.
constexpr float m0 = 0.5625f, m5 = 1.0f;
const float projection[16] = {m0, 0, 0, 0, 0, m5, 0, 0, 0, 0, 100.f / 99.9f, 1, 0, 0, -0.1f * 100.f / 99.9f, 0};
const float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// Static quads on the z = 10 plane, all y 2..8. Ordinals 0..3.
constexpr float quadDepth = 10.f, quadBottom = 2.f, quadSize = 6.f;
constexpr float quadLeft[4] = {-16.f, -8.f, 0.f, 8.f}; // plain, cutout, parallax, tree
constexpr float parallaxHeight = 0.4f;                 // UV shift 0.5 * height * eye
constexpr float treeBindingRef = 0.1f, cutoutRef = 0.5f;

struct StaticVertex
{
    float position[3];
    uint8_t normal[4], tangent[4], binormal[4]; // x in .b, y in .g, z in .r
    int16_t uv[4];                              // static: uv, lightmap uv; tree: Short4
};
static_assert(sizeof(StaticVertex) == 32);

inline StaticVertex vertex(float x, float y, float z, float u, float v)
{
    // Normal (0,0,-1), tangent (1,0,0), binormal (0,-1,0).
    return {{x, y, z}, {0, 128, 128, 255}, {128, 128, 255, 0}, {128, 0, 128, 0},
        {static_cast<int16_t>(u * 1024.f), static_cast<int16_t>(v * 1024.f), 0, 0}};
}

struct Level
{
    std::vector<StaticVertex> statics, tree;
    std::vector<uint16_t> indices{0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2}; // second: back
    vk_game::VertexSource vertexSources[2]{};
    vk_game::IndexSource indexSource{};
    uint32_t uvOffsets[2] = {24, vk_game::treeLayout};
    std::vector<level_surface::Binding> bindings;
    std::vector<uint8_t> texels[textureCount];
    uint32_t textureWidth[textureCount] = {4, 96, 4, 4, 4};

    Level()
    {
        const auto quad = [](std::vector<StaticVertex>& out, float left, float bottom, float z) {
            out.push_back(vertex(left, bottom, z, 0, 1));
            out.push_back(vertex(left, bottom + quadSize, z, 0, 0));
            out.push_back(vertex(left + quadSize, bottom + quadSize, z, 1, 0));
            out.push_back(vertex(left + quadSize, bottom, z, 1, 1));
        };
        for (uint32_t i = 0; i < 3; ++i)
            quad(statics, quadLeft[i], quadBottom, quadDepth);
        quad(tree, 0.f, 0.f, 0.f);
        // The same quad with hemisphere 0 at the bottom and 0.8 at the top.
        quad(tree, 0.f, 0.f, 0.f);
        for (size_t i = 4; i < 8; ++i)
            tree[i].normal[3] = (i == 5 || i == 6) ? 204 : 0;
        vertexSources[0] = {reinterpret_cast<const uint8_t*>(statics.data()), static_cast<uint32_t>(statics.size()), 32};
        vertexSources[1] = {reinterpret_cast<const uint8_t*>(tree.data()), static_cast<uint32_t>(tree.size()), 32};
        indexSource = {indices.data(), static_cast<uint32_t>(indices.size())};

        bindings.resize(5);
        const auto bind = [&](uint32_t id, level_surface::Kind kind, uint32_t image, float alphaRef) {
            bindings[id].kind = kind;
            for (uint32_t& slot : bindings[id].images)
                slot = image;
            bindings[id].alphaRef = alphaRef;
        };
        bind(1, level_surface::Kind::Diagnostic, 0, 0.f);
        bind(2, level_surface::Kind::Diagnostic, 1, 0.f);
        bind(3, level_surface::Kind::Diagnostic, 1, 0.f);
        bind(4, level_surface::Kind::Cutout, 1, treeBindingRef);

        for (uint32_t t = 0; t < textureCount; ++t)
        {
            texels[t].resize(size_t(textureWidth[t]) * 4u * 4u);
            for (uint32_t i = 0; i < textureWidth[t] * 4u; ++i)
            {
                const uint32_t x = i % textureWidth[t];
                uint8_t* p = texels[t].data() + size_t(i) * 4u;
                if (t == 0)
                    p[0] = ((x + i / 4u) & 1u) ? 220 : 90, p[1] = 160, p[2] = 70, p[3] = 255;
                else if (t == 1) // thirds: alpha 0, 0.25, 0.75
                    p[0] = x < 32 ? 200 : 60, p[1] = x < 64 ? 90 : 210, p[2] = 120, p[3] = x < 32 ? 0 : x < 64 ? 64 : 191;
                else if (t == 2) // tangent normal (0, 0, 1): the mesh normal, toward the camera
                    p[0] = 128, p[1] = 255, p[2] = 128, p[3] = 128;
                else if (t == 4) // foliage normal steeply toward the camera
                    p[0] = 128, p[1] = 128, p[2] = 0, p[3] = 128;
                else
                    p[0] = 128, p[1] = 128, p[2] = 128, p[3] = 255;
            }
        }
    }
    Level(const Level&) = delete;
};

enum class Plant
{
    None, Static, Tree, Rigid, Skin, Hands, Light, Weather, Ui
};

inline level_weather::Image weatherCube(const std::string& name, uint8_t tint)
{
    level_weather::Image image{};
    image.name = name;
    image.format = level_weather::Format::RGBA8;
    image.size = 4u;
    image.cube = true;
    image.bytes.resize(384u);
    for (size_t i = 0; i < image.bytes.size(); ++i)
        image.bytes[i] = static_cast<uint8_t>((i % 4u) == 3u ? 255u : tint + (i % 4u) * 20u);
    image.hash = level_weather::hashBytes(image.bytes.data(), image.bytes.size());
    return image;
}

inline level_weather::Stream weatherStream(uint32_t generation, bool planted)
{
    level_weather::Stream w{};
    w.active = true;
    w.generation = generation;
    w.time = 12.5f;
    std::memcpy(w.sky.wvp, projection, sizeof(projection));
    std::memcpy(w.dome.wvp, projection, sizeof(projection));
    w.sky.color = 0xffffffffu;
    // Icosahedron around the camera: 12 vertices, 20 triangles.
    const float g = 1.618034f;
    const float points[12][3] = {{-1, g, 0}, {1, g, 0}, {-1, -g, 0}, {1, -g, 0}, {0, -1, g}, {0, 1, g}, {0, -1, -g},
        {0, 1, -g}, {g, 0, -1}, {g, 0, 1}, {-g, 0, -1}, {-g, 0, 1}};
    const uint16_t faces[60] = {0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6,
        7, 1, 8, 3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
    for (const auto& p : points)
    {
        level_weather::Vertex v{};
        for (uint32_t i = 0; i < 3; ++i)
            v.position[i] = p[i] * 10.f, v.direction[i] = p[i];
        w.sky.vertices.push_back(v);
    }
    w.sky.indices.assign(faces, faces + 60);
    w.sky.images[0] = std::make_shared<const level_weather::Image>(
        weatherCube(planted ? "sky\\planted_a" : "sky\\morning", planted ? 200 : 80));
    w.sky.images[1] = std::make_shared<const level_weather::Image>(
        weatherCube(planted ? "sky\\planted_b" : "sky\\evening", planted ? 210 : 100));
    w.environment[0] = w.sky.images[0];
    w.environment[1] = w.sky.images[1];
    return w;
}

inline level_lighting::Stream lightingStream(uint32_t generation, bool planted)
{
    level_lighting::Stream s{};
    s.active = true;
    s.generation = generation;
    std::memcpy(s.view, identity, sizeof(identity));
    std::memcpy(s.projection, projection, sizeof(projection));
    s.ambient[0] = s.ambient[1] = s.ambient[2] = 0.05f;
    s.environment[0] = 0.5f, s.environment[1] = 0.6f, s.environment[2] = 0.7f, s.environment[3] = 1.f;
    s.sunColor[0] = 1.f, s.sunColor[1] = 0.9f, s.sunColor[2] = 0.8f, s.sunColor[3] = 0.5f;
    s.sunDirection[1] = -0.6f, s.sunDirection[2] = 0.8f;
    s.fog[0] = 0.4f, s.fog[1] = 0.5f, s.fog[2] = 0.6f, s.fog[3] = 0.7f;
    s.fogDensity = 0.002f;
    s.sunActive = 1;
    level_lighting::Light light{};
    light.kind = level_lighting::Kind::Point;
    light.position[2] = 7.f;
    light.range = 30.f;
    light.invRange2 = 1.f / ((0.95f * 30.f) * (0.95f * 30.f));
    light.color[0] = planted ? 0.1f : 1.f, light.color[1] = 0.8f, light.color[2] = planted ? 1.f : 0.3f;
    light.specular = 0.5f;
    light.lod = 1.f;
    s.lights.push_back(light);
    return s;
}

inline level_model_surface::Binding modelBinding(level_model_surface::Mode mode, const std::string& tag, float half)
{
    level_model_surface::Binding b{};
    b.mode = mode;
    b.material = 0.75f;
    b.positive[0] = 1.f, b.positive[1] = 0.5f, b.positive[2] = 0.25f;
    b.negative[0] = 0.5f, b.negative[1] = 0.25f, b.negative[2] = 0.125f;
    auto geometry = std::make_shared<level_model_surface::Geometry>();
    geometry->vertices.resize(4);
    for (uint32_t i = 0; i < 4; ++i)
    {
        level_model_surface::Vertex& v = geometry->vertices[i];
        v.uv[0] = (i == 2 || i == 3) ? 1.f : 0.f;
        v.uv[1] = (i == 0 || i == 3) ? 1.f : 0.f;
        v.tangent[0] = 1.f;
        v.binormal[1] = -1.f;
    }
    (void)half;
    geometry->hash =
        level_model_surface::detail::hashVerticesLe(geometry->vertices.data(), geometry->vertices.size());
    b.geometry = geometry;
    for (uint32_t s = 0; s < level_model_surface::stageCount(mode); ++s)
    {
        level_model_surface::Image image{};
        image.name = tag + "_stage" + static_cast<char>('0' + s);
        image.width = image.height = 4u;
        image.levels = 1u;
        image.format = level_texture::Format::RGBA8;
        image.bytes.resize(64u);
        for (size_t i = 0; i < image.bytes.size(); ++i)
            image.bytes[i] = static_cast<uint8_t>((i % 4u) == 3u ? 255u : 40u + (i * 7u + tag.size() * 31u) % 180u);
        image.hash = level_model_surface::hashBytes(image.bytes.data(), image.bytes.size());
        b.images[s] = std::make_shared<const level_model_surface::Image>(std::move(image));
    }
    return b;
}

constexpr float shadowedAt[3] = {-13.f, 5.f, 4.f}; // in front of quad 0

inline level_lighting::Light shadowedLight(bool spot)
{
    level_lighting::Light light{};
    light.kind = spot ? level_lighting::Kind::Spot : level_lighting::Kind::OmniFace;
    light.shadow = 1;
    std::memcpy(light.position, shadowedAt, sizeof(shadowedAt));
    light.direction[2] = 1.f;
    light.cosHalf = std::cos(0.7853981634f);
    light.range = 30.f;
    light.invRange2 = 1.f / ((0.95f * 30.f) * (0.95f * 30.f));
    light.color[0] = light.color[1] = light.color[2] = 1.f;
    light.specular = 0.5f;
    light.lod = 1.f;
    return light;
}

// Corner order of every quad: bottom left, top left, top right, bottom right.
inline void corner(uint32_t i, float half, float position[3], float normal[3])
{
    position[0] = (i == 2 || i == 3) ? half : -half;
    position[1] = (i == 1 || i == 2) ? half : -half;
    position[2] = 0.f;
    normal[0] = normal[1] = 0.f;
    normal[2] = -1.f;
}

inline void place(float world[16], float x, float y, float z)
{
    std::memcpy(world, identity, sizeof(identity));
    world[12] = x, world[13] = y, world[14] = z;
}

struct Options
{
    uint32_t worldGeneration = 1, generation = 101, deviceFrame = 500;
    int32_t capturePlay = -1;
    Plant plant = Plant::None;
    bool sunActive = true; // the packet's sun
    // Shadowed lights before the point light: omni faces, or spots, looking
    // along +z from shadowedAt.
    uint32_t shadowed = 0;
    bool spot = false;
    // Planted winding: bit 0 static draw 0, 1 the tree, 2 rigid, 3 skinned,
    // 4 hands turn their back to the camera.
    uint32_t backFaces = 0;
    bool coincident = false; // draw 4 repeats static draw 0 with material 2
    // 6 (tessellated BumpPN) or 10-12 on the rigid and skinned quads; 0 keeps Bump.
    uint32_t modelMode = 0;
    uint32_t glossMode = 0; // level_gloss::Mode of static draw 1; 0 keeps Flat
    float detailScale = 4.f, foliageGloss = 0.6f, wetness = 0.3f;
    // Past the whole scene: the two routes fog differently, so identity and
    // lighting checks run without fog.
    float fogNear = 1000.f, fogFar = 2000.f;
    // The sun's light travels towards the camera, so the fog takes sun colour.
    bool sunAhead = false;
    bool steepFoliage = false; // mode 11: a normal that leans to the camera
    bool leafHemi = false;     // the tree draws the hemisphere-gradient quad
    bool treeBump = false;     // the tree's gloss is Bump, R4's deffer_tree_bump family
    // Every light takes this colour, and the specular does not depend on it, so
    // the accumulation is linear in R4's colour factor.
    const float* lightColor = nullptr;
};

// One frame. Owns everything the pointers reach; not copyable.
struct Frame
{
    std::vector<level_view::Draw> draws;
    std::vector<level_view::TreeInstance> instances{1};
    vk_game::TreeBatch batch{};
    level_view::Atmosphere atmosphere{};
    level_rigid::Stream rigid;
    level_skin::Stream skin, hands;
    std::vector<vk_game::RigidDraw> rigidDraws;
    std::vector<vk_game::SkinDraw> skinDraws, handDraws;
    float handsProjection[16]{};
    vk_game::FlatScene flatScene{};
    std::vector<float> staticMaterial;
    std::vector<level_gloss::Binding> gloss;
    std::vector<level_hemi::Binding> hemi;
    level_model_surface::Stream models;
    // The packet borrows from the streams it was packed from.
    level_lighting::Stream lighting;
    level_weather::Stream weather;
    vk_deferred::PacketStorage storage;
    const vk_game::DeferredPacket* packet = nullptr;
    std::vector<vk_frame::StaticExtra> extra;
    vk_frame::View view{};
    vk_frame::Frame frame{};
    std::string error;

    Frame(const Level& level, const Options& options)
    {
        draws = {{0, 100, 1, 0, 0, 32, 0, 4, 0, 6}, {1, 101, 2, 0, 0, 32, 4, 4, 0, 6},
            {2, 102, 3, 0, 0, 32, 8, 4, 0, 6}, {3, 103, 4, 1, 0, 32, 0, 4, 0, 6}};
        if (options.plant == Plant::Static)
            draws[0].indexCount = 3;
        for (uint32_t i : {0u, 3u})
            if (options.backFaces & (i ? 2u : 1u))
                draws[i].firstIndex = 6;
        if (options.coincident)
            draws.push_back({4, 104, 2, 0, 0, 32, 0, 4, 0, 6});
        if (options.leafHemi)
            draws[3].baseVertex = 4;
        const float treeX = quadLeft[3] + (options.plant == Plant::Tree ? 1.f : 0.f);
        const float rows[16] = {1, 0, 0, treeX, 0, 1, 0, quadBottom, 0, 0, 1, quadDepth, 1.f / 1024.f, 1.f / 1024.f, 1, 0};
        std::memcpy(instances[0].data, rows, sizeof(rows));
        batch = {3, -1, instances.data(), 1};

        atmosphere.sky[2] = 0.5f;
        atmosphere.fogNear = options.fogNear;
        atmosphere.fogFar = options.fogFar;
        atmosphere.direction[1] = -1.f;
        atmosphere.ambient[0] = 0.1f;

        buildRigid(options);
        buildSkin(skin, options, 1, "skin", options.plant == Plant::Skin ? -3.f : -4.f, -4.f, 10.f, 2.f);
        buildSkin(hands, options, 1, "hands", options.plant == Plant::Hands ? 0.6f : 0.45f, -0.35f, 1.f, 0.15f);
        if (options.backFaces & 4u)
        {
            rigid.draws[0].ib = {0, 2, 1, 0, 3, 2};
            rigid.draws[0].mesh = level_rigid::meshHash(rigid.draws[0]);
        }
        for (auto [stream, bit] : {std::pair{&skin, 8u}, std::pair{&hands, 16u}})
            if (options.backFaces & bit)
            {
                auto mesh = std::make_shared<level_skin::Mesh>(*stream->draws[0].geometry);
                mesh->ib = {0, 2, 1, 0, 3, 2};
                stream->draws[0].mesh = level_skin::meshHash(*mesh);
                stream->draws[0].geometry = mesh;
            }
        vk_rigid::marshal(rigid, rigidDraws);
        vk_skin::marshal(skin, skinDraws);
        vk_skin::marshal(hands, handDraws);
        std::memcpy(handsProjection, projection, sizeof(projection));
        handsProjection[10] = 1.0001f, handsProjection[14] = -0.005f;

        flatScene = {options.generation, projection, draws.data(), static_cast<uint32_t>(draws.size()),
            options.capturePlay, &batch, 1, &atmosphere, rigidDraws.data(), static_cast<uint32_t>(rigidDraws.size()),
            skinDraws.data(), static_cast<uint32_t>(skinDraws.size()), handDraws.data(),
            static_cast<uint32_t>(handDraws.size()), handsProjection};

        staticMaterial.assign(draws.size(), 0.5f);
        gloss.assign(draws.size(), level_gloss::Binding{});
        for (auto& g : gloss)
            g.mode = level_gloss::Mode::Flat;
        gloss[2].mode = level_gloss::Mode::Bump;
        gloss[2].images[0] = 2;
        gloss[2].parallax = level_gloss::Parallax::Classic;
        gloss[2].heightImage = 3;
        gloss[2].parallaxHeight = parallaxHeight;
        if (options.treeBump)
        {
            gloss[3].mode = level_gloss::Mode::Bump;
            gloss[3].images[0] = 2;
        }
        if (options.glossMode)
        {
            auto& g = gloss[1];
            g.mode = static_cast<level_gloss::Mode>(options.glossMode);
            if (g.mode == level_gloss::Mode::Foliage)
                g.foliageNormal = 4, g.dry = g.wet = 0.5f;
            if (g.mode == level_gloss::Mode::Terrain)
                g.images[0] = g.images[1] = g.images[2] = g.images[3] = 2;
        }
        hemi.resize(draws.size());
        for (size_t i = 0; i < draws.size(); ++i)
            hemi[i] = {i == 3 ? level_hemi::Source::Tree : level_hemi::Source::Vertex,
                level.bindings[draws[i].material].images[0]};

        if (options.modelMode == 0)
        {
            models.rigid.push_back(modelBinding(level_model_surface::Mode::Bump, "rigid", 2.f));
            models.skin.push_back(modelBinding(level_model_surface::Mode::Bump, "skinned", 2.f));
        }
        else
        {
            const auto mode = static_cast<level_model_surface::Mode>(options.modelMode);
            auto binding = modelBinding(mode, "mode" + std::to_string(options.modelMode), 2.f);
            if (mode == level_model_surface::Mode::FlatDetail || mode == level_model_surface::Mode::ColorClassic)
                binding.scale = options.detailScale;
            if (mode == level_model_surface::Mode::ColorClassic)
                binding.parallax = 0.02f;
            if (mode == level_model_surface::Mode::ArefFoliage)
            {
                binding.material = 0.15f;
                binding.alphaRef = cutoutRef;
                binding.foliageGloss = options.foliageGloss;
                binding.wetness = options.wetness;
                if (options.steepFoliage)
                {
                    level_model_surface::Image image = *binding.images[1];
                    image.name += "_steep";
                    for (size_t i = 0; i < image.bytes.size(); ++i)
                        image.bytes[i] = i % 4u == 2u ? 0u : 128u;
                    image.hash = level_model_surface::hashBytes(image.bytes.data(), image.bytes.size());
                    binding.images[1] = std::make_shared<const level_model_surface::Image>(std::move(image));
                }
            }
            if (level_model_surface::isPN(mode))
            {
                binding.tessLod = 1.f;
                std::memcpy(binding.tessProjection, projection, sizeof(binding.tessProjection));
            }
            if (level_model_surface::isPN(mode))
            {
                binding.tessLod = 1.f;
                std::memcpy(binding.tessProjection, projection, sizeof(binding.tessProjection));
            }
            models.rigid.push_back(binding);
            models.skin.push_back(binding);
        }
        models.hands.push_back(modelBinding(level_model_surface::Mode::Hud, "arm", 0.15f));

        level_lighting::Direct direct{};
        direct.active = true;
        direct.response[0] = 0.5f, direct.response[1] = 0.75f, direct.response[2] = 1.5f, direct.response[3] = 0.25f;
        direct.sun[0] = 1.f, direct.sun[1] = 0.9f, direct.sun[2] = 0.8f;
        lighting = lightingStream(options.generation, options.plant == Plant::Light);
        lighting.sunActive = options.sunActive ? 1 : 0;
        if (options.sunAhead)
        {
            lighting.sunDirection[1] = 0.f;
            lighting.sunDirection[2] = -1.f;
        }
        lighting.lights.insert(lighting.lights.begin(), options.shadowed, shadowedLight(options.spot));
        if (options.lightColor)
        {
            direct.response[0] = 1.f, direct.response[1] = 0.f;
            for (level_lighting::Light& light : lighting.lights)
                std::memcpy(light.color, options.lightColor, sizeof(light.color));
        }
        weather = weatherStream(options.generation, options.plant == Plant::Weather);
        packet = storage.pack(lighting, staticMaterial, gloss, hemi, weather, direct, models,
            flatScene, textureCount, error);
        if (!packet)
            return;

        extra.assign(draws.size(), vk_frame::StaticExtra{});
        view = {};
        view.width = width, view.height = height;
        view.scene = &flatScene;
        view.deferred = packet;
        view.staticExtra = extra.data();
        view.staticExtraCount = static_cast<uint32_t>(extra.size());
        view.heightFog = 1;
        frame = {vk_game::version, sizeof(vk_frame::Frame), vk_frame::layout, options.worldGeneration,
            options.generation, options.deviceFrame, 1, &view, packet->modelImages, nullptr, nullptr,
            packet->modelImageCount, 0, 0, 0, nullptr};
    }
    Frame(const Frame&) = delete;

private:
    void buildRigid(const Options& options)
    {
        rigid.active = true;
        rigid.generation = options.generation;
        level_rigid::Draw d;
        d.object = 1, d.lifetime = 1, d.model = level_rigid::modelHash("rigid");
        d.count = 6, d.vertices = 4;
        d.vb.resize(4);
        for (uint32_t i = 0; i < 4; ++i)
            corner(i, 2.f, d.vb[i].position, d.vb[i].normal);
        d.ib = {0, 1, 2, 0, 2, 3};
        d.mesh = level_rigid::meshHash(d);
        place(d.world, options.plant == Plant::Rigid ? -11.f : -12.f, -4.f, 10.f);
        std::memcpy(d.previous, d.world, sizeof(d.world));
        rigid.draws.push_back(std::move(d));
    }
    static void buildSkin(level_skin::Stream& stream, const Options& options, uint32_t object, const char* name,
        float x, float y, float z, float half)
    {
        stream.active = true;
        stream.generation = options.generation;
        auto mesh = std::make_shared<level_skin::Mesh>();
        mesh->influences = 1;
        mesh->vb.resize(4);
        for (uint32_t i = 0; i < 4; ++i)
        {
            corner(i, half, mesh->vb[i].position, mesh->vb[i].normal);
            mesh->vb[i].weights[0] = 1.f;
        }
        mesh->ib = {0, 1, 2, 0, 2, 3};
        level_skin::Draw d;
        d.object = object, d.lifetime = 1, d.model = level_rigid::modelHash(name);
        d.mesh = level_skin::meshHash(*mesh);
        d.count = 6, d.vertices = 4;
        d.geometry = mesh;
        d.palette.resize(1);
        d.palette[0].rows[0] = d.palette[0].rows[5] = d.palette[0].rows[10] = 1.f;
        d.previousPalette = d.palette;
        place(d.world, x, y, z);
        std::memcpy(d.previous, d.world, sizeof(d.world));
        stream.draws.push_back(std::move(d));
    }
};

// Frame::images, cubes and meshes with one entry nothing refers to, listed
// first so that every binding index moves.
struct UnusedTables
{
    std::vector<uint8_t> texels = std::vector<uint8_t>(384, 90);
    float points[9]{};
    std::vector<vk_game::DeferredModelImage> images;
    std::vector<vk_game::DeferredModelBinding> rigid, skin, hands;
    vk_game::DeferredModelImage cube{};
    vk_frame::Mesh mesh{};
    vk_game::DeferredPacket packet{};

    explicit UnusedTables(Frame& frame)
    {
        static const char name[] = "spare";
        const uint64_t hash = level_model_surface::hashBytes(texels.data(), 64);
        const auto format = static_cast<uint32_t>(level_texture::Format::RGBA8);
        packet = *frame.packet;
        images.push_back({name, 5, 4, 4, 1, format, hash, texels.data(), 64});
        images.insert(images.end(), packet.modelImages, packet.modelImages + packet.modelImageCount);
        const auto shift = [](std::vector<vk_game::DeferredModelBinding>& out,
                               const vk_game::DeferredModelBinding* data, uint32_t count) {
            out.assign(data, data + count);
            for (auto& binding : out)
                for (uint32_t& image : binding.images)
                    if (image != vk_frame::unused)
                        ++image;
            return out.data();
        };
        packet.rigid = shift(rigid, packet.rigid, packet.rigidCount);
        packet.skin = shift(skin, packet.skin, packet.skinCount);
        packet.hands = shift(hands, packet.hands, packet.handCount);
        packet.modelImages = images.data();
        packet.modelImageCount = static_cast<uint32_t>(images.size());
        cube = {name, 5, 4, 4, 1, format, level_model_surface::hashBytes(texels.data(), texels.size()), texels.data(),
            384};
        mesh = {1, points, nullptr, static_cast<uint32_t>(vk_frame::MeshKind::Normals), 12, 3, 0, 0, 0};
        frame.view.deferred = &packet;
        frame.frame.images = packet.modelImages;
        frame.frame.imageCount = packet.modelImageCount;
        frame.frame.cubes = &cube;
        frame.frame.cubeCount = 1;
        frame.frame.meshes = &mesh;
        frame.frame.meshCount = 1;
    }
    UnusedTables(const UnusedTables&) = delete;
};

// UI: two opaque rectangles, one translucent rectangle and two reticle lines,
// all in the lower right corner, away from the 3D content.
// The pixels the two opaque quads cover, not their vertex coordinates: flat.vert
// adds half a pixel and divides by w=0.9999, so right of and below the screen
// centre a quad starting at 460 first covers pixel 461.
constexpr int opaqueRects[2][4] = {{461, 281, 521, 341}, {541, 281, 601, 341}};
constexpr uint32_t reticleColor = 0xff00ff00u;

struct Ui
{
    std::vector<uint8_t> texels = std::vector<uint8_t>(4 * 4 * 4, 255);
    vk_game::FlatImage image{};
    std::vector<level_ui::Vertex> vertices[4];
    std::vector<vk_game::FlatDraw> draws;
    vk_game::FlatFrame frame{};

    Ui(uint32_t deviceFrame, bool planted)
    {
        image = {4, 4, level_ui::hashBytes(texels.data(), texels.size()), texels.data(),
            static_cast<uint32_t>(texels.size())};
        static const char name[] = "ui\\white";
        const auto rect = [&](uint32_t slot, float l, float t, float r, float b, uint32_t color) {
            vertices[slot] = {{l, t, color, 0, 0}, {r, t, color, 1, 0}, {r, b, color, 1, 1}, {l, t, color, 0, 0},
                {r, b, color, 1, 1}, {l, b, color, 0, 1}};
            draws.push_back({static_cast<uint32_t>(level_ui::Role::Artwork), false,
                {0, 0, int32_t(width), int32_t(height)}, name, sizeof(name) - 1, &image, vertices[slot].data(), 6});
        };
        rect(0, 460, 280, 520, 340, planted ? 0xffff0000u : 0xffffffffu);
        rect(1, 540, 280, 600, 340, 0xff3060c0u);
        rect(2, 400, 280, 440, 340, 0x80ffffffu);
        vertices[3] = {{470.f, 260.5f, reticleColor, 0, 0}, {590.f, 260.5f, reticleColor, 0, 0},
            {620.5f, 270.f, reticleColor, 0, 0}, {620.5f, 340.f, reticleColor, 0, 0}};
        draws.push_back({static_cast<uint32_t>(level_ui::Role::Reticle), false,
            {0, 0, int32_t(width), int32_t(height)}, nullptr, 0, nullptr, vertices[3].data(), 4});
        frame = {deviceFrame, width, height, false, true, draws.data(), static_cast<uint32_t>(draws.size())};
    }
    Ui(const Ui&) = delete;

    // The portable form the engine archives as draws.bin.
    level_ui::Frame portable() const
    {
        auto shared = std::make_shared<level_ui::Image>();
        shared->width = image.width, shared->height = image.height, shared->hash = image.hash;
        shared->rgba = texels;
        level_ui::Frame out;
        out.deviceFrame = frame.deviceFrame, out.width = frame.width, out.height = frame.height;
        out.menu = false, out.sample = true;
        for (const vk_game::FlatDraw& d : draws)
        {
            level_ui::Draw converted;
            converted.role = static_cast<level_ui::Role>(d.role);
            converted.shadow = d.shadow;
            std::memcpy(converted.clip, d.clip, sizeof(d.clip));
            if (d.name)
                converted.name.assign(d.name, d.nameBytes), converted.image = shared;
            converted.vertices.assign(d.vertices, d.vertices + d.vertexCount);
            out.draws.push_back(std::move(converted));
        }
        return out;
    }
};
}
