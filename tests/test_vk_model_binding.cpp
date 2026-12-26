// The module's scalar check against the engine's validateBinding, all 13 modes.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"
#include "../tools/renderer_research/nativevk/game/model_binding_check.h"

#include <cstdio>
#include <functional>
#include <limits>
#include <memory>
#include <vector>

namespace
{
using level_model_surface::Binding;
using level_model_surface::Mode;

Binding validFor(Mode mode)
{
    Binding b{};
    b.mode = mode;
    b.material = mode == Mode::ArefFoliage ? 0.15f : 0.75f;
    for (int i = 0; i < 3; ++i)
        b.positive[i] = 0.5f, b.negative[i] = 0.25f;
    if (mode == Mode::DetailClassic || mode == Mode::ColorClassic || mode == Mode::DetailPN || mode == Mode::FlatDetail)
        b.scale = 4.f;
    if (mode == Mode::Classic || mode == Mode::DetailClassic || mode == Mode::ColorClassic)
        b.parallax = 0.02f;
    if (mode == Mode::Aref || mode == Mode::ArefFoliage)
        b.alphaRef = 0.5f;
    if (mode == Mode::ArefFoliage)
        b.foliageGloss = 0.6f, b.wetness = 0.3f;
    if (level_model_surface::isPN(mode))
    {
        b.tessLod = 0.5f;
        b.tessProjection[0] = b.tessProjection[5] = b.tessProjection[11] = 1.f;
        b.tessProjection[14] = -0.1f;
    }
    auto geometry = std::make_shared<level_model_surface::Geometry>();
    geometry->vertices.resize(3);
    geometry->hash = level_model_surface::detail::hashVerticesLe(geometry->vertices.data(), 3);
    b.geometry = geometry;
    for (uint32_t s = 0; s < level_model_surface::stageCount(mode); ++s)
    {
        auto image = std::make_shared<level_model_surface::Image>();
        image->name = "stage";
        image->width = image->height = 4u;
        image->levels = 1u;
        image->format = level_texture::Format::RGBA8;
        image->bytes.assign(64u, 1u);
        image->hash = level_model_surface::hashBytes(image->bytes.data(), image->bytes.size());
        b.images[s] = image;
    }
    return b;
}

vk_game::DeferredModelBinding words(const Binding& b)
{
    vk_game::DeferredModelBinding out{};
    out.mode = static_cast<uint32_t>(b.mode);
    out.material = b.material, out.scale = b.scale, out.parallax = b.parallax;
    for (int i = 0; i < 3; ++i)
        out.positive[i] = b.positive[i], out.negative[i] = b.negative[i];
    out.alphaRef = b.alphaRef, out.tessLod = b.tessLod;
    std::memcpy(out.tessProjection, b.tessProjection, sizeof(out.tessProjection));
    out.foliageGloss = b.foliageGloss, out.wetness = b.wetness;
    return out;
}
}

TEST(VkModelBinding, AnswersAsValidateBindingForAllModes)
{
    const float values[] = {-1.f, -0.f, 0.f, 0.05f, 0.09f, 0.15f, 0.5f, 0.51f, 1.f, 1.01f, 1.34f, 4.f,
        std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()};
    std::vector<std::function<float&(Binding&)>> fields = {
        [](Binding& b) -> float& { return b.material; }, [](Binding& b) -> float& { return b.scale; },
        [](Binding& b) -> float& { return b.parallax; }, [](Binding& b) -> float& { return b.alphaRef; },
        [](Binding& b) -> float& { return b.foliageGloss; }, [](Binding& b) -> float& { return b.wetness; },
        [](Binding& b) -> float& { return b.tessLod; }};
    for (int i = 0; i < 3; ++i)
    {
        fields.push_back([i](Binding& b) -> float& { return b.positive[i]; });
        fields.push_back([i](Binding& b) -> float& { return b.negative[i]; });
    }
    for (int i = 0; i < 16; ++i)
        fields.push_back([i](Binding& b) -> float& { return b.tessProjection[i]; });
    size_t cases = 0, rejected = 0, different = 0;
    for (uint32_t m = 1; m <= 13; ++m)
    {
        const Mode mode = static_cast<Mode>(m);
        const bool hands = mode == Mode::Hud || mode == Mode::HudPN || mode == Mode::HudFlat;
        CHECK(level_model_surface::validateBinding(validFor(mode), hands, 3, false, true));
        CHECK(gamevk::bindingScalarsValid(words(validFor(mode)), hands, 3));
        for (size_t f = 0; f < fields.size(); ++f)
            for (const float value : values)
                for (const bool h : {false, true})
                {
                    Binding b = validFor(mode);
                    fields[f](b) = value;
                    const bool engine = level_model_surface::validateBinding(b, h, 3, false, true);
                    const bool module = gamevk::bindingScalarsValid(words(b), h, 3);
                    ++cases;
                    rejected += !engine;
                    if (engine != module && ++different < 8)
                        std::printf("  mode=%u field=%zu value=%g hands=%d engine=%d\n", m, f, value, h, engine);
                }
    }
    CHECK(different == 0);
    CHECK(rejected > 0 && rejected < cases);
}
