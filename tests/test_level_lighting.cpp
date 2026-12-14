#include "mini_test.h"

#include "../ogsr_engine/Include/level_lighting.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

// CPU-only tests for level_lighting.h: Light kinds/layout, Stream validation,
// light ordering, attenuation/range precision, receipt (58+16*n words) and FNV-1a64 digest,
// plus the deferred Direct struct (positive, boundary, inactive, NaN, range).
// All recomputed independently. No engine/D3D/device/game state.
// Original author: Nemotron 3 Ultra (free)
// Fixes: Nemotron 3 Ultra (free)

namespace
{
using level_lighting::Kind;
using level_lighting::Light;
using level_lighting::Stream;
using level_lighting::validate;
using level_lighting::receipt;
using level_lighting::digest;

constexpr uint64_t kRefOffsetBasis = 14695981039346656037ULL;
constexpr uint64_t kRefPrime       = 1099511628211ULL;

uint64_t RefFnv1a64(const void* data, size_t size)
{
    uint64_t state = kRefOffsetBasis;
    if (!data || size == 0)
    {
        return state;
    }
    for (const uint8_t* b = static_cast<const uint8_t*>(data); size--; ++b)
    {
        state ^= *b;
        state *= kRefPrime;
    }
    return state;
}

inline void RefWord(uint64_t& s, uint32_t w)
{
    for (int i = 0; i < 4; ++i)
    {
        s ^= (w >> (8 * i)) & 0xFFu;
        s *= kRefPrime;
    }
}

uint64_t RefDigest(const std::vector<uint32_t>& w)
{
    uint64_t s = kRefOffsetBasis;
    for (auto x : w)
    {
        RefWord(s, x);
    }
    return s;
}

inline uint32_t FB(float v)
{
    return std::bit_cast<uint32_t>(v);
}

inline float BF(uint32_t b)
{
    return std::bit_cast<float>(b);
}

void MIdentity(float m[16])
{
    for (int i = 0; i < 16; ++i)
    {
        m[i] = 0.0f;
    }
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

void MProj(float m[16])
{
    for (int i = 0; i < 16; ++i)
    {
        m[i] = 0.0f;
    }
    m[0] = m[5] = 1.0f;
    m[10] = 101.0f / 99.0f;
    m[11] = 1.0f;
    m[14] = -200.0f / 99.0f;
    m[15] = 0.0f;
}

Light LPoint(float p[3], float r, uint32_t sh = 0)
{
    Light L{};
    std::memcpy(L.position, p, 12);
    L.range = r;
    L.invRange2 = 1.0f / ((0.95f * r) * (0.95f * r));
    L.kind = Kind::Point;
    L.shadow = sh;
    L.lod = 1.0f;
    L.color[0] = L.color[1] = L.color[2] = L.specular = 1.0f;
    return L;
}

Light LSpot(float p[3], float d[3], float r, float ch, uint32_t sh = 0)
{
    Light L{};
    std::memcpy(L.position, p, 12);
    std::memcpy(L.direction, d, 12);
    float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len > 0.0f)
    {
        L.direction[0] /= len;
        L.direction[1] /= len;
        L.direction[2] /= len;
    }
    L.range = r;
    L.invRange2 = 1.0f / ((0.95f * r) * (0.95f * r));
    L.cosHalf = ch;
    L.kind = Kind::Spot;
    L.shadow = sh;
    L.lod = 0.5f;
    L.color[0] = L.color[1] = L.color[2] = L.specular = 1.0f;
    return L;
}

Light LOmni(float p[3], float d[3], float r, float ch)
{
    Light L{};
    std::memcpy(L.position, p, 12);
    std::memcpy(L.direction, d, 12);
    float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (len > 0.0f)
    {
        L.direction[0] /= len;
        L.direction[1] /= len;
        L.direction[2] /= len;
    }
    L.range = r;
    L.invRange2 = 1.0f / ((0.95f * r) * (0.95f * r));
    L.cosHalf = ch;
    L.kind = Kind::OmniFace;
    L.shadow = 1;
    L.lod = 0.5f;
    L.color[0] = L.color[1] = L.color[2] = L.specular = 1.0f;
    return L;
}

Stream Base(bool act = true, uint32_t gen = 1)
{
    Stream s{};
    s.active = act;
    s.generation = gen;
    MIdentity(s.view);
    MProj(s.projection);
    for (int i = 0; i < 4; ++i)
    {
        s.ambient[i] = 0.1f;
        s.environment[i] = 0.5f;
        s.sunColor[i] = 1.0f;
        s.sunDirection[i] = (i == 1) ? -1.0f : 0.0f;
        s.fog[i] = 0.0f;
    }
    s.rain = s.wetness = s.fogDensity = 0.0f;
    s.sunActive = 1;
    return s;
}

template <class F>
void ExpectBad(F f, const char* d)
{
    Stream s = Base();
    f(s);
    CHECK(!validate(s));
    // Description 'd' is for human readability; mini_test CHECK does not stream.
    (void)d;
}

std::vector<uint32_t> ExpRec(const Stream& s)
{
    std::vector<uint32_t> w;
    w.push_back(s.generation);
    w.push_back(static_cast<uint32_t>(s.lights.size()));
    for (int i = 0; i < 16; ++i)
    {
        w.push_back(FB(s.view[i]));
    }
    for (int i = 0; i < 16; ++i)
    {
        w.push_back(FB(s.projection[i]));
    }
    for (int i = 0; i < 4; ++i)
    {
        w.push_back(FB(s.ambient[i]));
    }
    for (int i = 0; i < 4; ++i)
    {
        w.push_back(FB(s.environment[i]));
    }
    for (int i = 0; i < 4; ++i)
    {
        w.push_back(FB(s.sunColor[i]));
    }
    for (int i = 0; i < 4; ++i)
    {
        w.push_back(FB(s.sunDirection[i]));
    }
    for (int i = 0; i < 4; ++i)
    {
        w.push_back(FB(s.fog[i]));
    }
    w.push_back(FB(s.rain));
    w.push_back(FB(s.wetness));
    w.push_back(FB(s.fogDensity));
    w.push_back(s.sunActive);
    for (const Light& L : s.lights)
    {
        for (int i = 0; i < 3; ++i)
        {
            w.push_back(FB(L.position[i]));
        }
        w.push_back(FB(L.invRange2));
        for (int i = 0; i < 3; ++i)
        {
            w.push_back(FB(L.direction[i]));
        }
        w.push_back(FB(L.cosHalf));
        for (int i = 0; i < 3; ++i)
        {
            w.push_back(FB(L.color[i]));
        }
        w.push_back(FB(L.specular));
        w.push_back(static_cast<uint32_t>(L.kind));
        w.push_back(L.shadow);
        w.push_back(FB(L.range));
        w.push_back(FB(L.lod));
    }
    return w;
}

float RuntimeNaN()
{
    volatile float x = std::numeric_limits<float>::quiet_NaN();
    return x;
}

float RuntimeInf()
{
    volatile float x = std::numeric_limits<float>::infinity();
    return x;
}

float RuntimeNegInf()
{
    volatile float x = -std::numeric_limits<float>::infinity();
    return x;
}

} // namespace

// Compile-time layout checks promoted from runtime CHECK_EQ.
static_assert(sizeof(Light) == 64, "Light must be 64 bytes");
static_assert((uint32_t)Kind::Point == 1u, "Kind::Point value");
static_assert((uint32_t)Kind::Spot == 2u, "Kind::Spot value");
static_assert((uint32_t)Kind::OmniFace == 3u, "Kind::OmniFace value");

TEST(LevelLighting, StreamDefaults)
{
    Stream s{};
    CHECK(!s.active);
    CHECK_EQ(s.generation, 0u);
    CHECK(s.lights.empty());
    for (int i = 0; i < 16; ++i)
    {
        CHECK_EQ(s.view[i], 0.0f);
    }
    for (int i = 0; i < 16; ++i)
    {
        CHECK_EQ(s.projection[i], 0.0f);
    }
    for (int i = 0; i < 4; ++i)
    {
        CHECK_EQ(s.ambient[i], 0.0f);
        CHECK_EQ(s.environment[i], 0.0f);
        CHECK_EQ(s.sunColor[i], 0.0f);
        CHECK_EQ(s.sunDirection[i], 0.0f);
        CHECK_EQ(s.fog[i], 0.0f);
    }
    CHECK_EQ(s.rain, 0.0f);
    CHECK_EQ(s.wetness, 0.0f);
    CHECK_EQ(s.fogDensity, 0.0f);
    CHECK_EQ(s.sunActive, 0u);
}

TEST(LevelLighting, InactiveGen0EmptyValid)
{
    Stream s{};
    s.active = false;
    s.generation = 0;
    CHECK(validate(s));
    CHECK_EQ(receipt(s).size(), 0u);
    CHECK_EQ(digest(s), kRefOffsetBasis);
}

TEST(LevelLighting, InactiveNonZeroGenInvalid)
{
    Stream s = Base(false, 1);
    CHECK(!validate(s));
}

TEST(LevelLighting, InactiveWithLightsInvalid)
{
    Stream s = Base(false, 0);
    float p[3] = {0, 0, 0};
    s.lights.push_back(LPoint(p, 10));
    CHECK(!validate(s));
}

TEST(LevelLighting, ActiveGen0Invalid)
{
    Stream s = Base(true, 0);
    CHECK(!validate(s));
}

TEST(LevelLighting, ActiveEmptyValid)
{
    Stream s = Base(true, 1);
    CHECK(validate(s));
}

TEST(LevelLighting, ActiveMaxLights)
{
    Stream s = Base(true, 1);
    float p[3] = {0, 0, 0};
    for (uint32_t i = 0; i < 1024; ++i)
    {
        s.lights.push_back(LPoint(p, 10));
    }
    CHECK(validate(s));
}

TEST(LevelLighting, ActiveTooManyLights)
{
    Stream s = Base(true, 1);
    float p[3] = {0, 0, 0};
    for (uint32_t i = 0; i < 1025; ++i)
    {
        s.lights.push_back(LPoint(p, 10));
    }
    CHECK(!validate(s));
}

TEST(LevelLighting, ViewMatrixRules)
{
    ExpectBad([](auto& s) { s.view[0] = std::numeric_limits<float>::quiet_NaN(); }, "view NaN");
    ExpectBad([](auto& s) { s.view[3] = 1.0f; }, "view not affine");
    ExpectBad([](auto& s) { s.view[15] = 0.0f; }, "view[15]!=1");
    ExpectBad([](auto& s) { s.view[0] = 2.0f; }, "view scaled");
    CHECK(validate(Base()));
}

TEST(LevelLighting, ProjectionRules)
{
    // projection[10] has no constraint except finiteness; perspective checks use [11]≈1
    ExpectBad([](auto& s) { s.projection[0] = 0.0f; }, "proj[0]<=0");
    ExpectBad([](auto& s) { s.projection[0] = -1.0f; }, "proj[0]neg");
    ExpectBad([](auto& s) { s.projection[5] = 0.0f; }, "proj[5]<=0");
    ExpectBad([](auto& s) { s.projection[11] = 0.0f; }, "proj[11]<=0");
    ExpectBad([](auto& s) { s.projection[14] = 0.0f; }, "proj[14]>=0");
    ExpectBad([](auto& s) { s.projection[14] = 1.0f; }, "proj[14]pos");
    ExpectBad([](auto& s) { s.projection[15] = 1.0f; }, "proj[15]!=0");
    CHECK(validate(Base()));
}

TEST(LevelLighting, SunActiveUnitDir)
{
    ExpectBad([](auto& s)
    {
        s.sunActive = 1;
        s.sunDirection[0] = s.sunDirection[1] = s.sunDirection[2] = 1.0f;
    }, "sunActive=1 non-unit");
    ExpectBad([](auto& s)
    {
        s.sunActive = 1;
        s.sunDirection[0] = s.sunDirection[1] = s.sunDirection[2] = 0.0f;
    }, "sunActive=1 zero");
    ExpectBad([](auto& s)
    {
        s.sunActive = 1;
        s.sunDirection[0] = std::numeric_limits<float>::quiet_NaN();
    }, "sunActive=1 NaN");
    Stream s = Base();
    s.sunActive = 0;
    s.sunDirection[0] = s.sunDirection[1] = s.sunDirection[2] = 0.0f;
    CHECK(validate(s));
    CHECK(validate(Base()));
}

TEST(LevelLighting, FiniteAllFields)
{
    // Stream-level finite checks
    {
        Stream s = Base();
        s.view[0] = RuntimeInf();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.projection[0] = RuntimeNegInf();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.ambient[0] = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.environment[0] = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.sunColor[0] = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.sunDirection[0] = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.fog[0] = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.rain = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.wetness = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.fogDensity = RuntimeNaN();
        CHECK(!validate(s));
    }

    // Light-level finite checks
    float p[3] = {0, 0, 0};
    {
        Stream s = Base();
        s.lights.push_back(LPoint(p, 10));
        s.lights[0].position[0] = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.lights.push_back(LPoint(p, 10));
        s.lights[0].invRange2 = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.lights.push_back(LPoint(p, 10));
        s.lights[0].direction[0] = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.lights.push_back(LPoint(p, 10));
        s.lights[0].cosHalf = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.lights.push_back(LPoint(p, 10));
        s.lights[0].color[0] = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.lights.push_back(LPoint(p, 10));
        s.lights[0].specular = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.lights.push_back(LPoint(p, 10));
        s.lights[0].range = RuntimeNaN();
        CHECK(!validate(s));
    }
    {
        Stream s = Base();
        s.lights.push_back(LPoint(p, 10));
        s.lights[0].lod = RuntimeNaN();
        CHECK(!validate(s));
    }
}

TEST(LevelLighting, KindValid)
{
    float p[3] = {0, 0, 0};
    float d[3] = {0, 0, -1};
    Stream s = Base();
    // Correct order: OmniFace (shadowed), shadowed Spot, Point, unshadowed Spot
    s.lights = {
        LOmni(p, d, 40.0f, 0.5f),       // shadowed OmniFace
        LSpot(p, d, 30.0f, 0.5f, 1),    // shadowed Spot
        LPoint(p, 20.0f),                // Point
        LSpot(p, d, 10.0f, 0.5f, 0)     // unshadowed Spot
    };
    CHECK(validate(s));
}

TEST(LevelLighting, KindInvalid)
{
    float p[3] = {0, 0, 0};
    Stream s = Base();
    Light L = LPoint(p, 10);
    L.kind = static_cast<Kind>(0);
    s.lights.push_back(L);
    CHECK(!validate(s));
    L.kind = static_cast<Kind>(4);
    s.lights[0] = L;
    CHECK(!validate(s));
    L.kind = static_cast<Kind>(99);
    s.lights[0] = L;
    CHECK(!validate(s));
}

TEST(LevelLighting, ShadowFlags)
{
    float p[3] = {0, 0, 0};
    float d[3] = {0, 0, -1};
    Stream s = Base();
    Light L = LPoint(p, 10, 1);
    s.lights.push_back(L);
    CHECK(!validate(s));
    L.shadow = 0;
    s.lights[0] = L;
    CHECK(validate(s));
    L = LSpot(p, d, 10, 0.5f, 0);
    s.lights[0] = L;
    CHECK(validate(s));
    L.shadow = 1;
    s.lights[0] = L;
    CHECK(validate(s));
    L = LOmni(p, d, 10, 0.5f);
    L.shadow = 0;
    s.lights[0] = L;
    CHECK(!validate(s));
    L.shadow = 1;
    s.lights[0] = L;
    CHECK(validate(s));
}

TEST(LevelLighting, RangePositive)
{
    float p[3] = {0, 0, 0};
    Stream s = Base();
    Light L = LPoint(p, -1.0f);
    s.lights.push_back(L);
    CHECK(!validate(s));
    L = LPoint(p, 0.0f);
    s.lights[0] = L;
    CHECK(!validate(s));
    L = LPoint(p, 10.0f);
    s.lights[0] = L;
    CHECK(validate(s));
}

TEST(LevelLighting, InvRange2Precision)
{
    float p[3] = {0, 0, 0};
    Stream s = Base();
    Light L = LPoint(p, 10.0f);
    float exp = 1.0f / ((0.95f * 10.0f) * (0.95f * 10.0f));
    CHECK(std::fabs(L.invRange2 - exp) <= 1e-5f * std::fabs(exp));
    L.invRange2 = exp * 1.0001f;
    s.lights.push_back(L);
    CHECK(!validate(s));
    L.invRange2 = exp;
    s.lights[0] = L;
    CHECK(validate(s));
}

TEST(LevelLighting, LodRange)
{
    float p[3] = {0, 0, 0};
    Stream s = Base();
    Light L = LPoint(p, 10.0f);
    L.lod = -0.1f;
    s.lights.push_back(L);
    CHECK(!validate(s));
    L.lod = 1.1f;
    s.lights[0] = L;
    CHECK(!validate(s));
    // Point lights must have lod == 1.0f exactly (producer rule).
    L.lod = 1.0f;
    s.lights[0] = L;
    CHECK(validate(s));
    L.lod = 0.0f;
    s.lights[0] = L;
    CHECK(!validate(s));
    L.lod = 0.5f;
    s.lights[0] = L;
    CHECK(!validate(s));
}

TEST(LevelLighting, ColorSpecularNonNeg)
{
    float p[3] = {0, 0, 0};
    Stream s = Base();
    Light L = LPoint(p, 10.0f);
    L.color[0] = -0.1f;
    s.lights.push_back(L);
    CHECK(!validate(s));
    L.color[0] = 0.0f;
    L.color[1] = 5.0f;
    s.lights[0] = L;
    CHECK(validate(s));
    L.specular = -0.1f;
    s.lights[0] = L;
    CHECK(!validate(s));
    L.specular = 2.0f;
    s.lights[0] = L;
    CHECK(validate(s));
}

TEST(LevelLighting, PointDirCosHalfZero)
{
    float p[3] = {0, 0, 0};
    Stream s = Base();
    Light L = LPoint(p, 10.0f);
    L.direction[0] = 1.0f;
    s.lights.push_back(L);
    CHECK(!validate(s));
    L.direction[0] = L.direction[1] = L.direction[2] = 0.0f;
    L.cosHalf = 0.5f;
    s.lights[0] = L;
    CHECK(!validate(s));
    L.cosHalf = 0.0f;
    s.lights[0] = L;
    CHECK(validate(s));
}

TEST(LevelLighting, SpotOmniDirNormalized)
{
    float p[3] = {0, 0, 0};
    float d[3] = {0, 0, -1};
    // Spot
    {
        Stream s = Base();
        Light L = LSpot(p, d, 10.0f, 0.5f);
        s.lights.push_back(L);
        CHECK(validate(s));
        L.direction[0] = 2.0f;
        s.lights[0] = L;
        CHECK(!validate(s));
    }
    // OmniFace
    {
        Stream s = Base();
        Light L = LOmni(p, d, 10.0f, 0.5f);
        s.lights.push_back(L);
        CHECK(validate(s));
        L.direction[0] = 2.0f;
        s.lights[0] = L;
        CHECK(!validate(s));
    }
}

TEST(LevelLighting, SpotCosHalfRange)
{
    float p[3] = {0, 0, 0};
    float d[3] = {0, 0, -1};
    Stream s = Base();
    Light L = LSpot(p, d, 10.0f, 1.1f);
    s.lights.push_back(L);
    CHECK(!validate(s));
    L = LSpot(p, d, 10.0f, -1.1f);
    s.lights[0] = L;
    CHECK(!validate(s));
    for (float v : {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f})
    {
        L = LSpot(p, d, 10.0f, v);
        s.lights[0] = L;
        CHECK(validate(s));
    }
    L = LOmni(p, d, 10.0f, 1.1f);
    s.lights[0] = L;
    CHECK(!validate(s));
}

TEST(LevelLighting, LightOrderGroups)
{
    float p[3] = {0, 0, 0};
    float d[3] = {0, 0, -1};
    Stream s = Base();
    // Group 0 (shadowed): OmniFace then shadowed Spot, descending range
    // Group 1 (Point): descending range
    // Group 2 (unshadowed Spot): descending range
    s.lights = {
        LOmni(p, d, 50.0f, 0.5f),       // group 0, range 50
        LSpot(p, d, 40.0f, 0.5f, 1),    // group 0, range 40
        LPoint(p, 30.0f),                // group 1, range 30
        LPoint(p, 20.0f),                // group 1, range 20
        LSpot(p, d, 10.0f, 0.5f, 0),    // group 2, range 10
        LSpot(p, d, 5.0f, 0.5f, 0)      // group 2, range 5
    };
    CHECK(validate(s));
}

TEST(LevelLighting, LightOrderWrongGroup)
{
    float p[3] = {0, 0, 0};
    float d[3] = {0, 0, -1};
    Stream s = Base();
    // Point (group 1) before shadowed Spot (group 0) is wrong order
    s.lights = {LPoint(p, 30.0f), LSpot(p, d, 50.0f, 0.5f, 1)};
    CHECK(!validate(s));
}

TEST(LevelLighting, LightOrderNonIncreasing)
{
    float p[3] = {0, 0, 0};
    float d[3] = {0, 0, -1};
    Stream s = Base();
    // Group 0: range increases (40 then 50)
    s.lights = {LSpot(p, d, 40.0f, 0.5f, 1), LSpot(p, d, 50.0f, 0.5f, 1)};
    CHECK(!validate(s));
    // Group 1: range increases (20 then 30)
    s.lights = {LPoint(p, 20.0f), LPoint(p, 30.0f)};
    CHECK(!validate(s));
    // Group 2: range increases (5 then 10)
    s.lights = {LSpot(p, d, 5.0f, 0.5f, 0), LSpot(p, d, 10.0f, 0.5f, 0)};
    CHECK(!validate(s));
}

TEST(LevelLighting, ReceiptEmptyActive)
{
    Stream s = Base(true, 42);
    s.lights.clear();
    auto r = receipt(s);
    auto e = ExpRec(s);
    CHECK_EQ(r.size(), e.size());
    CHECK_EQ(e.size(), 58u);
    for (size_t i = 0; i < e.size(); ++i)
    {
        CHECK_EQ(r[i], e[i]);
    }
    CHECK_EQ(r[0], 42u);
    CHECK_EQ(r[1], 0u);
    CHECK_EQ(r[57], 1u);
}

TEST(LevelLighting, ReceiptOneLight)
{
    float p[3] = {1.0f, 2.0f, 3.0f};
    float d[3] = {0.0f, 0.0f, -1.0f};
    Stream s = Base(true, 7);
    s.lights.push_back(LSpot(p, d, 25.0f, 0.7071f, 1));
    auto r = receipt(s);
    auto e = ExpRec(s);
    CHECK_EQ(r.size(), e.size());
    CHECK_EQ(e.size(), 74u);
    CHECK_EQ(r[58], FB(p[0]));
    CHECK_EQ(r[59], FB(p[1]));
    CHECK_EQ(r[60], FB(p[2]));
    CHECK_EQ(r[70], static_cast<uint32_t>(Kind::Spot));
    CHECK_EQ(r[71], 1u);
}

TEST(LevelLighting, ReceiptSignedZeroOrder)
{
    Stream s = Base(true, 1);
    float p[3] = {-0.0f, 0.0f, 1.0f};
    float d[3] = {0.0f, -0.0f, -1.0f};
    s.lights.push_back(LSpot(p, d, 10.0f, 0.5f, 0));
    auto r = receipt(s);
    auto e = ExpRec(s);
    CHECK_EQ(r.size(), e.size());
    for (size_t i = 0; i < e.size(); ++i)
    {
        CHECK_EQ(r[i], e[i]);
    }
    CHECK_EQ(r[58], FB(-0.0f));
    CHECK_EQ(r[59], FB(0.0f));
    CHECK_EQ(r[62], FB(0.0f));
    CHECK_EQ(r[63], FB(-0.0f));
    Stream s2 = Base(true, 1);
    s2.lights = {LPoint(p, 20.0f), LPoint(p, 10.0f)};
    CHECK(receipt(s2) != r);
}

TEST(LevelLighting, DigestMatchesRef)
{
    float p[3] = {1.0f, -2.0f, 3.0f};
    float d[3] = {0.0f, 0.0f, -1.0f};
    Stream s = Base(true, 5);
    // Correct order: OmniFace (shadowed), shadowed Spot, Point
    s.lights = {
        LOmni(p, d, 35.0f, 0.5f),       // shadowed OmniFace
        LSpot(p, d, 25.0f, 0.7071f, 1), // shadowed Spot
        LPoint(p, 15.0f)                 // Point
    };
    CHECK(validate(s));
    auto r = receipt(s);
    CHECK_EQ(digest(s), RefDigest(r));
    CHECK_EQ(digest(s), RefDigest(ExpRec(s)));
    Stream e = Base(true, 9);
    e.lights.clear();
    CHECK_EQ(digest(e), RefDigest(ExpRec(e)));
    CHECK_EQ(receipt(e).size(), 58u);
}

TEST(LevelLighting, DigestOrderSensitive)
{
    float d[3] = {0.0f, 0.0f, -1.0f};
    Stream a = Base(true, 1);
    Stream b = Base(true, 1);
    // Same range, different position: both valid, but digest differs
    float p1[3] = {1.0f, 2.0f, 3.0f};
    float p2[3] = {4.0f, 5.0f, 6.0f};
    a.lights = {LSpot(p1, d, 10.0f, 0.5f, 0), LSpot(p2, d, 10.0f, 0.5f, 0)};
    b.lights = {LSpot(p2, d, 10.0f, 0.5f, 0), LSpot(p1, d, 10.0f, 0.5f, 0)};
    CHECK(validate(a));
    CHECK(validate(b));
    CHECK(digest(a) != digest(b));
}

TEST(LevelLighting, NegColorRejected)
{
    float p[3] = {0.0f, 0.0f, 0.0f};
    Stream s = Base();
    Light L = LPoint(p, 10.0f);
    L.color[1] = -0.5f;
    s.lights.push_back(L);
    CHECK(!validate(s));
}

TEST(LevelLighting, NegSpecularRejected)
{
    float p[3] = {0.0f, 0.0f, 0.0f};
    Stream s = Base();
    Light L = LPoint(p, 10.0f);
    L.specular = -0.5f;
    s.lights.push_back(L);
    CHECK(!validate(s));
}

TEST(LevelLighting, ColorAboveOnePreserved)
{
    float p[3] = {0.0f, 0.0f, 0.0f};
    Stream s = Base();
    Light L = LPoint(p, 10.0f);
    L.color[0] = 5.0f;
    L.color[1] = 10.0f;
    L.color[2] = 0.0f;
    L.specular = 3.14f;
    s.lights.push_back(L);
    CHECK(validate(s));
}

level_lighting::Direct BaseDirect()
{
    level_lighting::Direct d{};
    d.active = true;
    d.response[0] = 0.35f;
    d.response[1] = 0.5f;
    d.response[2] = 2.0f;
    d.response[3] = 1.0f;
    d.sun[0] = 1.0f;
    d.sun[1] = 0.9f;
    d.sun[2] = 0.8f;
    d.sun[3] = 0.0f;
    return d;
}

TEST(LevelLighting, DirectDefaults)
{
    level_lighting::Direct d{};
    CHECK(!d.active);
    for (int i = 0; i < 4; ++i)
    {
        CHECK_EQ(d.response[i], 0.0f);
        CHECK_EQ(d.sun[i], 0.0f);
    }
    CHECK(level_lighting::validateDirect(d));
}

TEST(LevelLighting, DirectPositive)
{
    CHECK(level_lighting::validateDirect(BaseDirect()));
}

TEST(LevelLighting, DirectBoundary)
{
    level_lighting::Direct lo{};
    lo.active = true;
    lo.response[0] = lo.response[1] = lo.response[3] = 0.0f;
    lo.response[2] = 0.0f;
    lo.sun[0] = lo.sun[1] = lo.sun[2] = lo.sun[3] = 0.0f;
    CHECK(level_lighting::validateDirect(lo));
    level_lighting::Direct hi{};
    hi.active = true;
    hi.response[0] = hi.response[1] = hi.response[3] = 1.0f;
    hi.response[2] = 10.0f;
    hi.sun[0] = hi.sun[1] = hi.sun[2] = 5.0f;
    hi.sun[3] = 0.0f;
    CHECK(level_lighting::validateDirect(hi));
}

TEST(LevelLighting, DirectInactiveNonzeroInvalid)
{
    for (int i = 0; i < 4; ++i)
    {
        level_lighting::Direct d{};
        d.response[i] = 0.5f;
        CHECK(!level_lighting::validateDirect(d));
        level_lighting::Direct e{};
        e.sun[i] = 0.5f;
        CHECK(!level_lighting::validateDirect(e));
    }
    level_lighting::Direct neg{};
    neg.response[0] = -0.0f;
    CHECK(level_lighting::validateDirect(neg));
}

TEST(LevelLighting, DirectNaNInvalid)
{
    {
        level_lighting::Direct d = BaseDirect();
        d.response[0] = RuntimeNaN();
        CHECK(!level_lighting::validateDirect(d));
    }
    {
        level_lighting::Direct d = BaseDirect();
        d.response[2] = RuntimeNaN();
        CHECK(!level_lighting::validateDirect(d));
    }
    {
        level_lighting::Direct d = BaseDirect();
        d.sun[1] = RuntimeNaN();
        CHECK(!level_lighting::validateDirect(d));
    }
    {
        level_lighting::Direct d{};
        d.sun[3] = RuntimeNaN();
        CHECK(!level_lighting::validateDirect(d));
    }
}

TEST(LevelLighting, DirectRangeInvalid)
{
    {
        level_lighting::Direct d = BaseDirect();
        d.response[0] = 1.0001f;
        CHECK(!level_lighting::validateDirect(d));
    }
    {
        level_lighting::Direct d = BaseDirect();
        d.response[1] = -0.1f;
        CHECK(!level_lighting::validateDirect(d));
    }
    {
        level_lighting::Direct d = BaseDirect();
        d.response[2] = 10.0001f;
        CHECK(!level_lighting::validateDirect(d));
    }
    {
        level_lighting::Direct d = BaseDirect();
        d.response[3] = 1.5f;
        CHECK(!level_lighting::validateDirect(d));
    }
    {
        level_lighting::Direct d = BaseDirect();
        d.sun[0] = -1.0f;
        CHECK(!level_lighting::validateDirect(d));
    }
    {
        level_lighting::Direct d = BaseDirect();
        d.sun[3] = 1.0f;
        CHECK(!level_lighting::validateDirect(d));
    }
    {
        level_lighting::Direct d = BaseDirect();
        d.response[0] = RuntimeInf();
        CHECK(!level_lighting::validateDirect(d));
    }
}
