// -immersion_reference seeds take the fixed-clock time, not the device frame.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

#include <filesystem>
#include <fstream>
#include <string>

namespace
{
constexpr uint32_t kGoal[3] = {0x3f800000u, 0x40000000u, 0xc0400000u};

uint32_t offset(uint32_t input) { return pipdlssg::ReferenceUnstuckOffset(input, 1234u, 2u, kGoal, 700u); }
} // namespace

TEST(ReferenceSeed, SameTimeGivesSameSeedOnAnyFrame)
{
    for (uint32_t t = 10000; t < 10500; t += 10)
    {
        CHECK_EQ(pipdlssg::ReferenceTick(31, t), pipdlssg::ReferenceTick(29, t));
        CHECK_EQ(offset(pipdlssg::ReferenceTick(31, t)), offset(pipdlssg::ReferenceTick(29, t)));
    }
    // The old input, the frame number, does not: R4 runs two frames ahead.
    uint32_t differing = 0;
    for (uint32_t frame = 29; frame < 129; ++frame)
        differing += offset(frame + 2) != offset(frame) ? 1u : 0u;
    CHECK(differing > 90u);
}

TEST(ReferenceSeed, DifferentTimeGivesDifferentSeed)
{
    uint32_t differing = 0;
    for (uint32_t t = 10000; t < 11000; t += 10)
        differing += offset(pipdlssg::ReferenceTick(31, t)) != offset(pipdlssg::ReferenceTick(31, t + 10)) ? 1u : 0u;
    CHECK(differing > 90u);
}

// The engine calls cannot be linked here, so the call sites are read: none may
// hand a seed function the device frame.
TEST(ReferenceSeed, NoSeedCallTakesTheDeviceFrame)
{
    const std::filesystem::path engine = std::filesystem::path(__FILE__).parent_path() / ".." / "ogsr_engine";
    const struct { const char* file; const char* call; int calls; } sites[] = {
        {"xrGame/ik/IKLimb.cpp", "reference_unstuck_offset(", 2},
        {"xrGame/ParticlesObject.cpp", "particle_reference_seed(", 3},
        {"Layers/xrRender/HOM.cpp", "hom_tri_skip_delay(", 2},
        {"Layers/xrRender/HOM.cpp", "hom_vis_retest_delay(", 2},
        {"Layers/xrRender/LightTrack.cpp", "cros_tick_delay(", 7},
        {"Layers/xrRenderPC_R4/light_vis.cpp", "vis_retest_delay(", 4},
        {"xrGame/ActorAnimation.cpp", "gait_ref_first_foot_draw(", 2},
    };
    for (const auto& site : sites)
    {
        std::ifstream in(engine / site.file);
        CHECK(static_cast<bool>(in));
        int calls = 0;
        for (std::string line; std::getline(in, line);)
            if (line.find(site.call) != std::string::npos)
            {
                ++calls;
                CHECK(line.find("Device.dwFrame") == std::string::npos);
                // A definition names the parameter; a call passes the tick.
                if (line.find("u32 frame") == std::string::npos && line.find("u32 tick") == std::string::npos)
                    CHECK(line.find("ReferenceTick()") != std::string::npos);
            }
        CHECK_EQ(calls, site.calls);
    }
}

// Skeleton bounds take no seed in reference mode: they are recomputed on every calculation.
TEST(ReferenceSeed, SkeletonBoundsAreRecomputedOnEveryReferenceCalculation)
{
    std::ifstream in(std::filesystem::path(__FILE__).parent_path() / ".." / "ogsr_engine" / "Layers" / "xrRender" / "SkeletonRigid.cpp");
    CHECK(static_cast<bool>(in));
    int gates = 0;
    for (std::string line; std::getline(in, line);)
        gates += line.find("if (reference || UCalc_Visibox >= psSkeletonUpdate)") != std::string::npos ? 1 : 0;
    CHECK_EQ(gates, 1);
}

// The bullet job draws from its own stream, and a ray test does not repose a drawn skeleton.
TEST(ReferenceSeed, WorkerJobAndRayTestGuardsArePresent)
{
    const std::filesystem::path engine = std::filesystem::path(__FILE__).parent_path() / ".." / "ogsr_engine";
    const struct { const char* file; const char* line; } sites[] = {
        {"xrGame/Level_Bullet_Manager.cpp", "const CReferenceRng ref_rng(immersion_sim::ReferenceBulletSeed + ImmersionReplay::ReferenceTick());"},
        {"xr_3da/xr_collide_form.cpp", "if (!(vk_startup::options.pinsReferencePose() && ImmersionReplay::ReferenceActive()))"},
        {"xr_3da/device.cpp", "const CReferenceRng ref_rng(immersion_sim::ReferenceSeqParallelSeed + ImmersionReplay::ReferenceTick());"},
        {"xr_3da/device.cpp", "const CReferenceRng ref_rng(immersion_sim::ReferenceSeqFrameSeed + ImmersionReplay::ReferenceTick());"},
        {"xrGame/CustomMonster.cpp", "const CReferenceRng ref_rng(immersion_sim::ReferenceVisionSeed + ImmersionReplay::ReferenceTick() + ID());"},
        {"xrGame/vision_client.cpp", "const CReferenceRng ref_rng(immersion_sim::ReferenceVisionSeed + ImmersionReplay::ReferenceTick() + m_object->ID());"},
        {"xrGame/CustomMonster.cpp", "RunReferenceInline(vision);"},
        {"xrGame/vision_client.cpp", "RunReferenceInline(vision);"},
        {"Layers/xrRender/r__dsgraph_build.cpp", "const bool leftover = ImmersionReplay::ReferenceActive() &&"},
        {"xrGame/PHElement.cpp", "m_SelfID = kUnboundElementId;"},
    };
    for (const auto& site : sites)
    {
        std::ifstream in(engine / site.file);
        CHECK(static_cast<bool>(in));
        int found = 0;
        for (std::string line; std::getline(in, line);)
            found += line.find(site.line) != std::string::npos ? 1 : 0;
        CHECK_EQ(found, 1);
    }
}
