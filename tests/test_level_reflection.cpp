#include "mini_test.h"

#include "../ogsr_engine/Include/level_reflection.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// CPU-only tests for the portable transparent reflection cubes in
// level_reflection.h: FNV-1a64 over face-major tight bytes, strict name
// validation, strict cube validation (square edge bounds, BC top-edge
// multiple of 4, six UNORM formats, mip prefixes, face-major totals, hash
// recompute) and stale-hash rejection. No D3D/device/game state, no huge
// allocations.
// Tests by Muse Spark (Meta, T3 Code).

namespace {

using level_reflection::Cube;
using level_reflection::maxCacheBytes;
using level_reflection::maxCubeBytes;
using level_reflection::maxCubes;
using level_reflection::maxEdge;
using level_reflection::maxLevels;
using level_reflection::validate;

constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL; // 0xcbf29ce484222325
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

// Independent FNV-1a64 reference over a byte sequence.
std::uint64_t RefFnv1a64(const std::uint8_t* data, std::size_t len) {
    std::uint64_t h = kFnvOffsetBasis;
    for (std::size_t i = 0; i < len; ++i) {
        h ^= static_cast<std::uint64_t>(data[i]);
        h *= kFnvPrime;
    }
    return h;
}

// Tight per-face total for one square mip prefix using the header under
// test; the cube total is six faces.
bool FaceBytes(level_texture::Format fmt, std::uint32_t edge, std::uint32_t levels,
    std::uint64_t& perFace) {
    return level_model_surface::detail::tightChainBytes(fmt, edge, edge, levels, perFace);
}

Cube MakeCube(const std::string& name, level_texture::Format fmt, std::uint32_t edge,
    std::uint32_t levels, std::uint8_t fill) {
    Cube cube{};
    cube.name = name;
    cube.format = fmt;
    cube.edge = edge;
    cube.levels = levels;
    std::uint64_t perFace = 0;
    if (!FaceBytes(fmt, edge, levels, perFace) || perFace == 0 ||
        perFace > maxCubeBytes / 6u)
        return cube;
    cube.bytes.assign(static_cast<std::size_t>(perFace * 6u), fill);
    cube.hash = level_model_surface::hashBytes(cube.bytes.data(), cube.bytes.size());
    return cube;
}

TEST(LevelReflection, Constants) {
    static_assert(maxEdge == 4096u);
    static_assert(maxLevels == 13u);
    static_assert(maxCubes == 32u);
    static_assert(maxCubeBytes == (128ULL << 20));
    static_assert(maxCacheBytes == (256ULL << 20));
    static_assert(level_reflection::kFaceCount == 6u);
    static_assert(noexcept(validate(std::declval<const Cube&>(), true)));
}

TEST(LevelReflection, PositiveSmallCubes) {
    const level_texture::Format fmts[] = {level_texture::Format::BC1, level_texture::Format::BC2,
        level_texture::Format::BC3, level_texture::Format::RGBA8, level_texture::Format::BGRA8,
        level_texture::Format::BGRX8};
    for (auto fmt : fmts) {
        Cube img = MakeCube("env\\probe01", fmt, 4, 3, 0xAB);
        CHECK(validate(img, false));
        CHECK(validate(img, true));
        // 1x1 single-mip tail is legal uncompressed; BC faces need a
        // 4x4 top mip, so their smallest tail is 4x4x1.
        const bool bc = fmt == level_texture::Format::BC1 || fmt == level_texture::Format::BC2 ||
            fmt == level_texture::Format::BC3;
        Cube tiny = MakeCube("env\\tiny", fmt, bc ? 4u : 1u, 1, 0x11);
        CHECK(validate(tiny, true));
        // Partial prefix: first two mips of a larger chain.
        Cube part = MakeCube("env\\part", fmt, 16, 2, 0x33);
        CHECK(validate(part, true));
        // Hash agrees with the independent reference on the face-major bytes.
        CHECK_EQ(img.hash, RefFnv1a64(img.bytes.data(), img.bytes.size()));
    }
}

TEST(LevelReflection, PositiveFullChains) {
    // 8x8 full chain is 4 levels; 64x64 full chain is 7 levels.
    Cube full = MakeCube("env\\full", level_texture::Format::BC1, 8, 4, 0x5A);
    CHECK(validate(full, true));
    Cube big = MakeCube("env\\big", level_texture::Format::RGBA8, 64, 7, 0xC4);
    CHECK(validate(big, true));
    // Face-major total is exactly six tight faces.
    std::uint64_t perFace = 0;
    CHECK(FaceBytes(level_texture::Format::BC1, 8, 4, perFace));
    CHECK_EQ(full.bytes.size(), static_cast<std::size_t>(perFace * 6u));
}

TEST(LevelReflection, RejectsEdges) {
    Cube zero = MakeCube("env\\ok", level_texture::Format::RGBA8, 4, 3, 1);
    zero.edge = 0;
    CHECK(!validate(zero, false));
    Cube over = MakeCube("env\\ok", level_texture::Format::RGBA8, 4, 3, 1);
    over.edge = 4097;
    CHECK(!validate(over, false));
    // BC top edge must be divisible by 4.
    for (auto fmt :
        {level_texture::Format::BC1, level_texture::Format::BC2, level_texture::Format::BC3}) {
        Cube bc = MakeCube("env\\ok", fmt, 4, 1, 1);
        bc.edge = 6;
        // 6x6 single mip lays out (rounds to whole blocks) but the top
        // edge is not a multiple of 4: rejected with matching bytes.
        std::uint64_t perFace = 0;
        if (FaceBytes(fmt, 6, 1, perFace) && bc.bytes.size() != static_cast<std::size_t>(perFace * 6u)) {
            bc.bytes.assign(static_cast<std::size_t>(perFace * 6u), 2);
            bc.hash = level_model_surface::hashBytes(bc.bytes.data(), bc.bytes.size());
        } else if (bc.bytes.empty()) {
            bc.bytes.assign(96, 2); // 6 faces of one 8-byte BC1 block row pair
            bc.hash = level_model_surface::hashBytes(bc.bytes.data(), bc.bytes.size());
        }
        CHECK(!validate(bc, false));
    }
    // Uncompressed formats accept any nonzero edge; 6x6 single mip is fine.
    Cube free = MakeCube("env\\ok", level_texture::Format::RGBA8, 6, 1, 7);
    CHECK(validate(free, true));
    // Total over the 128 MiB cube cap fails without any huge allocation.
    Cube huge{};
    huge.name = "env\\huge";
    huge.format = level_texture::Format::RGBA8;
    huge.edge = 4096;
    huge.levels = 1;
    huge.hash = 1; // 6 x 64 MiB tight: empty bytes must fail on size
    CHECK(!validate(huge, false));
}

TEST(LevelReflection, RejectsLevels) {
    Cube none = MakeCube("env\\ok", level_texture::Format::RGBA8, 4, 3, 1);
    none.levels = 0;
    CHECK(!validate(none, false));
    Cube many = MakeCube("env\\ok", level_texture::Format::RGBA8, 4, 3, 1);
    many.levels = 14; // past the header max and past 1x1 for any edge
    CHECK(!validate(many, false));
    // Extra levels past 1x1: 1x1 with 2 levels, 4x4 full chain is 3 levels.
    Cube extra{};
    extra.name = "env\\ok";
    extra.format = level_texture::Format::RGBA8;
    extra.edge = 1;
    extra.levels = 2;
    extra.bytes.assign(48, 2); // two faces' worth would still be wrong
    extra.hash = level_model_surface::hashBytes(extra.bytes.data(), extra.bytes.size());
    CHECK(!validate(extra, false));
    Cube past = MakeCube("env\\ok", level_texture::Format::BC1, 4, 3, 5);
    past.levels = 4;
    CHECK(!validate(past, false));
}

TEST(LevelReflection, RejectsFormats) {
    const level_texture::Format bad[] = {level_texture::Format::BC1_SRGB,
        level_texture::Format::BC3_SRGB, level_texture::Format::BC7, level_texture::Format::RGBA8_SRGB,
        level_texture::Format::R8, level_texture::Format::RG8,
        level_texture::Format::RGBA16F, level_texture::Format::Invalid};
    for (auto fmt : bad) {
        Cube cube{};
        cube.name = "env\\badfmt";
        cube.format = fmt;
        cube.edge = 4;
        cube.levels = 1;
        std::uint64_t perFace = 0;
        if (FaceBytes(fmt, 4, 1, perFace) && perFace > 0 &&
            perFace <= maxCubeBytes / 6u)
            cube.bytes.assign(static_cast<std::size_t>(perFace * 6u), 0xAA);
        else
            cube.bytes.assign(384, 0xAA); // 6 faces x 64 tight RGBA8 bytes
        cube.hash = level_model_surface::hashBytes(cube.bytes.data(), cube.bytes.size());
        CHECK(!validate(cube, false));
    }
}

TEST(LevelReflection, RejectsLayoutAndBytes) {
    // Truncated and extended totals.
    Cube trunc = MakeCube("env\\ok", level_texture::Format::RGBA8, 4, 3, 9);
    trunc.bytes.pop_back();
    CHECK(!validate(trunc, false));
    Cube extra = MakeCube("env\\ok", level_texture::Format::RGBA8, 4, 3, 9);
    extra.bytes.push_back(0);
    CHECK(!validate(extra, false));
    // One face short or one face too many.
    Cube five = MakeCube("env\\ok", level_texture::Format::BC1, 4, 3, 9);
    std::uint64_t perFace = 0;
    CHECK(FaceBytes(level_texture::Format::BC1, 4, 3, perFace));
    five.bytes.assign(static_cast<std::size_t>(perFace * 5u), 9);
    five.hash = level_model_surface::hashBytes(five.bytes.data(), five.bytes.size());
    CHECK(!validate(five, false));
    Cube seven = MakeCube("env\\ok", level_texture::Format::BC1, 4, 3, 9);
    seven.bytes.assign(static_cast<std::size_t>(perFace * 7u), 9);
    seven.hash = level_model_surface::hashBytes(seven.bytes.data(), seven.bytes.size());
    CHECK(!validate(seven, false));
    // Zero hash and mutated hash.
    Cube zh = MakeCube("env\\ok", level_texture::Format::RGBA8, 4, 3, 9);
    zh.hash = 0;
    CHECK(!validate(zh, false));
    Cube mut = MakeCube("env\\ok", level_texture::Format::RGBA8, 4, 3, 9);
    CHECK(validate(mut, false)); // nonzero hash passes without rehash
    mut.bytes[mut.bytes.size() / 2u] ^= 0xFFu; // deep in another face
    CHECK(validate(mut, false)); // still passes: rehash not requested
    CHECK(!validate(mut, true));
}

TEST(LevelReflection, RejectsNames) {
    CHECK(!level_model_surface::validName(""));
    CHECK(!level_model_surface::validName("ENV\\UPPER"));
    CHECK(!level_model_surface::validName("a/B"));
    CHECK(!level_model_surface::validName("a:b"));
    CHECK(!level_model_surface::validName("\\lead"));
    CHECK(!level_model_surface::validName("trail\\"));
    CHECK(!level_model_surface::validName("a\\\\b"));
    CHECK(!level_model_surface::validName("a\\.\\b"));
    CHECK(!level_model_surface::validName("a\\..\\b"));
    CHECK(!level_model_surface::validName("."));
    CHECK(!level_model_surface::validName(".."));
    CHECK(!level_model_surface::validName("bad\ttab"));
    CHECK(!level_model_surface::validName(std::string("emb\0ed", 6)));
    CHECK(!level_model_surface::validName(std::string(256, 'a')));
    Cube bad = MakeCube("ENV\\UPPER", level_texture::Format::RGBA8, 4, 3, 7);
    CHECK(!validate(bad, false));
    Cube slash = MakeCube("a/b", level_texture::Format::RGBA8, 4, 3, 7);
    CHECK(!validate(slash, false));
    Cube dot = MakeCube("a\\..\\b", level_texture::Format::RGBA8, 4, 3, 7);
    CHECK(!validate(dot, false));
}

TEST(LevelReflection, StaleHashRejected) {
    Cube cube = MakeCube("env\\stale", level_texture::Format::BGRA8, 8, 2, 0x2A);
    CHECK(validate(cube, true));
    const std::uint64_t before = cube.hash;
    cube.bytes[0] ^= 0x01u; // first byte of the +X face
    CHECK(!validate(cube, true)); // stale hash no longer matches
    cube.hash = RefFnv1a64(cube.bytes.data(), cube.bytes.size());
    CHECK(cube.hash != before);
    CHECK(validate(cube, true));
}

} // namespace
