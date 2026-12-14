#include "mini_test.h"
#include "../ogsr_engine/Include/vk_walk_telemetry.h"

#include <limits>
#include <string>

// N5.1 walk telemetry formatting and finiteness unit tests.
// Author: Gemini 4 Hydrogen (Medium), December 2026.

TEST(VkWalk, FiniteSampleFormatsCanonicalRow)
{
    vk_walk::Sample s{};
    s.dev = 42u;
    s.ready = true;
    s.alive = true;
    s.paused = false;
    s.precache = 0u;
    s.sector = 15;
    s.mstate = 0x00000001u;
    s.hasActor = true;
    s.actorPos[0] = -246.7260f;
    s.actorPos[1] = -19.5321f;
    s.actorPos[2] = -141.0000f;
    s.camPos[0] = -246.7260f;
    s.camPos[1] = -17.8500f;
    s.camPos[2] = -141.0000f;
    s.camDir[0] = 0.0000f;
    s.camDir[1] = 0.0000f;
    s.camDir[2] = 1.0000f;
    s.hasRange = true;
    s.forwardRange = 12.3456f;

    CHECK(vk_walk::isFinite(s));
    const std::string line = vk_walk::formatLine(s);
    CHECK(line == "VKWALK dev=42 ready=1 alive=1 paused=0 precache=0 finite=1 sector=15 mstate=0x00000001 actor=-246.7260,-19.5321,-141.0000 cam=-246.7260,-17.8500,-141.0000 dir=0.0000,0.0000,1.0000 range=12.3456");
}

TEST(VkWalk, RejectsMissingActorAndNonFiniteCoordinates)
{
    vk_walk::Sample s{};
    s.dev = 7u;
    s.ready = false;
    s.alive = false;
    s.paused = true;
    s.precache = 59u;
    s.sector = -1;
    s.hasActor = false;
    s.camPos[0] = 1.0f;
    s.camPos[1] = 2.0f;
    s.camPos[2] = 3.0f;
    s.camDir[0] = 0.0f;
    s.camDir[1] = 0.0f;
    s.camDir[2] = 1.0f;
    s.hasRange = false;

    CHECK(!vk_walk::isFinite(s));
    const std::string missingActor = vk_walk::formatLine(s);
    CHECK(missingActor == "VKWALK dev=7 ready=0 alive=0 paused=1 precache=59 finite=0 sector=-1 mstate=0x00000000 actor=none cam=1.0000,2.0000,3.0000 dir=0.0000,0.0000,1.0000 range=none");

    s.hasActor = true;
    s.actorPos[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!vk_walk::isFinite(s));
    CHECK(vk_walk::formatLine(s).find("finite=0") != std::string::npos);
    CHECK(vk_walk::formatLine(s).find("actor=none") != std::string::npos);

    s.actorPos[0] = 0.0f;
    s.hasRange = true;
    s.forwardRange = -1.0f;
    CHECK(!vk_walk::isFinite(s));
    CHECK(vk_walk::formatLine(s).find("range=none") != std::string::npos);
}
