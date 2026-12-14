// Author: Claude Sonnet 5.5 (claude-sonnet-5-5)
#include "mini_test.h"

#include "../ogsr_engine/Include/immersion_sim_clock.h"
#include "../ogsr_engine/Include/vk_reference_pose.h"

#include <cstdint>

using namespace vk_reference_pose;

namespace
{
constexpr std::uint32_t Seed = immersion_sim::Seed;
}

TEST(VkReferencePose, GateRequiresReferenceAndMatchedOrVulkanRigid)
{
    //            reference matched rigid  modeIsR4
    CHECK(Active(true, true, true, true));    // matched opaque R4 control
    CHECK(Active(true, false, true, false));  // Vulkan rigid
    CHECK(!Active(true, false, true, true));  // R4 rigid without the control flag
    CHECK(!Active(true, false, false, false)); // Vulkan without rigid
    CHECK(!Active(true, false, false, true));  // ordinary R4
    CHECK(!Active(false, true, true, true));   // no reference
    CHECK(!Active(false, false, true, false));
    CHECK(!Active(false, false, false, true));
}

TEST(VkReferencePose, ChoiceIsReproducible)
{
    for (std::uint32_t id = 0; id < 64; ++id)
        for (std::uint32_t frame = 0; frame < 64; ++frame)
            CHECK_EQ(IdleBit(Seed, CrouchIdleSite, id, frame), IdleBit(Seed, CrouchIdleSite, id, frame));
    volatile std::uint32_t id = 1234u; // keep the check out of constant folding
    CHECK_EQ(IdleBit(Seed, CrouchIdleSite, id, 87u), IdleBit(Seed, CrouchIdleSite, id, 87u));
}

TEST(VkReferencePose, BothValuesAcrossIdsAndFrames)
{
    int ones = 0, total = 0;
    bool idZero = false, idOne = false;
    for (std::uint32_t id = 1; id <= 100; ++id)
    {
        bool z = false, o = false;
        for (std::uint32_t frame = 0; frame < 200; ++frame)
        {
            const int b = IdleBit(Seed, CrouchIdleSite, id, frame);
            CHECK(b == 0 || b == 1);
            (b ? o : z) = true;
            ones += b;
            ++total;
        }
        CHECK(z && o); // each object sees both values over frames
        idZero = idZero || IdleBit(Seed, CrouchIdleSite, id, 87u) == 0;
        idOne = idOne || IdleBit(Seed, CrouchIdleSite, id, 87u) == 1;
    }
    CHECK(idZero && idOne); // one frame, both values across IDs
    CHECK(ones > total * 45 / 100 && ones < total * 55 / 100);
}

TEST(VkReferencePose, InputsChangeTheHash)
{
    int idDiff = 0, frameDiff = 0, siteDiff = 0, seedDiff = 0;
    for (std::uint32_t i = 0; i < 256; ++i)
    {
        idDiff += IdleBit(Seed, CrouchIdleSite, i, 5u) != IdleBit(Seed, CrouchIdleSite, i + 1000u, 5u);
        frameDiff += IdleBit(Seed, CrouchIdleSite, 7u, i) != IdleBit(Seed, CrouchIdleSite, 7u, i + 1000u);
        siteDiff += IdleBit(Seed, CrouchIdleSite, i, 5u) != IdleBit(Seed, CrouchIdleSite + 1, i, 5u);
        seedDiff += IdleBit(Seed, CrouchIdleSite, i, 5u) != IdleBit(Seed ^ 1u, CrouchIdleSite, i, 5u);
    }
    CHECK(idDiff > 0 && frameDiff > 0 && siteDiff > 0 && seedDiff > 0);
}

TEST(VkReferencePose, ConfiguredChoiceIsKeptOnEveryPath)
{
    for (int cfg = 0; cfg <= 1; ++cfg)
        for (int drawn = 0; drawn <= 1; ++drawn)
            for (int active = 0; active <= 1; ++active)
                CHECK_EQ(ResolveCrouchState(cfg, drawn, active != 0, Seed, 42u, 87u), cfg);
}

TEST(VkReferencePose, OrdinaryAndNonMatchedModesKeepTheDrawnValue)
{
    for (std::uint32_t id = 1; id < 50; ++id)
        for (std::uint32_t frame = 0; frame < 50; ++frame)
            for (int drawn = 0; drawn <= 1; ++drawn)
            {
                CHECK_EQ(ResolveCrouchState(-1, drawn, Active(false, false, false, true), Seed, id, frame), drawn); // default R4
                CHECK_EQ(ResolveCrouchState(-1, drawn, Active(true, false, false, true), Seed, id, frame), drawn);  // reference, not matched
                CHECK_EQ(ResolveCrouchState(-1, drawn, Active(true, false, true, true), Seed, id, frame), drawn);   // R4 rigid, no control
                CHECK_EQ(ResolveCrouchState(-1, drawn, Active(false, false, true, false), Seed, id, frame), drawn); // Vulkan rigid, no reference
            }
}

TEST(VkReferencePose, MatchedModesIgnoreTheRandomDrawAndTheRenderer)
{
    // R4 control and Vulkan rigid pass different gate inputs but get the same bit for the same
    // seed/ID/frame, whatever the (stream-dependent) draw was.
    volatile bool ref = true; // runtime inputs, not constant-folded
    const bool r4Control = Active(ref, true, true, true);
    const bool vulkan = Active(ref, false, true, false);
    CHECK(r4Control && vulkan);
    for (std::uint32_t id = 1; id < 100; ++id)
        for (std::uint32_t frame = 0; frame < 100; ++frame)
        {
            const int a = ResolveCrouchState(-1, 0, r4Control, Seed, id, frame);
            const int b = ResolveCrouchState(-1, 1, vulkan, Seed, id, frame);
            CHECK_EQ(a, b);
            CHECK_EQ(a, IdleBit(Seed, CrouchIdleSite, id, frame));
        }
}
