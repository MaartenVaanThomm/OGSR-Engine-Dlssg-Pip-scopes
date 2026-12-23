#pragma once
// Particle orientation check (particle.ps): one full-target quad with a 2x2
// four-colour texture. Stated before the first scored run.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
//
// Corners as FillSprite writes them (ParticleEffect.cpp:271-325, rotation 0):
// BL (0,1), TL (0,0), BR (1,1), TR (1,0) with lt=(0,0), rb=(1,1). So texel
// (0,0) appears top left. Indices 0,1,2,3,2,1 (R_Backend.cpp:26-40).
// White vertex, no fog, soft factor 1, alpha blend with a=1: colour = texel.
// kSize 62 puts pixels 15 and 46 exactly on the texel centres u = .25 and .75,
// so the four samples do not depend on filtering. Tolerance: the particle
// pass's colour tolerance.

#include <array>
#include <cstdint>

#include "particles_fixture.h"

namespace particle_uv_fixture
{
namespace base = particles_fixture;
constexpr uint32_t kSize = 62;
// Rows top down: red, green / blue, yellow.
constexpr uint8_t kTexels[16]{255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 0, 255};

enum class Fault
{
    None,
    MirroredU, // u replaced by 1 - u
    MirroredV
};
constexpr uint32_t kSamples[4][2]{{15, 15}, {46, 15}, {15, 46}, {46, 46}};

inline std::array<level_particles::Vertex, 4> quad(Fault fault = Fault::None)
{
    constexpr float e = base::kDepth, z = base::kDepth;
    std::array<level_particles::Vertex, 4> v{{{{-e, -e, z}, base::kWhite, {0, 1}}, {{-e, e, z}, base::kWhite, {0, 0}},
        {{e, -e, z}, base::kWhite, {1, 1}}, {{e, e, z}, base::kWhite, {1, 0}}}};
    for (auto& vertex : v)
    {
        if (fault == Fault::MirroredU)
            vertex.uv[0] = 1 - vertex.uv[0];
        if (fault == Fault::MirroredV)
            vertex.uv[1] = 1 - vertex.uv[1];
    }
    return v;
}

// Expected rgb at kSamples[i].
inline std::array<float, 3> expected(uint32_t i, Fault fault = Fault::None)
{
    const uint32_t texel = fault == Fault::MirroredU ? i ^ 1u : fault == Fault::MirroredV ? i ^ 2u : i;
    return {kTexels[texel * 4] / 255.f, kTexels[texel * 4 + 1] / 255.f, kTexels[texel * 4 + 2] / 255.f};
}
}
