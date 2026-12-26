#include "mini_test.h"
#include "../ogsr_engine/Include/level_preview.h"

#include "../ogsr_engine/Include/level_equipment.h"
#include "../ogsr_engine/Include/level_hands.h"
#include "../ogsr_engine/Include/level_model_surface.h"
#include "../ogsr_engine/Include/level_rigid.h"
#include "../ogsr_engine/Include/level_skin.h"
#include "../ogsr_engine/Include/level_shadow.h"
#include "../ogsr_engine/Include/level_view.h"
#include "../ogsr_engine/Include/level_wallmark.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// CPU-only tests for the portable first-person equipment validation
// (ogsr_engine/Include/level_equipment.h, N7 M4 interface) and the two
// appended level_view::View fields. Covers the whole portable contract
// without an engine, D3D, device, WARP or game state:
//  - View field defaults and independence from other streams
//  - the inactive path: valid exactly with generation 0, no draws, no bindings
//    (even with garbage in other streams), PiP always inactive
//  - the active path: equipment.active == (wallmarks.active && !pip),
//    deferred, shadows.active, hands.active
//  - shared nonzero generation across equipment/hands/shadows/wallmarks
//  - level_hands::validate(view) required on active path
//  - level_skin::validate(equipment) for immutable mesh rules
//  - equipment.draws and equipmentBindings equal lengths, empty active legal
//  - per-draw: object==1, shared nonzero lifetime, material-specific validation
// OGSR equipment regressions by GPT-6.3 Astra (Codex).
// No names, counts, hardcoded IDs. No producer/GPU changes.
// Author: Nemotron 3 Ultra (NVIDIA, T3 Code)

namespace
{
using level_skin::Bone;
using level_skin::Draw;
using level_skin::Mesh;
using level_skin::Stream;
using level_skin::Vertex;
using level_model_surface::Binding;
using level_model_surface::Geometry;
using level_model_surface::Image;
using level_model_surface::Mode;
using level_model_surface::hashBytes;
using level_model_surface::validateBinding;

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();

// --- builders ---

std::shared_ptr<const Mesh> MakeEquipmentMesh(uint32_t rows = 3u)
{
    auto m = std::make_shared<Mesh>();
    m->influences = 1u; // rigid single = 1W
    m->vb.resize(rows);
    for (uint32_t i = 0; i < rows; ++i)
    {
        Vertex& v = m->vb[i];
        v.position[0] = static_cast<float>(i) + 1.0f;
        v.position[1] = 2.0f;
        v.position[2] = 3.0f;
        v.normal[2] = 1.0f;
        v.joints[0] = 0u; // joint0 only
        v.weights[0] = 1.0f;
        // missing slots zero
        v.joints[1] = v.joints[2] = v.joints[3] = 0u;
        v.weights[1] = v.weights[2] = v.weights[3] = 0.0f;
    }
    m->ib.resize(3u);
    m->ib[0] = 0u;
    m->ib[1] = rows > 1u ? 1u : 0u;
    m->ib[2] = rows > 2u ? 2u : 0u;
    return m;
}

std::vector<Bone> MakePalette(uint32_t size, float x)
{
    std::vector<Bone> palette(size);
    for (uint32_t b = 0; b < size; ++b)
    {
        Bone& bone = palette[b];
        bone.rows[0] = 1.0f;
        bone.rows[5] = 1.0f;
        bone.rows[10] = 1.0f;
        bone.rows[3] = x + static_cast<float>(b);
        bone.rows[7] = -x;
        bone.rows[11] = x * 0.5f;
    }
    return palette;
}

void MakeMatrix(float m[16], float x)
{
    for (uint32_t i = 0; i < 16u; ++i)
        m[i] = 0.0f;
    m[0] = 1.0f;
    m[5] = 1.0f;
    m[10] = 1.0f;
    m[12] = x;
    m[15] = 1.0f;
}

Draw MakeEquipmentDraw(uint32_t lifetime, const std::shared_ptr<const Mesh>& mesh,
                       uint32_t paletteSize, float x)
{
    Draw d;
    d.object = 1u; // equipment namespace, primary slot
    d.lifetime = lifetime;
    d.model = level_rigid::modelHash("equipment");
    d.child = 0u;
    d.mesh = level_skin::meshHash(*mesh);
    d.first = 0u;
    d.count = 3u;
    d.vertices = static_cast<uint32_t>(mesh->vb.size());
    d.geometry = mesh;
    d.palette = MakePalette(paletteSize, x);
    d.previousPalette = d.palette;
    MakeMatrix(d.world, x);
    std::memcpy(d.previous, d.world, sizeof(d.previous));
    d.history = false;
    return d;
}

std::shared_ptr<const Image> MakeImage(const char* name = "test\\equip")
{
    auto img = std::make_shared<Image>();
    img->name = name;
    img->width = 4;
    img->height = 4;
    img->levels = 1;
    img->format = level_texture::Format::RGBA8;
    img->bytes.assign(64, 0xAB);
    img->hash = hashBytes(img->bytes.data(), img->bytes.size());
    return img;
}

// Minimal row-major perspective projection the level_lighting.h contract
// accepts: finite, positive x/y scales, [11] approximately 1, [14] < 0 and
// an exact zero [15].
void SetProjection(float (&out)[16], float scale = 1.f, float wDiv = 1.f, float nearPush = -1.f)
{
    for (float& v : out)
        v = 0.f;
    out[0] = scale;
    out[5] = scale;
    out[11] = wDiv;
    out[14] = nearPush;
}

Binding MakeHudBinding(std::size_t verts = 4)
{
    Binding b;
    b.mode = Mode::Hud;
    b.material = 0.25f;
    b.positive[0] = b.positive[1] = b.positive[2] = 0.5f;
    b.negative[0] = b.negative[1] = b.negative[2] = 0.5f;
    b.scale = 0.f; // Hud doesn't use scale
    b.parallax = 0.f; // Hud doesn't use parallax
    b.alphaRef = 0.f; // Hud doesn't use alphaRef
    b.tessLod = 0.f; // Hud isn't PN
    for (float& v : b.tessProjection)
        v = 0.f;
    auto geo = std::make_shared<Geometry>();
    geo->vertices.resize(verts);
    for (std::size_t i = 0; i < verts; ++i)
    {
        geo->vertices[i].uv[0] = 0.25f;
        geo->vertices[i].uv[1] = 0.75f;
        geo->vertices[i].tangent[0] = 1.f;
        geo->vertices[i].binormal[2] = 1.f;
    }
    geo->hash = level_model_surface::detail::hashVerticesLe(
        geo->vertices.data(), geo->vertices.size());
    b.geometry = geo;
    auto img = MakeImage();
    b.images[0] = img;
    b.images[1] = img; // Hud uses 2 stages (t2 is rain, omitted on dry)
    return b;
}

void MakeWorldVp(float p[16])
{
    for (uint32_t i = 0; i < 16u; ++i)
        p[i] = 0.0f;
    p[0] = 1.0f;
    p[5] = 1.0f;
    p[10] = 1.0f;
    p[15] = 1.0f;
}

void MakeHudProjection(float p[16])
{
    for (uint32_t i = 0; i < 16u; ++i)
        p[i] = 0.0f;
    p[11] = 1.0f;
    p[14] = -0.005f;
}

level_view::View MakeBaseView(uint32_t generation)
{
    level_view::View v{};
    v.pip = false;
    v.frame = 10u;
    v.play = 1u;
    v.width = 64u;
    v.height = 64u;
    MakeWorldVp(v.viewProjection);
    v.directory = L"test";

    // Skin active for hands pairing
    v.skin.active = true;
    v.skin.generation = generation;

    // Hands active and valid
    v.hands.active = true;
    v.hands.generation = generation;
    MakeHudProjection(v.handsProjection);

    // Deferred armed
    v.deferred = true;

    // Shadows active
    v.shadows.active = true;
    v.shadows.generation = generation;
    for (uint32_t ci = 0; ci < 3u; ++ci)
    {
        float span = level_shadow::kCascadeSpans[ci];
        float want = 2.0f / span;
        for (int i = 0; i < 16; ++i)
            v.shadows.cascades[ci].transform[i] = 0.f;
        v.shadows.cascades[ci].transform[0] = want;
        v.shadows.cascades[ci].transform[5] = want;
        v.shadows.cascades[ci].transform[10] = want;
        v.shadows.cascades[ci].transform[15] = 1.f;
        // At least one static per cascade
        v.shadows.cascades[ci].statics.push_back(level_shadow::Static{});
        v.shadows.cascades[ci].statics[0].ordinal = 0;
        v.shadows.cascades[ci].statics[0].visual = 0;
        v.shadows.cascades[ci].statics[0].material = 1;
        v.shadows.cascades[ci].statics[0].vb = 0;
        v.shadows.cascades[ci].statics[0].ib = 0;
        v.shadows.cascades[ci].statics[0].stride = 32;
        v.shadows.cascades[ci].statics[0].baseVertex = 0;
        v.shadows.cascades[ci].statics[0].vertexCount = 4;
        v.shadows.cascades[ci].statics[0].firstIndex = 0;
        v.shadows.cascades[ci].statics[0].indexCount = 6;
        v.shadows.cascades[ci].statics[0].lod = -1;
        v.shadows.cascades[ci].statics[0].mode = level_shadow::Mode::Opaque;
    }
    v.shadows.wind.image = UINT32_MAX;

    // Wallmarks active
    v.wallmarks.active = true;
    v.wallmarks.generation = generation;
    v.wallmarks.eye[0] = 0.f; v.wallmarks.eye[1] = 0.f; v.wallmarks.eye[2] = 0.f;
    v.wallmarks.direction[0] = 0.f; v.wallmarks.direction[1] = 0.f; v.wallmarks.direction[2] = 1.f;

    return v;
}

#define CHECK_INVALID(view, token)                                              \
    do                                                                          \
    {                                                                           \
        std::string err_;                                                       \
        if (level_equipment::validate((view), err_))                            \
            mini::Fail(__FILE__, __LINE__, "expected invalid: " token);         \
        else if (!(err_ == (token)))                                            \
            mini::Fail(__FILE__, __LINE__, "expected " token ", got " + err_);  \
    } while (0)

#define CHECK_VALID(view)                                                       \
    do                                                                          \
    {                                                                           \
        std::string err_;                                                       \
        if (!level_equipment::validate((view), err_))                           \
            mini::Fail(__FILE__, __LINE__, "expected valid, got " + err_);      \
    } while (0)

} // namespace

// --- View fields default ---

TEST(LevelEquipment, ViewEquipmentFieldsDefault)
{
    level_view::View v{};
    CHECK(!v.equipment.active);
    CHECK_EQ(v.equipment.generation, 0u);
    CHECK(v.equipment.draws.empty());
    CHECK(v.equipmentBindings.empty());
    // Equipment stream is independent of other streams
    v.skin.active = true;
    v.skin.generation = 9u;
    CHECK(!v.equipment.active);
    CHECK_EQ(v.equipment.generation, 0u);
}

// --- Inactive path ---
// For inactive path: equipment.active must be false AND (wallmarks.active == false || pip == true)

TEST(LevelEquipment, InactiveEquipmentValidOnlyAsEmpty)
{
    level_view::View v = MakeBaseView(5u);
    // Make equipment inactive by setting wallmarks inactive
    v.wallmarks.active = false;
    v.equipment.active = false; // matches expected inactive
    v.equipment.generation = 0u;
    CHECK_VALID(v);
    // Even with garbage in other streams
    v.skin.active = false;
    v.hands.active = false;
    v.shadows.active = false;
    v.deferred = false;
    v.pip = true;
    CHECK_VALID(v); // nothing but equipment stream shape is inspected on this path
}

TEST(LevelEquipment, InactiveRejectsGenerationOrDrawsOrBindings)
{
    const auto mesh = MakeEquipmentMesh();
    level_view::View v = MakeBaseView(5u);
    // Make equipment inactive via wallmarks
    v.wallmarks.active = false;
    v.equipment.active = false;
    v.equipment.generation = 1u;
    CHECK_INVALID(v, "equipment_inactive_generation");
    v.equipment.generation = 0u;
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 1u, 1.0f));
    CHECK_INVALID(v, "equipment_inactive_draws");
    v.equipment.draws.clear();
    v.equipmentBindings.push_back(MakeHudBinding());
    CHECK_INVALID(v, "equipment_inactive_bindings");
}

// --- Active path: prerequisites ---

TEST(LevelEquipment, ActiveRequiresMainNotPip)
{
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    v.equipment.draws.clear();
    v.equipmentBindings.clear();
    CHECK_VALID(v);
    // When pip becomes true, expected active becomes false, so we must also set equipment.active = false
    v.pip = true;
    v.equipment.active = false;
    CHECK_INVALID(v, "equipment_inactive_generation"); // inactive with generation 5 fails
    // Now with generation 0
    v.equipment.generation = 0u;
    CHECK_VALID(v);
}

TEST(LevelEquipment, ActiveRequiresWallmarksAndNotPip)
{
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    v.equipment.draws.clear();
    v.equipmentBindings.clear();
    // Disable wallmarks - expected active becomes false, so equipment.active must be false
    v.wallmarks.active = false;
    v.equipment.active = false;
    CHECK_INVALID(v, "equipment_inactive_generation"); // inactive with generation 5 fails
    v.equipment.generation = 0u;
    CHECK_VALID(v);
    // Re-enable wallmarks - expected active becomes true, so equipment.active must be true
    v.wallmarks.active = true;
    v.equipment.active = true;
    v.equipment.generation = 5u;
    CHECK_VALID(v);
    // Now PiP - expected active becomes false
    v.pip = true;
    v.equipment.active = false;
    CHECK_INVALID(v, "equipment_inactive_generation");
    v.equipment.generation = 0u;
    CHECK_VALID(v);
    v.pip = false;
    v.equipment.active = true;
    v.equipment.generation = 5u;
    CHECK_VALID(v);
}

TEST(LevelEquipment, ActiveRequiresDeferred)
{
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    v.equipment.draws.clear();
    v.equipmentBindings.clear();
    v.deferred = false;
    CHECK_INVALID(v, "equipment_without_deferred");
}

TEST(LevelEquipment, ActiveRequiresShadowsActive)
{
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    v.equipment.draws.clear();
    v.equipmentBindings.clear();
    v.shadows.active = false;
    CHECK_INVALID(v, "equipment_without_active_shadows");
}

TEST(LevelEquipment, ActiveRequiresHandsActive)
{
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    v.equipment.draws.clear();
    v.equipmentBindings.clear();
    v.hands.active = false;
    CHECK_INVALID(v, "equipment_without_active_hands");
}

// --- Shared generation ---

TEST(LevelEquipment, ActiveRequiresNonzeroMatchingGeneration)
{
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 0u;
    v.equipment.draws.clear();
    v.equipmentBindings.clear();
    CHECK_INVALID(v, "equipment_zero_generation");
    v.equipment.generation = 4u;
    CHECK_INVALID(v, "equipment_generation_mismatch_hands");
    v.equipment.generation = 5u;
    v.hands.generation = 6u;
    CHECK_INVALID(v, "equipment_generation_mismatch_hands");
    v.hands.generation = 5u;
    v.shadows.generation = 6u;
    CHECK_INVALID(v, "equipment_generation_mismatch_shadows");
    v.shadows.generation = 5u;
    v.wallmarks.generation = 6u;
    CHECK_INVALID(v, "equipment_generation_mismatch_wallmarks");
    v.wallmarks.generation = 5u;
    CHECK_VALID(v);
}

// --- Hands validation required ---

TEST(LevelEquipment, ActiveRequiresValidHands)
{
    const auto mesh = MakeEquipmentMesh(); // 3 vertices
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 1u, 1.0f));
    v.equipmentBindings.push_back(MakeHudBinding(3));
    // Hands projection wrong (world VP fails zero words check first)
    MakeWorldVp(v.handsProjection);
    CHECK_INVALID(v, "hands_projection_zero_words");
    // Fix hands, should pass equipment too
    MakeHudProjection(v.handsProjection);
    CHECK_VALID(v);
}

// --- Equipment skin stream validation ---

TEST(LevelEquipment, EquipmentStreamValidatesMeshRules)
{
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;

    const auto mesh = MakeEquipmentMesh(); // 3 vertices
    // Bad mesh hash
    Draw bad = MakeEquipmentDraw(7u, mesh, 1u, 1.0f);
    bad.mesh += 1u;
    v.equipment.draws.push_back(bad);
    v.equipmentBindings.push_back(MakeHudBinding(3)); // Match 3 vertices
    CHECK_INVALID(v, "equipment_stream_invalid");

    // Duplicate (object,lifetime,model,child)
    v.equipment.draws.clear();
    v.equipmentBindings.clear();
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 1u, 1.0f));
    v.equipmentBindings.push_back(MakeHudBinding(3));
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 1u, 2.0f));
    v.equipmentBindings.push_back(MakeHudBinding(3));
    CHECK_INVALID(v, "equipment_stream_invalid");

    // Palette bound: 1..128 bones
    v.equipment.draws.clear();
    v.equipmentBindings.clear();
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 128u, 1.0f));
    v.equipmentBindings.push_back(MakeHudBinding(3));
    CHECK_VALID(v);
    v.equipment.draws[0] = MakeEquipmentDraw(7u, mesh, 129u, 1.0f);
    CHECK_INVALID(v, "equipment_stream_invalid");
}

// --- Equal lengths ---

TEST(LevelEquipment, ActiveRequiresEqualDrawsAndBindings)
{
    const auto mesh = MakeEquipmentMesh();
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 1u, 1.0f));
    // Missing binding
    CHECK_INVALID(v, "equipment_draws_bindings_length_mismatch");
    v.equipmentBindings.push_back(MakeHudBinding());
    v.equipmentBindings.push_back(MakeHudBinding()); // Extra binding
    CHECK_INVALID(v, "equipment_draws_bindings_length_mismatch");
}

// --- Empty active legal ---

TEST(LevelEquipment, ActiveEmptyDrawsAndBindingsValid)
{
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    v.equipment.draws.clear();
    v.equipmentBindings.clear();
    CHECK_VALID(v);
}

// --- Per-draw rules ---

TEST(LevelEquipment, PerDrawObjectMustBeOne)
{
    const auto mesh = MakeEquipmentMesh(); // 3 vertices
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    Draw d = MakeEquipmentDraw(7u, mesh, 1u, 1.0f);
    d.object = 0u;
    v.equipment.draws.push_back(d);
    v.equipmentBindings.push_back(MakeHudBinding(3));
    CHECK_INVALID(v, "equipment_object_invalid");
    d.object = 2u;
    v.equipment.draws[0] = d;
    CHECK_INVALID(v, "equipment_object_invalid");
    d.object = 65534u;
    v.equipment.draws[0] = d;
    CHECK_INVALID(v, "equipment_object_invalid");
    d.object = 1u;
    v.equipment.draws[0] = d;
    CHECK_VALID(v);
}

TEST(LevelEquipment, PerDrawSharedNonzeroLifetime)
{
    const auto mesh = MakeEquipmentMesh(); // 3 vertices
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    // Zero lifetime - caught by stream validation
    Draw d = MakeEquipmentDraw(0u, mesh, 1u, 1.0f);
    v.equipment.draws.push_back(d);
    v.equipmentBindings.push_back(MakeHudBinding(3));
    CHECK_INVALID(v, "equipment_stream_invalid");
    // Shared lifetime OK - different children
    v.equipment.draws.clear();
    v.equipmentBindings.clear();
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 1u, 1.0f));
    v.equipment.draws[0].child = 0u;
    v.equipmentBindings.push_back(MakeHudBinding(3));
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 1u, 2.0f));
    v.equipment.draws[1].child = 1u;
    v.equipmentBindings.push_back(MakeHudBinding(3));
    CHECK_VALID(v);
    // Mismatched lifetime
    v.equipment.draws[1] = MakeEquipmentDraw(8u, mesh, 1u, 3.0f);
    v.equipment.draws[1].child = 1u;
    CHECK_INVALID(v, "equipment_lifetime_mismatch");
}

TEST(LevelEquipment, TwoWeightsValidateUnderHudAndModelMaterials)
{
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    // Mesh with influences != 1 (3 vertices, uses joints 0 and 1 -> needs palette size >= 2)
    auto mesh = std::make_shared<Mesh>();
    mesh->influences = 2u;
    mesh->vb.resize(3u);
    for (uint32_t i = 0; i < 3u; ++i)
    {
        Vertex& vert = mesh->vb[i];
        vert.position[0] = static_cast<float>(i) + 1.0f;
        vert.position[1] = 2.0f;
        vert.position[2] = 3.0f;
        vert.normal[2] = 1.0f;
        vert.joints[0] = 0u;
        vert.joints[1] = 1u;
        vert.weights[0] = 0.5f;
        vert.weights[1] = 0.5f;
    }
    mesh->ib = {0u, 1u, 2u};
    // Use palette size 2 to accommodate maxJoint=1
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 2u, 1.0f));
    v.equipmentBindings.push_back(MakeHudBinding(3));
    CHECK_VALID(v);
    auto& binding = v.equipmentBindings[0];
    binding.mode = Mode::Classic;
    binding.parallax = 0.02f;
    CHECK_INVALID(v, "equipment_binding_invalid");
    binding.images[2] = MakeImage();
    CHECK_VALID(v);
    // Null geometry - caught by stream validation
    v.equipment.draws.clear();
    v.equipmentBindings.clear();
    Draw d = MakeEquipmentDraw(7u, mesh, 2u, 1.0f);
    d.geometry.reset();
    v.equipment.draws.push_back(d);
    v.equipmentBindings.push_back(MakeHudBinding(3));
    CHECK_INVALID(v, "equipment_stream_invalid");
}

TEST(LevelEquipment, PerDrawBindingValidatedAsHudHandsTrueRehashFalse)
{
    const auto mesh = MakeEquipmentMesh(); // 3 vertices
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 1u, 1.0f));
    Binding b = MakeHudBinding(3);
    b.mode = Mode::Bump;
    v.equipmentBindings.push_back(b);
    CHECK_INVALID(v, "equipment_binding_mode_unsupported");
    // Wrong hands flag
    b = MakeHudBinding(3);
    b.mode = Mode::Hud;
    v.equipmentBindings[0] = b;
    // The binding itself is valid Hud, but validateBinding called with hands=true
    // should accept it. Let's test a binding that fails only with hands=true.
    // Actually, Mode::Hud requires hands=true, so this should pass.
    // Test a binding that would fail: wrong stage count (e.g., missing image)
    b = MakeHudBinding(3);
    b.images[1].reset(); // Hud needs 2 stages
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    // Valid Hud binding
    b = MakeHudBinding(3);
    v.equipmentBindings[0] = b;
    CHECK_VALID(v);
    // Nonfinite material fails
    b = MakeHudBinding(3);
    b.material = kNaN;
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    // Material out of range
    b = MakeHudBinding(3);
    b.material = 1.5f;
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    // Nonfinite hemisphere
    b = MakeHudBinding(3);
    b.positive[0] = kInf;
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    // Nonfinite tess words on non-PN mode should be exactly zero
    b = MakeHudBinding(3);
    b.tessLod = 0.5f;
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    b = MakeHudBinding(3);
    b.tessProjection[0] = 1.f;
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    // AlphaRef must be exactly zero on non-Aref
    b = MakeHudBinding(3);
    b.alphaRef = 0.5f;
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    // Scale and parallax must be exactly zero on Hud
    b = MakeHudBinding(3);
    b.scale = 0.5f;
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    b = MakeHudBinding(3);
    b.parallax = 0.25f;
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    // Image slots: Hud uses 2, null in range fails, present past range fails
    b = MakeHudBinding(3);
    b.images[0].reset();
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    b = MakeHudBinding(3);
    b.images[2] = MakeImage("test\\spill");
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    // Replica rows mismatch
    b = MakeHudBinding(4); // 4 vertices vs draw's 3
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
    // Fix: make binding with 3 vertices
    b = MakeHudBinding(3);
    v.equipmentBindings[0] = b;
    CHECK_VALID(v);
    // Geometry hash zero fails
    b = MakeHudBinding(3);
    auto geo = std::make_shared<Geometry>(*b.geometry);
    geo->hash = 0u;
    b.geometry = geo;
    v.equipmentBindings[0] = b;
    CHECK_INVALID(v, "equipment_binding_invalid");
}

TEST(LevelEquipment, MultipleDrawsWithSharedGeometryAndLifetime)
{
    const auto mesh = MakeEquipmentMesh(); // 3 vertices
    level_view::View v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    // Multiple draws sharing geometry, same lifetime, different child
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 1u, 1.0f));
    v.equipment.draws[0].child = 0u;
    v.equipmentBindings.push_back(MakeHudBinding(3));
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, mesh, 1u, 2.0f));
    v.equipment.draws[1].child = 1u;
    v.equipmentBindings.push_back(MakeHudBinding(3));
    CHECK_VALID(v);
}

// Interactive pass isolation by GPT-6.3 Astra (Codex).
TEST(LevelEquipment, PreviewRecognizesOnlyTheSupportedPairs)
{
    using level_preview::equipmentShaderIssue;
    constexpr auto rigid = "deffer_model_hud_bump-hq_0";
    constexpr auto skin = "deffer_model_hud_bump-hq_1";
    constexpr auto pixel = "deffer_base_hud_bump-hq";
    CHECK(!equipmentShaderIssue(rigid, pixel, true, false, false));
    CHECK(!equipmentShaderIssue(skin, pixel, false, false, false));
    const auto checkReason = [](const char* reason, const char* expected) {
        CHECK(reason && std::strcmp(reason, expected) == 0);
    };
    checkReason(equipmentShaderIssue(rigid, "different", true, false, false), "equipment_ps_unsupported");
    checkReason(equipmentShaderIssue(skin, pixel, true, false, false), "equipment_vs_unsupported");
    checkReason(equipmentShaderIssue(rigid, pixel, false, false, false), "equipment_vs_unsupported");
    checkReason(equipmentShaderIssue(rigid, pixel, true, true, false), "equipment_tess_unsupported");
    checkReason(equipmentShaderIssue(skin, pixel, false, false, true), "equipment_tess_unsupported");
    CHECK(!level_preview::canOmit(false, level_preview::Issue::Shader));
    CHECK(!level_preview::canOmit(false, level_preview::Issue::PassLayout));
}

TEST(LevelEquipment, OgsrMaterialPairsMatchTheRealSkinLayout)
{
    using level_preview::equipmentShaderIssue;
    constexpr auto flat = "deffer_base_flat";
    constexpr auto bump = "deffer_base_bump-hq";
    CHECK(!equipmentShaderIssue("deffer_model_flat_0", flat, true, false, false));
    CHECK(!equipmentShaderIssue("deffer_model_bump-hq_1", bump, false, false, false, 1));
    CHECK(!equipmentShaderIssue("deffer_model_bump-hq_2", bump, false, false, false, 2));
    CHECK(equipmentShaderIssue("deffer_model_bump-hq_2", bump, false, false, false, 1));
    CHECK(equipmentShaderIssue("deffer_model_flat_0", bump, true, false, false));
    CHECK(equipmentShaderIssue("deffer_model_flat_0", flat, true, true, false));
    CHECK(equipmentShaderIssue("deffer_model_flat_0", flat, false, false, false, 0));
    CHECK(equipmentShaderIssue("deffer_model_flat_5", flat, false, false, false, 5));
    CHECK(!equipmentShaderIssue("deffer_model_hud_bump-hq_2", "deffer_base_hud_bump-hq", false, false, false, 2));
    CHECK(equipmentShaderIssue("deffer_model_hud_bump-hq_2", "deffer_base_hud_bump-hq", false, false, false, 1));
}

TEST(LevelEquipment, OgsrFlatUsesOnlyTheBaseTexture)
{
    auto v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, MakeEquipmentMesh(), 1u, 1.0f));
    auto b = MakeHudBinding(3);
    b.mode = Mode::Flat;
    v.equipmentBindings.push_back(b);
    CHECK_INVALID(v, "equipment_binding_invalid");
    v.equipmentBindings[0].images[1].reset();
    CHECK_VALID(v);
}

TEST(LevelEquipment, HeldParticleLayoutAndFog)
{
    auto v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    v.equipment.draws.push_back(MakeEquipmentDraw(7u, MakeEquipmentMesh(), 1u, 1.0f));
    auto b = MakeHudBinding(3);
    b.mode = Mode::HudParticleHard;
    b.images[1].reset();
    v.equipmentBindings.push_back(b);
    CHECK_VALID(v);
    v.equipmentBindings[0].hudFogPlane[2] = std::numeric_limits<float>::infinity();
    CHECK_INVALID(v, "equipment_particle_fog");
    v.equipmentBindings[0] = b;
    v.equipmentBindings[0].transparency = std::numeric_limits<float>::quiet_NaN();
    CHECK_INVALID(v, "equipment_particle_hotness");
    v.equipmentBindings[0] = b;
    v.equipmentBindings[0].mode = Mode::HudParticleAlpha;
    CHECK_INVALID(v, "equipment_particle_layout");
}

TEST(LevelEquipment, PreviewKeepsValidSiblingsAndBindingOrder)
{
    auto v = MakeBaseView(5u);
    v.equipment.active = true;
    v.equipment.generation = 5u;
    const auto mesh = MakeEquipmentMesh();
    for (uint32_t child = 0; child < 3; ++child)
    {
        const auto* ps = child == 1 ? "unrecognized" : "deffer_base_hud_bump-hq";
        if (level_preview::equipmentShaderIssue("deffer_model_hud_bump-hq_0", ps, true, false, false) &&
            level_preview::canOmit(true, level_preview::Issue::Shader))
            continue;
        auto draw = MakeEquipmentDraw(7u, mesh, 1u, static_cast<float>(child));
        draw.child = child;
        v.equipment.draws.push_back(draw);
        v.equipmentBindings.push_back(MakeHudBinding(3));
    }
    CHECK_VALID(v);
    CHECK(v.equipment.draws.size() == 2 && v.equipmentBindings.size() == 2);
    CHECK(v.equipment.draws.at(0).child == 0 && v.equipment.draws.at(1).child == 2);
    v.equipmentBindings.pop_back();
    CHECK_INVALID(v, "equipment_draws_bindings_length_mismatch");
}

TEST(LevelEquipment, ConstantValues)
{
    // Constant expression test - use volatile to avoid C4127
    volatile uint32_t expected = 0xf0000000u;
    CHECK_EQ(level_equipment::kIdBase, expected);
}


// Equipment continuity tests by GPT-6.2 Sol (Codex, medium).
TEST(LevelEquipment, HistoryPolicyKeepsOnlyValidNativeMainViews)
{
    using level_equipment::historyAction;
    using Action = level_equipment::HistoryAction;

    CHECK(historyAction(false, false, true, false, true) == Action::Resolve);
    CHECK(historyAction(false, false, true, true, true) == Action::Restart);
    CHECK(historyAction(false, false, false, false, true) == Action::Restart);
    CHECK(historyAction(false, false, true, false, false) == Action::Restart);
    CHECK(historyAction(false, true) == Action::Cancel);
    CHECK(historyAction(true, false, true, false, true) == Action::Skip);
    CHECK(historyAction(true, false, true, false, false) == Action::Skip);
    CHECK(historyAction(true, true) == Action::Skip);
}

TEST(LevelEquipment, HistoryMatchesByDrawKeyAndKeepsCurrentReceipt)
{
    const auto mesh = MakeEquipmentMesh();
    auto view = MakeBaseView(5u);
    view.equipment = Stream{true, 5u, {MakeEquipmentDraw(7u, mesh, 1u, 1.f),
                                       MakeEquipmentDraw(7u, mesh, 1u, 2.f)}};
    view.equipment.draws[1].child = 1u;
    view.equipmentBindings = {MakeHudBinding(3), MakeHudBinding(3)};
    level_skin::History history;
    CHECK(history.resolve(view.equipment, false, 10u));
    CHECK(!view.equipment.draws[0].history);
    CHECK(!view.equipment.draws[1].history);

    // Reordering the HUD leaves must not pair poses by encounter index.
    view.equipment.draws = {MakeEquipmentDraw(7u, mesh, 1u, 4.f),
                            MakeEquipmentDraw(7u, mesh, 1u, 3.f)};
    view.equipment.draws[0].child = 1u;
    const auto digest = level_skin::digest(view.equipment);
    const auto keyDigest = level_skin::keyDigest(view.equipment);
    CHECK(history.resolve(view.equipment, false, 11u));
    CHECK_VALID(view);
    CHECK(level_skin::digest(view.equipment) != digest);
    CHECK_EQ(level_skin::keyDigest(view.equipment), keyDigest);
    CHECK(view.equipment.draws[0].history && view.equipment.draws[1].history);
    CHECK_EQ(view.equipment.draws[0].previous[12], 2.f);
    CHECK_EQ(view.equipment.draws[0].previousPalette[0].rows[3], 2.f);
    CHECK_EQ(view.equipment.draws[1].previous[12], 1.f);
    CHECK_EQ(view.equipment.draws[1].previousPalette[0].rows[3], 1.f);
}

TEST(LevelEquipment, HistoryResetsAfterSwitchAndMissingDraw)
{
    const auto mesh = MakeEquipmentMesh();
    level_skin::History history;
    Stream first{true, 5u, {MakeEquipmentDraw(7u, mesh, 1u, 1.f)}};
    CHECK(history.resolve(first, false, 10u));

    // Reattaching the same model with a different lifetime is a new weapon.
    Stream switched{true, 5u, {MakeEquipmentDraw(8u, mesh, 1u, 2.f)}};
    CHECK(history.resolve(switched, false, 11u));
    CHECK(!switched.draws[0].history);
    Stream consecutive{true, 5u, {MakeEquipmentDraw(8u, mesh, 1u, 3.f)}};
    CHECK(history.resolve(consecutive, false, 12u));
    CHECK(consecutive.draws[0].history);

    Stream missing{true, 5u, {}};
    CHECK(history.resolve(missing, false, 13u));
    Stream returned{true, 5u, {MakeEquipmentDraw(8u, mesh, 1u, 4.f)}};
    CHECK(history.resolve(returned, false, 14u));
    CHECK(!returned.draws[0].history);
    CHECK_EQ(returned.draws[0].previous[12], 4.f);
    CHECK_EQ(returned.draws[0].previousPalette[0].rows[3], 4.f);
}

TEST(LevelEquipment, HistoryResetsAfterGapGenerationChangeAndClear)
{
    const auto mesh = MakeEquipmentMesh();
    level_skin::History history;
    Stream first{true, 5u, {MakeEquipmentDraw(7u, mesh, 1u, 1.f)}};
    CHECK(history.resolve(first, false, 10u));
    Stream gap{true, 5u, {MakeEquipmentDraw(7u, mesh, 1u, 2.f)}};
    CHECK(history.resolve(gap, false, 12u));
    CHECK(!gap.draws[0].history);

    Stream generation{true, 6u, {MakeEquipmentDraw(7u, mesh, 1u, 3.f)}};
    CHECK(history.resolve(generation, false, 13u));
    CHECK(!generation.draws[0].history);
    history.clear();
    Stream cut{true, 6u, {MakeEquipmentDraw(7u, mesh, 1u, 4.f)}};
    CHECK(history.resolve(cut, false, 14u));
    CHECK(!cut.draws[0].history);
    CHECK_EQ(cut.draws[0].previous[12], 4.f);
    CHECK_EQ(cut.draws[0].previousPalette[0].rows[3], 4.f);
}
