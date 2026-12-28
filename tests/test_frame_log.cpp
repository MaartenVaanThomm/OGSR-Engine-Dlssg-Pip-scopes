// Author: Claude Sonnet 5.6.
#include "mini_test.h"

#include "../ogsr_engine/Include/vk_frame_log.h"

static bool requested(const wchar_t* one) {
    const wchar_t* args[] = {L"xrEngine.exe", L"-renderer_r5_vk", one};
    return vk_frame_log::requested(args, 3);
}

TEST(FrameLog, OnWithTheSwitchOrValidation)
{
    CHECK(requested(L"-r5_frame_log"));
    CHECK(requested(L"-vk_validation"));
}

TEST(FrameLog, OffWithoutEitherAndOnLongerSwitches)
{
    CHECK(!requested(L"-vk_live"));
    CHECK(!requested(L"-r5_frame_logger"));
    CHECK(!requested(L"-r5_frame_log=0"));
    CHECK(!requested(L"-vk_validation_off"));
    CHECK(!requested(L"r5_frame_log"));
}
