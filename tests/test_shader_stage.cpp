#include "mini_test.h"

#include "../ogsr_engine/Include/level_model_surface.h"
#include "../ogsr_engine/Include/shader_stage.h"

// N8 M2 2B stage presence: PN pair, flat pair with empty wrappers and a
// corrupted one-stage pair against the real model classifier.
// Claude Sonnet 5.6 (Claude Code).

namespace {

struct Stage {
    bool present{};
};

bool classifies(const char* ps, const Stage* hs, const Stage* ds) {
    level_model_surface::Mode mode{};
    return level_model_surface::classify(ps, false, shader_stage::present(hs), shader_stage::present(ds), mode);
}

} // namespace

TEST(ShaderStage, TessellatedPairStaysPresent) {
    const Stage hs{true}, ds{true};
    CHECK(shader_stage::classifyPair(shader_stage::present(&hs), shader_stage::present(&ds)) == shader_stage::Pair::Tess);
    CHECK(classifies("deffer_base_bump(TESS_PN,)", &hs, &ds));
}

TEST(ShaderStage, EmptyWrappersStayAbsent) {
    const Stage hs{}, ds{};
    CHECK(!shader_stage::present(&hs));
    CHECK(!shader_stage::present<Stage>(nullptr));
    CHECK(shader_stage::classifyPair(shader_stage::present(&hs), shader_stage::present(&ds)) == shader_stage::Pair::Flat);
    CHECK(classifies("deffer_base_flat", &hs, &ds));
    CHECK(classifies("deffer_base_flat", nullptr, nullptr));
    CHECK(!classifies("deffer_base_bump(TESS_PN,)", &hs, &ds));
}

TEST(ShaderStage, OneStagePairIsCorrupt) {
    const Stage full{true}, empty{};
    CHECK(shader_stage::classifyPair(true, false) == shader_stage::Pair::Corrupt);
    CHECK(shader_stage::classifyPair(false, true) == shader_stage::Pair::Corrupt);
    CHECK(!classifies("deffer_base_bump(TESS_PN,)", &full, &empty));
    CHECK(!classifies("deffer_base_flat", &full, &empty));
    CHECK(!classifies("deffer_base_flat", &empty, &full));
}

TEST(ShaderStage, ExactTokens) {
    CHECK(shader_stage::hasToken("-r5 -m2b_digest", "-m2b_digest"));
    CHECK(shader_stage::hasToken("-m2b_digest\t-r5", "-m2b_digest"));
    CHECK(!shader_stage::hasToken("-m2b_digestX", "-m2b_digest"));
    CHECK(!shader_stage::hasToken("x-m2b_digest", "-m2b_digest"));
    CHECK(shader_stage::hasToken("-m2b_digestX -m2b_digest", "-m2b_digest"));
    CHECK(!shader_stage::hasToken("", "-m2b_digest"));
}

TEST(ShaderStage, DigestHashSeesEveryLine) {
    using shader_stage::hashLine;
    const auto a = hashLine(hashLine(shader_stage::kHashSeed, "ab"), "c");
    const auto b = hashLine(hashLine(shader_stage::kHashSeed, "a"), "bc");
    CHECK(a != b);
    CHECK(a == hashLine(hashLine(shader_stage::kHashSeed, "ab"), "c"));
}
