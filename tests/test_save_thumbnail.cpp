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
}
