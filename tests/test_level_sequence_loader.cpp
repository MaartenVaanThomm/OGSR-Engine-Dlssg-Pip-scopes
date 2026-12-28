// Author: GPT-6.3 Astra (gpt-6.3-astra).
#include "../ogsr_engine/Include/level_sequence_loader.h"
#include "../ogsr_engine/Include/level_texture_choice.h"
#include "../ogsr_engine/Include/vk_deferred_packet.h"
#include "mini_test.h"
#include <filesystem>
#include <fstream>

namespace {
vk_ui_seq::Sequence parseSeq(const std::string& text)
{
    vk_ui_seq::Sequence seq;
    CHECK(vk_ui_seq::parse(text, seq));
    return seq;
}

// Engine PCH and FS are unavailable in the portable runner. Pin the calls as well
// as exercising the actual batch/cache implementations with in-memory DDS inputs.
std::string engineSource(const char* file)
{
    std::ifstream in(std::filesystem::path(__FILE__).parent_path() / "../ogsr_engine/Layers/xrRenderPC_R4" / file);
    CHECK(in.good());
    return {std::istreambuf_iterator<char>(in), {}};
}
}

TEST(LevelSequenceLoader, LiveBatchToDraw)
{
    const auto source = engineSource("level_texture_loader.h");
    CHECK(source.find("level_gloss_loader::load(") < source.find("beginBatch("));
    CHECK(source.find("beginBatch(") < source.find("level_backend::textureBegin("));
    CHECK(engineSource("vk_level_backend.cpp").find("level_surface_anim::select(") != std::string::npos);

    for (bool collect : {false, true}) {
        level_texture::Catalog cat;
        cat.names = {"fire", "gloss"};
        level_surface::Catalog surf;
        surf.materials.resize(2);
        surf.materials[1].kind = level_surface::Kind::Base;
        std::unordered_map<uint32_t, int> staged;
        CHECK(level_texture_loader::beginBatch(collect, cat, surf, staged,
            [](const std::string&) { return parseSeq("10\na\nmissing\nbad\nb\n"); },
            [](const std::string& key) { return key == "bad" ? 0 : key == "missing" ? 99 : key == "a" ? 1 : 2; },
            [&](uint32_t count) { return count == (collect ? 5u : 2u); }));
        CHECK_EQ(cat.names[1], std::string("gloss"));
        CHECK_EQ(surf.materials.size(), collect ? 5u : 2u);
        CHECK_EQ(surf.materials[1].images[0], 0u);
        if (!collect)
            continue;
        CHECK_EQ(staged.at(0), 1);
        for (uint32_t tick : {0u, 1u, 2u}) {
            std::vector<level_view::Draw> draws(1);
            draws[0].material = 1;
            struct Hemi { uint32_t image; };
            struct Gloss { uint32_t images[1], foliageNormal, detailImage, detailCorrection, heightImage; };
            std::vector<Hemi> hemi;
            std::vector<Gloss> gloss;
            level_surface_anim::select(surf.animated, tick * 100, draws, hemi, gloss);
            const auto& row = surf.materials.at(draws[0].material);
            CHECK_EQ(staged.at(row.images[5]), tick == 1 ? 99 : tick == 0 ? 1 : 2);
        }
    }
}

TEST(LevelSequenceLoader, AllCorruptWithoutBase)
{
    level_texture::Catalog cat;
    cat.names = {"fire"};
    level_surface::Catalog surf;
    surf.materials.resize(2);
    std::unordered_map<uint32_t, int> staged;
    CHECK(level_texture_loader::beginBatch(true, cat, surf, staged,
        [](const std::string&) { return parseSeq("10\nbad\n"); },
        [](const std::string& key) { return key == "ed\\ed_not_existing_texture" ? 9 : 0; },
        [](uint32_t count) { return count == 1; }));
    CHECK_EQ(staged.at(0), 9);
    CHECK(surf.animated.empty());
}

TEST(LevelSequenceLoader, RawFramesDoNotResolveLogicalSequences)
{
    CHECK(engineSource("level_model_images.h").find("resolveLogical(") != std::string::npos);
    using namespace level_model_images;
    using namespace level_texture_choice;
    const auto media = [](Root, const char* ext) { return std::string_view(ext) == ".seq"; };
    CHECK(choose("b", media).source == Source::NotDds);
    CHECK(choose("b", media, true).source == Source::Placeholder);
    for (bool bFirst : {true, false}) {
        State s;
        const auto load = [&](const std::string& key) {
            return resolveLogical(s, key, [](const std::string& name) {
                    return parseSeq(name == "a" ? "10\nB.OGM\nb\n" : "10\nc\nd\n");
                },
                [](const std::string& name, level_model_surface::Image& out) {
                    out.bytes = {static_cast<uint8_t>(name.at(0))};
                    return true;
                }, [](const char*) { CHECK(false); }, [] { return ImagePtr{}; });
        };
        load(bFirst ? "b" : "a");
        load(bFirst ? "a" : "b");
        CHECK_EQ(s.count(), size_t(5));
        CHECK_EQ(s.bytes, 5ull);
        CHECK_EQ(s.cache.at("a")->bytes.at(0), 'b');
        CHECK_EQ(s.cache.at("b")->bytes.at(0), 'c');
        vk_deferred::PacketStorage packet;
        for (uint32_t tick : {0u, 1u}) {
            packet.reset();
            packet.setTime(100 * tick);
            CHECK_EQ(packet.modelImage(s.cache.at("b")), tick);
            CHECK_EQ(packet.publishImages()->modelImageCount, 2u);
        }
    }
}

TEST(LevelSequenceLoader, RejectWholeSetBeforeCommit)
{
    using namespace level_model_images;
    for (int mode : {0, 1, 2}) {
        State s;
        if (mode == 0)
            s.frames = 510; // room for two frames but no wrapper
        if (mode == 1)
            s.bytes = level_model_surface::maxTextureBytes - 2;
        const auto before = s.bytes;
        const auto count = s.count();
        int warnings = 0;
        const auto seq = parseSeq("10\na\nb\n");
        const ImagePtr still = std::make_shared<level_model_surface::Image>();
        for (int i = 0; i < 2; ++i)
            CHECK(resolveLogical(s, std::string(mode == 2 ? 250 : 1, 's'), [&](const std::string&) { return seq; },
                [](const std::string&, level_model_surface::Image& out) { out.bytes = {1}; return true; },
                [&](const char*) { ++warnings; }, [&] { return still; }) == still);
        CHECK_EQ(warnings, 1);
        CHECK_EQ(s.bytes, before);
        CHECK_EQ(s.count(), count);
        CHECK(s.cache.empty());
    }
}

TEST(LevelSequenceLoader, OnlyPlainImageDrawn)
{
    const std::string_view names[]{"plain", "a@seq@fire", "b@seq@fire"};
    CHECK_EQ(level_model_surface::firstStrayImage(3, [&](size_t i) { return names[i]; },
        [](size_t i) { return i == 0; }), size_t(1));
}
