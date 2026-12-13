#pragma once

// r5_yard.h — original atmospheric post-industrial rail depot scene ("yard").
//
// Standalone header-only C++20 scene + camera + HLSL for the direct native
// DX12 / DX11 same-image in-engine benchmark. Uses only the C++ standard
// library and the Windows SDK DirectXMath headers; no engine includes, no
// game assets, no textures, no external files. All geometry is generated
// procedurally with a fixed seed, so every run builds the identical mesh.
//
// Ownership: this worker owns ONLY this file. The host workers own the
// DX12/DX11 device, swapchain, PSO, upload and draw submission; they consume
// this header through the API below and must not modify it.
//
// API (namespace yard):
//   struct Vertex { float position[3], normal[3], colour[3]; };
//   struct Mesh   { std::vector<Vertex> vertices; std::vector<uint32_t> idx; };
//   inline Mesh build();                              // whole depot scene
//   inline std::array<float,20> camera(frame, width, height); // VP and pixel scale
//   inline constexpr char shader[] = R"(... HLSL ...)"; // VSMain / PSMain
//
// Host PSO checklist (both backends, identical image):
//   - Input layout: POSITION float3, NORMAL float3, COLOR float3 (VSMain).
//   - Entry points: VSMain (vs_5_0), PSMain (ps_5_0); cbuffer b0 holds ONE
//     row_major float4x4 `vp` and a float4 pixel scale. No textures, no samplers,
//     no UAVs, no other bindings.
//   - Topology: single indexed triangle list from build().
//   - Rasterizer: culling DISABLED (sky shell is viewed from inside).
//   - Depth: D32_FLOAT, LESS_EQUAL, clear 1.0. Sky depth stays below 1.
//   - RT: single RGBA8 UNORM, no blending.
//   - Clear colour: (0.65, 0.73, 0.78, 1.0) — matches shader fog colour.
//   - Frame loop: camera(frame % 600, width, height), 600 deterministic frames.
//
// Scene (all vertex-coloured albedo; light/fog live in the shader):
//   warm weathered concrete ground with patchwork tone shifts, gravel rail
//   bed with ballast shoulders + cinder centre strip, two steel rails +
//   ~60 creosote sleepers, siding stub, service road with dashed centreline
//   and grounded weed tufts, six detailed containers (oxide red / slate blue
//   / olive / ochre) with end-door locking rods, warehouse hall with gable
//   roof, plinth / pilasters / ridge / gutters, door + window bands, span
//   gantry crane, seven power-line poles with sagging catenary wire pairs,
//   ring of pines, distant hills, fence run, barrels / crates / pallets /
//   shed / signal / light mast / puddle, dark contact-shadow quads under
//   masses, and an inward-facing sky shell whose smooth gradient + faint
//   procedural clouds are evaluated per-pixel from world direction (no
//   billboard clouds) so no pixel is ever left to the clear colour alone.
// Triangle budget: ~11k triangles total (vertices ~45k), hard cap 300k.
// Z-fighting: every decal/shadow quad is lifted >= 0.015 above its parent;
// no two surfaces are coplanar.

#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include <DirectXMath.h>

namespace yard
{

struct Vertex
{
    float position[3];
    float normal[3];
    float colour[3];
};

struct Mesh
{
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

namespace detail
{

inline constexpr unsigned kFrames = 600; // camera loop length

inline std::uint32_t hashU(std::uint32_t x)
{
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

inline float hash01(std::uint32_t x)
{
    return static_cast<float>(hashU(x) & 0xffffffu) / 16777216.0f;
}

struct Builder
{
    std::vector<Vertex> v;
    std::vector<std::uint32_t> idx;
    std::uint32_t counter = 0;

    std::uint32_t vert(float x, float y, float z,
        float nx, float ny, float nz, float r, float g, float b)
    {
        Vertex vt{};
        vt.position[0] = x;
        vt.position[1] = y;
        vt.position[2] = z;
        vt.normal[0] = nx;
        vt.normal[1] = ny;
        vt.normal[2] = nz;
        vt.colour[0] = r;
        vt.colour[1] = g;
        vt.colour[2] = b;
        v.push_back(vt);
        return counter++;
    }

    void tri(std::uint32_t a, std::uint32_t b, std::uint32_t c)
    {
        idx.push_back(a);
        idx.push_back(b);
        idx.push_back(c);
    }

    // Flat quad from four corners with one face normal and one colour.
    void quad(float x0, float y0, float z0, float x1, float y1, float z1,
        float x2, float y2, float z2, float x3, float y3, float z3,
        float nx, float ny, float nz, const float c[3])
    {
        const std::uint32_t a = vert(x0, y0, z0, nx, ny, nz, c[0], c[1], c[2]);
        const std::uint32_t b = vert(x1, y1, z1, nx, ny, nz, c[0], c[1], c[2]);
        const std::uint32_t d = vert(x2, y2, z2, nx, ny, nz, c[0], c[1], c[2]);
        const std::uint32_t e = vert(x3, y3, z3, nx, ny, nz, c[0], c[1], c[2]);
        tri(a, b, d);
        tri(a, d, e);
    }

    // Axis-aligned box; per-face tonal jitter when vary > 0.
    void box(float cx, float cy, float cz, float sx, float sy, float sz,
        const float c[3], float vary = 0.0f, std::uint32_t seed = 1)
    {
        const float x0 = cx - sx * 0.5f, x1 = cx + sx * 0.5f;
        const float y0 = cy - sy * 0.5f, y1 = cy + sy * 0.5f;
        const float z0 = cz - sz * 0.5f, z1 = cz + sz * 0.5f;
        for (int face = 0; face < 6; ++face)
        {
            const float m = 1.0f + (hash01(seed * 31u + static_cast<std::uint32_t>(face)) - 0.5f) * vary;
            const float fc[3] = { c[0] * m, c[1] * m, c[2] * m };
            switch (face)
            {
            case 0: // +Y
                quad(x0, y1, z0, x0, y1, z1, x1, y1, z1, x1, y1, z0, 0, 1, 0, fc);
                break;
            case 1: // -Y
                quad(x0, y0, z0, x1, y0, z0, x1, y0, z1, x0, y0, z1, 0, -1, 0, fc);
                break;
            case 2: // +X
                quad(x1, y0, z0, x1, y0, z1, x1, y1, z1, x1, y1, z0, 1, 0, 0, fc);
                break;
            case 3: // -X
                quad(x0, y0, z0, x0, y1, z0, x0, y1, z1, x0, y0, z1, -1, 0, 0, fc);
                break;
            case 4: // +Z
                quad(x0, y0, z1, x0, y1, z1, x1, y1, z1, x1, y0, z1, 0, 0, 1, fc);
                break;
            default: // -Z
                quad(x0, y0, z0, x1, y0, z0, x1, y1, z0, x0, y1, z0, 0, 0, -1, fc);
                break;
            }
        }
    }

    // Vertical tapered cylinder; flat facets, fan caps.
    void cyl(float bx, float by, float bz, float rB, float rT, float h,
        std::uint32_t seg, const float c[3], const float cap[3], std::uint32_t seed = 1)
    {
        constexpr float kPi = 3.14159265358979323846f;
        for (std::uint32_t i = 0; i < seg; ++i)
        {
            const float a0 = static_cast<float>(i) / seg * 2.0f * kPi;
            const float a1 = static_cast<float>(i + 1) / seg * 2.0f * kPi;
            const float am = (a0 + a1) * 0.5f;
            const float nx = std::cos(am), nz = std::sin(am);
            const float m = 1.0f + (hash01(seed * 17u + i) - 0.5f) * 0.10f;
            const float fc[3] = { c[0] * m, c[1] * m, c[2] * m };
            quad(bx + std::cos(a0) * rB, by, bz + std::sin(a0) * rB,
                bx + std::cos(a1) * rB, by, bz + std::sin(a1) * rB,
                bx + std::cos(a1) * rT, by + h, bz + std::sin(a1) * rT,
                bx + std::cos(a0) * rT, by + h, bz + std::sin(a0) * rT,
                nx, 0.0f, nz, fc);
        }
        // Top cap fan (+Y).
        const std::uint32_t tc = vert(bx, by + h, bz, 0, 1, 0, cap[0], cap[1], cap[2]);
        std::uint32_t prev = 0;
        for (std::uint32_t i = 0; i <= seg; ++i)
        {
            const float a = static_cast<float>(i) / seg * 2.0f * kPi;
            const std::uint32_t r = vert(bx + std::cos(a) * rT, by + h, bz + std::sin(a) * rT,
                0, 1, 0, cap[0], cap[1], cap[2]);
            if (i > 0)
                tri(tc, prev, r);
            prev = r;
        }
        // Bottom cap fan (-Y).
        const std::uint32_t bc = vert(bx, by, bz, 0, -1, 0, cap[0], cap[1], cap[2]);
        prev = 0;
        for (std::uint32_t i = 0; i <= seg; ++i)
        {
            const float a = static_cast<float>(i) / seg * 2.0f * kPi;
            const std::uint32_t r = vert(bx + std::cos(a) * rB, by, bz + std::sin(a) * rB,
                0, -1, 0, cap[0], cap[1], cap[2]);
            if (i > 0)
                tri(bc, r, prev);
            prev = r;
        }
    }

    static void crossN(const float a[3], const float b[3], float out[3])
    {
        out[0] = a[1] * b[2] - a[2] * b[1];
        out[1] = a[2] * b[0] - a[0] * b[2];
        out[2] = a[0] * b[1] - a[1] * b[0];
    }

    // Oriented rectangular beam from a to b with width w / height h.
    void beam(const float a[3], const float b[3], float w, float h, const float c[3])
    {
        float d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
        const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        float dn[3] = { d[0] / len, d[1] / len, d[2] / len };
        float up[3] = { 0, 1, 0 };
        if (std::fabs(dn[1]) > 0.94f)
        {
            up[0] = 1;
            up[1] = 0;
            up[2] = 0;
        }
        float side[3], upv[3];
        crossN(dn, up, side);
        const float sl = std::sqrt(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
        side[0] /= sl;
        side[1] /= sl;
        side[2] /= sl;
        crossN(side, dn, upv);
        float p[8][3];
        for (int e = 0; e < 2; ++e)
        {
            const float* base = (e == 0) ? a : b;
            for (int s = 0; s < 2; ++s)
                for (int u = 0; u < 2; ++u)
                {
                    const int k = e * 4 + s * 2 + u;
                    const float fs = (s == 0) ? -0.5f : 0.5f;
                    const float fu = (u == 0) ? -0.5f : 0.5f;
                    p[k][0] = base[0] + side[0] * fs * w + upv[0] * fu * h;
                    p[k][1] = base[1] + side[1] * fs * w + upv[1] * fu * h;
                    p[k][2] = base[2] + side[2] * fs * w + upv[2] * fu * h;
                }
        }
        auto q = [&](int i0, int i1, int i2, int i3, float nx, float ny, float nz)
        {
            quad(p[i0][0], p[i0][1], p[i0][2], p[i1][0], p[i1][1], p[i1][2],
                p[i2][0], p[i2][1], p[i2][2], p[i3][0], p[i3][1], p[i3][2],
                nx, ny, nz, c);
        };
        q(0, 1, 3, 2, -dn[0], -dn[1], -dn[2]);
        q(4, 6, 7, 5, dn[0], dn[1], dn[2]);
        q(0, 4, 5, 1, -side[0], -side[1], -side[2]);
        q(2, 3, 7, 6, side[0], side[1], side[2]);
        q(0, 2, 6, 4, -upv[0], -upv[1], -upv[2]);
        q(1, 5, 7, 3, upv[0], upv[1], upv[2]);
    }

    // Gable (pitched) roof prism over walls spanning [x0,x1]x[z0,z1].
    void gable(float x0, float x1, float y0, float rise, float z0, float z1, const float c[3])
    {
        const float cx = (x0 + x1) * 0.5f;
        const float hw = (x1 - x0) * 0.5f;
        const float inv = 1.0f / std::sqrt(rise * rise + hw * hw);
        const float nxp[3] = { rise * inv, hw * inv, 0 };
        const float nxn[3] = { -rise * inv, hw * inv, 0 };
        quad(x1, y0, z0, x1, y0, z1, cx, y0 + rise, z1, cx, y0 + rise, z0,
            nxp[0], nxp[1], nxp[2], c);
        quad(x0, y0, z1, x0, y0, z0, cx, y0 + rise, z0, cx, y0 + rise, z1,
            nxn[0], nxn[1], nxn[2], c);
        const float g0[3] = { 0, 0, -1 }, g1[3] = { 0, 0, 1 };
        const std::uint32_t a0 = vert(x0, y0, z0, 0, 0, -1, c[0], c[1], c[2]);
        const std::uint32_t b0 = vert(x1, y0, z0, 0, 0, -1, c[0], c[1], c[2]);
        const std::uint32_t c0 = vert(cx, y0 + rise, z0, 0, 0, -1, c[0], c[1], c[2]);
        (void)g0;
        tri(a0, b0, c0);
        const std::uint32_t a1 = vert(x0, y0, z1, 0, 0, 1, c[0], c[1], c[2]);
        const std::uint32_t b1 = vert(x1, y0, z1, 0, 0, 1, c[0], c[1], c[2]);
        const std::uint32_t c1 = vert(cx, y0 + rise, z1, 0, 0, 1, c[0], c[1], c[2]);
        (void)g1;
        tri(a1, c1, b1);
    }
};

} // namespace detail

// Builds the whole depot scene in one indexed triangle list. Deterministic:
// fixed layout, fixed seed hash — every call returns the identical mesh.
inline Mesh build()
{
    detail::Builder b;
    auto C = [](float r, float g, float bl) {
        float c[3] = { r, g, bl };
        return std::array<float, 3>{ c[0], c[1], c[2] };
    };

    const auto concrete = C(0.60f, 0.565f, 0.51f);
    const auto gravel = C(0.42f, 0.40f, 0.375f);
    const auto steel = C(0.46f, 0.44f, 0.42f);
    const auto rust = C(0.52f, 0.27f, 0.14f);
    const auto creosote = C(0.23f, 0.175f, 0.125f);
    const auto darkTrim = C(0.19f, 0.18f, 0.175f);
    const auto shadowC = C(0.155f, 0.145f, 0.135f);

    // ---- Ground: 8x8 weathered concrete patchwork over [-190, 190].
    {
        constexpr int kN = 8;
        constexpr float kHalf = 190.0f;
        for (int gx = 0; gx < kN; ++gx)
        {
            for (int gz = 0; gz < kN; ++gz)
            {
                const float x0 = -kHalf + gx * (2 * kHalf / kN);
                const float x1 = -kHalf + (gx + 1) * (2 * kHalf / kN);
                const float z0 = -kHalf + gz * (2 * kHalf / kN);
                const float z1 = -kHalf + (gz + 1) * (2 * kHalf / kN);
                const float m = 0.90f + detail::hash01(static_cast<std::uint32_t>(gx * 131 + gz * 17 + 7)) * 0.20f;
                const float edge = (gx == 0 || gz == 0 || gx == kN - 1 || gz == kN - 1) ? 0.92f : 1.0f;
                const float c[3] = { concrete[0] * m * edge, concrete[1] * m * edge, concrete[2] * m * edge };
                const float n[3] = { 0, 1, 0 };
                b.quad(x0, 0, z0, x0, 0, z1, x1, 0, z1, x1, 0, z0, n[0], n[1], n[2], c);
            }
        }
        // Expansion-joint strips: thin darker inlays lifted 0.015 (no z-fight).
        for (int i = 0; i <= 4; ++i)
        {
            const float t = -kHalf + i * (2 * kHalf / 4);
            const float j[3] = { 0.42f, 0.40f, 0.37f };
            const float n[3] = { 0, 1, 0 };
            b.quad(t - 0.09f, 0.015f, -kHalf, t - 0.09f, 0.015f, kHalf,
                t + 0.09f, 0.015f, kHalf, t + 0.09f, 0.015f, -kHalf, n[0], n[1], n[2], j);
            b.quad(-kHalf, 0.015f, t - 0.09f, -kHalf, 0.015f, t + 0.09f,
                kHalf, 0.015f, t + 0.09f, kHalf, 0.015f, t - 0.09f, n[0], n[1], n[2], j);
        }
    }

    // ---- Outer apron disc (radius 520 at y=-0.5): dusty plain to the sky.
    {
        constexpr std::uint32_t kSeg = 64;
        constexpr float kPi = 3.14159265358979323846f;
        const float c[3] = { 0.55f, 0.52f, 0.46f };
        const std::uint32_t ctr = b.vert(0, -0.5f, 0, 0, 1, 0, c[0], c[1], c[2]);
        std::uint32_t prev = 0;
        for (std::uint32_t i = 0; i <= kSeg; ++i)
        {
            const float a = static_cast<float>(i) / kSeg * 2.0f * kPi;
            const std::uint32_t r = b.vert(std::cos(a) * 520.0f, -0.5f, std::sin(a) * 520.0f,
                0, 1, 0, c[0], c[1], c[2]);
            if (i > 0)
                b.tri(ctr, r, prev);
            prev = r;
        }
    }

    // ---- Rail bed, rails, sleepers along z in [-70, 60] at x = 0.
    b.box(0.0f, 0.125f, -5.0f, 4.6f, 0.25f, 130.0f, gravel.data(), 0.16f, 11);
    for (float sx = -0.75f; sx <= 0.75f; sx += 1.5f)
    {
        // Rail head + web + foot stacked boxes (steel top, rust sides feel).
        b.box(sx, 0.42f, -5.0f, 0.09f, 0.10f, 130.0f, steel.data(), 0.06f, 21);
        b.box(sx, 0.33f, -5.0f, 0.05f, 0.10f, 130.0f, rust.data(), 0.10f, 22);
        b.box(sx, 0.27f, -5.0f, 0.16f, 0.04f, 130.0f, rust.data(), 0.10f, 23);
    }
    for (int i = 0; i < 63; ++i)
    {
        const float z = -66.0f + i * 2.0f;
        b.box(0.0f, 0.28f, z, 2.5f, 0.12f, 0.55f, creosote.data(), 0.22f,
            static_cast<std::uint32_t>(100 + i));
    }
    // Siding stub bed + rails branching to x = 7 (short, ends in gravel stop).
    b.box(5.0f, 0.10f, 34.0f, 9.0f, 0.20f, 26.0f, gravel.data(), 0.16f, 31);
    for (float sx = 4.25f; sx <= 5.75f; sx += 1.5f)
        b.box(sx, 0.30f, 34.0f, 0.09f, 0.12f, 26.0f, rust.data(), 0.10f, 32);
    b.box(5.0f, 0.55f, 46.5f, 2.2f, 0.9f, 0.8f, creosote.data(), 0.1f, 33); // stop block
    // Ballast shoulders (pale crushed-stone strips, sit on bed top, no coplanar).
    {
        const float shoulder[3] = { 0.52f, 0.50f, 0.46f };
        const float cinder[3] = { 0.30f, 0.285f, 0.27f };
        const float n[3] = { 0, 1, 0 };
        b.quad(-2.95f, 0.265f, -70.0f, -2.95f, 0.265f, 60.0f, -2.05f, 0.265f, 60.0f,
            -2.05f, 0.265f, -70.0f, n[0], n[1], n[2], shoulder);
        b.quad(2.05f, 0.265f, -70.0f, 2.05f, 0.265f, 60.0f, 2.95f, 0.265f, 60.0f,
            2.95f, 0.265f, -70.0f, n[0], n[1], n[2], shoulder);
        // Dark cinder/oil centre strip between the rails (above ballast top,
        // below rail heads; sleepers pierce it, never coplanar with them).
        b.quad(-0.55f, 0.265f, -70.0f, -0.55f, 0.265f, 60.0f, 0.55f, 0.265f, 60.0f,
            0.55f, 0.265f, -70.0f, n[0], n[1], n[2], cinder);
    }

    // ---- Containers: six ribbed boxes, three stacks.
    {
        const float palettes[6][3] = {
            { 0.58f, 0.22f, 0.13f }, { 0.25f, 0.35f, 0.48f }, { 0.45f, 0.46f, 0.28f },
            { 0.72f, 0.55f, 0.25f }, { 0.38f, 0.20f, 0.16f }, { 0.30f, 0.42f, 0.38f },
        };
        const float spots[6][4] = {
            // cx, cz, rot90 (0 = long axis z, 1 = long axis x), stack level
            { -6.5f, -14.0f, 0.0f, 0.0f }, { -6.5f, -7.0f, 0.0f, 0.0f }, { -6.5f, -14.0f, 0.0f, 1.0f },
            { 8.5f, -12.0f, 1.0f, 0.0f }, { 8.5f, -2.0f, 1.0f, 0.0f }, { -11.0f, 6.0f, 0.0f, 0.0f },
        };
        for (int k = 0; k < 6; ++k)
        {
            const float cx = spots[k][0], cz = spots[k][1];
            const bool alongX = spots[k][2] > 0.5f;
            const float y0 = spots[k][3] * 2.65f;
            const float sx = alongX ? 6.1f : 2.5f;
            const float sz = alongX ? 2.5f : 6.1f;
            const float* pc = palettes[k];
            if (y0 < 0.01f) // contact shadow only under ground-level boxes
                b.box(cx, 0.02f, cz, sx + 0.7f, 0.02f, sz + 0.7f, shadowC.data());
            b.box(cx, y0 + 1.32f, cz, sx, 2.6f, sz, pc, 0.10f, static_cast<std::uint32_t>(200 + k));
            // Corner castings.
            for (int ex = -1; ex <= 1; ex += 2)
                for (int ez = -1; ez <= 1; ez += 2)
                    b.box(cx + ex * (sx * 0.5f - 0.12f), y0 + 1.32f, cz + ez * (sz * 0.5f - 0.12f),
                        0.24f, 2.6f, 0.24f, darkTrim.data());
            // End-door leaves + locking rods on one short face (grounded detail).
            {
                const float doorC[3] = { pc[0] * 0.88f, pc[1] * 0.88f, pc[2] * 0.88f };
                const float rodC[3] = { 0.22f, 0.21f, 0.20f };
                const float ex = alongX ? (sx * 0.5f + 0.035f) : 0.0f;
                const float ez = alongX ? 0.0f : (sz * 0.5f + 0.035f);
                const float eyc = y0 + 1.32f;
                if (alongX)
                {
                    b.box(cx + sx * 0.5f + 0.02f, eyc, cz, 0.06f, 2.4f, sz - 0.3f, doorC, 0.06f,
                        static_cast<std::uint32_t>(340 + k * 4));
                    for (int lr = 0; lr < 4; ++lr)
                    {
                        const float fz = (lr - 1.5f) * 0.5f * (sz - 0.3f);
                        b.box(cx + sx * 0.5f + 0.07f, eyc, cz + fz,
                            0.05f, 2.3f, 0.05f, rodC);
                    }
                    (void)ex;
                    (void)ez;
                }
                else
                {
                    b.box(cx, eyc, cz + sz * 0.5f + 0.02f, sx - 0.3f, 2.4f, 0.06f, doorC, 0.06f,
                        static_cast<std::uint32_t>(340 + k * 4));
                    for (int lr = 0; lr < 4; ++lr)
                    {
                        const float fx = (lr - 1.5f) * 0.5f * (sx - 0.3f);
                        b.box(cx + fx, eyc, cz + sz * 0.5f + 0.07f,
                            0.05f, 2.3f, 0.05f, rodC);
                    }
                }
            }
            // Corrugation ribs on the long sides.
            const int ribs = 9;
            for (int r = 0; r < ribs; ++r)
            {
                const float t = -0.5f + (r + 0.5f) / ribs;
                if (alongX)
                {
                    b.box(cx + t * (sx - 0.5f), y0 + 1.32f, cz + sz * 0.5f + 0.035f,
                        0.16f, 2.3f, 0.07f, pc, 0.14f, static_cast<std::uint32_t>(300 + k * 20 + r));
                    b.box(cx + t * (sx - 0.5f), y0 + 1.32f, cz - sz * 0.5f - 0.035f,
                        0.16f, 2.3f, 0.07f, pc, 0.14f, static_cast<std::uint32_t>(320 + k * 20 + r));
                }
                else
                {
                    b.box(cx + sx * 0.5f + 0.035f, y0 + 1.32f, cz + t * (sz - 0.5f),
                        0.07f, 2.3f, 0.16f, pc, 0.14f, static_cast<std::uint32_t>(300 + k * 20 + r));
                    b.box(cx - sx * 0.5f - 0.035f, y0 + 1.32f, cz + t * (sz - 0.5f),
                        0.07f, 2.3f, 0.16f, pc, 0.14f, static_cast<std::uint32_t>(320 + k * 20 + r));
                }
            }
        }
    }

    // ---- Warehouse hall at x = -16, z in [-30, -6].
    {
        const auto wall = C(0.66f, 0.60f, 0.52f);
        const auto roof = C(0.44f, 0.27f, 0.17f);
        b.box(-16.0f, 0.02f, -18.0f, 17.5f, 0.04f, 25.5f, shadowC.data()); // contact shadow
        b.box(-16.0f, 3.5f, -18.0f, 15.0f, 7.0f, 24.0f, wall.data(), 0.08f, 401);
        b.gable(-23.5f, -8.5f, 7.0f, 3.2f, -30.0f, -6.0f, roof.data());
        b.box(-16.0f, 7.05f, -18.0f, 16.2f, 0.25f, 25.2f, darkTrim.data()); // eave trim
        // Concrete plinth, pilaster strips, ridge cap and gutters (all offset,
        // never coplanar with the walls / roof planes).
        b.box(-8.42f, 0.55f, -18.0f, 0.16f, 1.1f, 24.2f, C(0.52f, 0.49f, 0.44f).data()); // plinth
        for (int pi = 0; pi < 5; ++pi)
            b.box(-8.40f, 3.5f, -27.0f + pi * 4.5f, 0.18f, 7.0f, 0.5f, C(0.60f, 0.55f, 0.48f).data(),
                0.06f, static_cast<std::uint32_t>(410 + pi)); // pilasters
        {
            const float ridgeA[3] = { -16.0f, 10.2f, -30.2f }, ridgeB[3] = { -16.0f, 10.2f, -5.8f };
            b.beam(ridgeA, ridgeB, 0.35f, 0.18f, darkTrim.data()); // ridge cap
            const float g0a[3] = { -23.6f, 7.0f, -30.1f }, g0b[3] = { -23.6f, 7.0f, -5.9f };
            const float g1a[3] = { -8.4f, 7.0f, -30.1f }, g1b[3] = { -8.4f, 7.0f, -5.9f };
            b.beam(g0a, g0b, 0.16f, 0.16f, darkTrim.data()); // gutters
            b.beam(g1a, g1b, 0.16f, 0.16f, darkTrim.data());
        }
        // Sliding doors (dark insets on the +X face, lifted to avoid coplanar).
        for (int d = 0; d < 3; ++d)
        {
            const float z = -26.0f + d * 8.0f;
            b.box(-8.44f, 2.4f, z, 0.10f, 4.4f, 3.4f, darkTrim.data());
            b.box(-8.38f, 2.4f, z, 0.10f, 3.8f, 0.18f, steel.data()); // door rib highlight
        }
        // Window band (pale glazing strip, lifted off the wall).
        b.box(-8.44f, 5.6f, -18.0f, 0.10f, 1.1f, 20.0f, C(0.36f, 0.46f, 0.53).data());
        for (int m = 0; m < 11; ++m) // mullions
            b.box(-8.36f, 5.6f, -27.0f + m * 1.8f, 0.12f, 1.1f, 0.12f, darkTrim.data());
        // Roof vents.
        b.cyl(-19.0f, 10.2f, -22.0f, 0.5f, 0.5f, 1.1f, 8, steel.data(), steel.data(), 402);
        b.cyl(-13.0f, 10.2f, -12.0f, 0.5f, 0.5f, 1.1f, 8, steel.data(), steel.data(), 403);
    }

    // ---- Span gantry crane over the main track at z = 8.
    {
        const auto crane = C(0.68f, 0.50f, 0.22f);
        for (float lx = -3.4f; lx <= 3.4f; lx += 6.8f)
            for (float lz = 6.4f; lz <= 9.6f; lz += 3.2f)
                b.box(lx, 4.5f, lz, 0.55f, 9.0f, 0.55f, crane.data(), 0.10f, 501);
        b.box(0.0f, 9.3f, 6.4f, 8.4f, 0.8f, 0.9f, crane.data(), 0.06f, 502);
        b.box(0.0f, 9.3f, 9.6f, 8.4f, 0.8f, 0.9f, crane.data(), 0.06f, 503);
        b.box(0.0f, 9.9f, 8.0f, 8.4f, 0.45f, 4.2f, darkTrim.data()); // top girder
        b.box(1.6f, 8.9f, 8.0f, 1.2f, 0.7f, 1.4f, darkTrim.data()); // trolley
        const float cableA[3] = { 1.6f, 8.6f, 8.0f }, cableB[3] = { 1.6f, 6.0f, 8.0f };
        b.beam(cableA, cableB, 0.07f, 0.07f, darkTrim.data());
        b.box(1.6f, 5.5f, 8.0f, 0.9f, 1.0f, 0.9f, rust.data(), 0.08f, 504); // hook block
    }

    // ---- Power-line poles (x = 10.5) with sagging wire pairs.
    {
        const auto poleC = C(0.30f, 0.235f, 0.17f);
        const auto wireC = C(0.12f, 0.115f, 0.11f);
        constexpr int kPoles = 7;
        float tops[kPoles][2][3];
        for (int p = 0; p < kPoles; ++p)
        {
            const float z = -48.0f + p * 16.0f;
            b.box(10.5f, 0.02f, z, 1.0f, 0.04f, 1.0f, shadowC.data());
            b.cyl(10.5f, 0.0f, z, 0.22f, 0.15f, 9.0f, 8, poleC.data(), poleC.data(),
                static_cast<std::uint32_t>(600 + p));
            b.box(10.5f, 8.35f, z, 2.4f, 0.16f, 0.16f, poleC.data(), 0.08f,
                static_cast<std::uint32_t>(610 + p));
            b.box(10.5f, 7.85f, z, 1.8f, 0.14f, 0.14f, poleC.data(), 0.08f,
                static_cast<std::uint32_t>(620 + p));
            for (int w = 0; w < 2; ++w)
            {
                const float y = (w == 0) ? 8.35f : 7.85f;
                const float x = (w == 0) ? 11.6f : 11.3f;
                tops[p][w][0] = x;
                tops[p][w][1] = y;
                tops[p][w][2] = z;
            }
        }
        for (int p = 0; p < kPoles - 1; ++p)
        {
            for (int w = 0; w < 2; ++w)
            {
                float prev[3] = { tops[p][w][0], tops[p][w][1], tops[p][w][2] };
                for (int s = 1; s <= 8; ++s)
                {
                    const float t = s / 8.0f;
                    float cur[3];
                    cur[0] = tops[p][w][0] + (tops[p + 1][w][0] - tops[p][w][0]) * t;
                    cur[2] = tops[p][w][2] + (tops[p + 1][w][2] - tops[p][w][2]) * t;
                    cur[1] = tops[p][w][1] + (tops[p + 1][w][1] - tops[p][w][1]) * t
                        - std::sin(t * 3.14159265f) * 0.55f;
                    b.beam(prev, cur, 0.05f, 0.05f, wireC.data());
                    prev[0] = cur[0];
                    prev[1] = cur[1];
                    prev[2] = cur[2];
                }
            }
        }
    }

    // ---- Pine treeline ring + distant hills.
    {
        for (int t = 0; t < 46; ++t)
        {
            const float a = t / 46.0f * 2.0f * 3.14159265f + detail::hash01(700 + t) * 0.12f;
            const float r = 120.0f + detail::hash01(750 + t) * 70.0f;
            const float x = std::cos(a) * r, z = std::sin(a) * r;
            const float h = 7.0f + detail::hash01(800 + t) * 7.0f;
            const float g = 0.85f + detail::hash01(850 + t) * 0.35f;
            const float leaf[3] = { 0.155f * g, 0.29f * g, 0.135f * g };
            const float trunkC[3] = { 0.26f, 0.20f, 0.15f };
            b.cyl(x, 0.0f, z, 0.28f, 0.22f, h * 0.35f, 6, trunkC, trunkC, static_cast<std::uint32_t>(900 + t));
            b.cyl(x, h * 0.25f, z, h * 0.30f, 0.02f, h * 0.55f, 8, leaf, leaf, static_cast<std::uint32_t>(950 + t));
            b.cyl(x, h * 0.50f, z, h * 0.21f, 0.02f, h * 0.45f, 8, leaf, leaf, static_cast<std::uint32_t>(1000 + t));
        }
        const float hillC[3] = { 0.36f, 0.42f, 0.38f };
        const float hillCap[3] = { 0.42f, 0.48f, 0.44f };
        const float hills[5][4] = {
            { -260.0f, -190.0f, 95.0f, 34.0f }, { 240.0f, -230.0f, 110.0f, 40.0f },
            { 40.0f, -330.0f, 130.0f, 46.0f }, { -320.0f, 120.0f, 90.0f, 30.0f },
            { 300.0f, 170.0f, 100.0f, 36.0f },
        };
        for (int i = 0; i < 5; ++i)
            b.cyl(hills[i][0], -1.0f, hills[i][1], hills[i][2], 4.0f, hills[i][3], 12,
                hillC, hillCap, static_cast<std::uint32_t>(1100 + i));
    }

    // ---- Service road with dashed centreline + grounded weed tufts.
    // (Clouds now live in the pixel shader; no floating billboards.)
    {
        const float asphalt[3] = { 0.38f, 0.375f, 0.365f };
        const float dashW[3] = { 0.72f, 0.70f, 0.64f };
        const float n[3] = { 0, 1, 0 };
        // East-west service road south of the fence: z in [17.5, 21.5].
        // Rides at 0.032 to clear the 0.015 expansion-joint inlays.
        b.quad(-30.0f, 0.032f, 17.5f, -30.0f, 0.032f, 21.5f, 24.0f, 0.032f, 21.5f,
            24.0f, 0.032f, 17.5f, n[0], n[1], n[2], asphalt);
        for (int d = 0; d < 13; ++d)
        {
            const float x0 = -28.0f + d * 4.0f;
            b.quad(x0, 0.040f, 19.35f, x0, 0.040f, 19.65f, x0 + 2.0f, 0.040f, 19.65f,
                x0 + 2.0f, 0.040f, 19.35f, n[0], n[1], n[2], dashW);
        }
        // Low weed/grass tufts: small grounded pyramids, never floating.
        for (int g = 0; g < 70; ++g)
        {
            const float gx = -40.0f + detail::hash01(1200 + g) * 80.0f;
            const float gz = -60.0f + detail::hash01(1260 + g) * 110.0f;
            // Keep tufts off the track bed / road / building footprints.
            if (gx > -3.5f && gx < 3.5f && gz > -70.0f && gz < 60.0f)
                continue;
            if (gz > 16.0f && gz < 23.0f)
                continue;
            if (gx > -24.0f && gx < -8.0f && gz > -31.0f && gz < -5.0f)
                continue;
            if (gx > 10.5f && gx < 16.5f && gz > 10.0f && gz < 15.0f)
                continue; // tool shed footprint
            const float gs = 0.18f + detail::hash01(1320 + g) * 0.30f;
            const float gh = 0.25f + detail::hash01(1380 + g) * 0.45f;
            const float gg = 0.8f + detail::hash01(1390 + g) * 0.4f;
            const float leaf[3] = { 0.30f * gg, 0.38f * gg, 0.18f * gg };
            const float yb = 0.0f;
            const std::uint32_t a = b.vert(gx - gs, yb, gz, 0, 1, 0, leaf[0], leaf[1], leaf[2]);
            const std::uint32_t cc = b.vert(gx + gs, yb, gz, 0, 1, 0, leaf[0], leaf[1], leaf[2]);
            const std::uint32_t dd = b.vert(gx, yb, gz + gs, 0, 1, 0, leaf[0], leaf[1], leaf[2]);
            const std::uint32_t ee = b.vert(gx, yb, gz - gs, 0, 1, 0, leaf[0], leaf[1], leaf[2]);
            const std::uint32_t tip = b.vert(gx, yb + gh, gz, 0, 1, 0,
                leaf[0] * 1.15f, leaf[1] * 1.15f, leaf[2] * 1.15f);
            b.tri(a, cc, tip);
            b.tri(dd, ee, tip);
        }
    }

    // ---- Depot clutter: barrels, crates, pallets, shed, fence, signal, mast.
    {
        const float barrelCols[4][3] = {
            { 0.50f, 0.25f, 0.13f }, { 0.24f, 0.33f, 0.44f },
            { 0.45f, 0.42f, 0.36f }, { 0.30f, 0.32f, 0.22f },
        };
        const float barrelSpots[12][2] = {
            { 4.2f, -20.0f }, { 5.1f, -20.3f }, { 4.6f, -19.1f }, { 5.9f, -19.5f },
            { -3.2f, 14.0f }, { -2.3f, 14.4f }, { -2.8f, 13.1f },
            { 12.5f, 2.0f }, { 13.4f, 2.4f }, { 12.9f, 3.2f },
            { -9.0f, -2.0f }, { -8.1f, -1.6f },
        };
        for (int i = 0; i < 12; ++i)
        {
            const float* bc = barrelCols[i % 4];
            const float x = barrelSpots[i][0], z = barrelSpots[i][1];
            b.box(x, 0.02f, z, 0.85f, 0.04f, 0.85f, shadowC.data());
            b.cyl(x, 0.04f, z, 0.34f, 0.34f, 0.95f, 10, bc, bc, static_cast<std::uint32_t>(1300 + i));
            b.box(x, 0.55f, z, 0.72f, 0.06f, 0.72f, darkTrim.data()); // hoop band
        }
        // Crates + pallets near the warehouse doors.
        for (int i = 0; i < 8; ++i)
        {
            const float x = -6.0f + (i % 4) * 1.35f;
            const float z = -24.0f + (i / 4) * 1.35f + (i % 2) * 3.0f;
            const float s = 1.05f + detail::hash01(1400 + i) * 0.25f;
            const float wood[3] = { 0.55f, 0.44f, 0.30f };
            b.box(x, 0.02f, z, s + 0.3f, 0.04f, s + 0.3f, shadowC.data());
            b.box(x, 0.12f + s * 0.5f, z, s, s, s, wood, 0.14f, static_cast<std::uint32_t>(1450 + i));
            b.box(x, 0.10f, z, s + 0.25f, 0.14f, s + 0.25f, creosote.data(), 0.1f,
                static_cast<std::uint32_t>(1470 + i)); // pallet
        }
        // Tool shed (north of the service road, clear of its surface).
        b.box(13.5f, 0.02f, 12.5f, 4.4f, 0.04f, 3.6f, shadowC.data());
        b.box(13.5f, 1.5f, 12.5f, 3.8f, 3.0f, 3.0f, C(0.58f, 0.52f, 0.44f).data(), 0.08f, 1501);
        b.box(13.5f, 3.15f, 12.5f, 4.3f, 0.22f, 3.5f, rust.data(), 0.08f, 1502);
        b.box(13.5f, 1.3f, 10.94f, 1.1f, 2.0f, 0.10f, darkTrim.data()); // shed door
        // Fence run along z = 14, x in [-20, 4].
        for (int i = 0; i <= 12; ++i)
        {
            const float x = -20.0f + i * 2.0f;
            b.box(x, 1.0f, 14.0f, 0.14f, 2.0f, 0.14f, creosote.data(), 0.12f,
                static_cast<std::uint32_t>(1520 + i));
        }
        {
            const float rail[3] = { 0.35f, 0.30f, 0.25f };
            const float r0[3] = { -20.0f, 1.55f, 14.0f }, r1[3] = { 4.0f, 1.55f, 14.0f };
            const float r2[3] = { -20.0f, 0.85f, 14.0f }, r3[3] = { 4.0f, 0.85f, 14.0f };
            b.beam(r0, r1, 0.09f, 0.09f, rail);
            b.beam(r2, r3, 0.09f, 0.09f, rail);
        }
        // Signal post + head near the main line.
        b.cyl(2.6f, 0.0f, -32.0f, 0.09f, 0.09f, 4.6f, 6, darkTrim.data(), darkTrim.data(), 1560);
        b.box(2.6f, 4.9f, -32.0f, 0.5f, 0.9f, 0.35f, darkTrim.data());
        b.box(2.6f, 5.05f, -31.80f, 0.22f, 0.22f, 0.06f, C(0.55f, 0.12f, 0.10f).data()); // red aspect
        b.box(2.6f, 4.68f, -31.80f, 0.22f, 0.22f, 0.06f, C(0.15f, 0.42f, 0.20f).data()); // green aspect
        // Light mast with twin lamp heads.
        b.cyl(-8.0f, 0.0f, 12.0f, 0.20f, 0.12f, 13.5f, 8, steel.data(), steel.data(), 1570);
        b.box(-8.0f, 13.4f, 12.0f, 2.2f, 0.18f, 0.18f, steel.data());
        b.box(-8.9f, 13.15f, 12.0f, 0.55f, 0.30f, 0.40f, C(0.93f, 0.90f, 0.80f).data());
        b.box(-7.1f, 13.15f, 12.0f, 0.55f, 0.30f, 0.40f, C(0.93f, 0.90f, 0.80f).data());
        b.box(-8.0f, 0.02f, 12.0f, 1.2f, 0.04f, 1.2f, shadowC.data());
        // Puddle with mud rim, riding above the service road (road at 0.032).
        {
            const float mud[3] = { 0.40f, 0.37f, 0.32f };
            const float wet[3] = { 0.52f, 0.60f, 0.66f };
            const float n[3] = { 0, 1, 0 };
            b.quad(2.5f, 0.048f, 20.0f, 2.5f, 0.048f, 24.0f, 7.5f, 0.048f, 24.0f, 7.5f, 0.048f, 20.0f,
                n[0], n[1], n[2], mud);
            b.quad(3.0f, 0.056f, 20.5f, 3.0f, 0.056f, 23.5f, 7.0f, 0.056f, 23.5f, 7.0f, 0.056f, 20.5f,
                n[0], n[1], n[2], wet);
        }
    }

    // ---- Sky shell: inward-facing gradient cylinder + zenith fan (radius 500).
    // Viewed from inside (culling is disabled on the host); normals point
    // inward so the fixed sun/ambient term in the shader stays well defined.
    {
        constexpr std::uint32_t kSeg = 96;
        constexpr float kPi = 3.14159265358979323846f;
        constexpr float kR = 500.0f;
        // Eight fine bands: vertex colours already near-continuous; the pixel
        // shader re-evaluates the same gradient from world direction, so no
        // Mach-band ring can survive interpolation.
        const float bands[9] = { -10.0f, 12.0f, 34.0f, 56.0f, 80.0f, 104.0f, 128.0f, 150.0f, 172.0f };
        for (int band = 0; band < 8; ++band)
        {
            const float y0 = bands[band], y1 = bands[band + 1];
            for (std::uint32_t i = 0; i < kSeg; ++i)
            {
                const float a0 = static_cast<float>(i) / kSeg * 2.0f * kPi;
                const float a1 = static_cast<float>(i + 1) / kSeg * 2.0f * kPi;
                const float am = (a0 + a1) * 0.5f;
                const float nx = -std::cos(am), nz = -std::sin(am); // inward
                const float t0 = (y0 + 10.0f) / 182.0f; // 0 horizon -> 1 zenith
                const float t1 = (y1 + 10.0f) / 182.0f;
                const float c0[3] = { 0.78f + (0.30f - 0.78f) * t0,
                    0.84f + (0.48f - 0.84f) * t0, 0.87f + (0.68f - 0.87f) * t0 };
                const float c1[3] = { 0.78f + (0.30f - 0.78f) * t1,
                    0.84f + (0.48f - 0.84f) * t1, 0.87f + (0.68f - 0.87f) * t1 };
                const std::uint32_t v0 = b.vert(std::cos(a0) * kR, y0, std::sin(a0) * kR,
                    nx, 0, nz, c0[0], c0[1], c0[2]);
                const std::uint32_t v1 = b.vert(std::cos(a1) * kR, y0, std::sin(a1) * kR,
                    nx, 0, nz, c0[0], c0[1], c0[2]);
                const std::uint32_t v2 = b.vert(std::cos(a1) * kR, y1, std::sin(a1) * kR,
                    nx, 0, nz, c1[0], c1[1], c1[2]);
                const std::uint32_t v3 = b.vert(std::cos(a0) * kR, y1, std::sin(a0) * kR,
                    nx, 0, nz, c1[0], c1[1], c1[2]);
                b.tri(v0, v2, v1);
                b.tri(v0, v3, v2);
            }
        }
        // Zenith cap fan (faces down-inward, seen from below).
        {
            const float zc[3] = { 0.30f, 0.48f, 0.68f };
            const std::uint32_t ctr = b.vert(0, 172.0f, 0, 0, -1, 0, zc[0], zc[1], zc[2]);
            std::uint32_t prev = 0;
            for (std::uint32_t i = 0; i <= kSeg; ++i)
            {
                const float a = static_cast<float>(i) / kSeg * 2.0f * kPi;
                const std::uint32_t r = b.vert(std::cos(a) * kR, 172.0f, std::sin(a) * kR,
                    0, -1, 0, zc[0], zc[1], zc[2]);
                if (i > 0)
                    b.tri(ctr, prev, r);
                prev = r;
            }
        }
    }

    Mesh m;
    m.vertices = std::move(b.v);
    m.indices = std::move(b.idx);
    return m;
}

// Smooth looping dolly: 600 deterministic frames. The eye sways laterally
// and breathes in height/range while looking at the depot heart, so every
// frame is a composed shot and frame 600 wraps exactly to frame 0.
// Returns the row-major row-vector view-projection (vp = view * proj) for
// HLSL mul(float4(pos, 1), vp). Aspect outside (0.1, 10) falls back to 16:9.
inline std::array<float, 20> camera(unsigned frame, float width, float height)
{
    float aspect = width / height;
    using namespace DirectX;
    const unsigned f = frame % detail::kFrames;
    const float t = static_cast<float>(f) / static_cast<float>(detail::kFrames) * XM_2PI;
    if (!(aspect > 0.1f && aspect < 10.0f))
        aspect = 16.0f / 9.0f;
    const XMVECTOR eye = XMVectorSet(13.5f * std::sin(t),
        7.2f + 1.1f * std::sin(2.0f * t + 1.0f), 25.0f + 3.0f * std::cos(t), 1.0f);
    const XMVECTOR at = XMVectorSet(1.5f * std::sin(t + 0.6f), 4.6f, -6.0f, 1.0f);
    const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    const XMMATRIX view = XMMatrixLookAtLH(eye, at, up);
    const XMMATRIX proj = XMMatrixPerspectiveFovLH(XM_PI / 3.0f, aspect, 0.1f, 1200.0f);
    XMFLOAT4X4 m{};
    XMStoreFloat4x4(&m, XMMatrixMultiply(view, proj));
    return { m._11, m._12, m._13, m._14, m._21, m._22, m._23, m._24, m._31, m._32,
        m._33, m._34, m._41, m._42, m._43, m._44, 2.f / width, -2.f / height, aspect, 0.f };
}

// One-cbuffer benchmark shader. VSMain (vs_5_0) transforms by vp and passes
// albedo through; PSMain (ps_5_0) applies a fixed warm sun + sky/ground
// ambient, a faint backlight wrap so silhouettes never crush, and distance
// fog into the clear colour. Sky pixels (outer cylinder and its elevated cap) ignore vertex
// colour/lighting and re-evaluate a smooth world-direction gradient with
// faint two-octave value-noise clouds (no sin-based hashes: frac/floor
// arithmetic only). No textures, samplers, UAVs or
// extra bindings; every path returns a defined float4.
inline constexpr char shader[] = R"HLSL(
cbuffer Frame : register(b0)
{
    row_major float4x4 vp;
    float4 pixelScale;
};

struct VSIn
{
    float3 pos  : POSITION;
    float3 norm : NORMAL;
    float3 col  : COLOR;
};

struct VSOut
{
    precise float4 clip  : SV_Position;
    float3 norm  : NORMAL;
    float3 col   : COLOR;
    float3 world : TEXCOORD0;
    nointerpolation float3 forward : TEXCOORD1;
    nointerpolation float3 right : TEXCOORD2;
    nointerpolation float3 up : TEXCOORD3;
    nointerpolation float2 scale : TEXCOORD4;
};

VSOut VSMain(VSIn i)
{
    VSOut o;
    o.clip  = mul(float4(i.pos, 1.0f), vp);
    o.norm  = i.norm;
    o.col   = i.col;
    o.world = i.pos;
    // Invert the focal scales of the 60 degree projection. Flat values
    // avoid face-dependent interpolation error along the sky shell.
    o.forward = vp._m03_m13_m23;
    o.right = vp._m00_m10_m20 * (pixelScale.z * pixelScale.z / 3.0f);
    o.up = vp._m01_m11_m21 / 3.0f;
    o.scale = pixelScale.xy;
    return o;
}

float skyHash(float2 p)
{
    float3 p3 = frac(float3(p.xyx) * 0.3183099f + float3(0.11f, 0.17f, 0.13f));
    p3 *= 19.19f;
    return frac((p3.x + p3.y) * p3.z);
}

float skyNoise(float2 p)
{
    float2 ip = floor(p);
    float2 fp = frac(p);
    float2 u = fp * fp * (3.0f - 2.0f * fp);
    return lerp(lerp(skyHash(ip), skyHash(ip + float2(1.0f, 0.0f)), u.x),
        lerp(skyHash(ip + float2(0.0f, 1.0f)), skyHash(ip + float2(1.0f, 1.0f)), u.x), u.y);
}

precise float4 PSMain(VSOut i) : SV_Target
{
    float isSky = step(400.0f, length(i.world.xz)) + step(171.0f, i.world.y);
    if (isSky > 0.5f)
    {
        // Evaluate the infinite sky at the actual pixel centre.
        float2 ndc = i.clip.xy * i.scale + float2(-1, 1);
        precise float3 dir = normalize(i.forward + i.right * ndc.x + i.up * ndc.y);
        float h = saturate((dir.y * 500.0f + 18.0f) / 182.0f);
        float hs = h * h * (3.0f - 2.0f * h);
        float3 horizon = float3(0.76f, 0.82f, 0.86f);
        float3 mid     = float3(0.47f, 0.63f, 0.79f);
        float3 zenith  = float3(0.30f, 0.48f, 0.68f);
        float3 skyCol = lerp(horizon, mid, saturate(hs * 2.0f));
        skyCol = lerp(skyCol, zenith, saturate(hs * 2.0f - 1.0f));
        // Faint procedural cirrus from view direction (two value-noise octaves).
        float2 skyp = dir.xz / (abs(dir.y) + 0.35f);
        float nse = skyNoise(skyp * 1.4f) * 0.65f + skyNoise(skyp * 2.9f + 7.3f) * 0.35f;
        float fade = saturate((h - 0.04f) / 0.22f) * (1.0f - saturate((h - 0.72f) / 0.24f));
        float cl = smoothstep(0.58f, 0.85f, nse) * fade;
        skyCol = lerp(skyCol, float3(0.92f, 0.93f, 0.94f), cl * 0.40f);
        return float4(saturate(skyCol), 1.0f);
    }
    float3 n = normalize(i.norm);
    float3 sunDir  = normalize(float3(-0.45f, 0.72f, 0.38f));
    float3 sunTint = float3(1.0f, 0.93f, 0.82f);
    float  ndl     = dot(n, sunDir);
    float  diff    = saturate(ndl) + 0.25f * saturate(-ndl);
    float  skyAmt  = n.y * 0.5f + 0.5f;
    float3 amb     = lerp(float3(0.30f, 0.305f, 0.32f), float3(0.55f, 0.60f, 0.68f), skyAmt);
    float3 col    = i.col * (amb + sunTint * diff * 0.95f);
    float  fogF   = saturate((i.clip.w - 60.0f) / (420.0f - 60.0f));
    float3 fogCol = float3(0.65f, 0.73f, 0.78f);
    col = lerp(col, fogCol, fogF);
    return float4(saturate(col), 1.0f);
}
)HLSL";

} // namespace yard
