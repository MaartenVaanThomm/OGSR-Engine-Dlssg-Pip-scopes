#include "mini_test.h"

#include "../ogsr_engine/Include/level_shadow_model.h"

#include <xmmintrin.h>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <vector>

// CPU-only tests for the portable dynamic shadow caster packet in
// level_shadow_model.h: the 44-byte Vertex layout, FNV-1a64 meshHash
// sensitivity to every payload region, validateMesh (rigid lanes, skinned
// residual reconstruction and equality, joint bounds, container caps, hash
// and maxJoint staleness) and validateDraw (identity, window, matrix, WVP
// order and tolerance, palette, alpha and transform rules on both the full
// inspect path and the O(1) fast path). No D3D/device/game state.
// Tests by Muse Spark 1.3 (Meta, T3 Code).

namespace {

using level_shadow_model::Draw;
using level_shadow_model::Mesh;
using level_shadow_model::Vertex;
using level_shadow_model::meshHash;
using level_shadow_model::validateDraw;
using level_shadow_model::validateMesh;
using level_skin::Bone;
using Image = level_model_surface::Image;

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();
constexpr float kInf = std::numeric_limits<float>::infinity();

// Skin-style quantization: q(w) = float(floor(w * 255 + .5)) / 255.
float Quant(float w) {
    return std::floor(w * 255.f + 0.5f) / 255.f;
}

void Identity(float (&m)[16]) {
    for (float& v : m)
        v = 0.f;
    m[0] = 1.f;
    m[5] = 1.f;
    m[10] = 1.f;
    m[15] = 1.f;
}

// Finite affine and deliberately nonsymmetric: world*cascade and
// cascade*world differ, so a swapped WVP order cannot pass by symmetry.
void Nonsymmetric(float (&m)[16]) {
    Identity(m);
    m[0] = 2.f;
    m[5] = 3.f;
    m[10] = -0.5f;
    m[12] = 1.f;
    m[13] = -2.f;
    m[14] = 0.5f;
}

void TiltedWorld(float (&m)[16]) {
    Identity(m);
    m[0] = 0.f;
    m[1] = -1.f;
    m[4] = 1.f;
    m[5] = 0.f;
    m[12] = 5.f;
    m[13] = 6.f;
    m[14] = 7.f;
}

void MulRowMajor(const float (&a)[16], const float (&b)[16], float (&out)[16]) {
    for (std::uint32_t e = 0; e < 16u; ++e) {
        const std::uint32_t row = e / 4u;
        const std::uint32_t col = e % 4u;
        double acc = 0.0;
        for (std::uint32_t k = 0; k < 4u; ++k)
            acc += static_cast<double>(a[row * 4u + k]) * static_cast<double>(b[k * 4u + col]);
        out[e] = static_cast<float>(acc);
    }
}

std::shared_ptr<Mesh> MakeRigidMesh() {
    auto m = std::make_shared<Mesh>();
    m->influences = 0;
    m->maxJoint = 0;
    m->vb.resize(4);
    for (std::uint32_t i = 0; i < 4u; ++i) {
        m->vb[i].position[0] = static_cast<float>(i);
        m->vb[i].position[1] = 1.f;
        m->vb[i].position[2] = 2.f;
        m->vb[i].uv[0] = 0.25f;
        m->vb[i].uv[1] = 0.75f;
    }
    m->ib.assign({0, 1, 2, 0, 2, 3});
    m->hash = meshHash(*m);
    return m;
}

std::shared_ptr<Mesh> MakeSkinnedMesh(std::uint32_t influences, const float (&w)[4],
                                      const std::uint16_t (&j)[4]) {
    auto m = std::make_shared<Mesh>();
    m->influences = influences;
    m->vb.resize(1);
    m->vb[0].position[0] = 1.f;
    m->vb[0].position[1] = 2.f;
    m->vb[0].position[2] = 3.f;
    m->vb[0].uv[0] = 0.5f;
    m->vb[0].uv[1] = 0.5f;
    for (std::uint32_t i = 0; i < 4u; ++i) {
        m->vb[0].joints[i] = j[i];
        m->vb[0].weights[i] = w[i];
    }
    m->ib.assign({0, 0, 0});
    std::uint32_t maxJoint = 0;
    for (std::uint32_t i = 0; i < influences; ++i) {
        if (j[i] > maxJoint)
            maxJoint = j[i];
    }
    m->maxJoint = maxJoint;
    m->hash = meshHash(*m);
    return m;
}

std::shared_ptr<const Image> MakeImage(const char* name = "test\\shadow") {
    auto img = std::make_shared<Image>();
    img->name = name;
    img->width = 4;
    img->height = 4;
    img->levels = 1;
    img->format = level_texture::Format::RGBA8;
    img->bytes.assign(64, 0xAB);
    img->hash = level_model_surface::hashBytes(img->bytes.data(), img->bytes.size());
    return img;
}

// Rigid happy draw: identity world against the given cascade transform, so
// the exact WVP is a copy of the transform.
Draw MakeRigidDraw(const std::shared_ptr<Mesh>& mesh, const float (&transform)[16],
                   std::uint32_t ordinal) {
    Draw d{};
    d.ordinal = ordinal;
    d.type = 4;
    d.object = 7;
    d.child = 9;
    d.model = 0x12345678ABCDEF01ULL;
    d.lod = 0.5f;
    d.first = 0;
    d.count = 6;
    d.vertices = 4;
    Identity(d.objectWorld);
    Identity(d.world);
    for (std::uint32_t i = 0; i < 16u; ++i)
        d.wvp[i] = transform[i];
    d.mesh = mesh;
    d.alphaRef = 0.f;
    return d;
}

// Skinned happy draw with one bone and an optional cutout image.
Draw MakeSkinnedDraw(const std::shared_ptr<Mesh>& mesh, const float (&transform)[16],
                     std::uint32_t ordinal, std::shared_ptr<const Image> alpha, float alphaRef) {
    Draw d{};
    d.ordinal = ordinal;
    d.type = 5;
    d.object = 3;
    d.child = 5;
    d.model = 0x0FEDCBA987654321ULL;
    d.lod = 0.09f;
    d.first = 0;
    d.count = 3;
    d.vertices = 1;
    Identity(d.objectWorld);
    Identity(d.world);
    for (std::uint32_t i = 0; i < 16u; ++i)
        d.wvp[i] = transform[i];
    d.mesh = mesh;
    Bone b{};
    b.rows[0] = 1.f;
    b.rows[5] = 1.f;
    b.rows[10] = 1.f;
    d.palette.push_back(b);
    d.alpha = alpha;
    d.alphaRef = alphaRef;
    return d;
}

bool BothPaths(const Draw& d, const float (&transform)[16]) {
    return validateDraw(d, transform, true) && validateDraw(d, transform, false);
}

std::size_t VertexBytes(const Vertex& v) {
    return sizeof(v);
}

std::size_t FieldOffset(const Vertex& v, const void* field) {
    return static_cast<std::size_t>(static_cast<const char*>(field) -
                                    reinterpret_cast<const char*>(const_cast<Vertex*>(&v)));
}

TEST(LevelShadowModel, VertexLayout) {
    Vertex v{};
    CHECK(VertexBytes(v) == 44u);
    CHECK(FieldOffset(v, &v.position) == 0u);
    CHECK(FieldOffset(v, &v.uv[0]) == 12u);
    CHECK(FieldOffset(v, &v.joints[0]) == 20u);
    CHECK(FieldOffset(v, &v.weights[0]) == 28u);
}

TEST(LevelShadowModel, MeshHashDeterministic) {
    auto m = MakeRigidMesh();
    CHECK(meshHash(*m) != 0ULL);
    CHECK_EQ(meshHash(*m), m->hash);
    auto twin = MakeRigidMesh();
    CHECK_EQ(meshHash(*twin), meshHash(*m));
}

TEST(LevelShadowModel, MeshHashMutation) {
    auto m = MakeRigidMesh();
    const std::uint64_t base = meshHash(*m);
    auto mutated = [&](auto&& fn) {
        Mesh copy = *m;
        fn(copy);
        return meshHash(copy) != base;
    };
    CHECK(mutated([](Mesh& c) { c.vb[1].position[2] += 1.f; }));
    CHECK(mutated([](Mesh& c) { c.vb[0].uv[1] += 0.5f; }));
    CHECK(mutated([](Mesh& c) { c.vb[2].joints[1] = 9; }));
    CHECK(mutated([](Mesh& c) { c.vb[3].weights[0] = 1.f; }));
    CHECK(mutated([](Mesh& c) { c.ib[4] = 1; }));
    CHECK(mutated([](Mesh& c) { c.influences = 1; }));
    CHECK(mutated([](Mesh& c) {
        Vertex v{};
        c.vb.push_back(v);
    }));
    CHECK(mutated([](Mesh& c) { c.ib.push_back(0); }));
}

TEST(LevelShadowModel, ValidateMeshRigid) {
    auto m = MakeRigidMesh();
    CHECK(validateMesh(*m));
    Mesh bad = *m;
    bad.vb[0].position[1] = kNaN;
    CHECK(!validateMesh(bad));
    bad = *m;
    bad.vb[3].uv[0] = kInf;
    CHECK(!validateMesh(bad));
    bad = *m;
    bad.vb[1].joints[2] = 4;
    CHECK(!validateMesh(bad));
    bad = *m;
    bad.vb[1].weights[2] = 0.5f;
    CHECK(!validateMesh(bad));
    bad = *m;
    bad.vb.clear();
    CHECK(!validateMesh(bad));
    bad = *m;
    bad.ib.clear();
    CHECK(!validateMesh(bad));
    bad = *m;
    bad.influences = 5;
    bad.hash = meshHash(bad);
    CHECK(!validateMesh(bad));
    bad = *m;
    bad.hash = 0;
    CHECK(!validateMesh(bad));
    bad = *m;
    bad.hash++;
    CHECK(!validateMesh(bad));
    // The cached maxJoint must read back the recomputed zero on rigid.
    bad = *m;
    bad.maxJoint = 7;
    bad.hash = meshHash(bad);
    CHECK(!validateMesh(bad));
    // An index outside the full VB fails even before any draw window.
    bad = *m;
    bad.ib[5] = 4;
    bad.hash = meshHash(bad);
    CHECK(!validateMesh(bad));
}

TEST(LevelShadowModel, ValidateMeshSkinnedWeights) {
    // 1W keeps the single slot as the residual.
    {
        const float w[4] = {1.f, 0.f, 0.f, 0.f};
        const std::uint16_t j[4] = {0, 0, 0, 0};
        CHECK(validateMesh(*MakeSkinnedMesh(1, w, j)));
    }
    // 2W stores the residual first: [1 - q(w), q(w)].
    {
        const float q = Quant(0.25f);
        const float w[4] = {1.f - q, q, 0.f, 0.f};
        const std::uint16_t j[4] = {5, 2, 0, 0};
        auto m = MakeSkinnedMesh(2, w, j);
        CHECK_EQ(m->maxJoint, 5u);
        CHECK(validateMesh(*m));
    }
    // 3W and 4W store the explicit weights then the residual last.
    {
        const float q0 = Quant(0.2f);
        const float q1 = Quant(0.3f);
        const float w[4] = {q0, q1, (1.f - q0) - q1, 0.f};
        const std::uint16_t j[4] = {1, 7, 3, 0};
        auto m = MakeSkinnedMesh(3, w, j);
        CHECK_EQ(m->maxJoint, 7u);
        CHECK(validateMesh(*m));
    }
    {
        const float q0 = Quant(0.1f);
        const float q1 = Quant(0.2f);
        const float q2 = Quant(0.3f);
        const float w[4] = {q0, q1, q2, ((1.f - q0) - q1) - q2};
        const std::uint16_t j[4] = {0, 4, 2, 9};
        auto m = MakeSkinnedMesh(4, w, j);
        CHECK_EQ(m->maxJoint, 9u);
        CHECK(validateMesh(*m));
    }
    // A nonzero unused lane fails.
    {
        const float q = Quant(0.25f);
        const float w[4] = {1.f - q, q, 0.f, 0.5f};
        const std::uint16_t j[4] = {0, 0, 0, 0};
        auto m = MakeSkinnedMesh(2, w, j);
        m->hash = meshHash(*m);
        CHECK(!validateMesh(*m));
    }
    // An explicit weight outside [0, 1] fails.
    {
        const float w[4] = {0.4f, 1.5f, 0.f, 0.f};
        const std::uint16_t j[4] = {0, 0, 0, 0};
        auto m = MakeSkinnedMesh(2, w, j);
        m->hash = meshHash(*m);
        CHECK(!validateMesh(*m));
    }
    // Weights that do not sum to 1 fail.
    {
        const float w[4] = {0.5f, 0.f, 0.f, 0.f};
        const std::uint16_t j[4] = {0, 0, 0, 0};
        auto m = MakeSkinnedMesh(1, w, j);
        m->hash = meshHash(*m);
        CHECK(!validateMesh(*m));
    }
    // A reconstructed residual outside the quantization range fails even
    // when the stored weights sum to 1.
    {
        const float w[4] = {0.6f, 0.6f, -0.2f, 0.f};
        const std::uint16_t j[4] = {0, 0, 0, 0};
        auto m = MakeSkinnedMesh(3, w, j);
        m->hash = meshHash(*m);
        CHECK(!validateMesh(*m));
    }
    // The stored residual must reproduce the sequential float32
    // 1-minus-explicitWeights reconstruction within 1e-5: the skin-legal
    // two-0.5-weights 3W case with its -1/255 residual is rejected here.
    {
        const float w[4] = {0.5f, 0.5f, -1.f / 255.f, 0.f};
        const std::uint16_t j[4] = {0, 0, 0, 0};
        auto m = MakeSkinnedMesh(3, w, j);
        m->hash = meshHash(*m);
        CHECK(!validateMesh(*m));
    }
    // A residual drifted by 1e-3 fails while the exact value passes.
    {
        const float q = Quant(0.4f);
        float w[4] = {1.f - q, q, 0.f, 0.f};
        const std::uint16_t j[4] = {0, 0, 0, 0};
        auto good = MakeSkinnedMesh(2, w, j);
        CHECK(validateMesh(*good));
        w[0] += 1e-3f;
        auto drifted = MakeSkinnedMesh(2, w, j);
        drifted->hash = meshHash(*drifted);
        CHECK(!validateMesh(*drifted));
    }
    // Used joint ids must stay below 128.
    {
        const float q = Quant(0.25f);
        const float w[4] = {1.f - q, q, 0.f, 0.f};
        const std::uint16_t j[4] = {128, 0, 0, 0};
        auto m = MakeSkinnedMesh(2, w, j);
        m->hash = meshHash(*m);
        CHECK(!validateMesh(*m));
    }
    // A non-finite uv fails even though the skin payload is finite.
    {
        const float q = Quant(0.25f);
        const float w[4] = {1.f - q, q, 0.f, 0.f};
        const std::uint16_t j[4] = {0, 0, 0, 0};
        auto m = MakeSkinnedMesh(2, w, j);
        m->vb[0].uv[1] = kNaN;
        m->hash = meshHash(*m);
        CHECK(!validateMesh(*m));
    }
    // A stale cached maxJoint fails with a matching hash.
    {
        const float q = Quant(0.25f);
        const float w[4] = {1.f - q, q, 0.f, 0.f};
        const std::uint16_t j[4] = {5, 2, 0, 0};
        auto m = MakeSkinnedMesh(2, w, j);
        m->maxJoint = 2;
        m->hash = meshHash(*m);
        CHECK(!validateMesh(*m));
    }
}

TEST(LevelShadowModel, ValidateDrawHappy) {
    float transform[16];
    Nonsymmetric(transform);
    auto rigid = MakeRigidMesh();
    CHECK(BothPaths(MakeRigidDraw(rigid, transform, 0), transform));
    // LOD edges are inclusive on both paths.
    {
        Draw lo = MakeRigidDraw(rigid, transform, 1);
        lo.lod = 0.09f;
        CHECK(BothPaths(lo, transform));
        Draw hi = MakeRigidDraw(rigid, transform, 2);
        hi.lod = 1.f;
        CHECK(BothPaths(hi, transform));
    }
    // Skinned cutout with a valid image and an interior threshold.
    {
        const float q = Quant(0.4f);
        const float w[4] = {1.f - q, q, 0.f, 0.f};
        const std::uint16_t j[4] = {0, 0, 0, 0};
        auto skinned = MakeSkinnedMesh(2, w, j);
        CHECK(validateMesh(*skinned));
        CHECK(BothPaths(MakeSkinnedDraw(skinned, transform, 3, MakeImage(), 0.5f), transform));
    }
    // Skinned opaque: no alpha image needs an exactly zero threshold.
    {
        const float w[4] = {1.f, 0.f, 0.f, 0.f};
        const std::uint16_t j[4] = {0, 0, 0, 0};
        auto skinned = MakeSkinnedMesh(1, w, j);
        CHECK(BothPaths(MakeSkinnedDraw(skinned, transform, 4, nullptr, 0.f), transform));
    }
}

TEST(LevelShadowModel, ValidateDrawTypeBounds) {
    float transform[16];
    Nonsymmetric(transform);
    auto rigid = MakeRigidMesh();
    for (std::uint32_t type : {0u, 1u, 2u, 3u, 6u, 7u, 100u}) {
        Draw d = MakeRigidDraw(rigid, transform, 0);
        d.type = type;
        CHECK(!validateDraw(d, transform, true));
        CHECK(!validateDraw(d, transform, false));
    }
    for (std::uint32_t type : {4u, 5u}) {
        Draw d = MakeRigidDraw(rigid, transform, 0);
        d.type = type;
        CHECK(BothPaths(d, transform));
    }
}

TEST(LevelShadowModel, ValidateDrawRejectsIdentity) {
    float transform[16];
    Nonsymmetric(transform);
    auto rigid = MakeRigidMesh();
    Draw bad = MakeRigidDraw(rigid, transform, 0);
    bad.mesh.reset();
    CHECK(!validateDraw(bad, transform, true));
    CHECK(!validateDraw(bad, transform, false));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.object = 65535;
    CHECK(!BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.model = 0;
    CHECK(!BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.lod = kNaN;
    CHECK(!BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.lod = 0.089f;
    CHECK(!BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.lod = 1.01f;
    CHECK(!BothPaths(bad, transform));
}

TEST(LevelShadowModel, ValidateDrawRejectsWindow) {
    float transform[16];
    Nonsymmetric(transform);
    auto rigid = MakeRigidMesh();
    Draw bad = MakeRigidDraw(rigid, transform, 0);
    bad.first = 4;
    CHECK(!BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.count = 0;
    CHECK(!BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.count = 4;
    CHECK(!BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.vertices = 0;
    CHECK(!BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.vertices = 5;
    CHECK(!BothPaths(bad, transform));
    // Index 3 is inside the full VB but outside a 3-vertex window: the
    // selected range scan rejects it while a window covering it passes.
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.vertices = 3;
    CHECK(!BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.first = 3;
    bad.count = 3;
    bad.vertices = 4;
    CHECK(BothPaths(bad, transform));
}

TEST(LevelShadowModel, ValidateDrawRejectsMatrices) {
    float transform[16];
    Nonsymmetric(transform);
    auto rigid = MakeRigidMesh();
    Draw bad = MakeRigidDraw(rigid, transform, 0);
    bad.objectWorld[0] = kNaN;
    CHECK(!BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.world[15] = 0.f;
    CHECK(!BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.wvp[7] = kInf;
    CHECK(!BothPaths(bad, transform));
    // The forward error bound accepts exact and rounding-level values.
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.wvp[0] += 1e-7f;
    CHECK(BothPaths(bad, transform));
    bad = MakeRigidDraw(rigid, transform, 0);
    bad.wvp[0] += 1e-3f;
    CHECK(!BothPaths(bad, transform));
}

TEST(LevelShadowModel, ValidateDrawWvpOrder) {
    float world[16];
    TiltedWorld(world);
    float transform[16];
    Nonsymmetric(transform);
    float wvp[16];
    MulRowMajor(world, transform, wvp);
    float swapped[16];
    MulRowMajor(transform, world, swapped);
    // The matrices are nonsymmetric: the swapped order differs far beyond
    // the error bound, so only the backend R4 order world*cascade passes.
    bool differ = false;
    for (std::uint32_t i = 0; i < 16u; ++i) {
        if (wvp[i] != swapped[i])
            differ = true;
    }
    CHECK(differ);
    auto rigid = MakeRigidMesh();
    Draw good = MakeRigidDraw(rigid, transform, 0);
    for (std::uint32_t i = 0; i < 16u; ++i) {
        good.world[i] = world[i];
        good.objectWorld[i] = world[i];
        good.wvp[i] = wvp[i];
    }
    CHECK(BothPaths(good, transform));
    Draw wrong = good;
    for (std::uint32_t i = 0; i < 16u; ++i)
        wrong.wvp[i] = swapped[i];
    CHECK(!validateDraw(wrong, transform, true));
    CHECK(!validateDraw(wrong, transform, false));
}

TEST(LevelShadowModel, ValidateDrawRejectsPalette) {
    float transform[16];
    Nonsymmetric(transform);
    auto rigid = MakeRigidMesh();
    // Rigid draws carry no palette.
    Draw bad = MakeRigidDraw(rigid, transform, 0);
    bad.palette.resize(1);
    CHECK(!BothPaths(bad, transform));
    // Skinned draws need 1..128 finite bone rows below used joint ids, with
    // world bit-identical to objectWorld.
    const float q = Quant(0.3f);
    const float w[4] = {1.f - q, q, 0.f, 0.f};
    const std::uint16_t j[4] = {0, 0, 0, 0};
    auto skinned = MakeSkinnedMesh(2, w, j);
    Draw good = MakeSkinnedDraw(skinned, transform, 0, nullptr, 0.f);
    CHECK(BothPaths(good, transform));
    bad = good;
    bad.palette.clear();
    CHECK(!BothPaths(bad, transform));
    bad = good;
    bad.palette.resize(129);
    CHECK(!BothPaths(bad, transform));
    bad = good;
    bad.palette[0].rows[4] = kNaN;
    CHECK(!BothPaths(bad, transform));
    bad = good;
    bad.world[12] += 1.f;
    CHECK(!BothPaths(bad, transform));
    // A used joint id at the palette size fails: two joints need two bones.
    {
        const std::uint16_t j2[4] = {0, 1, 0, 0};
        auto m2 = MakeSkinnedMesh(2, w, j2);
        CHECK(validateMesh(*m2));
        Draw d2 = MakeSkinnedDraw(m2, transform, 0, nullptr, 0.f);
        CHECK(!BothPaths(d2, transform));
        Bone extra{};
        d2.palette.push_back(extra);
        CHECK(BothPaths(d2, transform));
    }
}

TEST(LevelShadowModel, ValidateDrawAlpha) {
    float transform[16];
    Nonsymmetric(transform);
    const float q = Quant(0.3f);
    const float w[4] = {1.f - q, q, 0.f, 0.f};
    const std::uint16_t j[4] = {0, 0, 0, 0};
    auto skinned = MakeSkinnedMesh(2, w, j);
    Draw good = MakeSkinnedDraw(skinned, transform, 0, MakeImage(), 0.5f);
    CHECK(BothPaths(good, transform));
    // Threshold edges are inclusive.
    for (float edge : {0.f, 1.f}) {
        Draw d = good;
        d.alphaRef = edge;
        CHECK(BothPaths(d, transform));
    }
    for (float edge : {-0.1f, 1.1f}) {
        Draw d = good;
        d.alphaRef = edge;
        CHECK(!BothPaths(d, transform));
    }
    Draw bad = good;
    bad.alphaRef = kNaN;
    CHECK(!BothPaths(bad, transform));
    // A corrupt image fails the full path; the fast path trusts the
    // publication-time rehash and only checks presence.
    auto corrupt = std::make_shared<Image>(*MakeImage());
    corrupt->hash++;
    bad = good;
    bad.alpha = corrupt;
    CHECK(!validateDraw(bad, transform, true));
    CHECK(validateDraw(bad, transform, false));
    // Without an image the threshold must read exactly zero.
    bad = good;
    bad.alpha.reset();
    bad.alphaRef = 0.f;
    CHECK(BothPaths(bad, transform));
    bad.alphaRef = 1e-7f;
    CHECK(!BothPaths(bad, transform));
    // Unknown image names fail both paths.
    bad = good;
    bad.alpha = MakeImage("BAD\\NAME");
    CHECK(!validateDraw(bad, transform, true));
    CHECK(!validateDraw(bad, transform, false));
}

TEST(LevelShadowModel, ValidateDrawStaleMeshFastPath) {
    float transform[16];
    Nonsymmetric(transform);
    auto rigid = MakeRigidMesh();
    rigid->vb[0].position[0] += 2.f;
    // The stored hash no longer matches the payload: the full path
    // rehashes and fails while the O(1) path trusts publication.
    CHECK(!validateMesh(*rigid));
    Draw d = MakeRigidDraw(rigid, transform, 0);
    CHECK(!validateDraw(d, transform, true));
    CHECK(validateDraw(d, transform, false));
}

TEST(LevelShadowModel, ValidateDrawRejectsTransform) {
    float transform[16];
    Nonsymmetric(transform);
    auto rigid = MakeRigidMesh();
    const Draw good = MakeRigidDraw(rigid, transform, 0);
    CHECK(!validateDraw(good, nullptr, true));
    CHECK(!validateDraw(good, nullptr, false));
    float inf[16];
    for (std::uint32_t i = 0; i < 16u; ++i)
        inf[i] = transform[i];
    inf[5] = kInf;
    // An infinite transform with matching infinite WVP words would satisfy
    // a naive bound (Inf <= Inf), so it is rejected explicitly.
    Draw bad = good;
    for (std::uint32_t i = 0; i < 16u; ++i)
        bad.wvp[i] = inf[i];
    CHECK(!validateDraw(bad, inf, true));
    CHECK(!validateDraw(bad, inf, false));
    float nan[16];
    for (std::uint32_t i = 0; i < 16u; ++i)
        nan[i] = transform[i];
    nan[0] = kNaN;
    CHECK(!validateDraw(good, nan, true));
    CHECK(!validateDraw(good, nan, false));
}

TEST(LevelShadowModel, ValidateDrawFastPathCaps) {
    float transform[16];
    Nonsymmetric(transform);
    // Oversized containers fail the O(1) path without any rescan.
    auto big = MakeRigidMesh();
    big->vb.resize(65537);
    big->hash = meshHash(*big);
    big->maxJoint = 0;
    Draw d = MakeRigidDraw(big, transform, 0);
    d.vertices = 4;
    CHECK(!validateDraw(d, transform, false));
    CHECK(!validateDraw(d, transform, true));
    auto wide = MakeRigidMesh();
    wide->ib.assign(3145729, 0);
    wide->hash = meshHash(*wide);
    Draw d2 = MakeRigidDraw(wide, transform, 0);
    CHECK(!validateDraw(d2, transform, false));
    CHECK(!validateDraw(d2, transform, true));
    // A stale nonzero cached maxJoint fails rigid draws on both paths.
    auto stale = MakeRigidMesh();
    stale->maxJoint = 3;
    Draw d3 = MakeRigidDraw(stale, transform, 0);
    CHECK(!validateDraw(d3, transform, true));
    CHECK(!validateDraw(d3, transform, false));
}

TEST(LevelShadowModel, ValidateMeshRigidCaps) {
    Mesh m;
    m.influences = 0;
    m.vb.resize(65537);
    m.ib.assign({0, 0, 0});
    m.hash = meshHash(m);
    CHECK(!validateMesh(m));
    m.vb.resize(4);
    m.ib.assign(3145729, 0);
    m.hash = meshHash(m);
    CHECK(!validateMesh(m));
}

} // namespace

// Item 141: view-projection rows logged at the two effect stops (LEVELIVE view,
// bit patterns). The camera looks exactly level, so they hold denormals.
namespace {

constexpr std::uint32_t kLevelViews[2][16] = {
    {0xbe1d254e, 0x39c6e2f8, 0x3f7be8a8, 0x3f7bb743, 0x8002f04d, 0x3fbf90c5, 0x80000006, 0x80000006,
     0xbf53e66a, 0xb8936643, 0xbe3ab208, 0xbe3a8d6d, 0xc31550c1, 0x420be227, 0x435b2038, 0x435b2874},
    {0xbb073e10, 0x38a1d128, 0xbf8012aa, 0xbf7fffdb, 0x000706c0, 0x3fbf90c5, 0x00000006, 0x00000006,
     0x3f5782b2, 0x342e430a, 0xbb09ec31, 0xbb09d803, 0xc09ef473, 0x40d0dacb, 0xc239c0dd, 0xc238d8e3}};

// The engine's float product world * viewProjection.
void FloatProduct(const float (&world)[16], const float (&vp)[16], float (&out)[16]) {
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) {
            volatile float sum = 0.f;
            for (int k = 0; k < 4; ++k) {
                volatile float term = world[r * 4 + k] * vp[k * 4 + c];
                sum = sum + term;
            }
            out[r * 4 + c] = sum;
        }
}

struct FloatMode {
    unsigned saved = _mm_getcsr();
    explicit FloatMode(bool flush) { _mm_setcsr(flush ? (saved | 0x8040u) : (saved & ~0x8040u)); }
    ~FloatMode() { _mm_setcsr(saved); }
};

Draw MakeUpright(const std::shared_ptr<Mesh>& mesh, const float (&vp)[16], float scale) {
    Draw d = MakeRigidDraw(mesh, vp, 0);
    const float c = 0.0900164247f * scale, s = 0.995940268f * scale;
    const float world[16] = {c, 0.f, -s, 0.f, 0.f, scale, 0.f, 0.f, s, 0.f, c, 0.f,
                             -305.682129f, 19.1706829f, 84.3293991f, 1.f};
    std::memcpy(d.world, world, sizeof(world));
    std::memcpy(d.objectWorld, world, sizeof(world));
    FloatProduct(d.world, vp, d.wvp);
    return d;
}

} // namespace

TEST(LevelShadowModel, ValidateDrawLevelCameraDenormals) {
    auto rigid = MakeRigidMesh();
    for (const auto& bits : kLevelViews) {
        float vp[16];
        std::memcpy(vp, bits, sizeof(vp));
        for (float scale : {0.9f, 1.f})
            for (bool flush : {false, true}) {
                // Only the product runs in the chosen mode. With DAZ on in the
                // validator too, the denormals read as zero on both sides.
                Draw d;
                {
                    const FloatMode mode(flush);
                    d = MakeUpright(rigid, vp, scale);
                }
                CHECK(BothPaths(d, vp));
            }
    }
}

TEST(LevelShadowModel, ValidateDrawWvpFloorStaysTight) {
    auto rigid = MakeRigidMesh();
    for (const auto& bits : kLevelViews) {
        float vp[16];
        std::memcpy(vp, bits, sizeof(vp));
        Draw d = MakeUpright(rigid, vp, 1.f);
        Draw relative = d;
        relative.wvp[0] *= 1.0001f;
        CHECK(!validateDraw(relative, vp, false));
        // Element 4 (row 1, column 0) is denormal in both views.
        Draw absolute = d;
        CHECK(std::fabs(absolute.wvp[4]) < 1e-30f);
        absolute.wvp[4] = 1e-6f;
        CHECK(!validateDraw(absolute, vp, false));
    }
}

TEST(LevelShadowModel, IndexWindowCheckIsBoundToTheMeshObject) {
    float transform[16];
    Identity(transform);
    const auto good = MakeRigidMesh();
    alignas(level_shadow_model::Mesh) unsigned char storage[sizeof(level_shadow_model::Mesh)];
    const auto publish = [&](const level_shadow_model::Mesh& source) {
        return std::shared_ptr<level_shadow_model::Mesh>(new (storage) level_shadow_model::Mesh(source),
            [](level_shadow_model::Mesh* m) { m->~Mesh(); });
    };
    const void* address = nullptr;
    {
        auto first = publish(*good);
        address = first.get();
        Draw d = MakeRigidDraw(first, transform, 0u);
        CHECK(validateDraw(d, transform, false));
        CHECK(validateDraw(d, transform, false));
        Draw fewVertices = d;
        fewVertices.vertices = 1u; // same window, smaller bound: scanned again
        CHECK(!validateDraw(fewVertices, transform, false));
        Draw badRange = d;
        badRange.first = static_cast<std::uint32_t>(first->ib.size());
        CHECK(!validateDraw(badRange, transform, false));
        Draw badMatrix = d;
        badMatrix.world[3] = 1.f;
        CHECK(!validateDraw(badMatrix, transform, false));
    }
    level_shadow_model::Mesh bad = *good;
    bad.ib[0] = static_cast<std::uint16_t>(bad.vb.size());
    auto next = publish(bad);
    CHECK(static_cast<const void*>(next.get()) == address);
    Draw d = MakeRigidDraw(next, transform, 0u);
    CHECK(!validateDraw(d, transform, false));
}

TEST(LevelShadowModel, ForcedFullCheckRescansTheWindow) {
    float transform[16];
    Identity(transform);
    auto mesh = MakeRigidMesh();
    const Draw d = MakeRigidDraw(mesh, transform, 0u);
    CHECK(validateDraw(d, transform, false));
    mesh->ib[0] = static_cast<std::uint16_t>(mesh->vb.size());
    CHECK(validateDraw(d, transform, false)); // remembered
    level_mesh_check::forceFull = true;
    CHECK(!validateDraw(d, transform, false));
    level_mesh_check::forceFull = false;
}
