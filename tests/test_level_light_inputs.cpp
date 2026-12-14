#include "mini_test.h"

#include "../ogsr_engine/Include/vk_lighting.h"
#include "../ogsr_engine/Include/vk_startup_options.h"

#include <cstdio>
#include <initializer_list>
#include <string>

// N7 M1 first slice (-level_light_inputs) startup and row tests by Mistral
// Vibe (mistral-large-4-0), engine worker A, 14 December 2026; MSVC test fixes
// by Gemini 4 Hydrogen (Medium), 14 December 2026; N7.1 boot sector and boot
// view row cases by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5),
// 14 December 2026; N7.2 loading-site sector reset rule and projection diagnosis row cases
// by Claude Sonnet 5.5 (claude-sonnet-5-5), 14 December 2026. CPU-only: option
// pairing rules of vk_startup_options.h and the LEVELLIGHT / LEVELLIGHTDATA /
// LEVELLIGHTBOOT row grammar of vk_lighting.h over the stock fcef15e26
// level_lighting.h stream. No engine build, no D3D/Vulkan, no game state.

namespace
{

using vk_startup::Mode;

vk_startup::Options Select(std::initializer_list<const wchar_t*> args)
{
    return vk_startup::Select(args.begin(), static_cast<int>(args.size()));
}

template <size_t N>
vk_startup::Options Select(const wchar_t* const (&args)[N])
{
    return vk_startup::Select(args, static_cast<int>(N));
}

// A legal Vulkan hands+lighting request: game, live world chain, skin, hands,
// the new switch and exactly one reference/sim/replay each.
const wchar_t* kVkHands[] = {
    L"-renderer_r5_vk", L"-start", L"server(escape)",
    L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
    L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
    L"-level_light_inputs",
    L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
};

// The matched R4 control hands+lighting request.
const wchar_t* kR4Hands[] = {
    L"-r4", L"-start", L"server(escape)",
    L"-r4_live_world", L"-r4_surface", L"-r4_foliage", L"-r4_atmosphere",
    L"-r4_rigid", L"-r4_rigid_control", L"-r4_skin", L"-level_hands",
    L"-level_light_inputs",
    L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"
};

level_lighting::Stream sampleStream()
{
    level_lighting::Stream s{};
    s.active = true;
    s.generation = 1;
    // Affine orthonormal view: identity rotation with a translation row.
    s.view[0] = 1; s.view[5] = 1; s.view[10] = 1; s.view[15] = 1;
    s.view[12] = 3; s.view[13] = -2; s.view[14] = 7;
    // Row-vector perspective projection.
    s.projection[0] = 1.5f; s.projection[5] = 2.0f;
    s.projection[10] = -1.0f; s.projection[11] = 1.0f; s.projection[14] = -0.2f;
    s.ambient[0] = 0.01f; s.ambient[1] = 0.02f; s.ambient[2] = 0.03f;
    s.environment[0] = 0.5f; s.environment[1] = 0.6f; s.environment[2] = 0.7f; s.environment[3] = 1.0f;
    s.sunColor[0] = 1.0f; s.sunColor[1] = 0.9f; s.sunColor[2] = 0.8f; s.sunColor[3] = 0.5f;
    s.sunDirection[0] = 0.0f; s.sunDirection[1] = -1.0f; s.sunDirection[2] = 0.0f;
    s.fog[0] = 0.4f; s.fog[1] = 0.5f; s.fog[2] = 0.6f;
    s.rain = 0.25f; s.wetness = 0.1f; s.fogDensity = 0.02f;
    s.sunActive = 1;

    level_lighting::Light point{};
    point.kind = level_lighting::Kind::Point;
    point.shadow = 0;
    point.position[0] = 1; point.position[1] = 2; point.position[2] = 3;
    point.range = 10.0f;
    point.invRange2 = 1.0f / ((0.95f * 10.0f) * (0.95f * 10.0f));
    point.color[0] = 1.0f; point.color[1] = 0.5f; point.color[2] = 0.25f;
    point.specular = 0.5f;
    point.lod = 1.0f;
    level_lighting::Light spot{};
    spot.kind = level_lighting::Kind::Spot;
    spot.shadow = 0;
    spot.position[0] = -1; spot.position[1] = 4; spot.position[2] = 0;
    spot.direction[0] = 0; spot.direction[1] = 0; spot.direction[2] = -1;
    spot.cosHalf = 0.9f;
    spot.range = 20.0f;
    spot.invRange2 = 1.0f / ((0.95f * 20.0f) * (0.95f * 20.0f));
    spot.color[0] = 0.8f; spot.color[1] = 0.8f; spot.color[2] = 0.8f;
    spot.specular = 0.4f;
    spot.lod = 0.5f;

    level_lighting::Light shadowed{};
    shadowed.kind = level_lighting::Kind::OmniFace;
    shadowed.shadow = 1;
    shadowed.position[0] = 0; shadowed.position[1] = 1; shadowed.position[2] = 0;
    shadowed.direction[0] = 1; shadowed.direction[1] = 0; shadowed.direction[2] = 0;
    shadowed.cosHalf = 0.0f;
    shadowed.range = 30.0f;
    shadowed.invRange2 = 1.0f / ((0.95f * 30.0f) * (0.95f * 30.0f));
    shadowed.color[0] = 0.6f; shadowed.color[1] = 0.6f; shadowed.color[2] = 0.6f;
    shadowed.specular = 0.3f;
    shadowed.lod = 0.8f;

    s.lights.push_back(shadowed);
    s.lights.push_back(point);
    s.lights.push_back(spot);
    return s;
}

} // namespace

TEST(LevelLightInputsStartup, VulkanHandsRequestIsAccepted)
{
    const auto request = Select(kVkHands);
    CHECK(request.error == nullptr);
    CHECK(request.mode == Mode::game);
    CHECK(request.hands);
    CHECK(request.lightInputs);
}

TEST(LevelLightInputsStartup, MatchedR4ControlRequestIsAccepted)
{
    const auto request = Select(kR4Hands);
    CHECK(request.error == nullptr);
    CHECK(request.hands);
    CHECK(request.lightInputs);
    CHECK(request.matchedRigidControl());
}

TEST(LevelLightInputsStartup, RejectsOrphanDuplicateAndMissingReplayTokens)
{
    // Orphan: no -level_hands.
    {
        const auto request = Select({L"-renderer_r5_vk", L"-level_light_inputs",
            L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"});
        CHECK(request.mode == Mode::invalid);
        CHECK(request.error != nullptr);
        CHECK(!request.lightInputs);
    }
    // Duplicate switch.
    {
        std::initializer_list<const wchar_t*> args = {L"-renderer_r5_vk", L"-start", L"server(escape)",
            L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
            L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
            L"-level_light_inputs", L"-level_light_inputs",
            L"-immersion_reference", L"-immersion_sim", L"-immersion_replay"};
        const auto request = Select(args);
        CHECK(request.mode == Mode::invalid);
        CHECK(!request.lightInputs);
    }
    // Missing -immersion_replay.
    {
        std::initializer_list<const wchar_t*> args = {L"-renderer_r5_vk", L"-start", L"server(escape)",
            L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
            L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
            L"-level_light_inputs", L"-immersion_reference", L"-immersion_sim"};
        const auto request = Select(args);
        CHECK(request.mode == Mode::invalid);
        CHECK(!request.lightInputs);
    }
    // Duplicate -immersion_reference.
    {
        std::initializer_list<const wchar_t*> args = {L"-renderer_r5_vk", L"-start", L"server(escape)",
            L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
            L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands",
            L"-level_light_inputs", L"-immersion_reference", L"-immersion_reference",
            L"-immersion_sim", L"-immersion_replay"};
        const auto request = Select(args);
        CHECK(request.mode == Mode::invalid);
        CHECK(!request.lightInputs);
    }
}

TEST(LevelLightInputsStartup, HandsWithoutLightInputsStaysUnchanged)
{
    std::initializer_list<const wchar_t*> args = {L"-renderer_r5_vk", L"-start", L"server(escape)",
        L"-vk_live", L"-vk_world", L"-vk_textures", L"-vk_surface", L"-vk_foliage",
        L"-vk_atmosphere", L"-vk_rigid", L"-vk_skin", L"-level_hands"};
    const auto request = Select(args);
    CHECK(request.error == nullptr);
    CHECK(request.hands);
    CHECK(!request.lightInputs);
}

TEST(LevelLightInputsRows, SummaryCountsAndDigest)
{
    const level_lighting::Stream s = sampleStream();
    CHECK(level_lighting::validate(s));
    const std::string line = vk_lighting::lightLine(7, s);
    // point=1 spot=1 shadowed=1, digest recomputed independently below.
    const std::string prefix = "LEVELLIGHT 7 main 1 1 1 ";
    CHECK(line.compare(0, prefix.size(), prefix) == 0);
    CHECK(line.size() == prefix.size() + 16);
    for (size_t i = prefix.size(); i < line.size(); ++i)
    {
        const char c = line[i];
        CHECK((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
    }
    // The digest in the row equals level_lighting::digest.
    char expected[17];
    std::snprintf(expected, sizeof(expected), "%016llx", static_cast<unsigned long long>(level_lighting::digest(s)));
    CHECK(line.substr(prefix.size()) == expected);
}

TEST(LevelLightInputsRows, ReceiptChunksAreContiguous16WordRows)
{
    const level_lighting::Stream s = sampleStream();
    const auto lines = vk_lighting::dataLines(3, s);
    const size_t words = 58u + 16u * s.lights.size(); // 106 words -> 6+6+... chunks of 16
    CHECK(words == 106u);
    CHECK(lines.size() == (words + vk_lighting::kChunkWords - 1) / vk_lighting::kChunkWords);
    uint32_t expectedOffset = 0;
    size_t total = 0;
    for (const std::string& line : lines)
    {
        const std::string prefix = "LEVELLIGHTDATA 3 main " + std::to_string(expectedOffset) + " ";
        CHECK(line.compare(0, prefix.size(), prefix) == 0);
        const size_t count = (line.size() - prefix.size() + 8) / 9; // " 8hex" per word
        CHECK(count >= 1 && count <= 16);
        total += count;
        expectedOffset += static_cast<uint32_t>(count);
    }
    CHECK(total == words);
}

TEST(LevelLightInputsRows, BootAndErrorRows)
{
    CHECK(vk_lighting::bootLine(9) == "LEVELLIGHTBOOT 9 main");
    CHECK(vk_lighting::errorLine("null_sun") == "LEVELLIGHT error null_sun");
    CHECK(vk_lighting::errorLine(nullptr) == "LEVELLIGHT error unknown");
}

// ---- N7.1 boot fixes (Claude Sonnet 5.5, claude-sonnet-5-5, 14 December 2026) ----

TEST(LevelLightInputsBoot, NativeInvalidSectorMapsToMinusOne)
{
    int64_t out = 123;
    CHECK(vk_lighting::sectorToSigned(UINT64_MAX, out));
    CHECK(out == -1);
    CHECK(out == level_live::kUnknownSector);
    // The engine's size_t sector id (x64) and any narrower unsigned type use their own maximum.
    out = 123;
    CHECK(vk_lighting::sectorToSigned(static_cast<size_t>(-1), out));
    CHECK(out == -1);
    out = 123;
    CHECK(vk_lighting::sectorToSigned(UINT32_MAX, out));
    CHECK(out == -1);
}

TEST(LevelLightInputsBoot, ValidSectorIdsKeepTheirValue)
{
    const uint64_t ids[] = {0u, 1u, 17u, 4096u, 0xFFFFFFFEull, 0xFFFFFFFFull, 0x100000000ull,
        static_cast<uint64_t>(INT64_MAX)};
    for (uint64_t id : ids)
    {
        int64_t out = -7;
        CHECK(vk_lighting::sectorToSigned(id, out));
        CHECK(out == static_cast<int64_t>(id));
    }
    // A sector id narrowed to 32 bits before the comparison is NOT the sentinel at
    // native width: this is the bug (4294967295 logged instead of -1) in one line.
    int64_t out = 0;
    CHECK(vk_lighting::sectorToSigned(static_cast<uint64_t>(static_cast<uint32_t>(UINT64_MAX)), out));
    CHECK(out == 4294967295ll);
}

TEST(LevelLightInputsBoot, UnrepresentableSectorFailsClosed)
{
    int64_t out = 5;
    CHECK(!vk_lighting::sectorToSigned(static_cast<uint64_t>(INT64_MAX) + 1u, out));
    CHECK(!vk_lighting::sectorToSigned(UINT64_MAX - 1u, out));
}

TEST(LevelLightInputsBoot, BootPredicateAcceptsOnlyTheLoadingView)
{
    int64_t sector = 0;
    CHECK(vk_lighting::sectorToSigned(UINT64_MAX, sector)); // INVALID_SECTOR_ID at native width
    const uint32_t play = level_live::kUnavailablePlay;
    // The pilot case: first view of generation 1, no device number involved.
    CHECK(vk_lighting::bootCandidate(0, 1, play, sector, false, true, true));
    CHECK(vk_lighting::bootCandidate(1, 2, play, sector, false, true, true));
    // Not the first main view of the generation.
    CHECK(!vk_lighting::bootCandidate(1, 1, play, sector, false, true, true));
    // A real sector, a real play, a sampled view, a non-affine tail or a perspective projection never qualify.
    CHECK(!vk_lighting::bootCandidate(0, 1, play, 0, false, true, true));
    CHECK(!vk_lighting::bootCandidate(0, 1, 0, sector, false, true, true));
    CHECK(!vk_lighting::bootCandidate(0, 1, play, sector, true, true, true));
    CHECK(!vk_lighting::bootCandidate(0, 1, play, sector, false, false, true));
    CHECK(!vk_lighting::bootCandidate(0, 1, play, sector, false, true, false));
    // The narrowed sentinel (the former bug) is a real sector: not boot, so it
    // would have fallen into the regular path and failed projection_not_perspective.
    int64_t narrowed = 0;
    CHECK(vk_lighting::sectorToSigned(static_cast<uint64_t>(static_cast<uint32_t>(UINT64_MAX)), narrowed));
    CHECK(!vk_lighting::bootCandidate(0, 1, play, narrowed, false, true, true));
}

TEST(LevelLightInputsBoot, BootViewRowMatchesTheStrictViewGrammar)
{
    level_view::Draw draws[2]{};
    draws[0].visual = 3;
    draws[0].indexCount = 36;
    draws[1].visual = 9;
    draws[1].indexCount = 12;
    float vp[16] = {
        0.5f, 0.0f, 0.5f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        -0.5f, 0.0f, 0.5f, 0.0f,
        2.0f, -3.0f, 4.0f, 1.0f};
    const std::string row = vk_lighting::bootViewLine(29, 1, 1920, 1080, draws, 2, vp);
    // Exactly the unchanged formatViewLine with play UINT32_MAX, sector -1, main.
    CHECK(row == level_live::formatViewLine(29, 0xFFFFFFFFu, false, -1, 1, 1920, 1080, draws, 2, vp));
    const std::string prefix = "LEVELIVE view 29 4294967295 main -1 1 1920 1080 2 ";
    CHECK(row.compare(0, prefix.size(), prefix) == 0);
    char digest[17];
    std::snprintf(digest, sizeof(digest), "%016llx", static_cast<unsigned long long>(level_live::hashDraws(draws, 2)));
    CHECK(row.compare(prefix.size(), 16, digest) == 0);
    // 27 tokens: LEVELIVE view dev play main sector gen w h draws digest + 16 VP words.
    size_t tokens = 0;
    for (size_t i = 0; i < row.size(); ++i)
        if (row[i] != ' ' && (i == 0 || row[i - 1] == ' '))
            ++tokens;
    CHECK(tokens == 27u);
    // The VP tail words [3,7,11,15] of the validator's boot check are 0,0,0,1 in the row.
    CHECK(row.size() >= 8 * 16 + 15);
    const std::string vpText = row.substr(row.size() - (16 * 8 + 15));
    CHECK(vpText.compare(0, 8, "3f000000") == 0); // 0.5f
    CHECK(vpText.substr(vpText.size() - 8) == "3f800000"); // 1.0f at [15]
    // The orphan guard of the validator: the pair is exactly these two lines.
    CHECK(vk_lighting::bootLine(29) == "LEVELLIGHTBOOT 29 main");
}

TEST(LevelLightInputsBoot, ArmedFirstLoadLeavesTheSectorLookupToR4)
{
    // Default (unarmed) routes keep the forced lookup at load, first load or reload.
    CHECK(vk_lighting::forceSectorLookupAtLoad(false, false));
    CHECK(vk_lighting::forceSectorLookupAtLoad(false, true));
    // Armed first load: R4's own post-precache request is the only one.
    CHECK(!vk_lighting::forceSectorLookupAtLoad(true, false));
    // Armed reload of a running level keeps the real gameplay sector.
    CHECK(vk_lighting::forceSectorLookupAtLoad(true, true));
}

TEST(LevelLightInputsBoot, ProjectionDiagnosisRowIsBoundedAndPathless)
{
    float identity[16] = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f};
    const std::string row = vk_lighting::projectionDiagLine(29, "projection_not_perspective", 1, 0,
        level_live::kUnavailablePlay, 15, false, true, true, identity);
    const std::string diagPrefix = "! R5VK light projection diagnosis dev=29 ";
    CHECK(row.compare(0, diagPrefix.size(), diagPrefix) == 0);
    CHECK(row.find("token=projection_not_perspective") != std::string::npos);
    CHECK(row.find("generation=1 firstMainGenDone=0 play=4294967295 sector=15 sampled=0 vpAffine=1 identityProjection=1") != std::string::npos);
    // Sector 15 is the only unmet boot condition here.
    CHECK(row.find("bootFirstMain=1 bootPlay=1 bootSector=0") != std::string::npos);
    // Words 0, 5, 10, 11, 14, 15 of the identity: 1, 1, 1, 0, 0, 1 as hex.
    CHECK(row.size() >= 6 * 8 + 5);
    CHECK(row.compare(row.size() - (6 * 8 + 5), std::string::npos,
        "3f800000,3f800000,3f800000,00000000,00000000,3f800000") == 0);
    CHECK(row.size() < 400u);
    CHECK(row.find('\\') == std::string::npos);
    CHECK(row.find(':') == std::string::npos); // no drive or path text
    // Not a LEVELLIGHT row: the strict row grammar is untouched.
    CHECK(row.compare(0, 11, "LEVELLIGHT ") != 0);
    CHECK(vk_lighting::projectionDiagLine(1, nullptr, 2, 2, 3, -1, true, false, false, identity).find("token=unknown") != std::string::npos);
}
