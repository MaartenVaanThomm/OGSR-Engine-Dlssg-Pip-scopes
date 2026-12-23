#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

using namespace pipdlssg;

TEST(PipSunFrustum, NeedsAllFourConditions)
{
    CHECK(PipSunUseTightFrustum(true, true, false, true));
    CHECK(!PipSunUseTightFrustum(false, true, false, true)); // cvar 0: today's path
    CHECK(!PipSunUseTightFrustum(true, false, false, true)); // main pass unchanged
    CHECK(!PipSunUseTightFrustum(true, true, true, true)); // shared sun maps: nothing to build
    CHECK(!PipSunUseTightFrustum(true, true, false, false)); // item 1 fell back: today's path
}

TEST(PipSunFrustum, CvarOffIsIdenticalToToday)
{
    // With the cvar at 0 every other combination must also stay off.
    for (bool renderingPip : {false, true})
        for (bool shareSun : {false, true})
            for (bool tightTaken : {false, true})
                CHECK(!PipSunUseTightFrustum(false, renderingPip, shareSun, tightTaken));
}

TEST(PipSunFrustum, TightExtraPlanesDropCuboidTail)
{
    // edge/near planes + 4 cuboid planes: only the leading part is kept
    CHECK(PipSunTightExtraPlaneCount(9, 4) == 5);
    CHECK(PipSunTightExtraPlaneCount(6, 4) == 2);
    CHECK(PipSunTightExtraPlaneCount(4, 4) == 0); // cuboid planes only
    CHECK(PipSunTightExtraPlaneCount(0, 4) == 0); // early return: nothing
}

TEST(PipSunFrustum, AppendOnlyWhenAllFit)
{
    const int cap = 12; // FRUSTUM_MAXPLANES
    CHECK(PipSunCanAppendPlanes(9, 3, cap)); // exactly full
    CHECK(!PipSunCanAppendPlanes(9, 4, cap)); // one over: skip, never partial
    CHECK(!PipSunCanAppendPlanes(7, 6, cap)); // the 2 edge + 1 near + 4 cuboid case (14 > 12)
    CHECK(PipSunCanAppendPlanes(4, 5, cap));
    CHECK(!PipSunCanAppendPlanes(4, 0, cap)); // nothing to add
    CHECK(!PipSunCanAppendPlanes(12, 1, cap));
}
