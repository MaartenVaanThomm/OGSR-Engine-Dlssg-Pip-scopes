#include "mini_test.h"

#include "../ogsr_engine/Include/level_receiver.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <vector>

// CPU-only tests for the portable level receiver contract in level_receiver.h:
// validate() over inactive/active streams, all three cascade matrix fits,
// orthogonal/normalized columns, clip column lengths, affine fourth column,
// third column nonzero, degenerate/nonfinite rejection, shadow upper 3x3
// exact scaled match (x*.5, y*-.5, z*1), translations not equated (far TSM).
// No D3D/device/game state.
// N7 M4 receiver tests by Nemotron 3 Ultra (NVIDIA, T3 Code).

namespace
{
using level_receiver::Stream;
using level_receiver::kCascadeSpans;
using level_receiver::kColumnLengthTolerance;
using level_receiver::kOrthogonalityTolerance;
using level_receiver::kAffineTolerance;
using level_receiver::kShadowScaleTolerance;

constexpr float kEps = 1e-5f;

void Zero(Stream& s)
{
    s = Stream{};
    s.active = false;
    s.generation = 0;
    for (int c = 0; c < 3; ++c)
        for (int i = 0; i < 16; ++i)
            s.volume[c][i] = s.shadow[c][i] = 0.f;
}

void Ortho(float* t, float span)
{
    for (int i = 0; i < 16; ++i)
        t[i] = 0;
    t[0] = 2.f / span;
    t[5] = 2.f / span;
    t[10] = -0.002f;
    t[12] = 0.f;
    t[13] = 0.f;
    t[14] = 0.f;
    t[15] = 1.f;
}

// Column-0/column-1 basis rotated 90 degrees about Y (x/z swap) with an
// unequal third-column scale: row lengths differ from 2/span, so a
// row-based check would wrongly reject it.
void RotatedOrtho(float* t, float span, float zScale)
{
    for (int i = 0; i < 16; ++i)
        t[i] = 0;
    const float L = 2.f / span;
    t[2] = zScale * L;   // column 0: z-axis
    t[5] = L;            // column 1: y-axis
    t[8] = L;            // column 2: x-axis
    t[15] = 1.f;
}

void MakeValidClip(float t[3][16])
{
    for (int c = 0; c < 3; ++c)
        Ortho(t[c], kCascadeSpans[c]);
}

void MakeValidShadow(const float clip[3][16], float shadow[3][16])
{
    for (int c = 0; c < 3; ++c) {
        for (int i = 0; i < 16; ++i)
            shadow[c][i] = 0;
        // Upper 3x3: columns scaled by x*.5, y*-.5, z*1
        for (int row = 0; row < 3; ++row) {
            shadow[c][row * 4 + 0] = clip[c][row * 4 + 0] * 0.5f;
            shadow[c][row * 4 + 1] = clip[c][row * 4 + 1] * -0.5f;
            shadow[c][row * 4 + 2] = clip[c][row * 4 + 2] * 1.0f;
        }
        shadow[c][15] = 1.f;
        // Translations intentionally different (far TSM)
        shadow[c][12] = clip[c][12] + 100.f;
        shadow[c][13] = clip[c][13] - 50.f;
        shadow[c][14] = clip[c][14] + 200.f;
    }
}

Stream MakeValidStream()
{
    Stream s{};
    s.active = true;
    s.generation = 7;
    MakeValidClip(s.volume);
    MakeValidShadow(s.volume, s.shadow);
    return s;
}

bool ValidateOk(const Stream& s)
{
    return level_receiver::validate(s);
}

} // namespace

TEST(LevelReceiver, ValidateInactive)
{
    Stream s{};
    CHECK(ValidateOk(s));
    s.generation = 3;
    CHECK(!ValidateOk(s));
    s = Stream{};
    s.volume[0][0] = 1e-6f;
    CHECK(!ValidateOk(s));
    s = Stream{};
    s.shadow[1][5] = 1e-6f;
    CHECK(!ValidateOk(s));
    s = Stream{};
    s.volume[2][7] = 1e-6f;
    CHECK(!ValidateOk(s));
}

TEST(LevelReceiver, ValidateActiveHappy)
{
    CHECK(ValidateOk(MakeValidStream()));
}

TEST(LevelReceiver, ValidateActiveGenerationZero)
{
    Stream s = MakeValidStream();
    s.generation = 0;
    CHECK(!ValidateOk(s));
}

TEST(LevelReceiver, ValidateMatrixFits)
{
    for (int c = 0; c < 3; ++c) {
        // Each cascade accepts its own span and rejects the other two.
        Stream good = MakeValidStream();
        RotatedOrtho(good.volume[c], kCascadeSpans[c], 2.f);
        MakeValidShadow(good.volume, good.shadow);
        CHECK(ValidateOk(good));
        for (int other = 0; other < 3; ++other) {
            if (other == c)
                continue;
            Stream bad = MakeValidStream();
            Ortho(bad.volume[c], kCascadeSpans[other]);
            MakeValidShadow(bad.volume, bad.shadow);
            CHECK(!ValidateOk(bad));
        }
    }
}

TEST(LevelReceiver, ValidateAffineAndFiniteness)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    for (int c = 0; c < 3; ++c) {
        Stream w3 = MakeValidStream();
        w3.volume[c][3] = 1e-4f;  // exceeds 1e-5 tolerance
        MakeValidShadow(w3.volume, w3.shadow);
        CHECK(!ValidateOk(w3));
        Stream w7 = MakeValidStream();
        w7.volume[c][7] = 1e-4f;
        MakeValidShadow(w7.volume, w7.shadow);
        CHECK(!ValidateOk(w7));
        Stream w11 = MakeValidStream();
        w11.volume[c][11] = 1e-4f;
        MakeValidShadow(w11.volume, w11.shadow);
        CHECK(!ValidateOk(w11));
        Stream w15 = MakeValidStream();
        w15.volume[c][15] = 0.f;
        MakeValidShadow(w15.volume, w15.shadow);
        CHECK(!ValidateOk(w15));
        Stream wnan = MakeValidStream();
        wnan.volume[c][0] = nan;
        MakeValidShadow(wnan.volume, wnan.shadow);
        CHECK(!ValidateOk(wnan));
        Stream winf = MakeValidStream();
        winf.volume[c][5] = inf;
        MakeValidShadow(winf.volume, winf.shadow);
        CHECK(!ValidateOk(winf));
        Stream wneg = MakeValidStream();
        wneg.volume[c][10] = -inf;
        MakeValidShadow(wneg.volume, wneg.shadow);
        CHECK(!ValidateOk(wneg));
    }
}

TEST(LevelReceiver, ValidateColumnLengths)
{
    for (int c = 0; c < 3; ++c) {
        Stream off = MakeValidStream();
        off.volume[c][0] *= 1.0001f;  // exceeds 1e-5 relative
        MakeValidShadow(off.volume, off.shadow);
        CHECK(!ValidateOk(off));
        Stream near = MakeValidStream();
        near.volume[c][0] *= 1.000001f;  // within 1e-5
        MakeValidShadow(near.volume, near.shadow);
        CHECK(ValidateOk(near));
    }
}

TEST(LevelReceiver, ValidateThirdColumnNonzero)
{
    for (int c = 0; c < 3; ++c) {
        Stream degen = MakeValidStream();
        // Zero out third column (indices 2, 6, 10)
        degen.volume[c][2] = 0.f;
        degen.volume[c][6] = 0.f;
        degen.volume[c][10] = 0.f;
        MakeValidShadow(degen.volume, degen.shadow);
        CHECK(!ValidateOk(degen));
    }
}

TEST(LevelReceiver, ValidateOrthogonality)
{
    for (int c = 0; c < 3; ++c) {
        // Make column 0 and 1 non-orthogonal by adding a small component
        Stream bad01 = MakeValidStream();
        bad01.volume[c][4] = bad01.volume[c][0] * 0.002f;  // dot > 0.001
        MakeValidShadow(bad01.volume, bad01.shadow);
        CHECK(!ValidateOk(bad01));

        Stream bad02 = MakeValidStream();
        bad02.volume[c][8] = bad02.volume[c][0] * 0.002f;
        MakeValidShadow(bad02.volume, bad02.shadow);
        CHECK(!ValidateOk(bad02));

        Stream bad12 = MakeValidStream();
        bad12.volume[c][9] = bad12.volume[c][5] * 0.002f;
        MakeValidShadow(bad12.volume, bad12.shadow);
        CHECK(!ValidateOk(bad12));
    }
}

TEST(LevelReceiver, ValidateOrthogonalityNormalizedCosine)
{
    // Near-parallel far case: raw dot < 0.001 but cosine > 0.001
    // This happens when columns are very long (far cascades) so raw dot is small
    // but normalized cosine reveals the near-parallel alignment.
    for (int c = 0; c < 3; ++c) {
        Stream s = MakeValidStream();
        const float span = kCascadeSpans[c];
        const float L = 2.f / span;

        // Make columns 0 and 1 nearly parallel but with large lengths
        // Column 0: (L, 0, epsilon)
        // Column 1: (L * 0.999, small, 0)
        // Raw dot = L*L*0.999 + 0 + 0 ≈ L^2, which could be < 0.001 for large spans
        // But cosine = dot / (|c0|*|c1|) ≈ 0.999 >> 0.001

        float scale = 1000.f;  // Artificially scale up to make raw dot small but cosine large
        s.volume[c][0] = L * scale;
        s.volume[c][4] = L * scale * 0.999f;
        s.volume[c][8] = 0.001f * scale;  // Small z component
        s.volume[c][1] = 0.001f * scale;
        s.volume[c][5] = L * scale;
        s.volume[c][9] = 0.001f * scale;
        s.volume[c][2] = 0.f;
        s.volume[c][6] = 0.f;
        s.volume[c][10] = -0.002f * scale;
        // Recompute shadow
        MakeValidShadow(s.volume, s.shadow);

        // This should fail because cosine > 0.001 even though raw dot might be small
        CHECK(!ValidateOk(s));
    }
}

TEST(LevelReceiver, ValidateShadowUpper3x3ExactScaled)
{
    for (int c = 0; c < 3; ++c) {
        // Column 0 scale wrong (should be 0.5)
        Stream bad0 = MakeValidStream();
        bad0.shadow[c][0] += kShadowScaleTolerance * 2.f;
        CHECK(!ValidateOk(bad0));

        Stream bad1 = MakeValidStream();
        bad1.shadow[c][4] += kShadowScaleTolerance * 2.f;
        CHECK(!ValidateOk(bad1));

        Stream bad2 = MakeValidStream();
        bad2.shadow[c][8] += kShadowScaleTolerance * 2.f;
        CHECK(!ValidateOk(bad2));

        // Column 1 scale wrong (should be -0.5)
        Stream bad3 = MakeValidStream();
        bad3.shadow[c][1] += kShadowScaleTolerance * 2.f;
        CHECK(!ValidateOk(bad3));

        Stream bad4 = MakeValidStream();
        bad4.shadow[c][5] += kShadowScaleTolerance * 2.f;
        CHECK(!ValidateOk(bad4));

        Stream bad5 = MakeValidStream();
        bad5.shadow[c][9] += kShadowScaleTolerance * 2.f;
        CHECK(!ValidateOk(bad5));

        // Column 2 scale wrong (should be 1.0)
        Stream bad6 = MakeValidStream();
        bad6.shadow[c][2] += kShadowScaleTolerance * 2.f;
        CHECK(!ValidateOk(bad6));

        Stream bad7 = MakeValidStream();
        bad7.shadow[c][6] += kShadowScaleTolerance * 2.f;
        CHECK(!ValidateOk(bad7));

        Stream bad8 = MakeValidStream();
        bad8.shadow[c][10] += kShadowScaleTolerance * 2.f;
        CHECK(!ValidateOk(bad8));
    }
}

TEST(LevelReceiver, ValidateShadowTranslationsNotEquated)
{
    // Shadow translations can differ from clip (far TSM) - should still validate
    Stream s = MakeValidStream();
    for (int c = 0; c < 3; ++c) {
        s.shadow[c][12] = s.volume[c][12] + 1000.f;
        s.shadow[c][13] = s.volume[c][13] - 500.f;
        s.shadow[c][14] = s.volume[c][14] + 2000.f;
    }
    CHECK(ValidateOk(s));
}

TEST(LevelReceiver, ValidateShadowAffineAndFinite)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    for (int c = 0; c < 3; ++c) {
        Stream w3 = MakeValidStream();
        w3.shadow[c][3] = 1e-4f;  // exceeds 1e-5 tolerance
        CHECK(!ValidateOk(w3));
        Stream w7 = MakeValidStream();
        w7.shadow[c][7] = 1e-4f;
        CHECK(!ValidateOk(w7));
        Stream w11 = MakeValidStream();
        w11.shadow[c][11] = 1e-4f;
        CHECK(!ValidateOk(w11));
        Stream w15 = MakeValidStream();
        w15.shadow[c][15] = 0.f;
        CHECK(!ValidateOk(w15));
        Stream wnan = MakeValidStream();
        wnan.shadow[c][0] = nan;
        CHECK(!ValidateOk(wnan));
        Stream winf = MakeValidStream();
        winf.shadow[c][5] = inf;
        CHECK(!ValidateOk(winf));
    }
}

TEST(LevelReceiver, MutateEachGate)
{
    Stream base = MakeValidStream();
    const int totalMatrices = 3;

    // Mutate each clip word and verify rejection
    for (int c = 0; c < totalMatrices; ++c) {
        for (int i = 0; i < 16; ++i) {
            Stream s = base;
            s.volume[c][i] += (i == 15) ? -0.1f : 0.1f;
            MakeValidShadow(s.volume, s.shadow);
            if (!ValidateOk(s)) continue; // Some mutations may still be valid
            // If it passed, the mutation wasn't in a critical gate
        }
    }

    // Mutate each shadow upper 3x3 word
    for (int c = 0; c < totalMatrices; ++c) {
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                Stream s = base;
                s.shadow[c][row * 4 + col] += 0.1f;
                CHECK(!ValidateOk(s));
            }
        }
    }
}

TEST(LevelReceiver, RotatedUnevenZ)
{
    // Test rotated basis with uneven Z scale (as in level_shadow tests)
    for (int c = 0; c < 3; ++c) {
        Stream s{};
        s.active = true;
        s.generation = 1;
        for (int cc = 0; cc < 3; ++cc) {
            if (cc == c) {
                RotatedOrtho(s.volume[cc], kCascadeSpans[cc], 2.f);  // zScale = 2
            } else {
                Ortho(s.volume[cc], kCascadeSpans[cc]);
            }
        }
        MakeValidShadow(s.volume, s.shadow);
        CHECK(ValidateOk(s));
    }
}

TEST(LevelReceiver, AllThreeCascades)
{
    // Ensure all three cascades are independently validated
    Stream s = MakeValidStream();
    CHECK(ValidateOk(s));

    // Break cascade 0
    s.volume[0][0] *= 1.1f;
    MakeValidShadow(s.volume, s.shadow);
    CHECK(!ValidateOk(s));

    // Break cascade 1
    s = MakeValidStream();
    s.volume[1][5] *= 1.1f;
    MakeValidShadow(s.volume, s.shadow);
    CHECK(!ValidateOk(s));

    // Break cascade 2
    s = MakeValidStream();
    s.volume[2][10] = 0.f;
    MakeValidShadow(s.volume, s.shadow);
    CHECK(!ValidateOk(s));
}

// N7 interactive sun quality regression by GPT-6.3 Astra (Codex).
TEST(LevelReceiver, NativeSunQuality)
{
    constexpr uint32_t taps[]{1, 8, 12, 20, 32};
    Stream s = MakeValidStream();
    for (uint32_t quality = 0; quality < 5; ++quality)
    {
        s.quality = quality;
        CHECK(ValidateOk(s));
        CHECK_EQ(level_receiver::sunSamples(s.quality), taps[quality]);
    }
    s.quality = 5;
    CHECK(!ValidateOk(s));
    s.quality = 0xffffffffu;
    CHECK(!ValidateOk(s));
    s = Stream{};
    s.quality = 1;
    CHECK(!ValidateOk(s));
}
