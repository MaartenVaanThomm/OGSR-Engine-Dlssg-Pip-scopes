// World-space UI stream tests by Claude Sonnet 5.6 (Claude Code).
#include <limits>
#include <string>
#include "mini_test.h"

#include "../ogsr_engine/Include/level_world_ui.h"

TEST(LevelWorldUi, ValidateRequiresTextureTrianglesAndFiniteValues) {
    level_world_ui::Stream s{};
    s.vertices.resize(3);
    CHECK(!level_world_ui::validate(s));
    s.texture = std::make_shared<level_post_pp::NoiseImage>();
    CHECK(level_world_ui::validate(s));
    s.vertices.resize(4);
    CHECK(!level_world_ui::validate(s));
    s.vertices.clear();
    CHECK(!level_world_ui::validate(s));
    s.vertices.resize(3);
    s.vertices[2].position[1] = std::numeric_limits<float>::quiet_NaN();
    CHECK(!level_world_ui::validate(s));
    s.vertices[2].position[1] = 0.0f;
    s.viewZ[2] = std::numeric_limits<float>::infinity();
    CHECK(!level_world_ui::validate(s));
}

TEST(LevelWorldUi, RepairDropsOnlyUndrawableTriangles) {
    level_world_ui::Stream s{};
    s.texture = std::make_shared<level_post_pp::NoiseImage>();
    s.vertices.resize(10);
    s.vertices[4].position[0] = std::numeric_limits<float>::infinity();
    s.vertices[7].uv[0] = std::numeric_limits<float>::quiet_NaN();
    const level_world_ui::Report r = level_world_ui::repair(s);
    CHECK_EQ(r.nonFinite, std::size_t(3));
    CHECK_EQ(r.incomplete, std::size_t(1));
    CHECK_EQ(r.badVertex, std::size_t(4));
    CHECK_EQ(s.vertices.size(), std::size_t(6));
    CHECK(level_world_ui::validate(s));
}

TEST(LevelWorldUi, RepairCapsAtWholeTriangles) {
    level_world_ui::Stream s{};
    s.vertices.resize(level_world_ui::kMaxVertices + 8);
    const level_world_ui::Report r = level_world_ui::repair(s);
    CHECK_EQ(s.vertices.size(), level_world_ui::kMaxVertices / 3 * 3);
    CHECK_EQ(r.overCap, level_world_ui::kMaxVertices + 8 - level_world_ui::kMaxVertices / 3 * 3);
}

TEST(LevelWorldUi, JoinsOnlyTheSameViewAndTexture) {
    level_world_ui::Stream a{};
    a.texture = std::make_shared<level_post_pp::NoiseImage>();
    a.vertices.resize(3);
    level_world_ui::Stream b = a;
    CHECK(level_world_ui::join(a, b));
    CHECK_EQ(a.vertices.size(), std::size_t(6));
    b.viewProjection[0] = 1.0f;
    CHECK(!level_world_ui::join(a, b));
    b.viewProjection[0] = 0.0f;
    b.texture = std::make_shared<level_post_pp::NoiseImage>();
    CHECK(!level_world_ui::join(a, b));
    CHECK_EQ(a.vertices.size(), std::size_t(6));
}

TEST(LevelWorldUi, DropLogsEveryEventWithARunningCountPerReason) {
    static std::string last;
    level_world_ui::logLine = [](const char* line) { last = line; };
    level_world_ui::dropCounts.clear();
    level_world_ui::drop("no_view_for_frame", 7, 12);
    level_world_ui::drop("no_texture", 8, 12);
    level_world_ui::drop("no_view_for_frame", 9, 24);
    CHECK_EQ(last, std::string("R5OMIT 9 tracers reason=no_view_for_frame count=2 vertices=24 bad_index=0 bad_value=0.000000"));
    level_world_ui::logLine = nullptr;
}
