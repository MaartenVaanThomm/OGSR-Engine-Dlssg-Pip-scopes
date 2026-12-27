// -vk_collect engine helpers: static extras, caster words and the removed-caster control.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code)
#include "mini_test.h"
#include "../ogsr_engine/Include/vk_collect_frame.h"

#include <cstring>
#include <memory>

TEST(VkCollect, DropCasterClosesTheOrdinalGapAndRemovesOneRecord)
{
    level_shadow::Cascade cascade;
    level_shadow::Static first{}, second{};
    first.ordinal = 0, first.visual = 7;
    second.ordinal = 2, second.visual = 9;
    cascade.statics = {first, second};
    level_shadow::Tree tree{};
    tree.draw.ordinal = 1;
    cascade.trees = {tree};
    level_shadow_model::Draw model{};
    model.ordinal = 3;
    cascade.models = {model};

    level_shadow::Static dropped{};
    CHECK(vk_collect::dropCaster(cascade, dropped));
    CHECK_EQ(dropped.visual, 7u);
    CHECK_EQ(cascade.statics.size(), size_t{1});
    CHECK_EQ(cascade.statics[0].ordinal, 1u);
    CHECK_EQ(cascade.trees[0].draw.ordinal, 0u);
    CHECK_EQ(cascade.models[0].ordinal, 2u);
    level_shadow::Cascade empty;
    CHECK(!vk_collect::dropCaster(empty, dropped));
}

TEST(VkCollect, DropCasterPicksOffviewAndCutoutCasters)
{
    using Kind = vk_collect::DropKind;
    CHECK(vk_collect::dropKind("") == Kind::Any);
    CHECK(vk_collect::dropKind(":offview") == Kind::Offview);
    CHECK(vk_collect::dropKind(":cutout") == Kind::Cutout);
    CHECK(vk_collect::dropKind(":tree") == Kind::Unknown);
    CHECK(vk_collect::dropKind(":visual=2874") == Kind::Visual);
    CHECK(vk_collect::dropVisual(":visual=2874") == 2874);
    CHECK(vk_collect::dropKind(":visual=") == Kind::Unknown);
    CHECK(vk_collect::dropKind(":visual=2x") == Kind::Unknown);
    {
        level_shadow::Cascade two;
        level_shadow::Static first{}, second{}, got{};
        first.visual = 3, second.ordinal = 1, second.visual = 2874;
        two.statics = {first, second};
        const level_view::View none{};
        CHECK(!vk_collect::dropCaster(two, none, Kind::Visual, got, 9));
        CHECK(vk_collect::dropCaster(two, none, Kind::Visual, got, 2874));
        CHECK(got.visual == 2874 && two.statics.size() == 1 && two.statics[0].visual == 3);
    }

    CHECK(vk_collect::dropKind(":tree=10756") == Kind::Tree);
    CHECK(vk_collect::dropVisual(":tree=10756") == 10756);
    CHECK(vk_collect::dropKind(":tree=") == Kind::Unknown);
    {
        level_shadow::Cascade trees;
        level_shadow::Static wall{}, got{};
        wall.ordinal = 2;
        level_shadow::Tree leaves{}, other{};
        leaves.draw.ordinal = 0, leaves.draw.visual = 10756, leaves.instances.resize(3);
        other.draw.ordinal = 1, other.draw.visual = 5, other.instances.resize(2);
        trees.statics = {wall};
        trees.trees = {leaves, other};
        trees.treeBatches = 2, trees.treeInstances = 5;
        level_view::View none;
        CHECK(!vk_collect::dropCaster(trees, none, Kind::Tree, got, 9));
        CHECK(vk_collect::dropCaster(trees, none, Kind::Tree, got, 10756));
        CHECK(got.visual == 10756 && trees.trees.size() == 1 && trees.trees[0].draw.ordinal == 0);
        CHECK(trees.statics[0].ordinal == 1 && trees.treeBatches == 1 && trees.treeInstances == 2);
    }

    level_shadow::Static seen{}, hidden{}, leaf{};
    seen.ordinal = 0, seen.visual = 7;
    hidden.ordinal = 1, hidden.visual = 8;
    leaf.ordinal = 2, leaf.visual = 9, leaf.mode = level_shadow::Mode::Cutout;
    level_view::View view;
    view.draws.resize(2);
    view.draws[0].visual = 7;
    view.draws[1].visual = 9;
    const auto drop = [&](Kind kind) {
        level_shadow::Cascade cascade;
        cascade.statics = {seen, hidden, leaf};
        level_shadow::Static dropped{};
        return vk_collect::dropCaster(cascade, view, kind, dropped) ? dropped.visual : 0u;
    };
    CHECK_EQ(drop(Kind::Any), 7u);
    CHECK_EQ(drop(Kind::Offview), 8u);
    CHECK_EQ(drop(Kind::Cutout), 9u);
    CHECK_EQ(drop(Kind::Unknown), 0u);
}

TEST(VkCollect, CasterWordsUseTheReceiptLayout)
{
    const vk_frame::LevelDraw level{1, 2, 3, 1, 4, 5, 32, 6, 7, 8, 9, -1, 24, 10, 0.5f, 2};
    float instance[16]{};
    instance[0] = 1.f;
    const vk_frame::TreeDraw tree{level, instance, 1, 3};
    float palette[12]{};
    const vk_frame::Mesh mesh{0x1122334455667788ull, nullptr, nullptr, 1, 44, 0, 0, 2, 0};
    vk_frame::ModelDraw model{};
    model.model = 0xAABBCCDD00000001ull;
    model.mesh = 0;
    model.image = vk_frame::unused;
    model.boneCount = 1;
    model.palette = palette;
    vk_frame::Frame frame{};
    frame.meshes = &mesh;
    frame.meshCount = 1;
    vk_frame::CasterGraph graph{};
    graph.statics = &level, graph.staticCount = 1;
    graph.trees = &tree, graph.treeCount = 1;
    graph.models = &model, graph.modelCount = 1;

    const vk_collect::CasterWords words = vk_collect::casterWords(frame, graph);
    CHECK_EQ(words.statics.size(), size_t{16});
    CHECK_EQ(words.statics[10], 0xffffffffu); // lod
    CHECK_EQ(words.statics[11], 1u);          // alternate set
    CHECK_EQ(words.statics[12], 2u);          // mode
    CHECK_EQ(words.trees.size(), size_t{16 + 2 + 16});
    CHECK_EQ(words.trees[16], 3u);
    CHECK_EQ(words.trees[17], 1u);
    CHECK_EQ(words.models.size(), size_t{65 + 12});
    CHECK_EQ(words.models[16], 1u); // bone count, at compare.py's index
    CHECK_EQ(words.models[10], 2u); // influences
    CHECK_EQ(words.models[11], 0x55667788u);
    CHECK_EQ(words.models[13], 0u); // no alpha image
}

TEST(VkCollect, StaticExtraMapsWindAndAlphaTest)
{
    CHECK_EQ(vk_collect::windKind(level_pip_wind::Variant::Trunk), 1u);
    CHECK_EQ(vk_collect::windKind(level_pip_wind::Variant::Still), 2u);
    CHECK_EQ(vk_collect::windKind(level_pip_wind::Variant::Branch), 3u);
    CHECK_EQ(vk_collect::windKind(level_pip_wind::Variant::Unknown), 0u);

    level_view::View view{};
    view.draws.resize(2);
    view.draws[1].ordinal = 1;
    view.foliage = view.deferred = true;
    view.mainWind = true;
    view.mainTreeAlphaRef = 0.25f;
    level_view::TreeBatch tree{};
    tree.ordinal = 1;
    tree.instances.resize(1);
    tree.wind.variant = level_pip_wind::Variant::Branch;
    view.trees = {tree};
    view.staticAref = level_view::StaticAref{0.75f, {"ps", ""}};
    level_surface::Binding binding{};
    binding.kind = level_surface::Kind::Cutout;
    std::vector<vk_frame::StaticExtra> extra;
    CHECK(vk_collect::staticExtra(view, [&](const level_view::Draw&) { return &binding; }, extra));
    CHECK_EQ(extra.size(), size_t{2});
    CHECK_EQ(extra[0].cutout, 1u);
    CHECK_EQ(extra[0].alphaRef, 0.75f);
    CHECK_EQ(extra[0].wind, 0u);
    CHECK_EQ(extra[1].cutout, 1u);
    CHECK_EQ(extra[1].alphaRef, 0.25f);
    CHECK_EQ(extra[1].wind, 3u);
}

TEST(VkCollect, InactiveSunKeepsTheViewWind)
{
    level_view::View view{};
    view.shadows.wind.image = 1;
    CHECK_EQ(level_view::frameWind(view).image, 1u);
    level_shadow::Wind wind{};
    wind.image = 5, wind.direction = 1.5f, wind.velocity = 2.f;
    wind.anim[2] = 3.f, wind.setup[3] = 4.f;
    view.inactiveSunWind = wind;
    CHECK_EQ(level_view::frameWind(view).image, 5u);

    const vk_frame::Wind out = vk_collect::frameWind(level_view::frameWind(view));
    CHECK_EQ(out.image, 5u);
    CHECK_EQ(out.direction, 1.5f);
    CHECK_EQ(out.velocity, 2.f);
    CHECK_EQ(out.anim[2], 3.f);
    CHECK_EQ(out.setup[3], 4.f);
}

TEST(VkCollect, LightCaptureHoldsTheSubmittedRows)
{
    level_lighting::Light rows[2]{};
    rows[1].position[0] = 3.f;
    vk_game::DeferredPacket packet{};
    packet.lights = rows;
    packet.lightCount = 2;
    packet.view[0] = 1.f;
    packet.projection[15] = 2.f;
    vk_frame::View view{};
    view.deferred = &packet;
    vk_frame::Frame frame{};
    frame.views = &view;
    CHECK(vk_collect::writeLightCapture(frame, L"."));

    FILE* file = nullptr;
    CHECK(!_wfopen_s(&file, L".\\main.lights", L"rb") && file);
    std::vector<uint8_t> bytes(136 + sizeof rows + 1);
    bytes.resize(std::fread(bytes.data(), 1, bytes.size(), file));
    std::fclose(file);
    _wremove(L".\\main.lights");
    CHECK_EQ(bytes.size(), 136 + sizeof rows);
    CHECK(!std::memcmp(bytes.data(), "R5LT\2\0\0\0", 8));
    CHECK(!std::memcmp(bytes.data() + 8, packet.view, 64));
    CHECK(!std::memcmp(bytes.data() + 72, packet.projection, 64));
    CHECK(!std::memcmp(bytes.data() + 136, rows, sizeof rows));
}

TEST(VkCollect, OnlyARejectedLoadingViewIsDropped)
{
    const auto rejected = static_cast<uint32_t>(vk_frame::Status::Rejected);
    const auto failed = static_cast<uint32_t>(vk_frame::Status::Failed);
    CHECK(vk_collect::dropSubmit(rejected, level_live::kUnavailablePlay, false));
    CHECK(!vk_collect::dropSubmit(rejected, 250, false));
    CHECK(!vk_collect::dropSubmit(failed, level_live::kUnavailablePlay, false));
    CHECK(!vk_collect::dropSubmit(failed, 250, false));
    CHECK(!vk_collect::dropSubmit(rejected, level_live::kUnavailablePlay, true));
    CHECK(vk_collect::dropPlay(level_live::kUnavailablePlay, false));
    CHECK(!vk_collect::dropPlay(level_live::kUnavailablePlay, true));
    CHECK(!vk_collect::dropPlay(250, false));
    CHECK(vk_collect::resizeDrop("view_extent", false));
    CHECK(vk_collect::resizeDrop("view_extent view=0 section=0", false));
    CHECK(!vk_collect::resizeDrop("view_extent", true));
    CHECK(!vk_collect::resizeDrop("view_sections", false));
}

// R05: a skipped submit is a late drop in play, fatal only for a reference play frame.
TEST(VkCollectFrame, SkippedSubmit)
{
    using vk_collect::SkippedFrame;
    CHECK(vk_collect::skippedFrame(level_live::kUnavailablePlay, false) == SkippedFrame::lateDrop);
    CHECK(vk_collect::skippedFrame(250, false) == SkippedFrame::lateDrop);
    CHECK(vk_collect::skippedFrame(level_live::kUnavailablePlay, true) == SkippedFrame::preplay);
    CHECK(vk_collect::skippedFrame(250, true) == SkippedFrame::fatal);
}

