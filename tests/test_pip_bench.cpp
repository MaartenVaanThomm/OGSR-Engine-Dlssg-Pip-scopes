#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

#include <string>
#include <vector>

using namespace pipdlssg;

namespace
{
constexpr float kDt = 1.f / 60.f;
}

TEST(PipBench, PercentileNearestRank)
{
    CHECK_EQ(BenchPercentile({}, 50.0), 0.0); // empty -> 0

    const std::vector<float> one = { 5.f };
    CHECK_EQ(BenchPercentile(one, 0.0), 5.0);   // single element, any p
    CHECK_EQ(BenchPercentile(one, 50.0), 5.0);
    CHECK_EQ(BenchPercentile(one, 100.0), 5.0);

    // Unsorted input is fine: the function takes a copy and sorts it.
    const std::vector<float> v = { 10.f, 1.f, 9.f, 2.f, 8.f, 3.f, 7.f, 4.f, 6.f, 5.f }; // 1..10
    CHECK_EQ(BenchPercentile(v, 0.0), 1.0);     // p=0 -> rank 1 (min)
    CHECK_EQ(BenchPercentile(v, 100.0), 10.0);  // p=100 -> rank n (max)
    CHECK_EQ(BenchPercentile(v, 10.0), 1.0);    // ceil(0.1 * 10) = 1
    CHECK_EQ(BenchPercentile(v, 25.0), 3.0);    // ceil(2.5) = 3
    CHECK_EQ(BenchPercentile(v, 50.0), 5.0);    // ceil(5) = 5
    CHECK_EQ(BenchPercentile(v, 90.0), 9.0);    // ceil(9) = 9
    CHECK_EQ(BenchPercentile(v, 95.0), 10.0);   // ceil(9.5) = 10
    CHECK_EQ(BenchPercentile(v, 99.0), 10.0);   // ceil(9.9) = 10
}

TEST(PipBench, Low1FpsUsesSlowestCeil1Percent)
{
    CHECK_EQ(BenchLow1Fps({}), 0.0); // empty -> 0

    // n < 100 -> slowest 1 frame: 1000 / 20 = 50 fps.
    CHECK_NEAR(BenchLow1Fps({ 16.f, 20.f, 17.f }), 50.0, 1e-9);

    // n = 250 -> ceil(2.5) = 3 slowest frames: three 100 ms frames -> 1000 / 100 = 10 fps.
    std::vector<float> v(250, 10.f);
    v[0] = v[1] = v[2] = 100.f;
    CHECK_NEAR(BenchLow1Fps(v), 10.0, 1e-9);

    // n = 100 -> ceil(1) = 1 slowest frame.
    std::vector<float> w(100, 10.f);
    w[42] = 50.f;
    CHECK_NEAR(BenchLow1Fps(w), 20.0, 1e-9);
}

TEST(PipBench, ComputeStatsAveragesAndPercentiles)
{
    const std::vector<float> frameMs = { 10.f, 20.f, 30.f, 40.f };
    const std::vector<float> pipCpu  = { 1.f, 2.f, 3.f, 4.f };
    const BenchStats s = BenchComputeStats(frameMs, pipCpu, 7);
    CHECK_EQ(s.frames, 4u);
    CHECK_EQ(s.discarded, 7u);
    CHECK_NEAR(s.meanMs, 25.0, 1e-12);
    CHECK_NEAR(s.avgFps, 1000.0 * 4 / 100.0, 1e-12); // avgFps vs meanMs: 40 vs 25
    CHECK_NEAR(s.p95Ms, 40.0, 1e-12);                 // ceil(0.95 * 4) = 4
    CHECK_NEAR(s.p99Ms, 40.0, 1e-12);
    CHECK_NEAR(s.pipCpuMs, 2.5, 1e-12);               // pipCpu mean over the same frames

    const BenchStats e = BenchComputeStats({}, {}, 3);
    CHECK_EQ(e.frames, 0u);
    CHECK_EQ(e.discarded, 3u);
    CHECK_EQ(e.avgFps, 0.0);
    CHECK_EQ(e.low1Fps, 0.0);
    CHECK_EQ(e.meanMs, 0.0);
    CHECK_EQ(e.p95Ms, 0.0);
    CHECK_EQ(e.p99Ms, 0.0);
    CHECK_EQ(e.pipCpuMs, 0.0);
}

TEST(PipBench, CostAndNoiseFromSegmentMeans)
{
    double cost = 0.0, noise = 0.0;
    CHECK(BenchCostAndNoise({ 10.0, 12.0 }, { 14.0, 20.0 }, cost, noise));
    CHECK_NEAR(cost, 17.0 - 11.0, 1e-12);  // mean(on) - mean(off)
    CHECK_NEAR(noise, 6.0, 1e-12);         // max(range on = 6, range off = 2)

    // Single segment per side -> range 0 -> noise 0, still valid.
    CHECK(BenchCostAndNoise({ 10.0 }, { 15.0 }, cost, noise));
    CHECK_NEAR(cost, 5.0, 1e-12);
    CHECK_EQ(noise, 0.0);

    // No valid on or no valid off -> false.
    CHECK(!BenchCostAndNoise({}, { 15.0 }, cost, noise));
    CHECK(!BenchCostAndNoise({ 10.0 }, {}, cost, noise));
    CHECK(!BenchCostAndNoise({}, {}, cost, noise));
}

TEST(PipBench, FrameAimedRule)
{
    CHECK(BenchFrameAimed(true, false, 0.f));        // PiP off: only zoom matters
    CHECK(BenchFrameAimed(true, true, kBenchAimK));   // PiP on, aim_k at threshold
    CHECK(!BenchFrameAimed(true, true, 0.998f));     // PiP on, aim_k below threshold
    CHECK(!BenchFrameAimed(false, false, 1.f));      // not zoomed
    CHECK(!BenchFrameAimed(false, true, 1.f));
}

TEST(PipBench, SegmentPipAlternatesStartingOff)
{
    CHECK(!BenchSegmentPipOn(0));
    CHECK(BenchSegmentPipOn(1));
    CHECK(!BenchSegmentPipOn(2));
    CHECK(BenchSegmentPipOn(3));
    CHECK(!BenchSegmentPipOn(4));
    CHECK(BenchSegmentPipOn(5));
}

TEST(PipBench, TagValidation)
{
    CHECK(BenchTagValid("a"));
    CHECK(BenchTagValid("Bench_01-x"));
    CHECK(BenchTagValid(std::string(32, 'a')));  // 32 chars ok
    CHECK(!BenchTagValid(""));                    // empty
    CHECK(!BenchTagValid(std::string(33, 'a'))); // too long
    CHECK(!BenchTagValid("a b"));                 // space
    CHECK(!BenchTagValid("a.b"));                 // dot
    CHECK(!BenchTagValid("a/b"));
}

TEST(PipBench, CsvHeadersExactlyAsSpec)
{
    CHECK_EQ(BenchFrameCsvHeader(), std::string("seg,attempt,pip,t_ms,frame_ms,pip_cpu_ms,aimed,counted,pip_fov,aim_k,snap_ok,pip_ran"));
    CHECK_EQ(BenchSummaryCsvHeader(), std::string("tag,row,pip,frames,discarded,valid,avg_fps,low1_fps,mean_ms,p95_ms,p99_ms,pip_cpu_ms"));
}

TEST(PipBench, FrameCountedRuleIncludesSnapOkAndPipRan)
{
    // R5: counted only when the sequencer counts (post-settle && aimed) AND the snapshot matches
    // the frame the delta measures AND the PiP pass ran iff the segment wants PiP on.
    CHECK(BenchFrameCounted(true, true, true, true));    // on-segment frame, pass ran
    CHECK(BenchFrameCounted(true, true, false, false));  // off-segment frame, no pass
    CHECK(!BenchFrameCounted(true, true, true, false));  // off-segment but pass ran (transition)
    CHECK(!BenchFrameCounted(true, true, false, true));   // on-segment but pass did not run (transition)
    CHECK(!BenchFrameCounted(true, false, true, true));  // snap_ok = 0 (render skipped)
    CHECK(!BenchFrameCounted(false, true, true, true));  // not counted by the sequencer (settle/not aimed)
}

TEST(PipBench, CostRowValidOnlyForCompleteRuns)
{
    // R8: valid only if the run completed all segments and both sides have 3 valid segments.
    CHECK(BenchCostRowValid(true, 3, 3));
    CHECK(!BenchCostRowValid(false, 3, 3));  // stopped/aborted
    CHECK(!BenchCostRowValid(true, 2, 3));   // an off segment invalid
    CHECK(!BenchCostRowValid(true, 3, 2));   // an on segment invalid
    CHECK(!BenchCostRowValid(true, 3, 0));
    CHECK(!BenchCostRowValid(true, 0, 0));
    CHECK(std::fabs(kBenchArmTimeoutS - 60.f) < 1e-6f); // R3 arming timeout constant
}

TEST(PipBench, SummaryCsvRowFormat)
{
    const std::vector<float> frameMs = { 10.f, 20.f, 30.f, 40.f };
    const std::vector<float> pipCpu  = { 1.f, 2.f, 3.f, 4.f };
    const BenchStats s = BenchComputeStats(frameMs, pipCpu, 7); // avg 40, low1 25, mean 25, p95/p99 40, cpu 2.5
    CHECK_EQ(BenchSummaryCsvRow("t1", "seg0", 0, s, true),
             std::string("t1,seg0,0,4,7,1,40.0000,25.0000,25.0000,40.0000,40.0000,2.5000"));
    CHECK_EQ(BenchSummaryCsvRow("t1", "cost", -1, s, false),
             std::string("t1,cost,-1,4,7,0,40.0000,25.0000,25.0000,40.0000,40.0000,2.5000"));
}

TEST(PipBench, SequencerFullRunAlwaysAimed)
{
    BenchSequencer seq;
    CHECK(seq.stage() == BenchStage::Idle);
    seq.Start();
    CHECK(seq.stage() == BenchStage::StartDelay);

    int frames = 0;
    int segmentEnds = 0;
    int lastSegSeen = -1;
    bool sawStartDelay = false, sawWarmup = false;
    std::vector<int> endedSegs, endedAttempts;
    std::vector<bool> endedValid;
    while (seq.stage() != BenchStage::Done && frames < 20000)
    {
        const BenchFrameInfo info = seq.Update(kDt, true);
        ++frames;
        if (info.stage == BenchStage::StartDelay)
            sawStartDelay = true;
        if (info.stage == BenchStage::Warmup)
            sawWarmup = true;
        if (info.stage == BenchStage::Segment)
        {
            // PiP alternates off/on starting off; first 1 s not counted (always aimed here).
            CHECK_EQ(info.pipOn, BenchSegmentPipOn(info.seg));
            CHECK(info.seg >= lastSegSeen); // segments never go backwards
            lastSegSeen = info.seg;
            CHECK_EQ(info.counted, info.tInStageS >= kBenchSettleS - 1e-4f);
            CHECK(info.tInStageS < kBenchSegmentS); // boundary frame belongs to the stage it started in
        }
        else
        {
            CHECK_EQ(info.seg, -1);
            CHECK(!info.counted);
        }
        if (seq.segmentEnded())
        {
            ++segmentEnds;
            CHECK_EQ(seq.lastSegment(), segmentEnds - 1); // segments 0..5 in order, attempt 0
            CHECK_EQ(seq.lastAttempt(), 0);
            CHECK(seq.lastSegmentValid());
            CHECK(!seq.lastSegmentWillRepeat());
            endedSegs.push_back(seq.lastSegment());
            endedAttempts.push_back(seq.lastAttempt());
            endedValid.push_back(seq.lastSegmentValid());
        }
    }
    CHECK(seq.stage() == BenchStage::Done);
    CHECK(sawStartDelay && sawWarmup);
    CHECK_EQ(segmentEnds, kBenchSegments);
    // ~ (8 + 5 + 6*20) s at 60 fps = 7980 frames.
    CHECK(frames > 7900 && frames < 8100);
}

TEST(PipBench, SequencerSegmentRepeatAndInvalidAfterTwoRetries)
{
    BenchSequencer seq;
    seq.Start();
    // Aim lost for the whole bench: every segment repeats twice, then is marked invalid.
    int frames = 0;
    int ends = 0;
    int seg0Attempts = 0;
    while (seq.stage() != BenchStage::Done && frames < 60000)
    {
        seq.Update(kDt, false);
        ++frames;
        if (seq.segmentEnded())
        {
            ++ends;
            if (seq.lastSegment() == 0)
            {
                ++seg0Attempts;
                CHECK_EQ(seq.lastAttempt(), seg0Attempts - 1);
                CHECK(!seq.lastSegmentValid());
                CHECK_EQ(seq.lastSegmentWillRepeat(), seq.lastAttempt() < kBenchMaxRetries);
            }
        }
    }
    CHECK(seq.stage() == BenchStage::Done);
    CHECK_EQ(seg0Attempts, 1 + kBenchMaxRetries);   // attempt 0 + 2 retries, never more
    CHECK_EQ(ends, kBenchSegments * (1 + kBenchMaxRetries));
}

TEST(PipBench, SequencerRepeatThenValidOnRetry)
{
    BenchSequencer seq;
    seq.Start();
    // In segment 0 attempt 0, lose aim for the second half (t >= 10 s): the aimed fraction of
    // post-settle frames drops below 90% and the segment repeats; attempt 1 is fully aimed.
    int frames = 0;
    int segment0Ends = 0;
    bool inSeg0Attempt0 = false;
    float prevT = 0.f;
    while (seq.stage() != BenchStage::Done && frames < 60000)
    {
        const bool aimed = !(inSeg0Attempt0 && prevT >= 10.f);
        const BenchFrameInfo info = seq.Update(kDt, aimed);
        ++frames;
        if (info.stage == BenchStage::Segment && info.seg == 0 && info.attempt == 0)
            inSeg0Attempt0 = true;
        prevT = info.tInStageS;
        if (seq.segmentEnded() && seq.lastSegment() == 0)
        {
            inSeg0Attempt0 = false;
            ++segment0Ends;
            if (segment0Ends == 1)
            {
                CHECK(!seq.lastSegmentValid());
                CHECK(seq.lastSegmentWillRepeat());
            }
            else
            {
                CHECK_EQ(seq.lastAttempt(), 1);
                CHECK(seq.lastSegmentValid());
                CHECK(!seq.lastSegmentWillRepeat());
            }
        }
    }
    CHECK(seq.stage() == BenchStage::Done);
    CHECK_EQ(segment0Ends, 2); // repeated once, then valid
}

TEST(PipBench, SequencerBoundaryFrameAndWantsPip)
{
    BenchSequencer seq;
    bool pip = false;
    CHECK(!seq.WantsPip(pip)); // Idle: unchanged
    seq.Start();
    CHECK(seq.stage() == BenchStage::StartDelay);
    CHECK(!seq.WantsPip(pip)); // StartDelay: unchanged

    // Run to the warm-up. The frame crossing the 8 s boundary still reports StartDelay;
    // the next Update performs the transition and starts the warm-up at t = 0.
    BenchFrameInfo info;
    int frames = 0;
    do
    {
        info = seq.Update(kDt, true);
        ++frames;
        if (info.stage == BenchStage::StartDelay)
        {
            CHECK(info.tInStageS < kBenchStartDelayS); // boundary frame stays in StartDelay
            if (info.tInStageS + kDt >= kBenchStartDelayS) // this Update crossed the boundary
                CHECK(seq.WantsPip(pip) && pip); // R5 lookahead: warm-up pip before its first Update
        }
    } while (info.stage == BenchStage::StartDelay && frames < 1000);
    // After the boundary-crossing Update the transition is pending: WantsPip looks through it.
    CHECK(seq.WantsPip(pip) && pip);
    CHECK(info.stage == BenchStage::Warmup);
    CHECK_NEAR(info.tInStageS, 0.0, 1e-6);
    CHECK(seq.WantsPip(pip) && pip); // warm-up forces PiP on

    // Run to segment 0 (PiP off); the first segment frame starts at t = 0.
    do
    {
        info = seq.Update(kDt, true);
    } while (info.stage == BenchStage::Warmup);
    const BenchFrameInfo segFirst = info;
    CHECK(segFirst.stage == BenchStage::Segment);
    CHECK_EQ(segFirst.seg, 0);
    CHECK_EQ(segFirst.attempt, 0);
    CHECK(!segFirst.pipOn);
    CHECK(seq.WantsPip(pip) && !pip);
    CHECK(!segFirst.counted); // settle

    BenchFrameInfo last;
    do
    {
        last = seq.Update(kDt, true);
    } while (!seq.segmentEnded());
    CHECK(last.stage == BenchStage::Segment);      // boundary frame still in the segment
    CHECK(last.tInStageS < kBenchSegmentS);
    CHECK_EQ(seq.lastSegment(), 0);
    // R5: right after the segment-ending Update the transition is pending, and WantsPip must
    // already report the NEXT segment's pip (the bench applies the toggle before that
    // segment's first frame renders).
    CHECK(seq.WantsPip(pip) && pip);
    const BenchFrameInfo next = seq.Update(kDt, true);
    CHECK(next.stage == BenchStage::Segment);
    CHECK_EQ(next.seg, 1);
    CHECK(next.pipOn);                               // alternating: segment 1 is on
    CHECK_NEAR(next.tInStageS, 0.0, 1e-6);
    CHECK(seq.WantsPip(pip) && pip);                 // still segment 1's pip after the Update
    CHECK(!seq.segmentEnded());                     // cleared by the next Update
}

TEST(PipBench, SequencerWantsPipLooksThroughPendingTransition)
{
    // R5 dedicated: on the frame AFTER a segment ended (pending transition), WantsPip called
    // before the next Update already returns the new segment's pip - both at a normal
    // advance (off -> on) and at a repeat (same segment, attempt+1).
    BenchSequencer seq;
    seq.Start();
    bool pip = false;
    BenchFrameInfo info;
    // run until the first segment frame (through start delay and warm-up)
    do { info = seq.Update(kDt, true); } while (info.stage != BenchStage::Segment);
    CHECK_EQ(info.seg, 0);
    CHECK(!info.pipOn);
    // run to the end of segment 0:
    do { info = seq.Update(kDt, true); } while (!seq.segmentEnded());
    CHECK_EQ(seq.lastSegment(), 0);
    CHECK(seq.WantsPip(pip) && pip); // pending transition to segment 1 (on) - before its first Update
    info = seq.Update(kDt, true);
    CHECK_EQ(info.seg, 1);
    CHECK(info.pipOn);
    CHECK(seq.WantsPip(pip) && pip);

    // Repeat case: make segment 1 unaimed so it repeats; after its end WantsPip must still
    // report segment 1 (on), not segment 2.
    do { info = seq.Update(kDt, false); } while (!seq.segmentEnded());
    CHECK_EQ(seq.lastSegment(), 1);
    CHECK(seq.lastSegmentWillRepeat());
    CHECK(seq.WantsPip(pip) && pip); // same segment again (attempt 1), still on
    info = seq.Update(kDt, true);
    CHECK_EQ(info.seg, 1);
    CHECK_EQ(info.attempt, 1);
    CHECK(info.pipOn);
    CHECK(seq.WantsPip(pip) && pip);
}

TEST(PipBench, FrameDriverPairsRowsAndAppliesBoundaryToggleBeforeRender)
{
    BenchFrameDriver driver;
    driver.Start();
    bool cvarPip = false;
    int rows = 0;
    int ignoredOnRender = -1;
    int skippedRender = -1;
    bool sawOffToOnBoundary = false;
    std::vector<bool> segmentValid(kBenchSegments, false);

    for (std::uint32_t renderedFrame = 0; renderedFrame < 200 && !driver.completed(); ++renderedFrame)
    {
        const BenchFrameInfo render = driver.nextFrame();
        const bool ignoreCvar =
            render.stage == BenchStage::Segment && render.seg == 1 && render.attempt == 0 &&
            std::fabs(render.tInStageS - 1.f) < 1e-5f;
        const bool skipRender =
            render.stage == BenchStage::Segment && render.seg == 2 && render.attempt == 0 &&
            std::fabs(render.tInStageS - 5.f) < 1e-5f;

        BenchRenderSnapshot snap;
        snap.frame = skipRender ? renderedFrame - 1 : renderedFrame;
        snap.pipCvar = cvarPip;
        snap.zoomed = true;
        snap.aimK = 1.f;
        snap.ran = ignoreCvar ? false : cvarPip;
        snap.cpuMs = static_cast<float>(1000 + renderedFrame);
        snap.fov = static_cast<float>(renderedFrame);

        const BenchDriverUpdate update = driver.Update(1.f, renderedFrame, snap);
        if (update.hasRow)
        {
            ++rows;
            CHECK(update.row.frame.stage == render.stage);
            CHECK_EQ(update.row.frame.seg, render.seg);
            CHECK_EQ(update.row.frame.attempt, render.attempt);
            CHECK_NEAR(update.row.frame.tInStageS, render.tInStageS, 1e-6);
            CHECK_EQ(update.row.frame.pipOn, render.pipOn);
            CHECK_NEAR(update.row.frameMs, 1000.f, 1e-6);
            CHECK_EQ(update.row.aimed, BenchFrameAimed(true, cvarPip, 1.f));
            CHECK_EQ(update.row.snapOk, !skipRender);
            CHECK_EQ(update.row.pipRan, snap.ran);

            if (ignoreCvar)
            {
                ignoredOnRender = static_cast<int>(renderedFrame);
                CHECK(!update.row.counted);
                CHECK(update.row.snapOk);
            }
            if (skipRender)
            {
                skippedRender = static_cast<int>(renderedFrame);
                CHECK(!update.row.counted);
                CHECK(!update.row.snapOk);
                CHECK_EQ(update.row.pipCpuMs, 0.f);
            }
        }

        if (driver.segmentEnded() &&
            driver.lastSegment() == 0 && !driver.lastSegmentWillRepeat())
        {
            CHECK(update.next.stage == BenchStage::Segment);
            CHECK_EQ(update.next.seg, 1);
            CHECK(update.setPip && update.pipOn);
            sawOffToOnBoundary = true;
        }
        if (driver.segmentEnded())
        {
            CHECK(driver.lastSegment() >= 0 && driver.lastSegment() < kBenchSegments);
            segmentValid[driver.lastSegment()] = driver.lastSegmentValid();
        }
        if (update.setPip)
            cvarPip = update.pipOn;
    }

    CHECK(driver.completed());
    CHECK_EQ(rows, kBenchSegments * 20); // one row for each 1 s render, including settle frames
    CHECK(ignoredOnRender >= 0);
    CHECK(skippedRender >= 0);
    CHECK(sawOffToOnBoundary);
    for (bool valid : segmentValid)
        CHECK(valid);
}

TEST(PipBench, FrameDriverUsesFinalCountedPredicateForRetryValidity)
{
    BenchFrameDriver driver;
    driver.Start();
    bool cvarPip = false;
    int segment0Attempts = 0;
    bool sawInvalidZeroCountAttempt = false;
    bool sawValidRetry = false;
    std::size_t attempt0PostSettle = 0;
    std::size_t attempt0Counted = 0;

    for (std::uint32_t renderedFrame = 0; renderedFrame < 200 && !driver.completed(); ++renderedFrame)
    {
        const BenchFrameInfo render = driver.nextFrame();
        const bool invalidateAttempt =
            render.stage == BenchStage::Segment && render.seg == 0 && render.attempt == 0;

        BenchRenderSnapshot snap;
        // Aimed remains true, but the stale snapshot makes every post-settle sample uncountable.
        snap.frame = invalidateAttempt ? 0xffffffffu : renderedFrame;
        snap.pipCvar = cvarPip;
        snap.zoomed = true;
        snap.aimK = 1.f;
        snap.ran = cvarPip;
        snap.cpuMs = 2.f;

        const BenchDriverUpdate update = driver.Update(1.f, renderedFrame, snap);
        if (update.hasRow && update.row.frame.seg == 0 && update.row.frame.attempt == 0)
        {
            if (update.row.frame.tInStageS >= kBenchSettleS)
            {
                ++attempt0PostSettle;
                if (update.row.counted)
                    ++attempt0Counted;
            }
        }
        if (driver.segmentEnded() && driver.lastSegment() == 0)
        {
            ++segment0Attempts;
            if (driver.lastAttempt() == 0)
            {
                sawInvalidZeroCountAttempt =
                    !driver.lastSegmentValid() && driver.lastSegmentWillRepeat();
            }
            else if (driver.lastAttempt() == 1)
            {
                sawValidRetry =
                    driver.lastSegmentValid() && !driver.lastSegmentWillRepeat();
            }
        }
        if (update.setPip)
            cvarPip = update.pipOn;
    }

    CHECK(driver.completed());
    CHECK_EQ(segment0Attempts, 2);
    CHECK(attempt0PostSettle > 0);
    CHECK_EQ(attempt0Counted, 0u);
    CHECK(sawInvalidZeroCountAttempt);
    CHECK(sawValidRetry);

    // Arming a fresh driver/run must not retain prior completion.
    driver.Start();
    CHECK(!driver.completed());
    CHECK(driver.stage() == BenchStage::StartDelay);
}

TEST(PipBench, FrameDriverScreenshotFrameNotCountedAndSegmentStaysValid)
{
    // R10: the render that took the bench screenshot (~240 ms frame time) lands in the CSV with
    // counted=0, but it still counts as aimed, so the segment's validity is unaffected.
    BenchFrameDriver driver;
    driver.Start();
    bool cvarPip = false;
    bool screenshotFed = false;
    int screenshotRowIndex = -1;
    bool seg1Valid = false, seg1Repeats = true;
    std::vector<bool> seg1CountedRows; // counted flag of each seg-1 post-settle row, in order

    for (std::uint32_t renderedFrame = 0; renderedFrame < 10000 && !driver.completed(); ++renderedFrame)
    {
        const BenchFrameInfo render = driver.nextFrame();
        // One post-settle frame of the first PiP-on segment (seg 1) takes the screenshot.
        const bool screenshotRender = !screenshotFed && render.stage == BenchStage::Segment &&
            render.seg == 1 && std::fabs(render.tInStageS - 5.f) < 1e-5f;

        BenchRenderSnapshot snap;
        snap.frame = renderedFrame;
        snap.pipCvar = cvarPip;
        snap.zoomed = true;
        snap.aimK = kBenchAimK;
        snap.ran = cvarPip;
        snap.cpuMs = 0.5f;
        snap.screenshot = screenshotRender;

        const BenchDriverUpdate update = driver.Update(screenshotRender ? 0.24f : 1.f, renderedFrame, snap);
        if (screenshotRender)
            screenshotFed = true;
        if (update.setPip)
            cvarPip = update.pipOn;

        if (update.hasRow && update.row.frame.seg == 1 && update.row.frame.tInStageS >= kBenchSettleS)
        {
            if (screenshotRender)
            {
                screenshotRowIndex = static_cast<int>(seg1CountedRows.size());
                CHECK(!update.row.counted);
                CHECK(!update.row.frame.counted);
                CHECK(update.row.aimed); // still aimed, so the aimed fraction keeps it
                CHECK(update.row.snapOk);
                CHECK(update.row.pipRan);
                CHECK_NEAR(update.row.frameMs, 240.f, 1e-3);
            }
            seg1CountedRows.push_back(update.row.counted);
        }
        if (driver.segmentEnded() && driver.lastSegment() == 1)
        {
            seg1Valid = driver.lastSegmentValid();
            seg1Repeats = driver.lastSegmentWillRepeat();
        }
    }

    CHECK(screenshotFed);
    CHECK(screenshotRowIndex >= 1); // a normal counted row exists before the screenshot
    CHECK(seg1CountedRows.size() > static_cast<std::size_t>(screenshotRowIndex) + 1); // and after it
    for (std::size_t i = 0; i < seg1CountedRows.size(); ++i)
        CHECK_EQ(seg1CountedRows[i], i != static_cast<std::size_t>(screenshotRowIndex)); // neighbours counted
    CHECK(seg1Valid);
    CHECK(!seg1Repeats);
    CHECK(driver.completed());
}
