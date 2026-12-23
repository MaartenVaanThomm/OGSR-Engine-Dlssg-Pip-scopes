// The orientation fixture's quad and its planted faults, without a GPU.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#include "mini_test.h"

#include "../tools/renderer_research/nativevk/offscreen/passes/particle_uv_fixture.h"

namespace ux = particle_uv_fixture;

// Affine sampling of the quad's uv at the four samples lands on the texel the
// fixture states, for the plain quad and for each mirrored one.
TEST(VkParticleUv, QuadCoordinatesGiveTheStatedTexels)
{
    for (const ux::Fault fault : {ux::Fault::None, ux::Fault::MirroredU, ux::Fault::MirroredV})
    {
        const auto v = ux::quad(fault);
        for (uint32_t i = 0; i < 4; ++i)
        {
            const float s = (ux::kSamples[i][0] + .5f) / ux::kSize, t = (ux::kSamples[i][1] + .5f) / ux::kSize;
            // v[1] is the top left corner, v[3] top right, v[0] bottom left.
            const float u = v[1].uv[0] + s * (v[3].uv[0] - v[1].uv[0]);
            const float w = v[1].uv[1] + t * (v[0].uv[1] - v[1].uv[1]);
            CHECK_NEAR(std::abs(u - .5f), .25f, 1e-6);
            CHECK_NEAR(std::abs(w - .5f), .25f, 1e-6);
            const uint32_t texel = (w > .5f) * 2 + (u > .5f);
            const auto want = ux::expected(i, fault);
            for (int c = 0; c < 3; ++c)
                CHECK_EQ(want[c], ux::kTexels[texel * 4 + c] / 255.f);
        }
    }
}

TEST(VkParticleUv, EveryMirrorChangesEverySample)
{
    for (const ux::Fault fault : {ux::Fault::MirroredU, ux::Fault::MirroredV})
        for (uint32_t i = 0; i < 4; ++i)
            CHECK(ux::expected(i, fault) != ux::expected(i));
}
