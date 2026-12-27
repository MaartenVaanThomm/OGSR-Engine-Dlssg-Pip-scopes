// ABI 13 frame format tests: the V1 acceptance list of
// docs/renderer/vulkan/N7_FRAME_FORMAT.md. CPU only, synthetic data.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "../ogsr_engine/Include/vk_collect_frame.h"
#include "../ogsr_engine/Include/vk_frame.h"

#include <cmath>
#include <functional>
#include <limits>

namespace
{
constexpr uint32_t kGen = 7u, kWorld = 3u, kTextures = 8u, kNone = vk_frame::unused;

// Stream fixtures as in test_vk_deferred_packet.cpp.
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
    s.generation = kGen;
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
    w.generation = kGen;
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

void identity(float (&m)[16])
{
    for (uint32_t i = 0; i < 16; ++i)
        m[i] = i % 5 ? 0.f : 1.f;
}
void ramp(float* m, std::size_t count, float base)
{
    for (std::size_t i = 0; i < count; ++i)
        m[i] = base + static_cast<float>(i);
}

std::shared_ptr<const level_model_surface::Image> picture(const char* name)
{
    return std::make_shared<const level_model_surface::Image>(makeModelImage(name));
}

level_shadow::Static caster(uint32_t ordinal)
{
    level_shadow::Static s{};
    s.ordinal = ordinal, s.visual = 100 + ordinal, s.material = 1, s.stride = 32, s.baseVertex = 2;
    s.vertexCount = 10, s.firstIndex = 3, s.indexCount = 6;
    return s;
}
level_shadow_model::Draw modelDraw(uint32_t ordinal, const std::shared_ptr<const level_shadow_model::Mesh>& mesh)
{
    level_shadow_model::Draw d{};
    d.ordinal = ordinal, d.type = 1, d.object = 2, d.child = 3, d.model = 0x1234567890ull;
    d.lod = 0.5f, d.first = 0, d.count = 3, d.vertices = 3;
    ramp(d.objectWorld, 16, 1.f), ramp(d.world, 16, 20.f), ramp(d.wvp, 16, 40.f);
    d.mesh = mesh;
    d.palette.resize(1);
    ramp(d.palette[0].rows, 12, 60.f);
    return d;
}
// Off-camera opaque (0), branch tree (1), alternate-mesh opaque (2), cutout (3), model (4).
void fillGraph(level_shadow::Cascade& c, const std::shared_ptr<const level_shadow_model::Mesh>& mesh)
{
    ramp(c.transform, 16, 0.5f);
    c.statics = {caster(0), caster(2), caster(3)};
    c.statics[1].alternate = true, c.statics[1].stride = 12;
    c.statics[2].mode = level_shadow::Mode::Cutout, c.statics[2].image = 4, c.statics[2].uvOffset = 28;
    c.statics[2].alphaRef = 0.25f;
    level_shadow::Tree tree{};
    tree.draw = caster(1), tree.draw.mode = level_shadow::Mode::Cutout, tree.draw.uvOffset = 24, tree.draw.image = 2;
    tree.kind = level_shadow::TreeMode::Branch;
    tree.instances.resize(2);
    ramp(tree.instances[0].data, 16, 1.f), ramp(tree.instances[1].data, 16, 100.f);
    c.trees = {tree};
    c.models = {modelDraw(4, mesh)};
}
level_wallmark::Draw surface(uint32_t ordinal, uint32_t uvOffset)
{
    level_wallmark::Draw d{};
    d.ordinal = ordinal, d.visual = 5, d.stride = 32, d.vertexCount = 4, d.indexCount = 6, d.image = 1;
    d.uvOffset = uvOffset;
    d.mode = 1;
    return d;
}
level_particles::Draw particle(uint32_t ordinal, level_particles::Phase phase, level_particles::Blend blend)
{
    level_particles::Draw d{};
    d.phase = phase, d.blend = blend, d.ordinal = ordinal, d.image = picture("particle");
    d.state = 1;
    d.vertices.resize(4);
    return d;
}
level_transparent::Draw planes(uint32_t ordinal, level_transparent::Family family,
    const std::shared_ptr<const level_shadow_model::Mesh>& mesh,
    const std::shared_ptr<const level_transparent::Normals>& normals)
{
    level_transparent::Draw d{};
    d.state = 1;
    d.ordinal = ordinal, d.family = family, d.hemi = 0.25f, d.sun = 0.5f, d.lod = 0.75f;
    d.model = modelDraw(ordinal, mesh), d.normals = normals, d.base = picture("glass");
    return d;
}

bool accept(const vk_frame::Input&, std::string&) { return true; }

// One synthetic main view with every stream, its scene and resident level.
struct Fixture
{
    level_view::View view{};
    std::vector<level_hemi::Binding> hemi;
    std::vector<vk_frame::StaticExtra> extra;
    std::vector<level_view::Draw> draws;
    std::vector<vk_game::RigidDraw> rigid;
    std::vector<vk_game::SkinDraw> skin, hands;
    float vp[16]{}, handsProjection[16]{}, rigidVertex = 0, palette[12]{};
    uint16_t index = 0;
    level_skin::Vertex skinVertex{};
    level_view::Atmosphere atmosphere{};
    vk_game::FlatScene scene{};
    vk_game::VertexSource vbs[2][1]{{{nullptr, 100, 32}}, {{nullptr, 100, 12}}};
    vk_game::IndexSource ibs[2][1]{{{nullptr, 300}}, {{nullptr, 300}}};
    vk_frame::LevelBuffers level{sizeof(vk_frame::LevelBuffers), kWorld,
        {{vbs[0], ibs[0], 1, 1}, {vbs[1], ibs[1], 1, 1}}};
    level_catalog::Catalog catalog{};
    level_texture::Catalog textures{};
    vk_frame::Storage storage;
    // A UI overlay: one glyph quad and one reticle line.
    uint8_t texels[64]{};
    vk_game::FlatImage uiImage{4, 4, 1, texels, 64};
    level_ui::Vertex uiVertices[6]{};
    vk_game::FlatDraw uiDraws[2]{{2, false, {0, 0, 640, 480}, "ui\\font", 7, &uiImage, uiVertices, 6},
        {4, false, {0, 0, 640, 480}, nullptr, 0, nullptr, uiVertices, 2}};
    vk_game::FlatFrame ui{11, 640, 480, false, false, uiDraws, 2};
    uint32_t sections = vk_frame::Section::all & ~vk_frame::Section::display; // the packer has no display source

    explicit Fixture(bool filled = true)
    {
        identity(vp), identity(handsProjection);
        view.width = 640, view.height = 480;
        draws.resize(2);
        for (uint32_t i = 0; i < 2; ++i)
            draws[i] = {i, 10 + i, 0, 0, 0, 32, 0, 3, 3 * i, 3};
        view.staticMaterial = {0.25f, 0.5f};
        view.staticGloss = makeGloss(2);
        hemi.resize(2);
        for (auto& h : hemi)
            h.image = 5;
        extra = {{0.5f, 1, 1, 0}, {0.f, 0, 3, 0}};

        view.lighting = makeLighting();
        view.lighting.lights[0] = makeSpot(), view.lighting.lights[0].shadow = 1;
        view.lighting.lights[1] = makePoint();
        view.weather = makeWeather(true);
        view.direct = makeDirect();

        rigid.resize(1), skin.resize(1), hands.resize(1);
        const auto receipt = [](uint32_t* words, uint32_t first, uint32_t generation) {
            words[first + 1] = 3, words[first + 2] = 4, words[generation] = kGen;
        };
        receipt(rigid[0].words, 9, 13), receipt(skin[0].words, 8, 14), receipt(hands[0].words, 8, 14);
        rigid[0].vertices = &rigidVertex, rigid[0].vertexCount = 4;
        rigid[0].indices = &index, rigid[0].indexCount = 3;
        for (auto* list : {&skin, &hands})
        {
            vk_game::SkinDraw& d = (*list)[0];
            d.words[12] = 1, d.palette = palette, d.previousPalette = palette, d.vertices = &skinVertex;
            d.vertexCount = 4, d.indices = &index, d.indexCount = 3;
        }
        view.modelSurface.rigid = {makeModelBinding(level_model_surface::Mode::Aref, "rigid")};
        view.modelSurface.skin = {makeModelBinding(level_model_surface::Mode::Bump, "skin")};
        view.modelSurface.hands = {makeModelBinding(level_model_surface::Mode::Hud, "hands")};

        scene = {kGen, vp, nullptr, 0, -1, nullptr, 0, &atmosphere, nullptr, 0, nullptr, 0, nullptr, 0,
            handsProjection};
        activate();
        if (filled)
            fill();
        bind();
    }
    void bind()
    {
        scene.draws = draws.data(), scene.count = static_cast<uint32_t>(draws.size());
        scene.rigid = rigid.data(), scene.rigidCount = static_cast<uint32_t>(rigid.size());
        scene.skin = skin.data(), scene.skinCount = static_cast<uint32_t>(skin.size());
        scene.hands = hands.data(), scene.handCount = static_cast<uint32_t>(hands.size());
    }
    // Every section active and empty.
    void activate()
    {
        const auto on = [](auto&... s) { ((s.active = true, s.generation = kGen), ...); };
        on(view.shadows, view.receiver, view.local, view.wallmarks, view.meadow, view.equipment, view.emissive,
            view.forward, view.transparent, view.particles);
        view.shadows.wind.image = 3;
        view.heightFog = true, view.shadows.twoSided = true, view.local.twoSided = false;
        for (auto& c : view.shadows.cascades)
            identity(c.transform);
    }
    void fill()
    {
        auto meshData = std::make_shared<level_shadow_model::Mesh>();
        meshData->influences = 1, meshData->vb.resize(3), meshData->ib = {0, 1, 2}, meshData->hash = 99;
        const std::shared_ptr<const level_shadow_model::Mesh> mesh = meshData;
        auto normalData = std::make_shared<level_transparent::Normals>();
        normalData->rows.resize(3), normalData->hash = 98;
        const std::shared_ptr<const level_transparent::Normals> normals = normalData;

        level_shadow::Wind& wind = view.shadows.wind;
        wind.direction = 1.f, wind.velocity = 2.f;
        ramp(wind.anim, 3, 3.f), ramp(wind.setup, 4, 6.f);
        for (auto& c : view.shadows.cascades)
            fillGraph(c, mesh);
        ramp(&view.receiver.volume[0][0], 48, 1.f), ramp(&view.receiver.shadow[0][0], 48, 200.f);
        view.receiver.quality = 2;

        level_local::Volume volume{};
        volume.ordinal = 0, volume.edge = level_local::kMinEdge;
        fillGraph(volume.graph, mesh);
        ramp(volume.shadow, 16, 2.f), ramp(volume.lmap, 16, 30.f);
        view.local.volumes = {volume};
        view.local.cookie = picture("cookie");

        ramp(view.wallmarks.eye, 3, 1.f), ramp(view.wallmarks.direction, 3, 4.f);
        ramp(view.wallmarks.viewProjection, 16, 7.f);
        view.wallmarks.draws = {surface(0, 24), surface(1, 28)};

        auto grassMesh = std::make_shared<level_meadow::Mesh>();
        grassMesh->vertices.resize(3), grassMesh->indices = {0, 1, 2}, grassMesh->hash = 97;
        level_meadow::Grass grass{};
        grass.object = 5, grass.mesh = grassMesh, grass.base = picture("grass"), grass.instances.resize(2);
        ramp(grass.instances[1].data, 20, 1.f);
        view.meadow.batches = {grass};
        level_meadow::Lod lod{};
        lod.base = picture("lod"), lod.hemi = picture("lodhemi"), lod.vertices.resize(4);
        view.meadow.lods = {lod};
        view.meadow.alphaRef = 0.5f, view.meadow.gloss = 0.25f, view.meadow.align = 0.125f;
        ramp(view.meadow.grass, 4, 1.f), ramp(view.meadow.setup, 4, 5.f);
        ramp(&view.meadow.benders[0][0], 128, 1.f);

        auto skinMesh = std::make_shared<level_skin::Mesh>();
        skinMesh->influences = 1, skinMesh->vb.resize(3), skinMesh->ib = {0, 1, 2};
        for (auto& v : skinMesh->vb)
            v.normal[2] = 1.f, v.weights[0] = 1.f;
        level_skin::Draw held{};
        held.object = 1, held.lifetime = 1, held.model = 1, held.mesh = level_skin::meshHash(*skinMesh);
        held.count = 3, held.vertices = 3, held.geometry = skinMesh;
        identity(held.world), identity(held.previous);
        level_skin::Bone bone{};
        bone.rows[0] = bone.rows[5] = bone.rows[10] = 1.f;
        held.palette = {bone}, held.previousPalette = {bone};
        view.equipment.draws = {held};
        view.equipmentBindings = {makeModelBinding(level_model_surface::Mode::Classic, "equipment", 3)};

        level_emissive::Draw lamp{};
        lamp.mode = level_emissive::Mode::Lamp, lamp.geometry = modelDraw(0, mesh), lamp.base = picture("lamp");
        view.emissive.draws = {lamp};
        view.emissive.affects = 0.75f;

        level_forward::Draw water{};
        water.geometry = surface(0, 28), water.kind = level_forward::Kind::Water;
        for (auto& image : water.waterImages)
            image = picture("water");
        level_forward::Draw plain{};
        plain.geometry = surface(1, 28), plain.kind = level_forward::Kind::Vertex;
        view.forward.draws = {water, plain};
        view.forward.heightFog = true, view.forward.skyRotation = 1.5f;
        ramp(view.forward.ambient, 3, 1.f), ramp(view.forward.hemi, 3, 4.f), ramp(view.forward.sunDirection, 3, 7.f);

        using level_transparent::Family;
        level_transparent::Draw lightmap{};
        lightmap.state = 1;
        lightmap.ordinal = 3, lightmap.family = Family::Lightmap, lightmap.level = surface(3, 24);
        lightmap.hemiImage = 2, lightmap.lightImage = 3;
        level_transparent::Draw environment = planes(1, Family::Environment, mesh, normals);
        auto cube = std::make_shared<level_reflection::Cube>();
        cube->name = "env", cube->edge = 4, cube->levels = 1, cube->format = level_texture::Format::RGBA8;
        cube->bytes.resize(384), cube->hash = 96;
        environment.cube = cube;
        view.transparent.sorted = {environment, lightmap};
        view.transparent.distort = {planes(1, Family::Glass, mesh, normals)};
        view.transparent.affects = 0.5f;
        using level_particles::Blend;
        using level_particles::Phase;
        view.particles.draws = {particle(0, Phase::Sorted, Blend::Alpha), particle(2, Phase::Sorted, Blend::Alpha),
            particle(0, Phase::Distortion, Blend::Alpha), particle(4, Phase::Additive, Blend::Add),
            particle(6, Phase::Additive, Blend::AlphaAdd)};
        ramp(view.particles.fogPlane, 4, 1.f);
    }

    vk_frame::Input input()
    {
        vk_frame::Input in{view, hemi, extra, scene, {catalog, textures}};
        in.sections = sections, in.worldGeneration = kWorld, in.textureCount = kTextures, in.deviceFrame = 11;
        in.ui = &ui;
        in.check = &accept;
        return in;
    }
    const vk_frame::Frame* pack(std::string& error) { return storage.pack(input(), error); }
    const vk_frame::Frame* pack()
    {
        std::string error;
        const vk_frame::Frame* frame = pack(error);
        CHECK_EQ(error, std::string());
        return frame;
    }
    vk_frame::Resident resident() const { return {kWorld, kTextures, 640, 480, &level}; }
    std::string check(const vk_frame::Frame& frame) const
    {
        vk_frame::Result result{sizeof(vk_frame::Result)};
        const bool ok = vk_frame::validate(frame, resident(), result);
        CHECK(ok == (result.token[0] == 0));
        return result.token;
    }
};

template <class T> T& mut(const T& value) { return const_cast<T&>(value); }
template <class T> T& deref(const T* value) { return *const_cast<T*>(value); }

// Applies one field fault, expects its token, restores it and expects success.
struct Faults
{
    Fixture& fixture;
    const vk_frame::Frame& frame;
    template <class T, class V> void operator()(T& field, V value, const char* token)
    {
        const T old = field;
        field = static_cast<T>(value);
        CHECK_EQ(fixture.check(frame), std::string(token));
        field = old;
        CHECK_EQ(fixture.check(frame), std::string());
    }
};
} // namespace

TEST(VkFrame, CompleteFramePasses)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    CHECK(frame != nullptr);
    if (!frame)
        return;
    CHECK_EQ(f.check(*frame), std::string());
    const vk_frame::View& v = frame->views[0];
    CHECK(v.wind && v.sun && v.local && v.wallmarks && v.meadow && v.equipment && v.emissive && v.forward && v.blended);
    CHECK_EQ(v.sections, vk_frame::Section::all & ~vk_frame::Section::display); // the packer has no display source
    CHECK_EQ(v.heightFog, 1u);
    CHECK(v.sun->twoSided == 1u && v.local->twoSided == 0u && v.wallmarks->draws[0].mode == 1u);
}

TEST(VkFrame, SubmittedViewDropsSectionsAndStillPasses)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    CHECK(frame != nullptr);
    if (!frame)
        return;
    const vk_frame::View& full = frame->views[0];
    const vk_frame::View drawn = vk_collect::submittedView(full);
    CHECK_EQ(vk_collect::armedSections(drawn), vk_frame::Section::wind | vk_frame::Section::sun |
        vk_frame::Section::local | vk_frame::Section::wallmarks | vk_frame::Section::meadow |
        vk_frame::Section::equipment | vk_frame::Section::emissive | vk_frame::Section::forward |
        vk_frame::Section::blended);
    CHECK(drawn.wind && drawn.sun && drawn.local && drawn.meadow && drawn.equipment && drawn.wallmarks &&
        drawn.emissive && drawn.forward && drawn.blended);
    CHECK_EQ(drawn.sections, vk_collect::submittedSections & ~vk_frame::Section::display); // no display source
    vk_frame::Frame submitted = *frame;
    submitted.views = &drawn;
    CHECK_EQ(f.check(submitted), std::string());
    CHECK(full.sun && full.sections == (vk_frame::Section::all & ~vk_frame::Section::display)); // untouched

    const vk_frame::View sun = vk_collect::submittedView(full, vk_frame::Section::wind | vk_frame::Section::sun);
    CHECK_EQ(vk_collect::armedSections(sun), sun.sections);
    CHECK(sun.wind && sun.sun && !sun.local);
    submitted.views = &sun;
    CHECK_EQ(f.check(submitted), std::string());
}

TEST(VkFrame, ActiveEmptyAndSunLocalOnlyPass)
{
    Fixture empty(false);
    empty.view.lighting.lights = {makePoint(), makeSpot()};
    const vk_frame::Frame* frame = empty.pack();
    CHECK(frame != nullptr);
    if (frame)
    {
        CHECK_EQ(empty.check(*frame), std::string());
        CHECK_EQ(frame->views[0].sun->cascades[0].order.count, 0u);
    }
    Fixture f;
    f.view.wallmarks = {}, f.view.meadow = {}, f.view.equipment = {}, f.view.emissive = {}, f.view.forward = {};
    f.view.transparent = {}, f.view.particles = {};
    f.sections = vk_frame::Section::wind | vk_frame::Section::sun | vk_frame::Section::local;
    frame = f.pack();
    CHECK(frame != nullptr);
    if (frame)
        CHECK_EQ(f.check(*frame), std::string());
}

TEST(VkFrame, PackingCopiesEveryValue)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    if (!frame)
        return;
    const vk_frame::View& v = frame->views[0];
    const auto same = [](const void* a, const void* b, std::size_t bytes) { CHECK(std::memcmp(a, b, bytes) == 0); };
    CHECK_EQ(frame->worldGeneration, kWorld);
    CHECK_EQ(frame->sceneGeneration, kGen);
    CHECK_EQ(frame->deviceFrame, 11u);
    CHECK_EQ(v.width, 640u);
    CHECK_EQ(v.height, 480u);
    CHECK(v.scene == &f.scene);
    same(v.staticExtra, f.extra.data(), sizeof(vk_frame::StaticExtra) * 2);

    CHECK_EQ(v.wind->image, 3u);
    CHECK_EQ(v.wind->direction, 1.f);
    CHECK_EQ(v.wind->velocity, 2.f);
    same(v.wind->anim, f.view.shadows.wind.anim, 12);
    same(v.wind->setup, f.view.shadows.wind.setup, 16);

    const auto caster_ = [&](const vk_frame::LevelDraw& d, const level_shadow::Static& s) {
        const uint32_t a[] = {d.ordinal, d.visual, d.material, d.set, d.vb, d.ib, d.stride, d.baseVertex,
            d.vertexCount, d.firstIndex, d.indexCount, d.uvOffset, d.image, d.mode};
        const uint32_t b[] = {s.ordinal, s.visual, s.material, s.alternate ? 1u : 0u, s.vb, s.ib, s.stride,
            s.baseVertex, s.vertexCount, s.firstIndex, s.indexCount, s.uvOffset, s.image,
            static_cast<uint32_t>(s.mode)};
        same(a, b, sizeof a);
        CHECK_EQ(d.lod, s.lod);
        CHECK_EQ(d.alphaRef, s.alphaRef);
    };
    const auto model_ = [&](const vk_frame::ModelDraw& d, const level_shadow_model::Draw& s) {
        same(d.objectWorld, s.objectWorld, 64), same(d.world, s.world, 64), same(d.wvp, s.wvp, 64);
        CHECK_EQ(d.model, s.model);
        CHECK(d.palette == s.palette[0].rows);
        const uint32_t a[] = {d.ordinal, d.type, d.object, d.child, d.firstIndex, d.indexCount, d.vertexCount,
            d.boneCount};
        const uint32_t b[] = {s.ordinal, s.type, s.object, s.child, s.first, s.count, s.vertices, 1u};
        same(a, b, sizeof a);
        CHECK_EQ(d.lod, s.lod);
        CHECK(frame->meshes[d.mesh].vertices == s.mesh->vb.data());
        CHECK(frame->meshes[d.mesh].indices == s.mesh->ib.data());
        CHECK_EQ(frame->meshes[d.mesh].hash, s.mesh->hash);
    };
    const auto graph_ = [&](const vk_frame::CasterGraph& g, const level_shadow::Cascade& s) {
        same(g.transform, s.transform, 64);
        CHECK_EQ(g.staticCount, 3u);
        CHECK_EQ(g.treeCount, 1u);
        CHECK_EQ(g.modelCount, 1u);
        CHECK_EQ(g.treeInstances, 2u);
        for (uint32_t i = 0; i < 3; ++i)
            caster_(g.statics[i], s.statics[i]);
        caster_(g.trees[0].level, s.trees[0].draw);
        CHECK(g.trees[0].instances == s.trees[0].instances[0].data);
        CHECK_EQ(g.trees[0].instanceCount, 2u);
        CHECK_EQ(g.trees[0].kind, 3u);
        model_(g.models[0], s.models[0]);
        // Off-camera (0), branch tree, alternate mesh (2), cutout (3), model.
        const uint32_t kinds[] = {1, 2, 1, 1, 3};
        CHECK_EQ(g.order.count, 5u);
        for (uint32_t i = 0; i < 5; ++i)
        {
            CHECK_EQ(g.order.items[i].ordinal, i);
            CHECK_EQ(g.order.items[i].kind, kinds[i]);
        }
        CHECK_EQ(g.statics[1].set, 1u);
        CHECK_EQ(g.statics[2].mode, 2u);
    };
    for (uint32_t c = 0; c < 3; ++c)
        graph_(v.sun->cascades[c], f.view.shadows.cascades[c]);
    same(v.sun->volume, f.view.receiver.volume, 192);
    same(v.sun->shadow, f.view.receiver.shadow, 192);
    CHECK_EQ(v.sun->quality, 2u);
    CHECK_EQ(v.sun->nearEdge, f.view.shadows.sizes.nearEdge);
    CHECK_EQ(v.sun->farEdge, f.view.shadows.sizes.farEdge);

    CHECK_EQ(v.local->count, 1u);
    graph_(v.local->volumes[0].graph, f.view.local.volumes[0].graph);
    same(v.local->volumes[0].shadow, f.view.local.volumes[0].shadow, 64);
    same(v.local->volumes[0].lmap, f.view.local.volumes[0].lmap, 64);
    CHECK_EQ(v.local->volumes[0].edge, level_local::kMinEdge);
    CHECK_EQ(v.local->atlasEdge, f.view.local.sizes.atlas);
    CHECK_EQ(v.local->arrayEdge, f.view.local.sizes.array);
    CHECK_EQ(v.local->minimumEdge, f.view.local.sizes.minimum);
    const auto named = [&](uint32_t id) { return std::string(frame->images[id].name); };
    CHECK_EQ(named(v.local->volumes[0].cookie), std::string("cookie"));

    same(v.wallmarks->eye, f.view.wallmarks.eye, 12);
    same(v.wallmarks->direction, f.view.wallmarks.direction, 12);
    same(v.wallmarks->viewProjection, f.view.wallmarks.viewProjection, 64);
    CHECK_EQ(v.wallmarks->draws[1].uvOffset, 28u);
    CHECK_EQ(v.wallmarks->draws[1].image, 1u);

    const vk_frame::Meadow& m = *v.meadow;
    CHECK(m.grass[0].instances == f.view.meadow.batches[0].instances[0].data);
    CHECK_EQ(m.grass[0].count, 2u);
    CHECK_EQ(m.grass[0].object, 5u);
    CHECK_EQ(named(m.grass[0].image), std::string("grass"));
    CHECK_EQ(frame->meshes[m.grass[0].mesh].kind, 3u);
    CHECK(m.lods[0].vertices == f.view.meadow.lods[0].vertices.data());
    CHECK_EQ(named(m.lods[0].baseImage), std::string("lod"));
    CHECK_EQ(named(m.lods[0].hemiImage), std::string("lodhemi"));
    CHECK_EQ(m.alphaRef, 0.5f);
    CHECK_EQ(m.gloss, 0.25f);
    CHECK_EQ(m.align, 0.125f);
    same(m.params, f.view.meadow.grass, 16);
    same(m.setup, f.view.meadow.setup, 16);
    same(m.benders, f.view.meadow.benders, 512);

    CHECK_EQ(v.equipment->count, 1u);
    CHECK(v.equipment->draws[0].vertices == f.view.equipment.draws[0].geometry->vb.data());
    CHECK_EQ(named(v.equipment->bindings[0].images[0]), std::string("equipment_stage0"));

    model_(v.emissive->draws[0].model, f.view.emissive.draws[0].geometry);
    CHECK_EQ(v.emissive->draws[0].mode, 1u);
    CHECK_EQ(named(v.emissive->draws[0].image), std::string("lamp"));
    CHECK_EQ(v.emissive->affects, 0.75f);

    CHECK_EQ(v.forward->draws[0].level.mode, 2u);
    CHECK_EQ(named(v.forward->draws[0].water[3]), std::string("water"));
    CHECK_EQ(v.forward->draws[1].water[0], kNone);
    CHECK_EQ(v.forward->heightFog, 1u);
    CHECK_EQ(v.forward->underground, 0u);
    CHECK_EQ(v.forward->skyRotation, 1.5f);
    same(v.forward->ambient, f.view.forward.ambient, 12);
    same(v.forward->hemi, f.view.forward.hemi, 12);
    same(v.forward->sunDirection, f.view.forward.sunDirection, 12);

    const vk_frame::Blended& b = *v.blended;
    model_(b.transparent[0].model, f.view.transparent.sorted[0].model);
    CHECK_EQ(b.transparent[0].hemi, 0.25f);
    CHECK_EQ(b.transparent[0].sun, 0.5f);
    CHECK_EQ(b.transparent[0].lod, 0.75f);
    CHECK_EQ(std::string(frame->cubes[b.transparent[0].cube].name), std::string("env"));
    CHECK_EQ(frame->meshes[b.transparent[0].normals].kind, 2u);
    CHECK_EQ(b.transparent[1].level.uvOffset, 24u);
    CHECK_EQ(b.transparent[1].hemiImage, 2u);
    CHECK_EQ(b.transparent[1].lightImage, 3u);
    CHECK(b.particles[0].vertices == f.view.particles.draws[0].vertices.data());
    CHECK_EQ(b.affects, 0.5f);
    same(b.fogPlane, f.view.particles.fogPlane, 16);

    // The packet names the frame's image table. Old-route fields stay zero.
    CHECK(v.deferred->modelImages == frame->images);
    CHECK_EQ(v.deferred->modelImageCount, frame->imageCount);
    CHECK_EQ(v.deferred->rigid[0].foliageGloss, 0.f);
    CHECK_EQ(v.deferred->rigid[0].wetness, 0.f);
}

// M2: 80 shadow volumes, and the second cookie beyond bit 63.
// Test by Claude Sonnet 5.6.
TEST(VkFrame, VolumesBeyond64KeepTheirCookie)
{
    Fixture f;
    const level_local::Volume first = f.view.local.volumes[0];
    const auto spot = f.view.lighting.lights[0];
    const auto point = f.view.lighting.lights[1];
    const auto fill = [&](uint32_t count) {
        f.view.lighting.lights.assign(count, spot);
        f.view.lighting.lights.push_back(point);
        f.view.local.volumes.assign(count, first);
        for (uint32_t i = 0; i < count; ++i)
            f.view.local.volumes[i].ordinal = i;
    };
    fill(level_local::kMaxVolumes);
    f.view.local.cookie2 = picture("cookie2");
    f.view.local.cookie2Mask.set(70);
    const vk_frame::Frame* frame = f.pack();
    if (frame)
    {
        const vk_frame::LocalShadows& local = *frame->views[0].local;
        const auto named = [&](uint32_t id) { return std::string(frame->images[id].name); };
        CHECK_EQ(local.count, level_local::kMaxVolumes);
        CHECK_EQ(named(local.volumes[70].cookie), std::string("cookie2"));
        CHECK_EQ(named(local.volumes[6].cookie), std::string("cookie"));
        CHECK_EQ(named(local.volumes[69].cookie), std::string("cookie"));
        CHECK_EQ(f.check(*frame), std::string());
    }
    fill(level_local::kMaxVolumes + 1u);
    std::string error;
    CHECK(f.storage.pack(f.input(), error) == nullptr);
    CHECK_EQ(error, std::string("local_volume_limit"));
}

TEST(VkFrame, BlendedListsMergeByOrdinal)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    if (!frame)
        return;
    const auto words = [](const vk_frame::PassList& list) {
        std::string out;
        for (uint32_t i = 0; i < list.count; ++i)
            out += std::to_string(list.items[i].ordinal) + (list.items[i].kind == 4 ? "m" : "p") +
                std::to_string(list.items[i].index) + " ";
        return out + "skip " + std::to_string(list.skipped);
    };
    const vk_frame::Blended& b = *frame->views[0].blended;
    CHECK_EQ(words(b.sorted), std::string("0p0 1m0 2p1 3m1 skip 0"));
    CHECK_EQ(words(b.distort), std::string("0p2 1m2 skip 0"));
    CHECK_EQ(words(b.additive), std::string("4p3 6p4 skip 5"));
    // Swap two source draws: the particle at 0 and the mesh at 1.
    f.view.particles.draws[0].ordinal = 1;
    f.view.transparent.sorted[0].ordinal = f.view.transparent.sorted[0].model.ordinal = 0;
    frame = f.pack();
    if (!frame)
        return;
    CHECK_EQ(words(frame->views[0].blended->sorted), std::string("0m0 1p0 2p1 3m1 skip 0"));
    CHECK_EQ(f.check(*frame), std::string());
}

TEST(VkFrame, HeaderAndGenerationFaults)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    if (!frame)
        return;
    Faults fault{f, *frame};
    vk_frame::Frame& h = mut(*frame);
    const vk_frame::View& v = frame->views[0];
    fault(h.version, 13u, "frame_version");
    fault(h.bytes, 80u, "frame_bytes");
    fault(h.layout, 1u, "frame_layout");
    fault(h.reserved, 1u, "frame_reserved");
    fault(h.worldGeneration, 4u, "frame_world_generation");
    fault(h.sceneGeneration, 0u, "frame_scene_generation_zero");
    fault(h.sceneGeneration, 8u, "scene_generation");
    fault(f.scene.generation, 8u, "scene_generation");
    fault(mut(v.deferred->generation), 8u, "packet_generation");
    fault(mut(v.deferred->weatherGeneration), 8u, "weather_generation");
    fault(f.rigid[0].words[13], 8u, "rigid_generation");
    fault(f.skin[0].words[14], 8u, "skin_generation");
    fault(f.hands[0].words[14], 8u, "hands_generation");
    fault(mut(v.heightFog), 2u, "view_height_fog");
    fault(mut(v.sun->twoSided), 2u, "sun_two_sided");
    fault(mut(v.local->twoSided), 2u, "local_two_sided");
    fault(mut(v.local->reserved), 1u, "local_reserved");
    fault(mut(v.local->volumes[0].reserved), 1u, "local_reserved");
    fault(mut(v.wallmarks->reserved), 1u, "wallmark_reserved");
    fault(mut(v.meadow->reserved), 1.f, "meadow_reserved");
    fault(mut(v.meadow->lods[0].reserved), 1u, "meadow_reserved");
    fault(mut(v.equipment->reserved), 1u, "equipment_reserved");
    fault(mut(v.forward->reserved), 1.f, "forward_reserved");
    fault(mut(v.blended->reserved), 1u, "blended_reserved");
    fault(mut(v.blended->transparent[0].state), 0u, "transparent_state");
    fault(mut(v.blended->particles[0].state), 0u, "particle_state");
    fault(mut(v.staticExtra[0].reserved), 1u, "static_extra_reserved");

    // A wrong result size returns before the frame is read.
    vk_frame::Result result{12};
    CHECK(!vk_frame::validate(*frame, f.resident(), result));
    CHECK_EQ(result.bytes, 12u);
    CHECK_EQ(result.status, 0u);
    result.bytes = sizeof result;
    h.worldGeneration = 9;
    CHECK(!vk_frame::validate(*frame, f.resident(), result));
    CHECK_EQ(result.status, 3u);
    CHECK_EQ(result.view, kNone);
    CHECK_EQ(result.reserved, 0u);
    h.worldGeneration = kWorld;
}

TEST(VkFrame, PackerRejectsMismatchedStreamGeneration)
{
    Fixture f;
    std::string error;
    f.view.meadow.generation = 8;
    CHECK(f.pack(error) == nullptr);
    CHECK_EQ(error, std::string("generation_mismatch_meadow"));
    f.view.meadow.generation = kGen;
    CHECK(f.pack(error) != nullptr);
    f.view.pip = true;
    CHECK(f.pack(error) == nullptr);
    CHECK_EQ(error, std::string("view_pip"));
}

TEST(VkFrame, PointerImageAndGeometryFaults)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    if (!frame)
        return;
    Faults fault{f, *frame};
    const vk_frame::View& v = frame->views[0];
    const vk_frame::CasterGraph& g = v.sun->cascades[0];
    fault(mut(g.statics), nullptr, "sun_caster_statics_null");
    fault(mut(g.order.items), nullptr, "sun_caster_items_null");
    fault(mut(v.wallmarks->draws), nullptr, "wallmark_null");
    fault(mut(v.local->volumes), nullptr, "local_volumes_null");
    fault(mut(v.blended->particles), nullptr, "blended_particles_null");
    fault(mut(frame->images), nullptr, "frame_images_null");
    fault(mut(v.sun), nullptr, "section_missing");
    fault(mut(v.blended), nullptr, "section_missing");
    fault(mut(v.sections), v.sections & ~vk_frame::Section::meadow, "section_unexpected");

    // Four image spaces and the mesh table.
    fault(mut(g.statics[2].image), kTextures, "sun_caster_level_image_index");
    fault(mut(v.blended->transparent[1].lightImage), kTextures, "transparent_level_image_index");
    fault(mut(v.wind->image), kTextures, "wind_level_image_index");
    fault(mut(v.emissive->draws[0].image), frame->imageCount, "emissive_frame_image_index");
    fault(mut(v.meadow->grass[0].image), frame->imageCount, "meadow_frame_image_index");
    fault(mut(v.blended->transparent[0].cube), frame->cubeCount, "transparent_cube_image_index");
    fault(mut(v.deferred->weatherSky.images[0]), v.deferred->weatherImageCount, "weather_weather_image_index");
    fault(mut(g.models[0].mesh), frame->meshCount, "sun_caster_mesh_index");

    const vk_frame::LevelDraw& d = g.statics[0];
    fault(mut(d.set), 2u, "sun_caster_set");
    fault(mut(d.vb), 1u, "sun_caster_buffer");
    fault(mut(d.ib), 1u, "sun_caster_buffer");
    fault(mut(d.stride), 12u, "sun_caster_stride");
    fault(mut(d.uvOffset), 24u, "sun_caster_uv_offset");
    fault(mut(g.statics[2].set), 1u, "sun_caster_cutout_alternate");
    fault(mut(v.wallmarks->draws[0].uvOffset), 26u, "wallmark_uv_offset");
    const vk_frame::LevelSet alternate = f.level.sets[1];
    f.level.sets[1].vbCount = f.level.sets[1].ibCount = 0;
    CHECK_EQ(f.check(*frame), std::string("sun_caster_alternate_set_empty"));
    f.level.sets[1] = alternate;

    fault(mut(d.baseVertex), 91u, "sun_caster_vertex_range");
    fault(mut(d.baseVertex), 0xffffffffu, "sun_caster_vertex_range");
    fault(mut(d.firstIndex), 295u, "sun_caster_index_range");
    fault(mut(d.firstIndex), 0xfffffffeu, "sun_caster_index_range");
}

TEST(VkFrame, OrderMathAndSectionFaults)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    if (!frame)
        return;
    Faults fault{f, *frame};
    const vk_frame::View& v = frame->views[0];
    const vk_frame::CasterGraph& g = v.sun->cascades[0];
    fault(mut(g.order.items[2].ordinal), 1u, "sun_caster_ordinal_duplicate");
    fault(mut(g.order.items[2].ordinal), 3u, "sun_caster_ordinal_missing");
    fault(mut(g.order.items[2].ordinal), 0u, "sun_caster_ordinal_reversed");
    fault(mut(g.order.count), 4u, "sun_caster_unused_entry");
    fault(mut(g.order.skipped), 1u, "sun_caster_skipped");
    fault(mut(g.statics[0].ordinal), 9u, "sun_caster_entry_ordinal");
    fault(mut(v.wallmarks->draws[1].ordinal), 0u, "wallmark_ordinal_duplicate");
    const vk_frame::Blended& b = *v.blended;
    fault(mut(b.sorted.items[1].ordinal), 0u, "sorted_ordinal_duplicate");
    fault(mut(b.sorted.items[2].ordinal), 0u, "sorted_ordinal_reversed");
    fault(mut(b.sorted.count), 3u, "blended_unused_entry");
    fault(mut(b.additive.skipped), 4u, "additive_skipped");

    const float nan = std::numeric_limits<float>::quiet_NaN();
    fault(mut(g.transform[5]), nan, "sun_caster_matrix_nonfinite");
    fault(mut(v.sun->shadow[2][3]), nan, "sun_matrix_nonfinite");
    fault(mut(v.wallmarks->viewProjection[0]), nan, "wallmark_matrix_nonfinite");
    fault(mut(g.models[0].palette), nullptr, "sun_caster_palette_missing");
    fault(mut(frame->meshes[g.models[0].mesh].maxJoint), 1u, "sun_caster_mesh_joint");

    fault(mut(v.local->volumes[0].cookie), kNone, "local_cookie_missing");
    fault(mut(v.local->volumes[0].light), 1u, "local_volume_light");
    fault(mut(v.deferred->lights[1].shadow), 1u, "local_volume_count");
    fault(mut(v.deferred->lights[0].shadow), 0u, "local_volume_count");

    fault(mut(frame->viewCount), 2u, "view_count");
    fault(mut(v.kind), 1u, "view_kind");
}

namespace
{
// A legal display section over the packed frame's images.
struct DisplayFixture
{
    vk_frame::SunShafts shafts{1.f, 0.5f, 0.5f};
    vk_frame::FlareQuad flare{}, sunDisc{};
    vk_frame::Display display{};
    vk_frame::View view{};
    vk_frame::Frame frame{};

    explicit DisplayFixture(const vk_frame::Frame& packed) : view(packed.views[0]), frame(packed)
    {
        display.shafts = &shafts, display.flare = &flare, display.sunDisc = &sunDisc;
        display.middleGray[0] = 1.f, display.middleGray[2] = 1.f;
        display.blur[0] = 1.f;
        display.exposure = display.gamma = display.saturation = 1.f;
        display.sunDirection[1] = -1.f;
        view.display = &display;
        view.sections |= vk_frame::Section::display;
        frame.views = &view;
    }
};
} // namespace

TEST(VkFrame, DisplaySectionActiveInactiveAndWrong)
{
    Fixture f;
    const vk_frame::Frame* packed = f.pack();
    CHECK(packed != nullptr);
    if (!packed)
        return;
    DisplayFixture d(*packed);
    CHECK_EQ(f.check(d.frame), std::string());
    CHECK_EQ(vk_collect::armedSections(d.view), vk_frame::Section::all);
    CHECK(vk_collect::submittedView(d.view).display == &d.display);
    d.display.shafts = nullptr, d.display.flare = nullptr, d.display.sunDisc = nullptr; // none this frame
    CHECK_EQ(f.check(d.frame), std::string());
    d.display.shafts = &d.shafts, d.display.flare = &d.flare, d.display.sunDisc = &d.sunDisc;

    Faults fault{f, d.frame};
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const uint32_t images = d.frame.imageCount;
    vk_frame::Display& x = d.display;
    fault(x.exposure, 0.49f, "display_exposure_range");
    fault(x.gamma, 1.51f, "display_exposure_range");
    fault(x.saturation, 0.49f, "display_exposure_range");
    fault(x.exposure, nan, "display_nonfinite");
    fault(x.flareBlend, nan, "display_nonfinite");
    fault(x.sunColor[2], nan, "display_nonfinite");
    fault(x.final.base1[3], nan, "display_nonfinite");
    fault(x.grading[1], 1.1f, "display_grading_range");
    fault(x.bloom[1], -0.1f, "display_bloom_range");
    fault(x.bloom[2], 0.1f, "display_bloom_range");
    fault(x.blur[0], 0.9f, "display_blur_range");
    fault(x.blur[3], 10.5f, "display_blur_range");
    fault(x.middleGray[0], 0.f, "display_middle_gray");
    fault(x.middleGray[1], -1.f, "display_middle_gray");
    fault(x.middleGray[2], 0.f, "display_middle_gray");
    fault(x.middleGray[3], -1.f, "display_middle_gray");
    fault(x.sunDirection[1], -1.01f, "display_sun_direction");
    fault(x.flags, 4u, "display_flags");
    fault(x.reserved, 1u, "display_reserved");
    fault(x.blueNoise, images, "display_frame_image_index");
    fault(x.final.noiseImage, images, "display_frame_image_index");
    fault(d.flare.image, images, "display_frame_image_index");
    fault(d.flare.blend, 1u, "display_blend"); // the gradient only adds
    fault(d.flare.corners[2][1], nan, "display_nonfinite");
    fault(d.sunDisc.image, images, "display_frame_image_index");
    fault(d.sunDisc.blend, 2u, "display_blend");
    fault(d.sunDisc.color[3], nan, "display_nonfinite");
    // One quad in both slots: the gradient slot keeps the gradient's rule.
    d.sunDisc.blend = 1u;
    d.display.flare = &d.sunDisc;
    CHECK_EQ(f.check(d.frame), std::string("display_blend"));
    d.display.flare = &d.flare;
    d.sunDisc.blend = 0u;
    fault(d.shafts.intensity, 0.f, "display_shafts_intensity");
    fault(d.shafts.radius, nan, "display_nonfinite");
    fault(d.view.display, nullptr, "section_missing");
    fault(d.view.sections, d.view.sections & ~vk_frame::Section::display, "section_unexpected");
}

TEST(VkFrame, Abi14Corrections)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    CHECK(frame != nullptr);
    if (!frame)
        return;
    Faults fault{f, *frame};
    const vk_frame::View& v = frame->views[0];
    vk_frame::LevelDraw& mark = mut(v.wallmarks->draws[0]);
    for (uint32_t mode : {1u, 2u, 3u})
    {
        mark.mode = mode;
        CHECK_EQ(f.check(*frame), std::string());
    }
    mark.mode = 1;
    fault(mark.mode, 0u, "wallmark_mode");
    fault(mark.mode, 4u, "wallmark_mode");

    vk_frame::TransparentDraw& t = mut(v.blended->transparent[0]);
    fault(t.state, 4u, "transparent_state");
    fault(t.state, 1u | (1u << 10), "transparent_state");
    const uint32_t state = t.state;
    t.state = 2u | (1u << 8);
    CHECK_EQ(f.check(*frame), std::string());
    t.state = state;

    vk_frame::ParticleDraw& p = mut(v.blended->particles[3]); // additive: no HUD order rule
    fault(p.state, 1u | 16u, "particle_state");
    fault(p.state, 1u | 8u, "blended_hud_matrix"); // HUD without the matrix
    float matrix[16]{};
    vk_frame::Blended& b = mut(*v.blended);
    fault(b.hudViewProjection, static_cast<const float*>(matrix), "blended_hud_matrix"); // matrix without HUD
    p.state = 3u | 4u | 8u;
    b.hudViewProjection = matrix;
    CHECK_EQ(f.check(*frame), std::string());
    matrix[5] = std::numeric_limits<float>::quiet_NaN();
    CHECK_EQ(f.check(*frame), std::string("blended_hud_matrix"));
    p.state = 1u;
    b.hudViewProjection = nullptr;

    // Result::section is the bit index in the "needs" checks too.
    vk_frame::View view = v;
    vk_frame::Frame changed = *frame;
    changed.views = &view;
    const auto section = [&](uint32_t bit) {
        view.sections = v.sections & ~bit;
        vk_frame::Result result{sizeof(vk_frame::Result)};
        CHECK(!vk_frame::validate(changed, f.resident(), result));
        return result.section;
    };
    view.forward = nullptr;
    CHECK_EQ(section(vk_frame::Section::forward), 8u);
    CHECK_EQ(f.check(changed), std::string("blended_needs_forward"));
    view = v;
    view.wind = nullptr;
    CHECK_EQ(section(vk_frame::Section::wind), 1u);
}

// Runtime wallmarks, tracers and HUD emissive draws.
TEST(VkFrame, RuntimeMarksTracersAndHudEmissive)
{
    std::string error;
    const std::vector<level_particles::Vertex> triangle(3);
    Fixture f;
    level_wallmark::RuntimeBatch mark{};
    mark.vertices = triangle, mark.image = picture("mark"), mark.mode = 4u, mark.cull = 2u;
    mark.blood[0] = 0.5f, mark.blood[1] = 0.25f;
    f.view.wallmarks.runtime = {mark};
    f.view.emissive.hudCount = 1u;
    auto& lamp = f.view.emissive.draws.back().geometry;
    std::memcpy(lamp.wvp, lamp.world, sizeof lamp.wvp); // handsProjection is the identity
    const vk_frame::Frame* frame = f.pack(error);
    CHECK(frame != nullptr);
    CHECK_EQ(error, std::string());
    if (!frame)
        return;
    const vk_frame::View& v = frame->views[0];
    CHECK(v.wallmarks->runtimeCount == 1u && v.wallmarks->runtime[0].vertexCount == 3u);
    CHECK(v.wallmarks->runtime[0].mode == 4u && v.wallmarks->runtime[0].blood[1] == 0.25f);
    CHECK_EQ(v.emissive->hudCount, 1u);

    const auto fault = [&](auto& field, auto value, const char* token) {
        const auto saved = field;
        field = static_cast<std::remove_reference_t<decltype(field)>>(value);
        vk_frame::Result result{};
        result.bytes = sizeof(result);
        CHECK(!vk_frame::validate(*frame, f.resident(), result));
        CHECK_EQ(std::string(result.token), std::string(token));
        field = saved;
    };
    auto& batch = mut(v.wallmarks->runtime[0]);
    fault(batch.mode, 3u, "wallmark_runtime_mode");
    fault(batch.cull, 0u, "wallmark_runtime_cull");
    fault(batch.mode, 2u, "wallmark_runtime_blood");
    fault(batch.vertexCount, 4u, "wallmark_vertex_count");
    fault(mut(batch.vertices[0].position[0]), std::numeric_limits<float>::quiet_NaN(), "wallmark_vertex_nonfinite");
    fault(mut(v.emissive->hudCount), v.emissive->count + 1u, "emissive_hud_count");
    fault(mut(v.emissive->draws[v.emissive->count - 1].model.wvp[0]), 9.f, "emissive_hud_wvp");

    Fixture unknown;
    mark.mode = 0u;
    unknown.view.wallmarks.runtime = {mark};
    CHECK(unknown.pack(error) == nullptr);
    CHECK_EQ(error, std::string("wallmark_runtime_shader"));
}

// The cigarette tip: flat emissive draws carry no image.
TEST(VkFrame, FlatEmissiveTakesNoImage)
{
    for (const level_emissive::Mode mode : {level_emissive::Mode::TipRed, level_emissive::Mode::TipLow})
    {
        Fixture f;
        f.view.emissive.draws.back().mode = mode;
        f.view.emissive.draws.back().base.reset();
        std::string error;
        const vk_frame::Frame* frame = f.pack(error);
        CHECK(frame != nullptr);
        CHECK_EQ(error, std::string());
        if (!frame)
            return;
        const vk_frame::Emissive& e = *frame->views[0].emissive;
        vk_frame::EmissiveDraw& d = mut(e.draws[e.count - 1]);
        CHECK(d.mode == static_cast<uint32_t>(mode) && d.image == kNone);
        d.image = 0;
        vk_frame::Result result{};
        result.bytes = sizeof(result);
        CHECK(!vk_frame::validate(*frame, f.resident(), result));
        CHECK_EQ(std::string(result.token), std::string("emissive_flat_image"));
    }
}

TEST(VkFrame, PackerRefusesUnsetSourceValues)
{
    const auto refuses = [](auto&& unset, const char* token) {
        Fixture f;
        unset(f.view);
        std::string error;
        CHECK(f.pack(error) == nullptr);
        CHECK_EQ(error, std::string(token));
    };
    refuses([](level_view::View& v) { v.heightFog.reset(); }, "height_fog_unset");
    refuses([](level_view::View& v) { v.shadows.twoSided.reset(); }, "sun_two_sided_unset");
    refuses([](level_view::View& v) { v.local.twoSided.reset(); }, "local_two_sided_unset");
    refuses([](level_view::View& v) { v.wallmarks.draws[1].mode = 0; }, "wallmark_mode_unset");
    refuses([](level_view::View& v) { v.transparent.sorted[0].state = 0; }, "transparent_state_unset");
    refuses([](level_view::View& v) { v.transparent.distort[0].state = 0; }, "transparent_state_unset");
    refuses([](level_view::View& v) { v.particles.draws[0].state = 0; }, "particle_state_unset");
    refuses([](level_view::View& v) { v.particles.draws[0].state = 1u | 8u; }, "particle_hud_matrix_unset");
}

TEST(VkFrame, HudSortedGeometry)
{
    Fixture f;
    // The environment mesh goes last: p0 p2 lightmap3 environment5.
    f.view.transparent.sorted[0].ordinal = f.view.transparent.sorted[0].model.ordinal = 5;
    std::swap(f.view.transparent.sorted[0], f.view.transparent.sorted[1]);
    const vk_frame::Frame* frame = f.pack();
    CHECK(frame != nullptr);
    if (!frame)
        return;
    const vk_frame::Blended& b = *frame->views[0].blended;
    vk_frame::TransparentDraw& near = mut(b.transparent[1]);
    vk_frame::TransparentDraw& glass = mut(b.transparent[2]);
    for (vk_frame::TransparentDraw* d : {&near, &glass})
        std::memcpy(d->model.wvp, d->model.world, sizeof d->model.wvp); // handsProjection is the identity
    CHECK_EQ(f.check(*frame), std::string());
    near.state |= vk_frame::kHudState;
    CHECK_EQ(f.check(*frame), std::string());
    near.model.wvp[0] += 1.f;
    CHECK_EQ(f.check(*frame), std::string("transparent_hud_wvp"));
    near.model.wvp[0] -= 1.f;
    Faults fault{f, *frame};
    fault(mut(b.transparent[0]).state, 1u | vk_frame::kHudState, "transparent_hud_lightmap");
    fault(glass.state, 1u | vk_frame::kHudState, "distort_hud_list");
    // A HUD particle that the world mesh and particle follow.
    float matrix[16]{};
    vk_frame::Blended& blended = mut(b);
    blended.hudViewProjection = matrix;
    mut(b.particles[b.sorted.items[0].index]).state |= 8u;
    CHECK_EQ(f.check(*frame), std::string("sorted_hud_order"));
}

// The pond view-projection of LevelShadowModel.ValidateDrawDenormalProducts as
// the hands projection of a HUD draw: projects() allows the same underflow.
TEST(VkFrame, HudWvpDenormalProducts)
{
    const float vp[16] = {
        -0x1.33735ap-1f, -0x1.0afp-137f, -0x1.66fc72p-1f, -0x1.66d638p-1f,
        -0x1.a5p-138f, 0x1.7f218ap+0f, 0.f, 0.f,
        0x1.2e1554p-1f, 0x1.064p-137f, -0x1.6d5d4ap-1f, -0x1.6d3662p-1f,
        -0x1.0e8a7p+7f, 0x1.2d04e8p+4f, -0x1.6734f8p+7f, -0x1.66a85p+7f};
    Fixture f;
    // The environment mesh goes last, as a HUD entry must.
    f.view.transparent.sorted[0].ordinal = f.view.transparent.sorted[0].model.ordinal = 5;
    std::swap(f.view.transparent.sorted[0], f.view.transparent.sorted[1]);
    const vk_frame::Frame* frame = f.pack();
    CHECK(frame != nullptr);
    if (!frame)
        return;
    const vk_frame::View& v = frame->views[0];
    vk_frame::TransparentDraw& near = mut(v.blended->transparent[1]);
    near.state |= vk_frame::kHudState;
    std::memcpy(f.handsProjection, vp, sizeof vp);
    CHECK(v.scene->handsProjection == f.handsProjection);
    for (int step = 0; step < 64; ++step)
    {
        const float angle = 0.0981747704f * static_cast<float>(step);
        const float c = std::cos(angle), s = std::sin(angle);
        const float world[16] = {c, 0.f, -s, 0.f, 0.f, 1.f, 0.f, 0.f, s, 0.f, c, 0.f, 3.f, 1.f, 7.f, 1.f};
        for (std::uint32_t e = 0; e < 16u; ++e)
        {
            near.model.world[e] = near.model.objectWorld[e] = world[e];
            volatile float sum = 0.f;
            for (std::uint32_t k = 0; k < 4u; ++k)
            {
                const volatile float term = world[e / 4u * 4u + k] * vp[k * 4u + e % 4u];
                sum = sum + term;
            }
            near.model.wvp[e] = sum;
        }
        CHECK_EQ(f.check(*frame), std::string());
        // A wrong value of that size is still refused.
        near.model.wvp[9] += 1e-40f;
        CHECK_EQ(f.check(*frame), std::string("transparent_hud_wvp"));
    }
}

TEST(VkFrame, PackerCarriesSourceValues)
{
    Fixture f;
    f.view.heightFog = false, f.view.shadows.twoSided = false, f.view.local.twoSided = true;
    f.view.wallmarks.draws[0].mode = 2, f.view.wallmarks.draws[1].mode = 3;
    f.view.transparent.sorted[0].state = 3u | (1u << 8);
    f.view.particles.draws[3].state = 3u | 4u | 8u; // additive: no HUD order rule
    std::array<float, 16> matrix{};
    matrix[0] = 5.f;
    f.view.particles.hudViewProjection = matrix;
    const vk_frame::Frame* frame = f.pack();
    CHECK(frame != nullptr);
    if (!frame)
        return;
    CHECK_EQ(f.check(*frame), std::string());
    const vk_frame::View& v = frame->views[0];
    CHECK_EQ(v.heightFog, 0u);
    CHECK_EQ(v.sun->twoSided, 0u);
    CHECK_EQ(v.local->twoSided, 1u);
    CHECK_EQ(v.wallmarks->draws[0].mode, 2u);
    CHECK_EQ(v.wallmarks->draws[1].mode, 3u);
    CHECK_EQ(v.blended->transparent[0].state, 3u | (1u << 8));
    CHECK(v.blended->hudViewProjection && v.blended->hudViewProjection[0] == 5.f);
    uint32_t hud = 0;
    for (uint32_t i = 0; i < v.blended->particleCount; ++i)
        hud += v.blended->particles[i].state == (3u | 4u | 8u);
    CHECK_EQ(hud, 1u);
}

namespace
{
level_display::Source displaySource()
{
    level_display::Source d{};
    d.drawShafts = true, d.drawFlare = true, d.drawSunDisc = true;
    d.shafts = level_display::Shafts{1.f, 2.f, 3.f};
    level_display::Flare flare{};
    flare.corners[5] = 6.f, flare.color[1] = 0.5f, flare.image = picture("flare");
    d.flare = flare;
    flare.corners[5] = 9.f, flare.image = picture("disc");
    flare.blend = level_display::SourceBlend::Replace; // the moon
    d.sunDisc = flare;
    level_display::Final final{};
    final.color = 7, final.gray = 8, final.brightness = {1.f, 2.f, 3.f}, final.noise = {4.f, 5.f, 6.f, 7.f};
    d.final = final;
    d.middleGray = {1.f, 0.f, 1.f, 0.f}, d.bloom = {1.f, 2.f, 0.f, 4.f}, d.blur = {1.f, 2.f, 3.f, 4.f};
    d.exposure = 1.1f, d.gamma = 0.9f, d.saturation = 1.f, d.flareBlend = 0.25f;
    d.grading = {0.1f, 0.2f, 0.3f}, d.sunDirection = {0.f, -1.f, 0.f}, d.sunColor = {4.f, 5.f, 6.f};
    d.useAces = true, d.combineBloom = false;
    d.noiseImage = picture("noise"), d.blueNoise = picture("blue");
    return d;
}
} // namespace

TEST(VkFrame, PackerCarriesTheDisplaySource)
{
    Fixture f;
    f.view.display = displaySource();
    f.sections = vk_frame::Section::all;
    const vk_frame::Frame* frame = f.pack();
    CHECK(frame != nullptr);
    if (!frame)
        return;
    CHECK_EQ(f.check(*frame), std::string());
    const vk_frame::Display* d = frame->views[0].display;
    CHECK(d && d->shafts && d->flare);
    if (!d || !d->shafts || !d->flare)
        return;
    CHECK_EQ(d->shafts->radius, 3.f);
    CHECK_EQ(d->flare->corners[1][1], 6.f);
    CHECK_EQ(std::string(frame->images[d->flare->image].name), std::string("flare"));
    CHECK(d->sunDisc != nullptr);
    if (d->sunDisc)
    {
        CHECK_EQ(d->sunDisc->corners[1][1], 9.f);
        CHECK_EQ(std::string(frame->images[d->sunDisc->image].name), std::string("disc"));
        CHECK_EQ(d->sunDisc->blend, 1u);
    }
    CHECK_EQ(d->flare->blend, 0u);
    {
    }
    CHECK_EQ(d->final.gray, 8u);
    CHECK_EQ(d->final.noise[3], 7.f);
    CHECK_EQ(std::string(frame->images[d->final.noiseImage].name), std::string("noise"));
    CHECK_EQ(std::string(frame->images[d->blueNoise].name), std::string("blue"));
    CHECK_EQ(d->bloom[3], 4.f);
    CHECK_EQ(d->flareBlend, 0.25f);
    CHECK_EQ(d->sunColor[2], 6.f);
    CHECK_EQ(d->flags, 1u);

    f.view.display->drawShafts = false, f.view.display->drawFlare = false, f.view.display->drawSunDisc = false;
    f.view.display->shafts.reset(), f.view.display->flare.reset(), f.view.display->sunDisc.reset();
    frame = f.pack();
    CHECK(frame && !frame->views[0].display->shafts && !frame->views[0].display->flare &&
        !frame->views[0].display->sunDisc);
}

TEST(VkFrame, SunSourceBlendFollowsTheShaderName)
{
    level_display::SourceBlend blend = level_display::SourceBlend::Replace;
    CHECK(level_display::sourceBlend("effects\\sun", blend) && blend == level_display::SourceBlend::Add);
    CHECK(level_display::sourceBlend("effects\\moon", blend) && blend == level_display::SourceBlend::Replace);
    CHECK(!level_display::sourceBlend("effects\\moon_new", blend));
    CHECK(!level_display::sourceBlend("", blend));
}

// C5-02. The resolver stands for level_model_images::resolve (texture, R4's placeholder, null).
TEST(VkFrame, SunDiscWithoutItsTextureNeverRefusesTheFrame)
{
    const auto run = [](const level_display::Image& resolved, const char* drawn) {
        Fixture f;
        f.view.display = displaySource();
        f.sections = vk_frame::Section::all;
        level_display::Flare quad = *f.view.display->sunDisc;
        quad.image = nullptr;
        f.view.display->sunDisc.reset();
        const bool placed = level_display::placeQuad(f.view.display->drawSunDisc, f.view.display->sunDisc, quad,
            "disc", [&](const char*) { return resolved; });
        CHECK_EQ(placed, drawn != nullptr);
        const vk_frame::Frame* frame = f.pack();
        CHECK(frame != nullptr);
        if (!frame)
            return;
        const vk_frame::FlareQuad* disc = frame->views[0].display->sunDisc;
        CHECK_EQ(disc != nullptr, drawn != nullptr);
        if (disc && drawn)
            CHECK_EQ(std::string(frame->images[disc->image].name), std::string(drawn));
    };
    run(picture("disc"), "disc");               // texture present: unchanged
    run(picture("placeholder"), "placeholder"); // texture missing, placeholder present
    run(nullptr, nullptr);                      // both missing: left out, the frame is accepted
}

TEST(VkFrame, PackerRefusesUnsetDisplayValues)
{
    const auto refuses = [](auto&& unset, const char* token) {
        Fixture f;
        f.view.display = displaySource();
        f.sections = vk_frame::Section::all;
        unset(*f.view.display);
        std::string error;
        CHECK(f.pack(error) == nullptr);
        CHECK_EQ(error, std::string(token));
    };
#define UNSET(field) refuses([](level_display::Source& d) { d.field = {}; }, "display_" #field "_unset");
    UNSET(drawShafts) UNSET(drawFlare) UNSET(drawSunDisc) UNSET(sunDisc) UNSET(shafts) UNSET(flare) UNSET(final) UNSET(middleGray) UNSET(bloom)
    UNSET(blur) UNSET(exposure) UNSET(gamma) UNSET(saturation) UNSET(flareBlend) UNSET(grading)
    UNSET(sunDirection) UNSET(sunColor) UNSET(useAces) UNSET(combineBloom) UNSET(noiseImage) UNSET(blueNoise)
#undef UNSET
    refuses([](level_display::Source& d) { d.flare->image = nullptr; }, "display_flare_image_unset");
    refuses([](level_display::Source& d) { d.sunDisc->image = nullptr; }, "display_sunDisc_image_unset");
}

TEST(VkFrame, ShadowFlagAfterPrefixIsRejected)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    if (!frame)
        return;
    vk_game::DeferredPacket& packet = mut(*frame->views[0].deferred);
    level_lighting::Light lights[3] = {packet.lights[0], packet.lights[1], packet.lights[0]};
    packet.lights = lights, packet.lightCount = 3;
    CHECK_EQ(f.check(*frame), std::string("local_shadow_prefix"));
    lights[2].shadow = 0;
    CHECK_EQ(f.check(*frame), std::string());
}

TEST(VkFrame, RepeatedPackingIsIdenticalAndResetLeavesNothing)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    if (!frame)
        return;
    const auto snapshot = [](const vk_frame::Frame& x) {
        const vk_frame::View& v = x.views[0];
        std::string out(reinterpret_cast<const char*>(&x), sizeof x);
        const auto add = [&](const void* data, std::size_t bytes) {
            out.append(static_cast<const char*>(data), bytes);
        };
        add(&v, sizeof v), add(v.sun, sizeof *v.sun), add(v.local, sizeof *v.local), add(v.blended, sizeof *v.blended);
        add(x.meshes, x.meshCount * sizeof(vk_frame::Mesh));
        add(v.blended->transparent, v.blended->transparentCount * sizeof(vk_frame::TransparentDraw));
        add(v.blended->sorted.items, v.blended->sorted.count * sizeof(vk_frame::PassItem));
        return out;
    };
    const std::string first = snapshot(*frame);
    const uint32_t images = frame->imageCount, meshes = frame->meshCount;
    const vk_frame::Frame* again = f.pack();
    CHECK(again == frame);
    CHECK(snapshot(*again) == first);
    CHECK_EQ(again->imageCount, images);
    CHECK_EQ(again->meshCount, meshes);
    f.storage.reset();
    CHECK_EQ(frame->version, 0u);
    CHECK_EQ(frame->viewCount, 0u);
    CHECK(frame->views == nullptr && frame->images == nullptr && frame->meshes == nullptr);
}

TEST(VkFrame, SourceValidatorsRejectBadStreams)
{
    Fixture f(false);
    f.view.shadows = {}, f.view.receiver = {}, f.view.local = {}, f.view.meadow = {}, f.view.equipment = {};
    f.view.emissive = {}, f.view.forward = {}, f.view.transparent = {}, f.view.particles = {}, f.view.wallmarks = {};
    f.view.rigid = {}, f.view.skin = {}, f.view.hands = {};
    vk_frame::Input in = f.input();
    std::string error;
    CHECK(vk_frame::checkSources(in, error));
    f.view.wallmarks.active = true;
    CHECK(!vk_frame::checkSources(in, error));
    CHECK_EQ(error, std::string("source_wallmarks_invalid"));
}

TEST(VkFrame, CarriedRecordFaults)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    if (!frame)
        return;
    Faults fault{f, *frame};
    const vk_frame::View& v = frame->views[0];
    const vk_game::DeferredPacket& p = *v.deferred;

    // 1. Model bindings.
    fault(mut(p.rigid[0].images[0]), kNone, "rigid_binding_image_missing");
    fault(mut(p.rigid[0].images[5]), 0u, "rigid_binding_image_unexpected");
    fault(mut(v.equipment->bindings[0].images[0]), kNone, "equipment_binding_image_missing");
    fault(mut(p.skin[0].geometryVertexCount), 3u, "skin_binding_geometry_rows");

    // 2. Static gloss.
    level_gloss::Binding& gloss = mut(p.staticGloss[0]);
    level_gloss::Binding bad = gloss;
    bad.mode = static_cast<level_gloss::Mode>(77);
    fault(gloss, bad, "gloss_binding");
    bad = gloss, bad.parallax = static_cast<level_gloss::Parallax>(77);
    fault(gloss, bad, "gloss_binding");
    bad = makeGloss(3)[2], bad.parallax = level_gloss::Parallax::Classic;
    fault(gloss, bad, "gloss_binding");
    fault(mut(p.staticGloss[1].foliageNormal), kTextures, "gloss_level_image_index");

    // 3 and 4. Hemisphere and lights.
    fault(mut(p.staticHemi[0].source), static_cast<level_hemi::Source>(77), "hemi_source");
    fault(mut(p.lights[1].kind), static_cast<level_lighting::Kind>(77), "light_kind");
    fault(mut(p.lights[1].shadow), 77u, "light_shadow");

    // 5. Weather.
    vk_game::DeferredPacket& packet = mut(p);
    const vk_game::DeferredWeatherImage& image = p.weatherImages[0];
    fault(mut(image.bytes), nullptr, "weather_image_pointer");
    fault(mut(image.name), nullptr, "weather_image_pointer");
    fault(mut(image.nameBytes), 0u, "weather_image_name");
    fault(mut(image.format), 77u, "weather_image_shape");
    fault(mut(image.edge), 5000u, "weather_image_shape");
    fault(mut(image.byteCount), image.byteCount - 1, "weather_image_bytes");
    fault(mut(image.extraLevels), image.extraLevels + 1, "weather_image_mips");
    fault(mut(image.mipByteCount), 4u, "weather_image_mips");
    fault(mut(image.hash), 0u, "weather_image_hash");
    fault(mut(image.cube), !image.cube, "weather_image_bytes");
    fault(packet.weatherSky.images[0], kNone, "weather_image_missing");
    fault(packet.weatherEnvironment[1], kNone, "weather_image_missing");
    fault(packet.weatherSky.images[0], p.weatherDome.images[0], "weather_image_cube");
    fault(packet.weatherDome.images[0], p.weatherSky.images[0], "weather_image_cube");
    fault(packet.weatherSky.vertices, nullptr, "weather_sky_null");
    fault(packet.weatherSky.indexCount, 3u, "weather_sky_geometry");
    fault(packet.weatherDome.indices, nullptr, "weather_dome_null");
    fault(packet.weatherDome.indexCount, 4u, "weather_dome_geometry");
    fault(packet.weatherActive, false, "weather_inactive");
    fault(packet.weatherTime, -1.f, "weather_time");
    fault(packet.weatherImageCount, 7u, "weather_image_count");

    // 6. UI.
    fault(f.uiDraws[0].vertices, nullptr, "ui_vertices_null");
    fault(f.uiDraws[0].image, nullptr, "ui_image_missing");
    const vk_game::FlatDraw glyph = f.uiDraws[0];
    f.uiDraws[0].vertices = nullptr, f.uiDraws[0].image = nullptr;
    CHECK_EQ(f.check(*frame), std::string("ui_image_missing"));
    f.uiDraws[0] = glyph;
    fault(f.uiDraws[0].role, 77u, "ui_draw_role");
    fault(f.uiDraws[0].vertexCount, 3u, "ui_draw_vertex_count");
    fault(f.uiDraws[0].name, nullptr, "ui_draw_name");
    fault(f.uiDraws[0].clip[2], 641, "ui_draw_clip");
    fault(f.uiDraws[1].shadow, true, "ui_draw_shadow");
    fault(f.uiDraws[1].image, &f.uiImage, "ui_reticle_resources");
    fault(f.uiDraws[1].vertexCount, 262144u, "ui_vertex_limit");
    fault(f.ui.draws, nullptr, "ui_draws_null");
    fault(f.ui.menu, true, "ui_menu");
    fault(f.ui.deviceFrame, 12u, "ui_device_frame");
    fault(f.uiImage.width, 0u, "ui_image_extent");
    fault(f.uiImage.rgba, nullptr, "ui_image_payload");
    fault(f.uiImage.bytes, 63u, "ui_image_payload");

    // Model and cube image records.
    fault(mut(frame->images[0].byteCount), 63u, "image_bytes");
    fault(mut(frame->images[0].width), 8u, "image_bytes");
    fault(mut(frame->images[0].name), "A", "image_name");
    fault(mut(frame->cubes[0].byteCount), 383u, "cube_bytes");
}

TEST(VkFrame, ShadowWordWithoutLocalAndDomeWithoutClouds)
{
    Fixture f;
    f.view.local = {};
    f.view.weather = makeWeather(false);
    f.view.lighting.lights = {makePoint(), makeSpot()};
    f.sections = vk_frame::Section::all & ~vk_frame::Section::local & ~vk_frame::Section::display;
    const vk_frame::Frame* frame = f.pack();
    if (!frame)
        return;
    CHECK_EQ(f.check(*frame), std::string());
    Faults fault{f, *frame};
    vk_game::DeferredPacket& p = mut(*frame->views[0].deferred);
    fault(mut(p.lights[0].shadow), 77u, "light_shadow");
    fault(p.weatherDome.images[0], 0u, "weather_dome_image_unexpected");
    fault(p.weatherWind, 1u, "weather_wind");
    fault(p.weatherDome.vertexCount, 3u, "weather_dome_geometry");
}

TEST(VkFrame, ModelModesTenToTwelveCopyFoliageWords)
{
    using level_model_surface::Mode;
    for (const Mode mode : {Mode::FlatDetail, Mode::ArefFoliage, Mode::ColorClassic})
    {
        Fixture f;
        level_model_surface::Binding b = makeModelBinding(mode, "rigid");
        if (mode == Mode::ArefFoliage)
            b.material = 0.15f, b.alphaRef = 0.5f, b.foliageGloss = 0.75f, b.wetness = 0.25f;
        else
            b.scale = 0.5f;
        f.view.modelSurface.rigid = {b};
        const vk_frame::Frame* frame = f.pack();
        if (!frame)
            return;
        CHECK_EQ(f.check(*frame), std::string());
        const vk_game::DeferredModelBinding& out = frame->views[0].deferred->rigid[0];
        CHECK_EQ(out.mode, static_cast<uint32_t>(mode));
        CHECK_EQ(out.foliageGloss, mode == Mode::ArefFoliage ? 0.75f : 0.f);
        CHECK_EQ(out.wetness, mode == Mode::ArefFoliage ? 0.25f : 0.f);
        CHECK_EQ(out.scale, b.scale);
    }
}

// R10: influence counts the recorder cannot draw are rejected before any image is acquired.
TEST(VkFrame, InfluenceCountsOutsideThePipelines)
{
    Fixture f;
    const vk_frame::Frame* frame = f.pack();
    CHECK(frame != nullptr);
    if (!frame)
        return;
    Faults fault{f, *frame};
    const vk_frame::View& v = frame->views[0];
    fault(mut(v.equipment->draws[0].words[11]), 0u, "equipment_influences");
    fault(mut(v.equipment->draws[0].words[11]), 5u, "equipment_influences");
    fault(mut(frame->meshes[v.emissive->draws[0].model.mesh].influences), 3u, "emissive_influences");
}

