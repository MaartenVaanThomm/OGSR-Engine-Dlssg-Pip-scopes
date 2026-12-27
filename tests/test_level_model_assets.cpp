#include "mini_test.h"

#include "../ogsr_engine/Include/level_model_assets.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

// CPU-only tests for the portable deferred animated surface assets in
// level_model_assets.h: FNV-1a64 over raw bytes, strict name validation,
// strict geometry and image validation (formats, tight mip chains, bounds,
// hash recompute), vertex and hash mutations, and hash agreement with
// level_texture::inspect. No D3D/device/game state, no huge allocations.
// Tests by Muse Spark (Meta, T3 Code).

namespace {

using level_model_surface::Geometry;
using level_model_surface::Image;
using level_model_surface::Vertex;
using level_model_surface::hashBytes;
using level_model_surface::maxGeometries;
using level_model_surface::maxGeometryBytes;
using level_model_surface::maxImageBytes;
using level_model_surface::maxImages;
using level_model_surface::maxTextureBytes;
using level_model_surface::maxVertices;
using level_model_surface::validateGeometry;
using level_model_surface::validateImage;
using level_model_surface::validName;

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

// Tight byte total for one mip chain using the header under test.
bool ChainBytes(level_texture::Format fmt, std::uint32_t w, std::uint32_t h, std::uint32_t levels,
    std::uint64_t& total) {
    total = 0;
    std::uint32_t cw = w, ch = h;
    for (std::uint32_t i = 0; i < levels; ++i) {
        std::uint32_t rowBytes = 0, rows = 0;
        if (!level_texture::layout(fmt, cw, ch, rowBytes, rows))
            return false;
        total += static_cast<std::uint64_t>(rowBytes) * rows;
        cw = cw > 1u ? cw >> 1 : 1u;
        ch = ch > 1u ? ch >> 1 : 1u;
    }
    return true;
}

Image MakeImage(const std::string& name, level_texture::Format fmt, std::uint32_t w, std::uint32_t h,
    std::uint32_t levels, std::uint8_t fill) {
    Image img{};
    img.name = name;
    img.format = fmt;
    img.width = w;
    img.height = h;
    img.levels = levels;
    std::uint64_t total = 0;
    if (!ChainBytes(fmt, w, h, levels, total) || total == 0 || total > 1024 * 1024)
        return img;
    img.bytes.assign(static_cast<std::size_t>(total), fill);
    img.hash = hashBytes(img.bytes.data(), img.bytes.size());
    return img;
}

Geometry MakeGeometry(std::size_t count, float uv0 = 0.25f) {
    Geometry g{};
    g.vertices.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        g.vertices[i].uv[0] = uv0;
        g.vertices[i].uv[1] = 0.5f;
        g.vertices[i].tangent[0] = 1.0f;
        g.vertices[i].binormal[2] = 1.0f;
    }
    // Hash over the exact little-endian 32-byte vertex stream, field by
    // field (uv, tangent, binormal): independent of the header's own
    // iteration, same LE byte order.
    std::vector<std::uint8_t> le;
    le.reserve(count * 32);
    auto pushFloatLe = [&le](float f) {
        std::uint32_t bits = 0;
        std::memcpy(&bits, &f, sizeof(bits));
        le.push_back(static_cast<std::uint8_t>(bits & 0xFFu));
        le.push_back(static_cast<std::uint8_t>((bits >> 8) & 0xFFu));
        le.push_back(static_cast<std::uint8_t>((bits >> 16) & 0xFFu));
        le.push_back(static_cast<std::uint8_t>((bits >> 24) & 0xFFu));
    };
    for (const Vertex& v : g.vertices) {
        for (float f : v.uv)
            pushFloatLe(f);
        for (float f : v.tangent)
            pushFloatLe(f);
        for (float f : v.binormal)
            pushFloatLe(f);
    }
    g.hash = RefFnv1a64(le.data(), le.size());
    return g;
}

TEST(ModelAssets, FailedNameIsReportedOnce) {
    level_model_surface::FailedNames failed;
    CHECK(!failed.known("a"));
    CHECK(failed.remember("a"));
    CHECK(failed.known("a"));
    CHECK(!failed.remember("a"));
    CHECK(!failed.known("b"));
    failed = {};
    CHECK(!failed.known("a"));
}

TEST(ModelAssets, Constants) {
    static_assert(maxImages == 2048u);
    static_assert(maxGeometries == 4096u);
    static_assert(maxVertices == 1048576u);
    static_assert(maxImageBytes == (128ULL << 20));
    static_assert(maxTextureBytes == (768ULL << 20));
    static_assert(maxGeometryBytes == (256ULL << 20));
    static_assert(sizeof(Vertex) == 32u);
    static_assert(offsetof(Vertex, uv) == 0u);
    static_assert(offsetof(Vertex, tangent) == 8u);
    static_assert(offsetof(Vertex, binormal) == 20u);
    static_assert(static_cast<std::uint64_t>(maxVertices) * sizeof(Vertex) <= maxGeometryBytes);
}

TEST(ModelAssets, HashBytesKnownAnswers) {
    CHECK_EQ(hashBytes(nullptr, 0), kFnvOffsetBasis);
    CHECK_EQ(hashBytes("", 0), kFnvOffsetBasis);
    const char* abc = "abc";
    CHECK_EQ(hashBytes(abc, 3), 0xe71fa2190541574bULL);
    const char* hello = "hello world";
    CHECK_EQ(hashBytes(hello, 11), 0x779a65e7023cd2e7ULL);
    // Matches the independent reference on binary data.
    const std::uint8_t bin[] = {0x00, 0xFF, 0x80, 0x01, 0x7F};
    CHECK_EQ(hashBytes(bin, sizeof(bin)), RefFnv1a64(bin, sizeof(bin)));
    // Null with nonzero length is invalid, never the empty hash.
    CHECK(hashBytes(nullptr, 4) != kFnvOffsetBasis);
}

TEST(ModelAssets, ValidNameAccepts) {
    CHECK(validName("a"));
    CHECK(validName("level\\wall01"));
    CHECK(validName("textures\\my tex 01"));
    CHECK(validName("a.b_c-d"));
    std::string high("\x80\xFF", 2); // bytes above 127 are opaque
    CHECK(validName("tex\\" + high));
}

TEST(ModelAssets, ValidNameRejects) {
    CHECK(!validName(""));
    CHECK(!validName("UPPER"));
    CHECK(!validName("a/B"));
    CHECK(!validName("a:b"));
    CHECK(!validName("\\lead"));
    CHECK(!validName("trail\\"));
    CHECK(!validName("a\\\\b"));
    CHECK(!validName("a\\.\\b"));
    CHECK(!validName("a\\..\\b"));
    CHECK(!validName("."));
    CHECK(!validName(".."));
    CHECK(!validName("a\\."));
    CHECK(!validName("a\\.."));
    CHECK(!validName("bad\ttab"));
    CHECK(!validName("bad\nline"));
    CHECK(!validName(std::string("emb\0ed", 6)));
    CHECK(!validName(std::string(256, 'a')));
    CHECK(!validName(std::string("ok\\") + std::string(253, 'a'))); // 256 total
}

TEST(ModelAssets, GeometryValid) {
    Geometry g = MakeGeometry(2);
    CHECK(validateGeometry(g, false));
    CHECK(validateGeometry(g, true));
    // Zero tangent/binormal is permitted (mesh-normal fallback).
    Geometry z = MakeGeometry(1);
    z.vertices[0].tangent[0] = z.vertices[0].tangent[1] = z.vertices[0].tangent[2] = 0.0f;
    z.vertices[0].binormal[0] = z.vertices[0].binormal[1] = z.vertices[0].binormal[2] = 0.0f;
    {
        const auto* vp = reinterpret_cast<const std::uint8_t*>(z.vertices.data());
        z.hash = RefFnv1a64(vp, 32); // little-endian host stream
        CHECK(validateGeometry(z, true));
    }
}

TEST(ModelAssets, GeometryRejects) {
    Geometry empty{};
    empty.hash = 1;
    CHECK(!validateGeometry(empty, false));
    Geometry zeroHash = MakeGeometry(1);
    zeroHash.hash = 0;
    CHECK(!validateGeometry(zeroHash, false));
    // Wrong nonzero hash passes without rehash, fails with rehash.
    Geometry wrong = MakeGeometry(1);
    wrong.hash ^= 0xFFu;
    if (wrong.hash == 0)
        wrong.hash = 1;
    CHECK(validateGeometry(wrong, false));
    CHECK(!validateGeometry(wrong, true));
    // Non-finite vertex fails.
    Geometry nan = MakeGeometry(1);
    nan.vertices[0].uv[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!validateGeometry(nan, false));
    Geometry inf = MakeGeometry(1);
    inf.vertices[0].tangent[1] = std::numeric_limits<float>::infinity();
    CHECK(!validateGeometry(inf, false));
}

TEST(ModelAssets, GeometryVertexMutationChangesHash) {
    Geometry g = MakeGeometry(3);
    const std::uint64_t before = g.hash;
    g.vertices[2].binormal[0] = 0.75f;
    CHECK(!validateGeometry(g, true)); // stale hash no longer matches
    const auto* vp = reinterpret_cast<const std::uint8_t*>(g.vertices.data());
    g.hash = RefFnv1a64(vp, 3 * 32);
    CHECK(g.hash != before);
    CHECK(validateGeometry(g, true));
}

TEST(ModelAssets, ImageFormatsSmallMips) {
    const level_texture::Format fmts[] = {level_texture::Format::BC1, level_texture::Format::BC2,
        level_texture::Format::BC3, level_texture::Format::RGBA8, level_texture::Format::BGRA8,
        level_texture::Format::BGRX8};
    for (auto fmt : fmts) {
        Image img = MakeImage("tex\\small01", fmt, 4, 4, 3, 0xAB);
        CHECK(validateImage(img, false));
        CHECK(validateImage(img, true));
        // BC 1x1 single mip is a legal tiny tail.
        Image tiny = MakeImage("tex\\tiny", fmt, 1, 1, 1, 0x11);
        CHECK(validateImage(tiny, true));
        // Non-square partial chain.
        Image rect = MakeImage("tex\\rect", fmt, 8, 4, 2, 0x33);
        CHECK(validateImage(rect, true));
    }
}

TEST(ModelAssets, ImageRejectsFormats) {
    const level_texture::Format bad[] = {level_texture::Format::BC1_SRGB, level_texture::Format::RGBA8_SRGB,
        level_texture::Format::R8, level_texture::Format::Invalid};
    for (auto fmt : bad) {
        Image img = MakeImage("tex\\bad", fmt, 4, 4, 1, 0xAA);
        if (img.bytes.empty())
            img.bytes.assign(64, 0xAA);
        img.hash = hashBytes(img.bytes.data(), img.bytes.size());
        CHECK(!validateImage(img, false));
    }
}

TEST(ModelAssets, ImageRejectsBounds) {
    Image zero{};
    zero.name = "tex\\ok";
    zero.format = level_texture::Format::RGBA8;
    zero.width = 0;
    zero.height = 4;
    zero.levels = 1;
    zero.bytes.assign(64, 1);
    zero.hash = hashBytes(zero.bytes.data(), zero.bytes.size());
    CHECK(!validateImage(zero, false));
    Image huge = zero;
    huge.width = 16385;
    CHECK(!validateImage(huge, false));
    Image h64k = zero;
    h64k.width = 16384;
    h64k.height = 16384;
    h64k.bytes.clear();
    h64k.hash = 1; // 1 GiB tight, no allocation: must fail on bounds
    CHECK(!validateImage(h64k, false));
    Image noLevels = MakeImage("tex\\ok", level_texture::Format::RGBA8, 4, 4, 1, 1);
    noLevels.levels = 0;
    CHECK(!validateImage(noLevels, false));
    Image manyLevels = MakeImage("tex\\ok", level_texture::Format::RGBA8, 4, 4, 3, 1);
    manyLevels.levels = 16;
    CHECK(!validateImage(manyLevels, false));
    // Extra levels past 1x1: 1x1 with 2 levels.
    Image extra{};
    extra.name = "tex\\ok";
    extra.format = level_texture::Format::RGBA8;
    extra.width = extra.height = 1;
    extra.levels = 2;
    extra.bytes.assign(8, 2);
    extra.hash = hashBytes(extra.bytes.data(), extra.bytes.size());
    CHECK(!validateImage(extra, false));
    // 4x4 full chain is 3 levels; claiming 4 is past 1x1.
    Image past = MakeImage("tex\\ok", level_texture::Format::BC1, 4, 4, 3, 5);
    past.levels = 4;
    CHECK(!validateImage(past, false));
}

TEST(ModelAssets, ImageRejectsNameLayoutHash) {
    Image bad = MakeImage("TEX\\UPPER", level_texture::Format::RGBA8, 4, 4, 1, 7);
    CHECK(!validateImage(bad, false));
    Image slash = MakeImage("a/b", level_texture::Format::RGBA8, 4, 4, 1, 7);
    CHECK(!validateImage(slash, false));
    Image dot = MakeImage("a\\..\\b", level_texture::Format::RGBA8, 4, 4, 1, 7);
    CHECK(!validateImage(dot, false));
    // Truncated bytes.
    Image trunc = MakeImage("tex\\ok", level_texture::Format::RGBA8, 4, 4, 1, 9);
    trunc.bytes.pop_back();
    CHECK(!validateImage(trunc, false));
    // Zero hash and mutated hash.
    Image zh = MakeImage("tex\\ok", level_texture::Format::RGBA8, 4, 4, 1, 9);
    zh.hash = 0;
    CHECK(!validateImage(zh, false));
    Image mut = MakeImage("tex\\ok", level_texture::Format::RGBA8, 4, 4, 1, 9);
    CHECK(validateImage(mut, false)); // nonzero hash passes without rehash
    mut.bytes[0] ^= 0xFFu;
    CHECK(validateImage(mut, false)); // still passes: rehash not requested
    CHECK(!validateImage(mut, true));
}

TEST(ModelAssets, HashMatchesLevelTextureInspect) {
    // Same tight bytes through level_texture::inspect must hash identically,
    // and inspect keeps working (legacy hash independence).
    Image img = MakeImage("tex\\agree", level_texture::Format::BC1, 8, 8, 3, 0x5A);
    CHECK(validateImage(img, true));
    level_texture::Image legacy{};
    legacy.width = img.width;
    legacy.height = img.height;
    legacy.format = img.format;
    std::size_t off = 0;
    std::uint32_t w = img.width, h = img.height;
    for (std::uint32_t i = 0; i < img.levels; ++i) {
        std::uint32_t rowBytes = 0, rows = 0;
        CHECK(level_texture::layout(img.format, w, h, rowBytes, rows));
        level_texture::Mip m{};
        m.width = w;
        m.height = h;
        m.data = img.bytes.data() + off;
        m.rowPitch = rowBytes;
        m.slicePitch = static_cast<std::size_t>(rowBytes) * rows;
        legacy.mips.push_back(m);
        off += static_cast<std::size_t>(rowBytes) * rows;
        w = w > 1u ? w >> 1 : 1u;
        h = h > 1u ? h >> 1 : 1u;
    }
    std::uint64_t bytes = 0, hash = 0;
    CHECK(level_texture::inspect(legacy, bytes, hash));
    CHECK_EQ(bytes, img.bytes.size());
    CHECK_EQ(hash, img.hash);
    // Legacy layout spot checks are unaffected by this header.
    std::uint32_t rb = 0, rs = 0;
    CHECK(level_texture::layout(level_texture::Format::BC1, 4, 4, rb, rs));
    CHECK_EQ(rb, 8u);
    CHECK_EQ(rs, 1u);
}

} // namespace
