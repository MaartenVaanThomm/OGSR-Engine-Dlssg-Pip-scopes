#include "mini_test.h"

#include "../ogsr_engine/Include/level_peaks.h"
#include "../ogsr_engine/Include/level_setting_rows.h"

#include <cstring>
#include <string>
#include <vector>

// N8 M4 A11 and A12.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
namespace {
std::vector<level_peaks::Row> g_rows;
bool g_pip = false;
void Collect(const level_peaks::Row& r) { g_rows.push_back(r); }
bool Pip() { return g_pip; }
void Fresh() {
    level_peaks::configure(&Collect, &Pip);
    level_peaks::flush(true);
    g_rows.clear();
    g_pip = false;
}
using level_peaks::List;

TEST(LevelPeaks, CapIsNotARefusalAndOneMoreIsLoggedAtOnceOnce) {
    Fresh();
    level_peaks::note(List::rigid, 2048, 4096);
    CHECK_EQ(g_rows.size(), 0u);
    level_peaks::note(List::rigid, 4096, 4096); // over the watch mark, not over the cap
    CHECK_EQ(g_rows.size(), 1u);
    CHECK(!g_rows[0].over);
    level_peaks::note(List::rigid, 4097, 4096); // boundary: the refused push
    CHECK_EQ(g_rows.size(), 2u);
    CHECK(g_rows[1].over);
    CHECK_EQ(g_rows[1].demand, 4097u);
    level_peaks::note(List::rigid, 4097, 4096);
    CHECK_EQ(g_rows.size(), 2u);
}

TEST(LevelPeaks, ViewsAreApartAndFinalFlushListsAllThenClears) {
    Fresh();
    level_peaks::note(List::skin, 10, 4096);
    g_pip = true;
    level_peaks::note(List::skin, 7, 4096);
    level_peaks::note(List::skin, 3, 4096); // not a new peak
    level_peaks::flush(true);
    CHECK_EQ(g_rows.size(), 2u);
    CHECK(!g_rows[0].pip && g_rows[0].demand == 10u && g_rows[0].final);
    CHECK(g_rows[1].pip && g_rows[1].demand == 7u);
    CHECK_EQ(std::strcmp(g_rows[0].list, "skin"), 0);
    g_rows.clear();
    level_peaks::flush(true);
    CHECK_EQ(g_rows.size(), 0u);
}

TEST(LevelPeaks, FrameFlushOnlyWhenGrownByAQuarter) {
    Fresh();
    level_peaks::note(List::ui, 100, 4096);
    level_peaks::flush(false);
    level_peaks::note(List::ui, 120, 4096);
    level_peaks::flush(false);
    CHECK_EQ(g_rows.size(), 1u);
    level_peaks::note(List::ui, 126, 4096);
    level_peaks::flush(false);
    CHECK_EQ(g_rows.size(), 2u);
}

std::vector<std::string> Due(level_setting_rows::Seen& seen, const level_setting_rows::Silent& s) {
    std::vector<std::string> out;
    level_setting_rows::silent(s, [&](const char* name, bool active, const std::string& value) {
        if (seen.due(name, active, value))
            out.push_back(std::string(name) + "=" + value);
    });
    return out;
}

TEST(LevelSettingRows, CompiledDefaultsGiveOnlyFrameGeneration) {
    level_setting_rows::Seen seen;
    level_setting_rows::Silent s; // compiled defaults: DLSS, DLAA, DLSS-G 2x
    s.dlssg = true;
    s.dlssSelected = true;
    const auto rows = Due(seen, s);
    CHECK_EQ(rows.size(), 1u);
    CHECK(rows[0] == "r_dlssg=2x");
}

TEST(LevelSettingRows, ReleaseValuesGiveNone) {
    level_setting_rows::Seen seen;
    level_setting_rows::Silent s; // n8.ltx: TAA, DLSS-G off
    CHECK_EQ(Due(seen, s).size(), 0u);
}

TEST(LevelSettingRows, EveryCommandHasItsOwnRow) {
    level_setting_rows::Seen seen;
    level_setting_rows::Silent s;
    s.dlssg = s.sunDetails = s.smapLowLod = s.wireframe = s.tessellation = true;
    s.grassShadows[0] = 2;
    s.bloomThreshold = 1;
    s.bloomSpeed = 50;
    s.parallaxRange = 90;
    s.anisoSmap = 4;
    s.dlssSelected = true;
    s.dlssQualityNative = s.dlssPresetDefault = false;
    s.scale3dss = 2;
    s.hudDrops1[0] = 5;
    s.hudDrops2[0] = 5;
    CHECK_EQ(Due(seen, s).size(), 15u);
    s.fsr3Selected = true;
    s.fsr3QualityNative = false;
    const auto more = Due(seen, s);
    CHECK_EQ(more.size(), 1u);
    CHECK(more[0].rfind("r_aa_fsr3_quality=", 0) == 0);
}

TEST(LevelSettingRows, ChangedValueOffOnAndReloadAreDueAgain) {
    level_setting_rows::Seen seen;
    level_setting_rows::Silent s;
    s.parallaxRange = 90;
    CHECK_EQ(Due(seen, s).size(), 1u);
    CHECK_EQ(Due(seen, s).size(), 0u);
    s.parallaxRange = 100;
    CHECK_EQ(Due(seen, s).size(), 1u);
    s.parallaxRange = 60;
    CHECK_EQ(Due(seen, s).size(), 0u);
    s.parallaxRange = 100;
    CHECK_EQ(Due(seen, s).size(), 1u);
    seen.reset();
    CHECK_EQ(Due(seen, s).size(), 1u);
}

TEST(LevelSettingRows, HudDropsNeedTheRaindropSetting) {
    level_setting_rows::Seen seen;
    level_setting_rows::Silent s;
    s.hudDrops1[0] = 5;
    s.hudRaindrops = false;
    CHECK_EQ(Due(seen, s).size(), 0u);
}
TEST(LevelPeaks, UnloadRowsCarryTheNameTakenWhileTheLevelLived) {
    Fresh();
    char name[] = "l01_escape";
    level_peaks::setLevel(name);
    level_peaks::note(List::rigid, 3, 4096);
    name[0] = 'x'; // the level and its name are gone by the unload flush
    level_peaks::flush(true);
    CHECK_EQ(g_rows.size(), 1u);
    CHECK_EQ(std::strcmp(g_rows[0].level, "l01_escape"), 0);
    level_peaks::setLevel(nullptr);
    g_rows.clear();
    level_peaks::note(List::rigid, 3, 4096);
    level_peaks::flush(true);
    CHECK_EQ(std::strcmp(g_rows[0].level, "none"), 0);
}

TEST(LevelPeaks, NoSinkCollectsNothing) {
    Fresh();
    level_peaks::configure(nullptr, &Pip);
    level_peaks::note(List::rigid, 5000, 4096);
    level_peaks::configure(&Collect, &Pip);
    level_peaks::flush(true);
    CHECK_EQ(g_rows.size(), 0u);
}
TEST(LevelSettingRows, DlssgModeChangesGiveARowAgain) {
    level_setting_rows::Seen seen;
    level_setting_rows::Silent s;
    s.dlssg = true;
    CHECK_EQ(Due(seen, s).size(), 1u);
    s.dlssgMode = "3x";
    CHECK(Due(seen, s) == std::vector<std::string>{"r_dlssg=3x"});
    s.dlssgMode = "4x";
    CHECK(Due(seen, s) == std::vector<std::string>{"r_dlssg=4x"});
    s.dlssg = false;
    CHECK_EQ(Due(seen, s).size(), 0u);
    s.dlssg = true;
    s.dlssgMode = "2x";
    CHECK_EQ(Due(seen, s).size(), 1u);
    seen.reset(); // a reload
    CHECK_EQ(Due(seen, s).size(), 1u);
}

TEST(LevelPeaks, PacketViewBeatsTheRendererFlag) {
    Fresh();
    g_pip = false;
    {
        const level_peaks::ViewScope view(true);
        level_peaks::note(List::transparent_sum, 9, 8192);
    }
    level_peaks::note(List::transparent_sum, 4, 8192); // main, after the PiP peak
    level_peaks::flush(true);
    CHECK_EQ(g_rows.size(), 2u);
    CHECK(!g_rows[0].pip && g_rows[0].demand == 4u);
    CHECK(g_rows[1].pip && g_rows[1].demand == 9u);
}
} // namespace

TEST(LevelPeaks, StaticViewAcceptsUpToItsCap)
{
    static_assert(level_peaks::kMaxStaticViewDraws == 8192);
    volatile std::size_t draws = 4097; // run time, not folded
    CHECK(level_peaks::staticViewFits(draws));
    draws = 8192;
    CHECK(level_peaks::staticViewFits(draws));
    draws = 8193;
    CHECK(!level_peaks::staticViewFits(draws));
}
