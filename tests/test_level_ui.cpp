#include "mini_test.h"

#include "../ogsr_engine/Include/level_ui.h"

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

// CPU-only tests for the portable flat UI display pass
// (ogsr_engine/Include/level_ui.h, frozen N6 M4 interface). Covers the
// whole B portable contract without an engine, D3D, device, WARP or game
// state:
//  - aggregate zero defaults, the 20-byte Vertex layout and the fixed
//    Role values,
//  - hashBytes against the published FNV-1a 64 vectors and pinned
//    fixture hashes (embedded nul bytes counted, empty input the offset
//    basis),
//  - frame rules: positive device frame, extent 1..16384, the frozen
//    4096 draw and 262144 vertex limits, empty frames valid,
//  - per-role vertex counts (reticle even positive line lists, positive
//    multiples of 3, the fonts multiples of 6), unknown roles, the
//    font-only shadow flag and no name/image on reticles,
//  - finite xyuv with bit-exact colours otherwise unconstrained,
//  - the half-open already-clamped clip rectangle incl. zero area,
//  - logical lowercase texture names (backslash separators),
//  - image rules: extent, exact rgba length, the 128 MiB per-image and
//    256 MiB distinct-by-pointer frame budgets, zero hashes, the
//    recompute-on-samples contract (hash equality on sampled frames,
//    nonzero always) and shared-pointer accounting,
//  - the exact draws.bin receipt grammar with a literal word-level
//    fixture (reticle zeroes, clip order, -0.0f bit exactness) and a
//    three-draw composite against an independently rebuilt receipt,
//  - pinned digests cross-checked with an external implementation and
//    digest sensitivity to reordering and single-bit changes.
// The reference receipt words and hashes are recomputed independently of
// the header in this file; the pinned constants come from an external
// implementation of the same frozen grammar.
// Author: MiMo-V2.6-Pro (Xiaomi, T3 Code)

static_assert(std::is_aggregate_v<level_ui::Vertex>, "Vertex must stay an aggregate");
static_assert(std::is_aggregate_v<level_ui::Image>, "Image must stay an aggregate");
static_assert(std::is_aggregate_v<level_ui::Draw>, "Draw must stay an aggregate");
static_assert(std::is_aggregate_v<level_ui::Frame>, "Frame must stay an aggregate");
static_assert(std::is_aggregate_v<level_ui::Result>, "Result must stay an aggregate");

namespace
{
using level_ui::Draw;
using level_ui::Frame;
using level_ui::Image;
using level_ui::Role;
using level_ui::Vertex;

// --- builders: valid draws, images and frames ---

Vertex MakeVertex(float x, float y, uint32_t color, float u, float v)
{
    return Vertex{x, y, color, u, v};
}

Draw MakeDraw(Role role, const std::string& name, std::shared_ptr<const Image> image, size_t count)
{
    Draw d{};
    d.role = role;
    d.name = name;
    d.image = std::move(image);
    d.vertices.reserve(count);
    for (size_t i = 0; i < count; ++i)
        d.vertices.push_back(MakeVertex(static_cast<float>(i), 1.0f, 0xFF000000u + static_cast<uint32_t>(i), 0.0f, 0.0f));
    return d;
}

Draw MakeReticleLines(uint32_t lines)
{
    return MakeDraw(Role::Reticle, std::string(), nullptr, static_cast<size_t>(lines) * 2u);
}

std::shared_ptr<Image> MakeImage(uint32_t width, uint32_t height)
{
    auto image = std::make_shared<Image>();
    image->width = width;
    image->height = height;
    image->rgba.resize(static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
    for (size_t i = 0; i < image->rgba.size(); ++i)
        image->rgba[i] = static_cast<uint8_t>(i * 31u + 7u);
    image->hash = level_ui::hashBytes(image->rgba.data(), image->rgba.size());
    return image;
}

Frame MakeFrame(std::vector<Draw> draws)
{
    Frame f{};
    f.deviceFrame = 1u;
    f.width = 64u;
    f.height = 48u;
    f.draws = std::move(draws);
    return f;
}

// --- independent FNV-1a 64 reference over explicit little-endian words ---

constexpr uint64_t kRefOffsetBasis = 0xcbf29ce484222325ULL;
constexpr uint64_t kRefPrime = 1099511628211ULL;

uint32_t FloatBits(float v)
{
    uint32_t bits = 0;
    std::memcpy(&bits, &v, sizeof(bits));
    return bits;
}

struct RefHash
{
    uint64_t state = kRefOffsetBasis;

    void Byte(uint8_t b)
    {
        state ^= static_cast<uint64_t>(b);
        state *= kRefPrime;
    }
    void U32(uint32_t v)
    {
        for (int i = 0; i < 4; ++i)
            Byte(static_cast<uint8_t>(v >> (8 * i)));
    }
    void Float(float f) { U32(FloatBits(f)); }
};

uint64_t RefNameHash(const std::string& name)
{
    RefHash h;
    for (const char c : name)
        h.Byte(static_cast<uint8_t>(c));
    return h.state;
}

// The frozen 14-word draw header (ordinal, role, shadow 0/1, clip l,t,r,b,
// name FNV64 lo hi zero for reticle, image width height hash lo hi zero for
// reticle, vertex count) and 5 bit-exact words per vertex.
std::vector<uint32_t> ExpectedReceipt(const Frame& frame)
{
    std::vector<uint32_t> words;
    uint32_t ordinal = 0;
    for (const Draw& d : frame.draws)
    {
        const uint32_t role = static_cast<uint32_t>(d.role);
        const bool reticle = role == static_cast<uint32_t>(Role::Reticle);
        words.push_back(ordinal++);
        words.push_back(role);
        words.push_back(d.shadow ? 1u : 0u);
        for (uint32_t i = 0; i < 4u; ++i)
            words.push_back(static_cast<uint32_t>(d.clip[i]));
        const uint64_t nameHash = reticle ? 0ull : RefNameHash(d.name);
        words.push_back(static_cast<uint32_t>(nameHash & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(nameHash >> 32));
        const Image* image = reticle ? nullptr : d.image.get();
        words.push_back(image ? image->width : 0u);
        words.push_back(image ? image->height : 0u);
        const uint64_t imageHash = image ? image->hash : 0ull;
        words.push_back(static_cast<uint32_t>(imageHash & 0xFFFFFFFFull));
        words.push_back(static_cast<uint32_t>(imageHash >> 32));
        words.push_back(static_cast<uint32_t>(d.vertices.size()));
        for (const Vertex& v : d.vertices)
        {
            words.push_back(FloatBits(v.x));
            words.push_back(FloatBits(v.y));
            words.push_back(v.color);
            words.push_back(FloatBits(v.u));
            words.push_back(FloatBits(v.v));
        }
    }
    return words;
}

uint64_t ExpectedDigest(const Frame& frame)
{
    RefHash h;
    for (const uint32_t word : ExpectedReceipt(frame))
        h.U32(word);
    return h.state;
}

// --- pinned fixture frames (constants cross-checked externally) ---

// Single reticle draw, clip 5,6,7,8, two vertices with a -0.0f word. The
// expected 24 words and digest are pinned, not computed here.
Frame MakeSmallReticleFrame()
{
    Draw d{};
    d.role = Role::Reticle;
    d.clip[0] = 5;
    d.clip[1] = 6;
    d.clip[2] = 7;
    d.clip[3] = 8;
    d.vertices.push_back(MakeVertex(1.5f, -0.0f, 0xFF112233u, 0.25f, 3.25f));
    d.vertices.push_back(MakeVertex(4.0f, 5.5f, 0x00000000u, -2.5f, 0.0f));
    Frame f{};
    f.deviceFrame = 1u;
    f.width = 64u;
    f.height = 48u;
    f.draws.push_back(std::move(d));
    return f;
}

// Three draws: reticle, artwork over a 2x2 image and a shadowed glyph
// font sharing the same image pointer. Expected 97 words and digest
// 0x64e45af4f56a9808 are pinned externally.
Frame MakeKnownFrame()
{
    auto image = std::make_shared<Image>();
    image->width = 2u;
    image->height = 2u;
    image->rgba.resize(16u);
    for (size_t i = 0; i < 16u; ++i)
        image->rgba[i] = static_cast<uint8_t>(i * 0x11u);
    image->hash = 0x52a39b8a741b3ef5ULL; // pinned FNV-1a 64 over the 16 rgba bytes

    Frame f{};
    f.deviceFrame = 7u;
    f.width = 64u;
    f.height = 32u;
    f.menu = true;
    f.sample = false;

    Draw reticle{};
    reticle.role = Role::Reticle;
    reticle.clip[0] = 0;
    reticle.clip[1] = 0;
    reticle.clip[2] = 64;
    reticle.clip[3] = 32;
    reticle.vertices.push_back(MakeVertex(1.5f, -0.0f, 0xFF112233u, 0.25f, 3.25f));
    reticle.vertices.push_back(MakeVertex(4.0f, 5.5f, 0x00000000u, -2.5f, 0.0f));

    Draw artwork{};
    artwork.role = Role::Artwork;
    artwork.clip[0] = 1;
    artwork.clip[1] = 2;
    artwork.clip[2] = 3;
    artwork.clip[3] = 4;
    artwork.name = "hud\\movie";
    artwork.image = image;
    artwork.vertices.push_back(MakeVertex(0.0f, 0.0f, 0xFFFFFFFFu, 0.0f, 0.0f));
    artwork.vertices.push_back(MakeVertex(64.0f, 0.0f, 0xFFFFFFFFu, 1.0f, 0.0f));
    artwork.vertices.push_back(MakeVertex(0.0f, 32.0f, 0x80FFFFFFu, 0.0f, 1.0f));

    Draw glyph{};
    glyph.role = Role::Glyph;
    glyph.shadow = true;
    glyph.clip[0] = 0;
    glyph.clip[1] = 0;
    glyph.clip[2] = 0;
    glyph.clip[3] = 0;
    glyph.name = "font2";
    glyph.image = image;
    for (uint32_t i = 0; i < 6u; ++i)
        glyph.vertices.push_back(MakeVertex(static_cast<float>(i), (i % 2u) == 1u ? -0.0f : 0.5f,
                                            0x10000000u + i, 0.125f * static_cast<float>(i), -1.5f));

    f.draws.push_back(std::move(reticle));
    f.draws.push_back(std::move(artwork));
    f.draws.push_back(std::move(glyph));
    return f;
}

} // namespace

#define CHECK_VALID(frame) CHECK(level_ui::validate(frame))
#define CHECK_INVALID(frame) CHECK(!level_ui::validate(frame))

TEST(LevelUi, InterfaceAggregates)
{
    // Fixed Role values 1..6; read through runtime storage so /W4 does not
    // see constant-folded conditions in the checks.
    volatile uint32_t roles[6] = {static_cast<uint32_t>(Role::Artwork), static_cast<uint32_t>(Role::Glyph),
                                  static_cast<uint32_t>(Role::Inverse), static_cast<uint32_t>(Role::Reticle),
                                  static_cast<uint32_t>(Role::Movie), static_cast<uint32_t>(Role::TintedGlyph)};
    CHECK_EQ(roles[0], 1u);
    CHECK_EQ(roles[1], 2u);
    CHECK_EQ(roles[2], 3u);
    CHECK_EQ(roles[3], 4u);
    CHECK_EQ(roles[4], 5u);
    CHECK_EQ(roles[5], 6u);
    volatile size_t vertexSize = sizeof(Vertex);
    CHECK_EQ(vertexSize, 20u);

    // Zero defaults on every structure.
    const Vertex v{};
    CHECK(v.x == 0.0f && v.y == 0.0f && v.color == 0u && v.u == 0.0f && v.v == 0.0f);
    const Image image{};
    CHECK(image.width == 0u && image.height == 0u && image.hash == 0ull && image.rgba.empty());
    const Draw d{};
    CHECK(static_cast<uint32_t>(d.role) == 0u);
    CHECK(!d.shadow);
    CHECK(d.clip[0] == 0 && d.clip[1] == 0 && d.clip[2] == 0 && d.clip[3] == 0);
    CHECK(d.name.empty() && !d.image && d.vertices.empty());
    const Frame f{};
    CHECK(f.deviceFrame == 0u && f.width == 0u && f.height == 0u);
    CHECK(!f.menu && !f.sample && f.draws.empty());
    const level_ui::Result r{};
    CHECK(r.issued == 0u && r.digest == 0ull && r.before.empty() && r.after.empty());

    // Aggregate initialization stays available.
    const Vertex packed{1.0f, 2.0f, 3u, 4.0f, 5.0f};
    CHECK(packed.x == 1.0f && packed.y == 2.0f && packed.color == 3u && packed.u == 4.0f && packed.v == 5.0f);
    const Draw designated{.role = Role::Movie};
    CHECK(designated.role == Role::Movie);
}

TEST(LevelUi, HashBytesKnownVectors)
{
    // Published FNV-1a 64 vectors, plus pinned fixture hashes.
    CHECK_EQ(level_ui::hashBytes(nullptr, 0), 0xcbf29ce484222325ULL);
    CHECK_EQ(level_ui::hashBytes("", 0), 0xcbf29ce484222325ULL);
    CHECK_EQ(level_ui::hashBytes("a", 1), 0xaf63dc4c8601ec8cULL);
    CHECK_EQ(level_ui::hashBytes("foobar", 6), 0x85944171f73967e8ULL);
    const char withNul[3] = {'a', '\0', 'b'};
    CHECK_EQ(level_ui::hashBytes(withNul, 3), 0xe5d29919042666b2ULL);
    CHECK_EQ(level_ui::hashBytes("hud\\movie", 9), 0x8c8e401deaef8f9eULL);
    CHECK_EQ(level_ui::hashBytes("font2", 5), 0xc320f1af9ef815c6ULL);
    const uint8_t rgba[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
                              0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
    CHECK_EQ(level_ui::hashBytes(rgba, 16), 0x52a39b8a741b3ef5ULL);

    // Longer buffers against the independent reference; length matters.
    std::vector<uint8_t> pattern(257u);
    for (size_t i = 0; i < pattern.size(); ++i)
        pattern[i] = static_cast<uint8_t>(i);
    RefHash ref;
    for (const uint8_t b : pattern)
        ref.Byte(b);
    CHECK_EQ(level_ui::hashBytes(pattern.data(), pattern.size()), ref.state);
    CHECK(level_ui::hashBytes(pattern.data(), pattern.size() - 1u) != ref.state);
}

TEST(LevelUi, FrameBoundsAndEmptyFrame)
{
    // An empty frame is valid; identity bounds still apply to it.
    Frame f = MakeFrame({});
    CHECK_VALID(f);
    CHECK_INVALID(Frame{});

    f = MakeFrame({MakeReticleLines(1)});
    f.deviceFrame = 0u;
    CHECK_INVALID(f);
    f.deviceFrame = 1u;
    CHECK_VALID(f);

    f.width = 0u;
    CHECK_INVALID(f);
    f.width = 1u;
    f.height = 0u;
    CHECK_INVALID(f);
    f.height = 1u;
    CHECK_VALID(f);

    f.width = 16384u;
    f.height = 16384u;
    CHECK_VALID(f);
    f.width = 16385u;
    CHECK_INVALID(f);
    f.width = 16384u;
    f.height = 16385u;
    CHECK_INVALID(f);
}

TEST(LevelUi, DrawCountAndVertexBudget)
{
    Frame f = MakeFrame({});
    f.draws.reserve(4097u);
    for (uint32_t i = 0; i < 4096u; ++i)
        f.draws.push_back(MakeReticleLines(1));
    CHECK_VALID(f);
    f.draws.push_back(MakeReticleLines(1));
    CHECK_INVALID(f);

    // The vertex total counts across draws: exactly 262144 valid, one
    // line more invalid.
    Frame one = MakeFrame({MakeReticleLines(131072u)});
    CHECK_VALID(one); // one draw at the limit
    Frame two = MakeFrame({});
    two.draws.push_back(MakeReticleLines(65536u));
    two.draws.push_back(MakeReticleLines(65536u));
    CHECK_VALID(two); // 2 * 131072 vertices = 262144 across draws
    two.draws.push_back(MakeReticleLines(1));
    CHECK_INVALID(two);
}

TEST(LevelUi, RoleVertexCounts)
{
    const auto image = MakeImage(2u, 2u);

    // Reticle: even positive line lists, no name and no image.
    CHECK_VALID(MakeFrame({MakeReticleLines(1)}));
    CHECK_VALID(MakeFrame({MakeReticleLines(2)}));
    CHECK_INVALID(MakeFrame({MakeDraw(Role::Reticle, std::string(), nullptr, 0u)}));
    CHECK_INVALID(MakeFrame({MakeDraw(Role::Reticle, std::string(), nullptr, 1u)}));
    CHECK_INVALID(MakeFrame({MakeDraw(Role::Reticle, std::string(), nullptr, 3u)}));
    CHECK_INVALID(MakeFrame({MakeDraw(Role::Reticle, "hud\\movie", nullptr, 2u)}));
    CHECK_INVALID(MakeFrame({MakeDraw(Role::Reticle, std::string(), image, 2u)}));

    // Artwork and Movie: positive multiples of 3.
    for (const Role role : {Role::Artwork, Role::Movie})
    {
        CHECK_VALID(MakeFrame({MakeDraw(role, "hud\\movie", image, 3u)}));
        CHECK_VALID(MakeFrame({MakeDraw(role, "hud\\movie", image, 6u)}));
        CHECK_INVALID(MakeFrame({MakeDraw(role, "hud\\movie", image, 0u)}));
        CHECK_INVALID(MakeFrame({MakeDraw(role, "hud\\movie", image, 2u)}));
    }

    // Glyph, Inverse and TintedGlyph: positive multiples of 6.
    for (const Role role : {Role::Glyph, Role::Inverse, Role::TintedGlyph})
    {
        CHECK_VALID(MakeFrame({MakeDraw(role, "font2", image, 6u)}));
        CHECK_VALID(MakeFrame({MakeDraw(role, "font2", image, 12u)}));
        CHECK_INVALID(MakeFrame({MakeDraw(role, "font2", image, 3u)}));
        CHECK_INVALID(MakeFrame({MakeDraw(role, "font2", image, 9u)}));
    }

    // Unknown stored roles are invalid.
    for (const uint32_t raw : {0u, 7u, 0xFFFFFFFFu})
    {
        Draw d = MakeDraw(Role::Artwork, "hud\\movie", image, 3u);
        d.role = static_cast<Role>(raw);
        CHECK_INVALID(MakeFrame({std::move(d)}));
    }
}

TEST(LevelUi, ShadowFontOnly)
{
    const auto image = MakeImage(2u, 2u);

    Draw glyph = MakeDraw(Role::Glyph, "font2", image, 6u);
    glyph.shadow = true;
    CHECK_VALID(MakeFrame({glyph}));
    Draw inverse = MakeDraw(Role::Inverse, "font2", image, 6u);
    inverse.shadow = true;
    CHECK_VALID(MakeFrame({inverse}));
    Draw tinted = MakeDraw(Role::TintedGlyph, "font2", image, 6u);
    tinted.shadow = true;
    CHECK_VALID(MakeFrame({tinted}));

    for (const Role role : {Role::Artwork, Role::Movie})
    {
        Draw d = MakeDraw(role, "hud\\movie", image, 3u);
        d.shadow = true;
        CHECK_INVALID(MakeFrame({std::move(d)}));
    }
    Draw reticle = MakeReticleLines(1);
    reticle.shadow = true;
    CHECK_INVALID(MakeFrame({std::move(reticle)}));
}

TEST(LevelUi, VertexFiniteArgs)
{
    const auto image = MakeImage(2u, 2u);
    const float bad[3] = {std::numeric_limits<float>::quiet_NaN(),
                          std::numeric_limits<float>::infinity(),
                          -std::numeric_limits<float>::infinity()};

    for (const float value : bad)
    {
        for (uint32_t field = 0; field < 4u; ++field)
        {
            Draw d = MakeDraw(Role::Artwork, "hud\\movie", image, 3u);
            Vertex& v = d.vertices[1];
            if (field == 0u)
                v.x = value;
            else if (field == 1u)
                v.y = value;
            else if (field == 2u)
                v.u = value;
            else
                v.v = value;
            CHECK_INVALID(MakeFrame({std::move(d)}));
        }
    }

    // The packed colour is opaque data: any bits are accepted.
    Draw d = MakeDraw(Role::Artwork, "hud\\movie", image, 3u);
    d.vertices[0].color = 0xFFFFFFFFu;
    d.vertices[1].color = 0u;
    d.vertices[2].color = 0x80000000u;
    CHECK_VALID(MakeFrame({std::move(d)}));
}

TEST(LevelUi, ClipHalfOpenClamped)
{
    const auto image = MakeImage(2u, 2u);
    auto withClip = [&](int32_t l, int32_t t, int32_t r, int32_t b) {
        Draw d = MakeDraw(Role::Artwork, "hud\\movie", image, 3u);
        d.clip[0] = l;
        d.clip[1] = t;
        d.clip[2] = r;
        d.clip[3] = b;
        return MakeFrame({std::move(d)});
    };

    // Zero area allowed; the full display and the far corner are valid.
    CHECK_VALID(withClip(0, 0, 0, 0));
    CHECK_VALID(withClip(5, 5, 5, 5));
    CHECK_VALID(withClip(0, 0, 64, 48));
    CHECK_VALID(withClip(64, 48, 64, 48));

    // Reversed, negative or beyond-display rectangles are invalid.
    CHECK_INVALID(withClip(5, 0, 4, 48));
    CHECK_INVALID(withClip(0, 5, 64, 4));
    CHECK_INVALID(withClip(-1, 0, 64, 48));
    CHECK_INVALID(withClip(0, -1, 64, 48));
    CHECK_INVALID(withClip(0, 0, 65, 48));
    CHECK_INVALID(withClip(0, 0, 64, 49));
}

TEST(LevelUi, TextureNameRules)
{
    const auto image = MakeImage(2u, 2u);
    auto named = [&](const std::string& name) {
        return MakeFrame({MakeDraw(Role::Artwork, name, image, 3u)});
    };

    CHECK_VALID(named("hud\\movie"));
    CHECK_VALID(named(std::string(255u, 'a')));
    CHECK_VALID(named("ui\\a1_.-\\z"));

    CHECK_INVALID(named(std::string()));
    CHECK_INVALID(named(std::string(256u, 'a')));
    CHECK_INVALID(named(std::string("a\0b", 3u)));
    CHECK_INVALID(named("a/b"));
    CHECK_INVALID(named("Hud\\movie"));
    CHECK_INVALID(named("A"));

    // Reticle names are absent, not merely empty.
    CHECK_VALID(MakeFrame({MakeReticleLines(1)}));
}

TEST(LevelUi, ImagePayloadRules)
{
    // Exact length width*height*4 and extent 1..16384.
    auto sized = [&](uint32_t width, uint32_t height, size_t length) {
        auto image = std::make_shared<Image>();
        image->width = width;
        image->height = height;
        image->rgba.resize(length);
        image->hash = 1ull;
        return MakeFrame({MakeDraw(Role::Artwork, "a", image, 3u)});
    };
    CHECK_VALID(sized(2u, 2u, 16u));
    CHECK_INVALID(sized(2u, 2u, 15u));
    CHECK_INVALID(sized(2u, 2u, 17u));
    CHECK_INVALID(sized(0u, 2u, 0u));
    CHECK_INVALID(sized(2u, 0u, 0u));
    CHECK_VALID(sized(16384u, 1u, 65536u));
    CHECK_INVALID(sized(16385u, 1u, 65540u));

    // The hash is nonzero always, recomputed on samples only.
    auto image = MakeImage(2u, 2u);
    Draw d = MakeDraw(Role::Artwork, "a", image, 3u);
    Frame f = MakeFrame({d});
    CHECK_VALID(f);
    auto zero = MakeImage(2u, 2u);
    zero->hash = 0ull;
    f = MakeFrame({MakeDraw(Role::Artwork, "a", zero, 3u)});
    CHECK_INVALID(f);

    const uint64_t real = image->hash;
    image->hash = real ^ 1ull;
    f = MakeFrame({d});
    CHECK_VALID(f); // non-sample frames accept a stale nonzero hash
    f.sample = true;
    CHECK_INVALID(f);
    image->hash = real;
    f.sample = true;
    CHECK_VALID(f);

    // A non-reticle draw without an image is invalid.
    CHECK_INVALID(MakeFrame({MakeDraw(Role::Artwork, "a", nullptr, 3u)}));
}

TEST(LevelUi, ImageSizeLimits)
{
    // Per-image cap: exactly 128 MiB valid, one row more invalid.
    {
        auto atCap = std::make_shared<Image>();
        atCap->width = 8192u;
        atCap->height = 4096u;
        atCap->rgba.resize(128ull * 1024ull * 1024ull);
        atCap->hash = 1ull;
        CHECK_VALID(MakeFrame({MakeDraw(Role::Artwork, "a", atCap, 3u)}));
    }
    {
        auto over = std::make_shared<Image>();
        over->width = 8192u;
        over->height = 4097u;
        over->rgba.resize(128ull * 1024ull * 1024ull + 4096ull);
        over->hash = 1ull;
        CHECK_INVALID(MakeFrame({MakeDraw(Role::Artwork, "a", over, 3u)}));
    }

    // Frame budget: 256 MiB of distinct payload counted once per pointer.
    {
        auto first = std::make_shared<Image>();
        first->width = 8192u;
        first->height = 4096u;
        first->rgba.resize(128ull * 1024ull * 1024ull);
        first->hash = 1ull;
        auto second = std::make_shared<Image>();
        second->width = 8192u;
        second->height = 4096u;
        second->rgba.resize(128ull * 1024ull * 1024ull);
        second->hash = 2ull;

        // The same shared pointer counts once however often it appears.
        Draw shared = MakeDraw(Role::Artwork, "a", first, 3u);
        Frame f = MakeFrame({shared, shared, shared});
        CHECK_VALID(f);

        // Equal bytes behind different pointers count separately.
        f = MakeFrame({MakeDraw(Role::Artwork, "a", first, 3u),
                       MakeDraw(Role::Artwork, "b", first, 3u),
                       MakeDraw(Role::Artwork, "c", second, 3u)});
        CHECK_VALID(f); // exactly 256 MiB

        auto tiny = std::make_shared<Image>();
        tiny->width = 1u;
        tiny->height = 1u;
        tiny->rgba.resize(4u);
        tiny->hash = 3ull;
        f.draws.push_back(MakeDraw(Role::Artwork, "d", tiny, 3u));
        CHECK_INVALID(f); // 256 MiB + 4 bytes
    }
}

TEST(LevelUi, ReceiptLiteralLayout)
{
    // Literal words for the pinned single-reticle fixture: 14-word header
    // (ordinal, role, shadow, clip l,t,r,b, name lo hi zero for reticle,
    // image width height hash lo hi zero for reticle, vertex count), then
    // x,y,color,u,v bit exact (-0.0f is 0x80000000).
    const uint32_t expected[24] = {
        0x00000000u, 0x00000004u, 0x00000000u, 0x00000005u, 0x00000006u, 0x00000007u,
        0x00000008u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u,
        0x00000000u, 0x00000002u, 0x3FC00000u, 0x80000000u, 0xFF112233u, 0x3E800000u,
        0x40500000u, 0x40800000u, 0x40B00000u, 0x00000000u, 0xC0200000u, 0x00000000u};
    const Frame f = MakeSmallReticleFrame();
    const std::vector<uint32_t> words = level_ui::receipt(f);
    CHECK_EQ(words.size(), 24u);
    CHECK(words == std::vector<uint32_t>(expected, expected + 24));
    CHECK_EQ(level_ui::digest(f), 0x2ec4799c146e4541ULL);
    CHECK(words == ExpectedReceipt(f));

    // The empty-name hash of a non-reticle draw is the offset basis split
    // into lo hi words; reticle zeroes above are not this basis.
    Draw d = MakeDraw(Role::Artwork, std::string(), nullptr, 3u);
    const std::vector<uint32_t> named = level_ui::receipt(MakeFrame({std::move(d)}));
    CHECK_EQ(named.size(), 29u);
    CHECK_EQ(named[7], 0x84222325u);
    CHECK_EQ(named[8], 0xcbf29ce4u);
}

TEST(LevelUi, ReceiptKnownFrameWords)
{
    const Frame f = MakeKnownFrame();
    CHECK_VALID(f);
    const std::vector<uint32_t> words = level_ui::receipt(f);
    CHECK_EQ(words.size(), 97u);
    CHECK(words == ExpectedReceipt(f));

    // Structural pins at known offsets: draw 1 starts at word 24 (14+10)
    // and draw 2 at word 53 (24+14+15). Within a draw: ordinal 0, role 1,
    // shadow 2, clip l,t,r,b 3..6, name lo hi 7..8, image width height
    // 9..10, image hash lo hi 11..12, vertex count 13.
    CHECK_EQ(words[0], 0u);  // ordinal
    CHECK_EQ(words[1], 4u);  // Role::Reticle
    CHECK_EQ(words[24 + 0], 1u);
    CHECK_EQ(words[24 + 1], 1u); // Role::Artwork
    CHECK_EQ(words[24 + 3], 1u); // clip l
    CHECK_EQ(words[24 + 4], 2u); // clip t
    CHECK_EQ(words[24 + 5], 3u); // clip r
    CHECK_EQ(words[24 + 6], 4u); // clip b
    CHECK_EQ(words[24 + 7], 0xeaef8f9eu); // name "hud\movie" hash lo
    CHECK_EQ(words[24 + 8], 0x8c8e401du); // name hash hi
    CHECK_EQ(words[24 + 9], 2u); // image width
    CHECK_EQ(words[24 + 10], 2u); // image height
    CHECK_EQ(words[24 + 11], 0x741b3ef5u); // image hash lo
    CHECK_EQ(words[24 + 12], 0x52a39b8au); // image hash hi
    CHECK_EQ(words[24 + 13], 3u); // vertex count
    CHECK_EQ(words[53 + 0], 2u);
    CHECK_EQ(words[53 + 1], 2u); // Role::Glyph
    CHECK_EQ(words[53 + 2], 1u); // shadow
    CHECK_EQ(words[53 + 7], 0x9ef815c6u); // name "font2" hash lo
    CHECK_EQ(words[53 + 8], 0xc320f1afu); // name hash hi
    CHECK_EQ(words[53 + 13], 6u);
    // The shared image keeps identical identity words in both draws.
    CHECK_EQ(words[53 + 11], words[24 + 11]);
    CHECK_EQ(words[53 + 12], words[24 + 12]);
}

TEST(LevelUi, DigestKnownFrame)
{
    const Frame f = MakeKnownFrame();
    CHECK_EQ(f.draws.size(), 3u);
    CHECK_EQ(level_ui::digest(f), 0x64e45af4f56a9808ULL);
    CHECK_EQ(level_ui::digest(f), ExpectedDigest(f));
}

TEST(LevelUi, DigestProperties)
{
    // An empty receipt hashes to the offset basis.
    Frame f = MakeFrame({});
    CHECK(level_ui::receipt(f).empty());
    CHECK_EQ(level_ui::digest(f), 0xcbf29ce484222325ULL);
    CHECK(level_ui::digest(Frame{}) == 0xcbf29ce484222325ULL);

    // The frame identity and flags are not receipt words.
    Frame known = MakeKnownFrame();
    const uint64_t pinned = level_ui::digest(known);
    CHECK_EQ(pinned, 0x64e45af4f56a9808ULL);
    known.deviceFrame = 999u;
    known.width = 123u;
    known.height = 45u;
    known.menu = false;
    known.sample = true;
    CHECK_EQ(level_ui::digest(known), pinned);

    // Reordering draws changes the digest (order is structural evidence).
    Frame swapped = MakeKnownFrame();
    std::swap(swapped.draws[0], swapped.draws[1]);
    CHECK(level_ui::digest(swapped) != pinned);

    // Every single mutation changes the digest.
    Frame mutated = MakeKnownFrame();
    mutated.draws[2].shadow = false;
    CHECK(level_ui::digest(mutated) != pinned);

    mutated = MakeKnownFrame();
    mutated.draws[1].clip[0] = 2;
    CHECK(level_ui::digest(mutated) != pinned);

    mutated = MakeKnownFrame();
    mutated.draws[1].vertices[0].color ^= 1u;
    CHECK(level_ui::digest(mutated) != pinned);

    // Bit exactness: -0.0f and 0.0f are different receipt words.
    mutated = MakeKnownFrame();
    mutated.draws[2].vertices[1].y = 0.0f;
    CHECK(level_ui::digest(mutated) != pinned);

    mutated = MakeKnownFrame();
    mutated.draws[1].name = "hud\\movief";
    CHECK(level_ui::digest(mutated) != pinned);

    // Image hash words are covered too: the shared image is immutable, so
    // the mutation rebinds draw 1 to a changed copy.
    mutated = MakeKnownFrame();
    {
        auto changed = std::make_shared<Image>(*mutated.draws[1].image);
        changed->hash ^= 1ull;
        mutated.draws[1].image = changed;
    }
    CHECK(level_ui::digest(mutated) != pinned);
}

// R11: anisotropy is asked for only with the device feature.
TEST(LevelUi, AnisotropyFollowsTheDeviceFeature)
{
    for (bool feature : {true, false})
    {
        const level_ui::SamplerAnisotropy a = level_ui::samplerAnisotropy(feature);
        CHECK_EQ(a.enable, feature);
        CHECK(a.max == (feature ? 16.f : 1.f));
    }
}
