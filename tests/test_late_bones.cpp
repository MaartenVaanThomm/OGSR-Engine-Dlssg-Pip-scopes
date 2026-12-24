// -immersion_reference watch: a skeleton recalculated after its draw in the same frame.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

#include <cstring>

TEST(LateBones, CalcBeforeDrawIsSilent)
{
    pipdlssg::LateBoneMark mark;
    CHECK(mark.Recalculated(0) == nullptr);
    CHECK(mark.Recalculated(31) == nullptr);
    mark.Drawn(31, "r4_main");
    CHECK(mark.Recalculated(32) == nullptr);
}

TEST(LateBones, CalcAfterDrawInSameFrameNamesPassOnce)
{
    pipdlssg::LateBoneMark mark;
    mark.Drawn(31, "r4_shadow");
    mark.Drawn(31, "r4_main");
    const char* pass = mark.Recalculated(31);
    CHECK(pass != nullptr && std::strcmp(pass, "r4_main") == 0);
    CHECK(mark.Recalculated(31) == nullptr);
    mark.Drawn(31, "vk_skin");
    CHECK(mark.Recalculated(31) != nullptr);
}
