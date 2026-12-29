#include "mini_test.h"

#include "../ogsr_engine/Include/level_frame.h"

#include <cmath>
#include <string>

// CPU sequence tests for the N8 M1 1A per-view frame record: moving frames,
// missed PiP frames, zoom-era continuity, cuts, reload/resize generations,
// swapped view IDs, stale generations and exposure records.

namespace {
using level_frame::Record;
using level_frame::Sequencer;
using level_frame::ViewId;

Record Begin(Sequencer& seq, ViewId v, uint64_t frame, uint32_t w = 1280, uint32_t h = 720,
             bool aaEnabled = true) {
    Record r{};
    std::string error;
    CHECK(seq.begin(v, frame, w, h, r, error, 0, aaEnabled));
    return r;
}

TEST(LevelFrame, MovingFramesAdvanceJitterAndSlot) {
    Sequencer seq;
    const Record a = Begin(seq, ViewId::Main, 10);
    CHECK_EQ(a.generation, 1u);
    CHECK_EQ(a.jitterPhase, 2u); // device frame 10 % FFX period 8
    CHECK(!a.historyValid);
    seq.commitPresented(ViewId::Main, true);
    const Record b = Begin(seq, ViewId::Main, 11);
    CHECK_EQ(b.jitterPhase, 3u);
    CHECK(b.historyValid);
    CHECK_EQ(b.historySlot, 11u % level_frame::kHistorySlotsPerView);
    CHECK(std::fabs(b.jitterX) <= 0.5f && std::fabs(b.jitterY) <= 0.5f);
}

TEST(LevelFrame, AADisabledUsesIdentityJitterAndNeverArmsHistory) {
    Sequencer seq;
    const Record off = Begin(seq, ViewId::Main, 10, 1280, 720, false);
    CHECK(!off.aaEnabled);
    CHECK_EQ(off.jitterPhase, 0u);
    CHECK_EQ(off.jitterX, 0.f);
    CHECK_EQ(off.jitterY, 0.f);
    CHECK(!off.historyValid);
    CHECK(!level_frame::temporalResolveEnabled(off));
    seq.commitPresented(ViewId::Main, false);

    const Record next = Begin(seq, ViewId::Main, 11, 1280, 720, false);
    CHECK_EQ(next.generation, off.generation);
    CHECK_EQ(next.jitterPhase, 0u);
    CHECK_EQ(next.jitterX, 0.f);
    CHECK_EQ(next.jitterY, 0.f);
    CHECK(!next.historyValid);

    Record bad = off;
    bad.jitterPhase = 1;
    std::string error;
    CHECK(!level_frame::validateRecord(bad, error));
    CHECK_EQ(error, "frame_aa_off_jitter_not_identity");
}

TEST(LevelFrame, AAToggleCutsHistoryAndKeepsDeviceFramePhase) {
    Sequencer seq;
    const Record on = Begin(seq, ViewId::Main, 10);
    CHECK(level_frame::temporalResolveEnabled(on));
    seq.commitPresented(ViewId::Main, true);

    const Record off = Begin(seq, ViewId::Main, 11, 1280, 720, false);
    CHECK_EQ(off.generation, on.generation + 1);
    CHECK(!off.historyValid);
    seq.commitPresented(ViewId::Main, false);
    const Record offNext = Begin(seq, ViewId::Main, 12, 1280, 720, false);
    CHECK_EQ(offNext.generation, off.generation);
    CHECK(!offNext.historyValid);
    seq.commitPresented(ViewId::Main, false);

    const Record reenabled = Begin(seq, ViewId::Main, 13);
    CHECK_EQ(reenabled.generation, off.generation + 1);
    CHECK(!reenabled.historyValid); // the first AA-on frame must warm up
    float x = 0.f, y = 0.f;
    uint32_t phase = 0, period = 0;
    level_frame::jitterOffsetFFX(13, 1280, 1280, x, y, phase, period);
    CHECK_EQ(reenabled.jitterPhase, phase);
    CHECK_EQ(reenabled.jitterPeriod, period);
    CHECK(std::fabs(reenabled.jitterX - x) < 1e-6f);
    CHECK(std::fabs(reenabled.jitterY - y) < 1e-6f);
    seq.commitPresented(ViewId::Main, true);

    const Record nextOn = Begin(seq, ViewId::Main, 14);
    CHECK(nextOn.historyValid);
    CHECK_EQ(nextOn.generation, reenabled.generation);
    CHECK_EQ(nextOn.jitterPhase, 6u);
    Record pip = nextOn;
    pip.viewId = ViewId::Pip;
    CHECK(!level_frame::temporalResolveEnabled(pip));
}

TEST(LevelFrame, MissedPipFramesAllowedButBackwardsRejected) {
    Sequencer seq;
    Begin(seq, ViewId::Pip, 10);
    const Record r = Begin(seq, ViewId::Pip, 13); // PiP presented every 3rd frame
    CHECK_EQ(r.frame, 13ull);
    Record out{};
    std::string error;
    CHECK(!seq.begin(ViewId::Pip, 12, 1280, 720, out, error));
    CHECK_EQ(error, "frame_not_monotonic");
    CHECK(!seq.begin(ViewId::Pip, 13, 1280, 720, out, error));
}

TEST(LevelFrame, CutAndResizeBumpGenerationAndKillHistory) {
    Sequencer seq;
    Begin(seq, ViewId::Main, 1);
    seq.commitPresented(ViewId::Main, true);
    seq.cut(ViewId::Main); // camera cut / reload
    const Record afterCut = Begin(seq, ViewId::Main, 2);
    CHECK_EQ(afterCut.generation, 2u);
    CHECK(!afterCut.historyValid);
    CHECK_EQ(afterCut.jitterPhase, 2u); // cut does not restart device-frame jitter
    seq.commitPresented(ViewId::Main, true);
    const Record resized = Begin(seq, ViewId::Main, 3, 1920, 1080); // resize
    CHECK_EQ(resized.generation, 3u);
    CHECK(!resized.historyValid);
    const Record sameSize = Begin(seq, ViewId::Main, 4, 1920, 1080);
    CHECK_EQ(sameSize.generation, 3u);
}

TEST(LevelFrame, SwappedViewAndStaleGenerationRejected) {
    Sequencer seq;
    Record r = Begin(seq, ViewId::Main, 1);
    std::string error;
    CHECK(!seq.check(r, ViewId::Pip, error));
    CHECK_EQ(error, "frame_view_mismatch");
    CHECK(seq.check(r, ViewId::Main, error));
    seq.cut(ViewId::Main);
    CHECK(!seq.check(r, ViewId::Main, error));
    CHECK_EQ(error, "frame_stale_generation");
}

TEST(LevelFrame, CameraCutKeepsExposureGenerationOnlyWhenAsked) {
    for (const bool keep : {true, false}) {
        Sequencer seq;
        seq.keepExposure(keep);
        const Record first = Begin(seq, ViewId::Main, 1);
        CHECK_EQ(first.exposureGeneration, first.generation);
        seq.commitPresented(ViewId::Main, true);
        seq.cameraCut(ViewId::Main);
        const Record cut = Begin(seq, ViewId::Main, 2);
        CHECK_EQ(cut.generation, first.generation + 1);
        CHECK(!cut.historyValid); // temporal history dies either way
        CHECK_EQ(cut.exposureGeneration, keep ? first.exposureGeneration : cut.generation);

        // An AA change drops history only.
        Record aaOff;
        std::string error;
        CHECK(seq.begin(ViewId::Main, 3, cut.width, cut.height, aaOff, error, 0, false));
        CHECK_EQ(aaOff.generation, cut.generation + 1);
        CHECK_EQ(aaOff.exposureGeneration, keep ? first.exposureGeneration : aaOff.generation);

        // Reload and resize restart exposure in both modes.
        seq.cut(ViewId::Main);
        Record reloaded;
        CHECK(seq.begin(ViewId::Main, 4, cut.width, cut.height, reloaded, error, 0, false));
        CHECK_EQ(reloaded.exposureGeneration, aaOff.exposureGeneration + 1);
        Record resized;
        CHECK(seq.begin(ViewId::Main, 5, cut.width / 2, cut.height, resized, error, 0, false));
        CHECK_EQ(resized.exposureGeneration, reloaded.exposureGeneration + 1);
        if (!keep) CHECK_EQ(resized.exposureGeneration, resized.generation);
    }
}

TEST(LevelFrame, ExposureRecordedPerGenerationStaleRejected) {
    Sequencer seq;
    Begin(seq, ViewId::Main, 1);
    std::string error;
    CHECK(seq.setExposure(ViewId::Main, 1, 1.25f, error));
    const Record r = Begin(seq, ViewId::Main, 2);
    CHECK(r.exposureRecorded);
    CHECK(std::fabs(r.exposure - 1.25f) < 1e-6f);
    CHECK(!seq.setExposure(ViewId::Main, 99, 1.0f, error));
    CHECK_EQ(error, "frame_exposure_stale_generation");
    CHECK(!seq.setExposure(ViewId::Main, 1, 0.0f, error));
    CHECK_EQ(error, "frame_exposure_invalid");
    // Unity stays the recorded value when unscaled on a fresh sequencer.
    Sequencer fresh;
    const Record u = Begin(fresh, ViewId::Pip, 1);
    CHECK(!u.exposureRecorded);
    CHECK(std::fabs(u.exposure - 1.0f) < 1e-6f);
}

TEST(LevelFrame, JitterMatchesFFXHaltonKnownValues) {
    float x = 0.f, y = 0.f;
    uint32_t phase = 0, period = 0;
    // R4 manifest values (lead re-verification): phase 5 and phase 3.
    level_frame::jitterOffsetFFX(5, 2560, 2560, x, y, phase, period);
    CHECK_EQ(period, 8u);
    CHECK_EQ(phase, 5u);
    CHECK(std::fabs(x - (-0.125f)) < 1e-6f);
    CHECK(std::fabs(y - (-0.277778f)) < 1e-5f);
    level_frame::jitterOffsetFFX(3, 2560, 2560, x, y, phase, period);
    CHECK(std::fabs(x - (-0.375f)) < 1e-6f);
    CHECK(std::fabs(y - (-0.055556f)) < 1e-5f);
    // Upscale: phase count grows with (display/render)^2.
    CHECK_EQ(level_frame::jitterPhaseCountFFX(1280, 2560), 32u);
    CHECK_EQ(level_frame::jitterPhaseCountFFX(2560, 2560), 8u);
}

TEST(LevelFrame, ValidateRecordRejectsBadFields) {
    Record r = Begin(*new Sequencer(), ViewId::Main, 1);
    std::string error;
    CHECK(level_frame::validateRecord(r, error));
    Record bad = r;
    bad.jitterX = 0.75f;
    CHECK(!level_frame::validateRecord(bad, error));
    CHECK_EQ(error, "frame_jitter_out_of_range");
    bad = r;
    bad.viewProjection[3] = std::nanf("");
    CHECK(!level_frame::validateRecord(bad, error));
    CHECK_EQ(error, "frame_non_finite_matrix");
    bad = r;
    bad.historySlot = level_frame::kHistorySlotsPerView;
    CHECK(!level_frame::validateRecord(bad, error));
    CHECK_EQ(error, "frame_history_slot_out_of_range");
}
} // namespace

TEST(LevelFrame, RecordNamesACameraCutOnlyWhenItDroppedHistory) {
    using namespace level_frame;
    Sequencer s;
    Record r{};
    std::string error;
    s.cameraCut(ViewId::Main); // startup: there was nothing to drop
    CHECK(s.begin(ViewId::Main, 1, 8, 8, r, error));
    CHECK(!r.cameraCut);
    s.commitPresented(ViewId::Main, true);
    s.cameraCut(ViewId::Main);
    CHECK(s.begin(ViewId::Main, 2, 8, 8, r, error));
    CHECK(r.cameraCut && !r.historyValid);
    s.commitPresented(ViewId::Main, true);
    CHECK(s.begin(ViewId::Main, 3, 8, 8, r, error));
    CHECK(!r.cameraCut && r.historyValid);
    s.cameraCut(ViewId::Main); // a resize in the same frame wins
    CHECK(s.begin(ViewId::Main, 4, 16, 8, r, error));
    CHECK(!r.cameraCut && !r.historyValid);
    s.commitPresented(ViewId::Main, true);
    s.cut(ViewId::Main); // reload or reset
    CHECK(s.begin(ViewId::Main, 5, 16, 8, r, error));
    CHECK(!r.cameraCut && !r.historyValid);
}

TEST(LevelFrame, DroppedHistoryIsInvalidOnceAndKeepsExposure) {
    using namespace level_frame;
    Sequencer s;
    s.keepExposure(true);
    Record r{};
    std::string error;
    CHECK(s.begin(ViewId::Main, 1, 8, 8, r, error));
    CHECK(s.setExposure(ViewId::Main, r.generation, .5f, error));
    s.commitPresented(ViewId::Main, true);
    CHECK(s.begin(ViewId::Main, 2, 8, 8, r, error));
    CHECK(r.historyValid);
    const auto exposureGeneration = r.exposureGeneration;
    s.commitPresented(ViewId::Main, true);
    s.dropHistory(ViewId::Main); // menu frames present no scene
    s.dropHistory(ViewId::Main);
    CHECK(s.begin(ViewId::Main, 9, 8, 8, r, error));
    CHECK(!r.historyValid && !r.cameraCut);
    CHECK_EQ(r.exposureGeneration, exposureGeneration);
    CHECK(r.exposureRecorded);
    s.commitPresented(ViewId::Main, true);
    CHECK(s.begin(ViewId::Main, 10, 8, 8, r, error));
    CHECK(r.historyValid);
}

TEST(LevelFrame, ClipJitterMovesNdcByTheOffsetAndKeepsHandsProjectionShape) {
    // HUD projection layout: words 12, 13, 15 zero, unit w axis.
    float m[16] = {1.2f, 0, 0, 0, 0, 1.6f, 0, 0, 0, 0, 1.f, 1.f, 0, 0, -.005f, 0};
    float j[16];
    std::memcpy(j, m, sizeof j);
    level_frame::jitterClip(j, .01f, -.02f);
    CHECK(j[12] == 0.f && j[13] == 0.f && j[15] == 0.f);
    CHECK(j[3] == m[3] && j[7] == m[7] && j[11] == m[11] && j[14] == m[14]);
    const float p[4] = {.3f, -.2f, 2.f, 1.f};
    const auto ndc = [&p](const float v[16], int axis) {
        float c = 0.f, w = 0.f;
        for (int k = 0; k < 4; ++k) {
            c += p[k] * v[k * 4 + axis];
            w += p[k] * v[k * 4 + 3];
        }
        return c / w;
    };
    CHECK(std::fabs(ndc(j, 0) - ndc(m, 0) - .01f) < 1e-6f);
    CHECK(std::fabs(ndc(j, 1) - ndc(m, 1) + .02f) < 1e-6f);
}
