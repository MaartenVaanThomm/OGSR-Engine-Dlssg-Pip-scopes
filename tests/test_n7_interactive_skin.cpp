// N7 interactive weight regressions by GPT-6.3 Astra (Codex).
#include "mini_test.h"
#define LEVEL_SKIN_BRIDGE_CORE_ONLY
#include "../ogsr_engine/Layers/xrRenderPC_R4/level_skin_bridge.h"
#undef LEVEL_SKIN_BRIDGE_CORE_ONLY

TEST(InteractiveSkin, SaturateExplicitWeightsOnly)
{
    using namespace level_skin_bridge::core;
    const float p[3]{}, n[3]{0.f, 1.f, 0.f};
    const uint16_t joints[4]{0, 1, 2, 3};
    level_skin::Vertex vertex{};
    const char* error = nullptr;
    uint32_t mask = 0;
    float weights[4]{1.00001f, -0.01f, 0.f, -1.f};
    CHECK(!packVertex(p, n, joints, weights, 2, vertex, error));
    CHECK(std::strcmp(error, "skin_weight_out_of_range") == 0);
    CHECK(preparePreviewWeights(weights, 2, mask, error));
    CHECK_EQ(mask, 1u);
    CHECK_EQ(weights[1], -0.01f);
    CHECK(packVertex(p, n, joints, weights, 2, vertex, error));
    CHECK_EQ(vertex.weights[0], 0.f);
    CHECK_EQ(vertex.weights[1], 1.f);
    CHECK(preparePreviewWeights(weights, 4, mask, error));
    CHECK_EQ(mask, 2u);
    CHECK_EQ(weights[3], -1.f);
    CHECK(packVertex(p, n, joints, weights, 4, vertex, error));
    CHECK_EQ(vertex.weights[1], 0.f);
    weights[0] = weights[1] = 0.5f;
    CHECK(preparePreviewWeights(weights, 3, mask, error));
    CHECK_EQ(mask, 0u);
    CHECK(packVertex(p, n, joints, weights, 3, vertex, error));
    CHECK(vertex.weights[2] < 0.f);
}

TEST(InteractiveSkin, RejectNonFiniteAndInvalidCounts)
{
    using namespace level_skin_bridge::core;
    const char* error = nullptr;
    uint32_t mask = 0;
    float weights[4]{};
    for (float v : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(),
                   -std::numeric_limits<float>::infinity()}) {
        weights[0] = v;
        CHECK(!preparePreviewWeights(weights, 2, mask, error));
        CHECK(std::strcmp(error, "skin_weight_not_finite") == 0);
    }
    CHECK(preparePreviewWeights(weights, 1, mask, error));
    CHECK(!preparePreviewWeights(weights, 0, mask, error));
    CHECK(!preparePreviewWeights(weights, 5, mask, error));
}
