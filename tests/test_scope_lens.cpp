// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code), Vulkan N7 worker B
#include "mini_test.h"
#include "../ogsr_engine/Include/pip_dlssg_math.h"

using pipdlssg::ScopeLens;
using pipdlssg::scopeLens;
using pipdlssg::hudPartListed;
using pipdlssg::hudPartsField;

TEST(ScopeLens, ExactShaderNamesOnly)
{
    CHECK(scopeLens("3dss_lplanes") == ScopeLens::hud);
    CHECK(scopeLens("3dss_base") == ScopeLens::hud);
    CHECK(scopeLens("3dss_reticle") == ScopeLens::distort);
    CHECK(scopeLens("3dss_reticle_susat") == ScopeLens::none);
    CHECK(scopeLens("3dss") == ScopeLens::none);
    CHECK(scopeLens("models_collimsight") == ScopeLens::none);
    CHECK(scopeLens(nullptr) == ScopeLens::none);
}

TEST(ScopeLens, HudPartsLeaveOutWhatVulkanSkips)
{
    CHECK(hudPartListed(ScopeLens::none, false));
    CHECK(!hudPartListed(ScopeLens::hud, false));
    CHECK(!hudPartListed(ScopeLens::none, true));
    CHECK(!hudPartListed(ScopeLens::hud, true));
}

TEST(ScopeLens, HudPartsFieldRefusesAListTooLongForTheLog)
{
    CHECK_EQ(std::string(hudPartsField(std::string(3500, 'a'))).size(), size_t(3500));
    CHECK_EQ(std::string(hudPartsField(std::string(3501, 'a'))), std::string("TOO_LONG"));
}
