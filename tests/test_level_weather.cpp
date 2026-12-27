#include "mini_test.h"

#include "../ogsr_engine/Include/level_weather.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

// CPU-only tests for the static weather contract in level_weather.h:
// FNV-1a64 over raw bytes, strict image validation (name, format, edge, cube, hash),
// strict stream validation (disabled vs active, sky/dome geometry, indices, images,
// environment cubes), all bounds and fail-closed rules. No D3D/device/game state,
// no huge allocations.
// Tests by Nemotron 3 Ultra (NVIDIA, T3 Code).
// Environment cube tests by Muse Spark (Meta, T3 Code).

namespace
{
using level_weather::Format;
using level_weather::Image;
using level_weather::Layer;
using level_weather::Stream;
using level_weather::Vertex;
using level_weather::detail::tightByteCount;
using level_weather::hashBytes;
using level_weather::validateImage;
using level_weather::validate;

constexpr std::uint64_t kFnvOffsetBasis = 14695981039346656037ULL; // 0xcbf29ce484222325
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

// Known-answer FNV-1a64 test vectors (independent of the header's implementation).
struct FnvVector { const char* data; std::size_t len; std::uint64_t hash; };
constexpr FnvVector kFnvVectors[] = {
    {"", 0, kFnvOffsetBasis},
    {"a", 1, 0xaf63dc4c8601ec8cULL},
    {"abc", 3, 0xe71fa2190541574bULL},
    {"hello world", 11, 0x779a65e7023cd2e7ULL},
    {"The quick brown fox jumps over the lazy dog", 43, 0xf3f9b7f5e7e47110ULL},
};
constexpr std::size_t kFnvVectorCount = sizeof(kFnvVectors) / sizeof(kFnvVectors[0]);

// Helper to create a valid cube Image for sky (BC3, edge multiple of 4, cube=true).
std::shared_ptr<const Image> MakeSkyImage(Format fmt, std::uint32_t edge, bool cube = true)
{
    std::size_t bytes = tightByteCount(fmt, edge, cube);
    if (bytes == 0 || bytes > 1024 * 1024) return nullptr; // keep allocations small
    auto img = std::make_shared<Image>();
    img->name = "sky_test";
    img->format = fmt;
    img->size = edge;
    img->cube = cube;
    img->bytes.assign(bytes, 0xAA);
    img->hash = hashBytes(img->bytes.data(), img->bytes.size());
    return img;
}

// Helper to create a valid 2D Image for dome (BGRA8/RGBA8, cube=false).
std::shared_ptr<const Image> MakeDomeImage(Format fmt, std::uint32_t edge)
{
    std::size_t bytes = tightByteCount(fmt, edge, false);
    if (bytes == 0 || bytes > 1024 * 1024) return nullptr;
    auto img = std::make_shared<Image>();
    img->name = "dome_test";
    img->format = fmt;
    img->size = edge;
    img->cube = false;
    img->bytes.assign(bytes, 0x55);
    img->hash = hashBytes(img->bytes.data(), img->bytes.size());
    return img;
}

// A minimal valid disabled stream (generation=0, clouds=false, time=wind=0, empty layers).
Stream MakeDisabledStream()
{
    Stream s{};
    s.active = false;
    s.clouds = false;
    s.generation = 0;
    s.time = 0.0f;
    s.wind = 0;
    return s;
}

// A minimal valid active stream without clouds (sky only, 12v/60i, cube images).
Stream MakeActiveNoCloudsStream()
{
    Stream s = MakeDisabledStream();
    s.active = true;
    s.generation = 1;
    s.time = 1.5f;
    s.wind = 0;

    // Sky: 12 vertices, 60 indices, nonzero directions, validated cube images.
    s.sky.vertices.resize(12);
    for (std::size_t i = 0; i < 12; ++i) {
        s.sky.vertices[i].position[0] = static_cast<float>((i % 4) - 1);
        s.sky.vertices[i].position[1] = static_cast<float>((i / 4) - 1);
        s.sky.vertices[i].position[2] = -1.0f;
        s.sky.vertices[i].direction[0] = static_cast<float>((i % 4) - 1) * 0.1f + 0.01f; // nonzero
        s.sky.vertices[i].direction[1] = static_cast<float>((i / 4) - 1) * 0.1f + 0.01f;
        s.sky.vertices[i].direction[2] = -1.0f;
    }
    // 60 indices = 20 triangles for a cube map skybox
    s.sky.indices = {
        0,1,2, 2,1,3,  4,5,6, 6,5,7,  8,9,10, 10,9,11,
        0,4,8, 8,4,12, 1,5,9, 9,5,13, 2,6,10, 10,6,14, // indices 12-14 don't exist; fix below
    };
    // Ensure exactly 60 indices within 0..11
    s.sky.indices.clear();
    const std::uint16_t quad[6][4] = {{0,1,2,3},{4,5,6,7},{8,9,10,11},{0,4,1,5},{2,6,3,7},{1,5,9,13}}; // not all valid
    // Simpler: two triangles per face of a cube (6 faces * 2 tris * 3 idx = 36), but contract says 60.
    // Just fill 0..11 repeating pattern to get 60 valid indices.
    for (int i = 0; i < 60; ++i) s.sky.indices.push_back(static_cast<std::uint16_t>(i % 12));

    s.sky.images[0] = MakeSkyImage(Format::BC3, 4, true);
    s.sky.images[1] = MakeSkyImage(Format::BC3, 4, true);
    s.sky.wvp[0] = 1.0f; s.sky.wvp[5] = 1.0f; s.sky.wvp[10] = 1.0f; s.sky.wvp[15] = 1.0f;

    // Environment: two ambient cubes on every active view, clouds or not.
    s.environment[0] = MakeSkyImage(Format::BC3, 4, true);
    s.environment[1] = MakeSkyImage(Format::BC3, 4, true);

    // Dome empty
    s.dome.vertices.clear();
    s.dome.indices.clear();
    s.dome.images[0] = nullptr;
    s.dome.images[1] = nullptr;
    s.dome.wvp[0] = 1.0f; s.dome.wvp[5] = 1.0f; s.dome.wvp[10] = 1.0f; s.dome.wvp[15] = 1.0f;

    return s;
}

// A minimal valid active stream with clouds (sky + dome, 2D dome images, zero dome directions, y>=0).
Stream MakeActiveCloudsStream()
{
    Stream s = MakeActiveNoCloudsStream();
    s.clouds = true;
    s.wind = 0xFF0000FF; // arbitrary packed wind

    // Dome: 3..65535 vertices, zero directions, position.y >= 0
    s.dome.vertices.resize(4);
    for (std::size_t i = 0; i < 4; ++i) {
        s.dome.vertices[i].position[0] = static_cast<float>(i % 2) - 0.5f;
        s.dome.vertices[i].position[1] = 1.0f; // y >= 0
        s.dome.vertices[i].position[2] = static_cast<float>(i / 2) - 0.5f;
        s.dome.vertices[i].direction[0] = 0.0f;
        s.dome.vertices[i].direction[1] = 0.0f;
        s.dome.vertices[i].direction[2] = 0.0f;
    }
    // Indices: 3..393216, multiple of 3
    s.dome.indices = {0,1,2, 2,1,3}; // 6 indices, 2 triangles

    s.dome.images[0] = MakeDomeImage(Format::BGRA8, 4);
    s.dome.images[1] = MakeDomeImage(Format::RGBA8, 4);
    return s;
}

} // namespace

TEST(LevelWeather, Fnv1aVectorsMatchIndependentReference)
{
    for (const FnvVector& v : kFnvVectors) {
        std::uint64_t got = hashBytes(reinterpret_cast<const std::uint8_t*>(v.data), v.len);
        CHECK_EQ(got, v.hash);
    }
}

TEST(LevelWeather, HashBytesNullPointerZeroLengthIsValid)
{
    std::uint64_t h = hashBytes(nullptr, 0);
    CHECK_EQ(h, kFnvOffsetBasis);
}

TEST(LevelWeather, PostHashMutationRequiresRehashFlag)
{
    Image img = *MakeSkyImage(Format::BC3, 4, true);
    CHECK(validateImage(img, false)); // original hash matches

    // Mutate one byte
    img.bytes[0] ^= 0xFF;
    CHECK(!validateImage(img, true));  // rehash=true catches mutation
    CHECK(validateImage(img, false));  // rehash=false accepts stale hash (pointer identity not checked)
}

TEST(LevelWeather, InvalidZeroHashRejected)
{
    Image img = *MakeSkyImage(Format::BC3, 4, true);
    img.hash = 0;
    CHECK(!validateImage(img, false));
    CHECK(!validateImage(img, true));
}

TEST(LevelWeather, InvalidByteSizeRejected)
{
    Image img = *MakeSkyImage(Format::BC3, 4, true);
    img.bytes.pop_back(); // size no longer matches tightByteCount
    CHECK(!validateImage(img, false));
    CHECK(!validateImage(img, true));
}

TEST(LevelWeather, BcEdgesMustBeMultipleOfFour)
{
    // BC1, BC2, BC3: edge % 4 != 0 -> tightByteCount returns 0 -> validateImage rejects
    for (Format fmt : {Format::BC1, Format::BC2, Format::BC3}) {
        CHECK_EQ(tightByteCount(fmt, 3, false), 0u);
        CHECK_EQ(tightByteCount(fmt, 5, false), 0u);
        CHECK_EQ(tightByteCount(fmt, 4, false), (fmt == Format::BC1 ? 8u : 16u));
        CHECK_EQ(tightByteCount(fmt, 8, true), (fmt == Format::BC1 ? 8u : 16u) * 4 * 6);
    }
}

TEST(LevelWeather, BgraRgbaAnyEdge)
{
    for (std::uint32_t edge = 1; edge <= 16; ++edge) {
        CHECK_EQ(tightByteCount(Format::BGRA8, edge, false), static_cast<std::size_t>(edge) * edge * 4);
        CHECK_EQ(tightByteCount(Format::RGBA8, edge, false), static_cast<std::size_t>(edge) * edge * 4);
        CHECK_EQ(tightByteCount(Format::BGRA8, edge, true), static_cast<std::size_t>(edge) * edge * 4 * 6);
        CHECK_EQ(tightByteCount(Format::RGBA8, edge, true), static_cast<std::size_t>(edge) * edge * 4 * 6);
    }
}

TEST(LevelWeather, ValidAndInvalidCubeFlags)
{
    // Cube true only valid with cube images; cube false only with 2D images.
    auto cubeImg = MakeSkyImage(Format::BC3, 4, true);
    auto domeImg = MakeDomeImage(Format::BGRA8, 4);

    CHECK(cubeImg->cube);
    CHECK(!domeImg->cube);
    CHECK(validateImage(*cubeImg, true));
    CHECK(validateImage(*domeImg, true));

    // Flip cube flag -> byte count mismatch -> reject
    Image badCube = *cubeImg; badCube.cube = false;
    CHECK(!validateImage(badCube, true));
    Image badDome = *domeImg; badDome.cube = true;
    CHECK(!validateImage(badDome, true));
}

TEST(LevelWeather, EmbeddedNulNameLengthFormatDimensions)
{
    Image img = *MakeSkyImage(Format::BC3, 4, true);

    // Embedded NUL
    img.name.assign("sky\0test", 8);
    CHECK(!validateImage(img, true));

    // Empty name
    img = *MakeSkyImage(Format::BC3, 4, true);
    img.name.clear();
    CHECK(!validateImage(img, true));

    // Name too long (>255)
    img = *MakeSkyImage(Format::BC3, 4, true);
    img.name.assign(256, 'x');
    CHECK(!validateImage(img, true));

    // Invalid format (0 or >5)
    img = *MakeSkyImage(Format::BC3, 4, true);
    img.format = static_cast<Format>(0);
    CHECK(!validateImage(img, true));
    img.format = static_cast<Format>(6);
    CHECK(!validateImage(img, true));

    // Edge out of range (0 or >4096)
    img = *MakeSkyImage(Format::BC3, 4, true);
    img.size = 0;
    CHECK(!validateImage(img, true));
    img.size = 4097;
    CHECK(!validateImage(img, true));

    // Cube with BC edge not multiple of 4
    img = *MakeSkyImage(Format::BC3, 4, true);
    img.size = 6; // not multiple of 4
    img.cube = true;
    CHECK(!validateImage(img, true));
}

TEST(LevelWeather, DisabledStreamCleanPassesDirtyFails)
{
    Stream clean = MakeDisabledStream();
    CHECK(validate(clean, false));
    CHECK(validate(clean, true));

    // Dirty: generation != 0
    Stream dirty = clean; dirty.generation = 1;
    CHECK(!validate(dirty, false));
    // Dirty: clouds = true
    dirty = clean; dirty.clouds = true;
    CHECK(!validate(dirty, false));
    // Dirty: time != 0
    dirty = clean; dirty.time = 0.001f;
    CHECK(!validate(dirty, false));
    // Dirty: wind != 0
    dirty = clean; dirty.wind = 1;
    CHECK(!validate(dirty, false));
    // Dirty: sky geometry not empty
    dirty = clean; dirty.sky.vertices.push_back({});
    CHECK(!validate(dirty, false));
    dirty = clean; dirty.sky.indices.push_back(0);
    CHECK(!validate(dirty, false));
    // Dirty: sky images not empty
    dirty = clean; dirty.sky.images[0] = MakeSkyImage(Format::BC3, 4, true);
    CHECK(!validate(dirty, false));
    // Dirty: dome geometry not empty
    dirty = clean; dirty.dome.vertices.push_back({});
    CHECK(!validate(dirty, false));
    // Dirty: dome images not empty
    dirty = clean; dirty.dome.images[0] = MakeDomeImage(Format::BGRA8, 4);
    CHECK(!validate(dirty, false));
    // Dirty: environment pointers not null
    dirty = clean; dirty.environment[0] = MakeSkyImage(Format::BC3, 4, true);
    CHECK(!validate(dirty, false));
    dirty = clean; dirty.environment[1] = MakeSkyImage(Format::BC3, 4, true);
    CHECK(!validate(dirty, false));
}

TEST(LevelWeather, ActiveNoCloudsSkyRequirements)
{
    Stream s = MakeActiveNoCloudsStream();
    CHECK(validate(s, true));

    // Generation must be > 0
    s.generation = 0;
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();

    // Time must be finite and >= 0
    s.time = -1.0f;
    CHECK(!validate(s, true));
    s.time = std::numeric_limits<float>::quiet_NaN();
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();

    // WVP matrices must be finite
    s.sky.wvp[0] = std::numeric_limits<float>::infinity();
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();
    s.dome.wvp[5] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();

    // Sky vertices exactly 12, finite positions and directions
    s.sky.vertices.pop_back(); // 11
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();
    s.sky.vertices[0].position[0] = std::numeric_limits<float>::infinity();
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();
    s.sky.vertices[0].direction[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();

    // Sky direction vectors must have nonzero length
    s.sky.vertices[0].direction[0] = 0.0f;
    s.sky.vertices[0].direction[1] = 0.0f;
    s.sky.vertices[0].direction[2] = 0.0f;
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();

    // Sky indices exactly 60, all in bounds
    s.sky.indices.pop_back(); // 59
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();
    s.sky.indices[0] = 12; // out of bounds
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();

    // Sky images must be cube and validated
    s.sky.images[0] = MakeDomeImage(Format::BGRA8, 4); // 2D, not cube
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();
    s.sky.images[0] = nullptr;
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();
    auto badImg = MakeSkyImage(Format::BC3, 4, true);
    auto mutableImg = std::make_shared<Image>(*badImg);
    mutableImg->bytes[0] ^= 0xFF; // corrupt hash
    s.sky.images[0] = mutableImg;
    CHECK(!validate(s, true)); // rehash=true by default in validate
    CHECK(validate(s, false)); // rehash=false accepts stale hash

    // With clouds=false: wind must be 0, dome must be empty
    s = MakeActiveNoCloudsStream();
    s.wind = 1;
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();
    s.dome.vertices.push_back({});
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();
    s.dome.images[0] = MakeDomeImage(Format::BGRA8, 4);
    CHECK(!validate(s, true));
}

TEST(LevelWeather, ActiveCloudsDomeRequirements)
{
    Stream s = MakeActiveCloudsStream();
    CHECK(validate(s, true));

    // clouds=true: wind can be nonzero
    s.wind = 0x12345678;
    CHECK(validate(s, true));
    s = MakeActiveCloudsStream();

    // Dome vertices: 3..65535
    s.dome.vertices.resize(2);
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.dome.vertices.resize(65536);
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();

    // Dome indices: 3..393216, multiple of 3
    s.dome.indices.resize(2);
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.dome.indices.resize(393217);
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.dome.indices.resize(4); // not multiple of 3
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();

    // Dome vertices: finite, zero direction, position.y >= 0
    s.dome.vertices[0].position[1] = -0.1f; // below horizon
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.dome.vertices[0].direction[0] = 0.001f; // not exactly zero
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.dome.vertices[0].position[0] = std::numeric_limits<float>::infinity();
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();

    // Dome indices in bounds
    s.dome.indices[0] = static_cast<std::uint16_t>(s.dome.vertices.size()); // OOB
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();

    // Dome images: must be 2D (cube=false) and validated
    s.dome.images[0] = MakeSkyImage(Format::BC3, 4, true); // cube image
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.dome.images[0] = nullptr;
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    auto badImg = MakeDomeImage(Format::BGRA8, 4);
    auto mutableImg = std::make_shared<Image>(*badImg);
    mutableImg->bytes[0] ^= 0xFF;
    s.dome.images[0] = mutableImg;
    CHECK(!validate(s, true));
    CHECK(validate(s, false)); // rehash=false accepts
}

TEST(LevelWeather, EnvironmentCubesRequiredBothCloudModes)
{
    // Missing environment pointer fails with or without clouds.
    Stream s = MakeActiveNoCloudsStream();
    s.environment[0] = nullptr;
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();
    s.environment[1] = nullptr;
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.environment[0] = nullptr;
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.environment[1] = nullptr;
    CHECK(!validate(s, true));

    // A 2D (non-cube) environment image fails.
    s = MakeActiveNoCloudsStream();
    s.environment[0] = MakeDomeImage(Format::BGRA8, 4);
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.environment[1] = MakeDomeImage(Format::RGBA8, 4);
    CHECK(!validate(s, true));

    // Corrupt environment bytes: rehash=true fails, rehash=false accepts.
    s = MakeActiveNoCloudsStream();
    auto badImg = MakeSkyImage(Format::BC3, 4, true);
    auto mutableImg = std::make_shared<Image>(*badImg);
    mutableImg->bytes[0] ^= 0xFF;
    s.environment[0] = mutableImg;
    CHECK(!validate(s, true));
    CHECK(validate(s, false));

    // Sharing one environment pointer is allowed, clouds or not.
    s = MakeActiveNoCloudsStream();
    s.environment[1] = s.environment[0];
    CHECK(validate(s, true));
    s = MakeActiveCloudsStream();
    s.environment[1] = s.environment[0];
    CHECK(validate(s, true));
}

TEST(LevelWeather, SharedImagePointersPermitted)
{
    Stream s = MakeActiveNoCloudsStream();
    // Same shared_ptr for both sky image slots
    s.sky.images[1] = s.sky.images[0];
    CHECK(validate(s, true));

    // Same image shared between sky and dome (when clouds=true)
    s = MakeActiveCloudsStream();
    s.dome.images[0] = s.sky.images[0]; // cube vs 2D mismatch -> will fail validation for dome
    CHECK(!validate(s, true));
    // But sharing two 2D dome images is fine
    s = MakeActiveCloudsStream();
    s.dome.images[1] = s.dome.images[0];
    CHECK(validate(s, true));
}

TEST(LevelWeather, InvalidGenerationTimeIndicesFacesFinite)
{
    Stream s = MakeActiveNoCloudsStream();

    // Generation 0 invalid for active
    s.generation = 0;
    CHECK(!validate(s, true));

    // Time non-finite or negative
    s = MakeActiveNoCloudsStream();
    s.time = -0.001f;
    CHECK(!validate(s, true));
    s.time = std::numeric_limits<float>::infinity();
    CHECK(!validate(s, true));

    // Sky indices count != 60
    s = MakeActiveNoCloudsStream();
    s.sky.indices.resize(61);
    CHECK(!validate(s, true));
    s.sky.indices.resize(59);
    CHECK(!validate(s, true));

    // Dome indices count not multiple of 3 (when clouds)
    s = MakeActiveCloudsStream();
    s.dome.indices.resize(5);
    CHECK(!validate(s, true));

    // Non-finite vertices/positions/directions
    s = MakeActiveNoCloudsStream();
    s.sky.vertices[0].position[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!validate(s, true));
    s = MakeActiveNoCloudsStream();
    s.sky.vertices[0].direction[1] = std::numeric_limits<float>::infinity();
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.dome.vertices[0].position[2] = -std::numeric_limits<float>::infinity();
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.dome.vertices[0].direction[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!validate(s, true));

    // Non-finite WVP
    s = MakeActiveNoCloudsStream();
    s.sky.wvp[3] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!validate(s, true));
    s = MakeActiveCloudsStream();
    s.dome.wvp[7] = std::numeric_limits<float>::infinity();
    CHECK(!validate(s, true));
}

TEST(LevelWeather, NoHugeAllocations)
{
    // tightByteCount returns actual byte count; validateImage rejects if > kMaxImageBytes (128 MiB).
    // Edge 4096, RGBA8, cube = 4096*4096*4*6 = 402,653,184 > 128 MiB -> tightByteCount returns count, validateImage rejects.
    std::size_t bytes4096 = tightByteCount(Format::RGBA8, 4096, true);
    CHECK_EQ(bytes4096, 402653184u);
    // Edge 2048, RGBA8, cube = 2048*2048*4*6 = 100,663,296 < 128 MiB -> allowed by validateImage.
    std::size_t bytes2048 = tightByteCount(Format::RGBA8, 2048, true);
    CHECK(bytes2048 > 0);
    CHECK(bytes2048 <= 134217728ULL);

    // Our test helpers refuse to allocate > 1 MiB.
    auto huge = MakeSkyImage(Format::RGBA8, 2048, true);
    CHECK(huge == nullptr); // helper returns nullptr for >1MiB
}

// Claude Sonnet 5.6: the further mip levels of a weather image.
TEST(LevelWeather, ExtraLevelByteCounts)
{
    using level_weather::detail::extraByteCount;
    CHECK(extraByteCount(level_weather::Format::RGBA8, 4, false, 0) == 0u);
    CHECK(extraByteCount(level_weather::Format::RGBA8, 4, false, 2) == 16u + 4u);
    CHECK(extraByteCount(level_weather::Format::RGBA8, 4, true, 2) == 6u * 20u);
    // Block levels round up to whole blocks: 8 -> 4, 2, 1 are one block each.
    CHECK(extraByteCount(level_weather::Format::BC1, 8, false, 3) == 3u * 8u);
    CHECK(extraByteCount(level_weather::Format::BC3, 1024, false, 10) != SIZE_MAX);
    CHECK(extraByteCount(level_weather::Format::RGBA8, 4, false, 3) == SIZE_MAX);
    CHECK(extraByteCount(level_weather::Format::RGBA8, 4, false, 40) == SIZE_MAX);
}

TEST(LevelWeather, MipChainMustMatchItsLevelCount)
{
    level_weather::Image image{};
    image.name = "sky\\mips";
    image.format = level_weather::Format::RGBA8;
    image.size = 4;
    image.bytes.assign(64, 7);
    image.hash = level_weather::hashBytes(image.bytes.data(), image.bytes.size());
    CHECK(level_weather::validateImage(image, true));
    image.extraLevels = 2;
    CHECK(!level_weather::validateImage(image, true));
    image.mips.assign(20, 9);
    CHECK(level_weather::validateImage(image, true)); // the hash covers level 0 only
    image.extraLevels = 1;
    CHECK(!level_weather::validateImage(image, true));
    image.extraLevels = 0;
    CHECK(!level_weather::validateImage(image, true));
}
