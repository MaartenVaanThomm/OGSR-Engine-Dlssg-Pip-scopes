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
        CHECK(preparePreviewWeights(weights, 2, mask, error));
        CHECK_EQ(weights[0], 0.f);
        CHECK_EQ(mask, 0x11u);
    }
    CHECK(preparePreviewWeights(weights, 1, mask, error));
    CHECK(!preparePreviewWeights(weights, 0, mask, error));
    CHECK(!preparePreviewWeights(weights, 5, mask, error));
}

// M3 (lead items 25/26) by Claude Sonnet 5.6.
TEST(InteractiveSkin, SourceVertexClampsAsR4Bytes)
{
    using namespace level_skin_bridge::core;
    const float p[3]{}, n[3]{0.f, 1.f, 0.f};
    const uint16_t joints[4]{0, 1, 2, 3};
    for (float source : {-3.f, -0.5f, -0.001f, 0.f, 0.3f, 1.f, 1.001f, 1.6f, 100.f})
    {
        // FSkinned.cpp: u8(clampr(iFloor(w * 255.f + .5f), 0, 255)).
        int byte = static_cast<int>(std::floor(source * 255.f + .5f));
        byte = byte < 0 ? 0 : byte > 255 ? 255 : byte;
        float weights[4]{source, 0.f, 0.f, 0.f};
        uint32_t changed = 0;
        level_skin::Vertex vertex{};
        const char* error = nullptr;
        CHECK(packSourceVertex(p, n, joints, weights, 2, changed, vertex, error));
        CHECK_EQ(vertex.weights[1], static_cast<float>(byte) / 255.f);
        CHECK_EQ(changed != 0u, source < 0.f || source > 1.f);
    }
    // Non-finite: the byte R4's expression stores on x64 is 0.
    for (float source : {std::nanf(""), INFINITY, -INFINITY})
    {
        float weights[4]{source, 0.f, 0.f, 0.f};
        uint32_t changed = 0;
        level_skin::Vertex vertex{};
        const char* error = nullptr;
        CHECK(packSourceVertex(p, n, joints, weights, 2, changed, vertex, error));
        CHECK_EQ(vertex.weights[1], 0.f);
        CHECK_EQ(vertex.weights[0], 1.f); // follows bone slot 0
    }
    // Still fail-closed: clamped explicit weights whose sum leaves no valid residual.
    float weights[4]{2.f, 2.f, 0.f, 0.f};
    uint32_t changed = 0;
    level_skin::Vertex vertex{};
    const char* error = nullptr;
    CHECK(!packSourceVertex(p, n, joints, weights, 3, changed, vertex, error));
    CHECK(std::strcmp(error, "skin_residual_range") == 0);
}

// M3 skin residual limit, by Claude Sonnet 5.6. R4's shader takes the last
// weight as 1 - explicit sum over the stored bytes.
TEST(InteractiveSkin, ResidualIsR4sAndOverflowIsAWeightRefusal)
{
    using namespace level_skin_bridge::core;
    const float p[3]{}, n[3]{0.f, 1.f, 0.f};
    const uint16_t joints[4]{0, 1, 2, 3};
    const float cases[][3] = {{0.2f, 0.3f, 0.1f}, {0.502f, 0.498f, 0.f}, {128.f / 255.f, 128.f / 255.f, 0.f},
        {85.f / 255.f, 85.f / 255.f, 86.f / 255.f}, {129.f / 255.f, 128.f / 255.f, 0.f}, {1.f, 1.f, 1.f}};
    for (uint32_t influences : {3u, 4u})
    {
        for (const auto& c : cases)
        {
            float weights[4]{c[0], c[1], influences == 4u ? c[2] : 0.f, 0.f};
            float r4 = 1.f;
            int bytes = 0;
            for (uint32_t i = 0; i + 1u < influences; ++i)
            {
                const int byte = static_cast<int>(std::floor(weights[i] * 255.f + .5f));
                bytes += byte;
                r4 -= static_cast<float>(byte) / 255.f;
            }
            uint32_t changed = 0;
            level_skin::Vertex vertex{};
            const char* error = nullptr;
            const bool packed = packSourceVertex(p, n, joints, weights, influences, changed, vertex, error);
            CHECK_EQ(packed, bytes <= 256);
            if (packed)
                CHECK_EQ(vertex.weights[influences - 1u], r4);
            else
                CHECK(isWeightRefusal(error));
        }
    }
    CHECK(isWeightRefusal("skin_weight_not_finite"));
    CHECK(!isWeightRefusal("skin_joint_out_of_range"));
    CHECK(!isWeightRefusal("skin_position_not_finite"));
    CHECK(!isWeightRefusal(nullptr));
}

// M3 (lead 27), Claude Sonnet 5.6: non-finite weights as R4 stores them.
TEST(InteractiveSkin, NonFiniteWeightsAreR4sByteZero)
{
    using namespace level_skin_bridge::core;
    const float p[3]{}, n[3]{0.f, 1.f, 0.f};
    const uint16_t joints[4]{0, 1, 2, 3};
    for (float bad : {std::nanf(""), -std::nanf(""), INFINITY, -INFINITY})
    {
        for (uint32_t influences : {2u, 3u, 4u})
        {
            float weights[4]{bad, bad, bad, 0.f};
            uint32_t changed = 0;
            level_skin::Vertex vertex{};
            const char* error = nullptr;
            CHECK(packSourceVertex(p, n, joints, weights, influences, changed, vertex, error));
            CHECK_EQ(changed >> 4u, (1u << (influences - 1u)) - 1u);
            // All explicit weights are 0, so the residual slot holds 1.
            const uint32_t residual = influences == 2u ? 0u : influences - 1u;
            for (uint32_t i = 0; i < influences; ++i)
                CHECK_EQ(vertex.weights[i], i == residual ? 1.f : 0.f);
        }
        // Mixed: finite neighbours keep their bytes.
        float mixed[4]{bad, 0.5f, 0.f, 0.f};
        uint32_t changed = 0;
        level_skin::Vertex vertex{};
        const char* error = nullptr;
        CHECK(packSourceVertex(p, n, joints, mixed, 3, changed, vertex, error));
        CHECK_EQ(changed >> 4u, 1u);
        CHECK_EQ(vertex.weights[1], 128.f / 255.f);
        // Negatives: without the source-row step the value is still refused,
        // and non-finite positions and normals stay refused.
        const float raw[4]{bad, 0.f, 0.f, 0.f};
        CHECK(!packVertex(p, n, joints, raw, 2, vertex, error));
        CHECK(std::strcmp(error, "skin_weight_not_finite") == 0);
        const float badVector[3]{bad, 0.f, 0.f};
        float weights[4]{0.5f, 0.f, 0.f, 0.f};
        CHECK(!packSourceVertex(badVector, n, joints, weights, 2, changed, vertex, error));
        CHECK(std::strcmp(error, "skin_position_not_finite") == 0);
        CHECK(!packSourceVertex(p, badVector, joints, weights, 2, changed, vertex, error));
        CHECK(std::strcmp(error, "skin_normal_not_finite") == 0);
    }
}
