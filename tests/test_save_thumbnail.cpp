#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

// A save before the first present after vid_restart keeps going without a
// thumbnail. Claude Sonnet 5.6 (Claude Code).

TEST(SaveThumbnail, OnlyAMissingImageDuringASaveIsSkipped) {
    const long noImage = static_cast<long>(0x8000FFFFu); // E_UNEXPECTED
    CHECK(pipdlssg::SkipSaveThumbnail(true, noImage));
    CHECK(!pipdlssg::SkipSaveThumbnail(false, noImage));
    CHECK(!pipdlssg::SkipSaveThumbnail(true, 0));
    CHECK(!pipdlssg::SkipSaveThumbnail(true, static_cast<long>(0x887A0005u)));
    // A captured image with no world frame since the reset is not used.
    CHECK(pipdlssg::SkipSaveThumbnail(true, 0, false));
    CHECK(!pipdlssg::SkipSaveThumbnail(false, 0, false));
    CHECK(!pipdlssg::SkipSaveThumbnail(true, static_cast<long>(0x887A0005u), false));
}

TEST(SaveThumbnail, F12SkipsOnlyTheMissingFirstPresent) {
    constexpr long noImage = static_cast<long>(0x8000FFFFu);
    CHECK(pipdlssg::SkipNormalScreenshot(true, noImage, true));
    CHECK(!pipdlssg::SkipNormalScreenshot(true, noImage, false));
    CHECK(!pipdlssg::SkipNormalScreenshot(false, noImage, true));
    CHECK(!pipdlssg::SkipNormalScreenshot(true, 0, true));
    CHECK(!pipdlssg::SkipNormalScreenshot(true, static_cast<long>(0x887A0005u), true));
}

// Lead 45E: a fold from before the reset does not count.
TEST(SaveThumbnail, OldExposureDoesNotCountAfterReset) {
    CHECK(!pipdlssg::ExposureAfterReset(true, 395u, 398u));
    CHECK(!pipdlssg::ExposureAfterReset(false, 398u, 398u));
    CHECK(pipdlssg::ExposureAfterReset(true, 398u, 398u));
}
