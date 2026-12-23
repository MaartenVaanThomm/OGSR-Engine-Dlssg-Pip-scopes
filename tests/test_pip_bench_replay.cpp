#include "mini_test.h"
#include "test_env.h"

#include "../ogsr_engine/Include/immersion_replay_script.h"
#include "../ogsr_engine/Include/pip_dlssg_math.h"

#include <fstream>
#include <sstream>
#include <string>
#include <vector>

using namespace pipdlssg;

namespace
{
BenchRenderSnapshot Snap(std::uint32_t frame, bool pip = true, bool zoomed = true, float aimK = 1.f, bool ran = true, float cpu = 1.5f)
{
    BenchRenderSnapshot s;
    s.frame = frame;
    s.pipCvar = pip;
    s.zoomed = zoomed;
    s.aimK = aimK;
    s.ran = ran;
    s.cpuMs = cpu;
    s.fov = 5.f;
    return s;
}

BenchReplayFrameState State(std::uint32_t replayFrame, bool flash, int playFrame, bool active = true)
{
    BenchReplayFrameState f;
    f.active = active;
    f.flash = flash;
    f.replayFrame = replayFrame;
    f.playFrame = playFrame;
    return f;
}

size_t CountColumns(const std::string& line)
{
    size_t n = 1;
    bool quoted = false;
    for (char ch : line)
    {
        if (ch == '"')
            quoted = !quoted;
        else if (ch == ',' && !quoted)
            ++n;
    }
    return n;
}

} // namespace

TEST(PipBenchReplay, TagFromStemSanitizes)
{
    CHECK_EQ(BenchReplayTagFromStem("scope_flick"), std::string("scope_flick"));
    CHECK_EQ(BenchReplayTagFromStem("my scope.v2"), std::string("my_scope_v2"));
    CHECK_EQ(BenchReplayTagFromStem(""), std::string("replay"));
    CHECK_EQ(BenchReplayTagFromStem(std::string(80, 'a')), std::string(32, 'a'));
    CHECK(BenchTagValid(BenchReplayTagFromStem("\xC5\xBC\xC3\xB3\xC5\x82w")));
}

TEST(PipBenchReplay, CsvPathBesideReplayCsv)
{
    CHECK_EQ(BenchReplayCsvPath("C:/a/b/foo_20260101_120000.csv"), std::string("C:/a/b/foo_20260101_120000.bench.csv"));
    CHECK_EQ(BenchReplayCsvPath("foo.CSV"), std::string("foo.bench.csv"));
    CHECK_EQ(BenchReplayCsvPath("foo.txt"), std::string("foo.txt.bench.csv"));
    CHECK_EQ(BenchReplayCsvPath("csv"), std::string("csv.bench.csv"));
    CHECK_EQ(BenchReplayCsvPath(""), std::string(".bench.csv"));
}

TEST(PipBenchReplay, SegmentMarkerParsing)
{
    std::string name;
    CHECK(BenchParseSegmentMarker("seg:flick_h", name) == BenchSegMarkerKind::Begin);
    CHECK_EQ(name, std::string("flick_h"));
    CHECK(BenchParseSegmentMarker("seg_end", name) == BenchSegMarkerKind::End);
    CHECK(name.empty());
    CHECK(BenchParseSegmentMarker("flick_right", name) == BenchSegMarkerKind::None);
    CHECK(BenchParseSegmentMarker("seg_end now", name) == BenchSegMarkerKind::None);
    CHECK(BenchParseSegmentMarker("seg:", name) == BenchSegMarkerKind::Invalid);
    CHECK(BenchParseSegmentMarker("seg:a b", name) == BenchSegMarkerKind::Invalid);
    CHECK(BenchParseSegmentMarker("seg:" + std::string(33, 'x'), name) == BenchSegMarkerKind::Invalid);
    CHECK(name.empty());
}

TEST(PipBenchReplay, ReplayCommandDetection)
{
    using immersion_replay::IsPipBenchReplayCommand;
    CHECK(IsPipBenchReplayCommand("pip_bench replay"));
    CHECK(IsPipBenchReplayCommand("  PIP_BENCH   Replay "));
    CHECK(!IsPipBenchReplayCommand("pip_bench replay now"));
    CHECK(!IsPipBenchReplayCommand("pip_bench stop"));
    CHECK(!IsPipBenchReplayCommand("pip_bench"));
    CHECK(!IsPipBenchReplayCommand("pip_bench_hold_zoom 1"));

    immersion_replay::Script script;
    std::string error;
    std::istringstream a("fixed_dt 0.01\r\ncmd r_fps_lock nofpslock\r\ncmd pip_bench replay\r\nwait 10\r\n");
    CHECK(immersion_replay::ParseScript(a, script, error));
    CHECK(immersion_replay::HasLeadingPipBenchReplay(script));

    // Only leading cmd lines count: after the first non-cmd command it is not a leading command.
    immersion_replay::Script late;
    std::istringstream b("cmd r_dlssg off\r\nwait 10\r\ncmd pip_bench replay\r\n");
    CHECK(immersion_replay::ParseScript(b, late, error));
    CHECK(!immersion_replay::HasLeadingPipBenchReplay(late));
}

TEST(PipBenchReplay, HeaderExtendsStaticHeaderAndRowsMatch)
{
    const std::string base = BenchFrameCsvHeader();
    const std::string header = BenchReplayCsvHeader();
    CHECK(header.compare(0, base.size(), base) == 0);
    CHECK(header.size() > base.size() && header[base.size()] == ',');

    BenchReplayRow row;
    row.seg = 2;
    row.segName = "a,b";
    row.marker = "x\"y+z";
    row.frameMs = 3.25f;
    row.counted = true;
    const std::string line = BenchReplayCsvRow(row);
    CHECK_EQ(CountColumns(line), CountColumns(header));
    CHECK(line.compare(0, 2, "2,") == 0);
    CHECK(line.find("\"a,b\"") != std::string::npos);
    CHECK(line.find("\"x\"\"y+z\"") != std::string::npos);
    // The 12 static columns come first, in order, with 4-decimal floats.
    CHECK(line.find("2,0,0,0.0000,3.2500,0.0000,0,1,0.0000,0.0000,0,0,") == 0);
}

TEST(PipBenchReplay, FlashFramesAreNeverCounted)
{
    BenchReplayRecorder rec;
    rec.Start();
    // Callback 10: replay frame 0 (flash) will render. No previous render yet.
    CHECK(!rec.OnCallback(0.5f, 9, Snap(9), State(0, true, -1)).hasRow);
    // Callback 11: the flash frame's delta - long, uncounted, attributed to the flash frame.
    auto s = rec.OnCallback(0.1f, 10, Snap(10), State(1, true, -1));
    CHECK(s.hasRow);
    CHECK(s.row.flash);
    CHECK(!s.row.counted);
    CHECK_EQ(s.row.replayFrame, 0u);
    CHECK_EQ(s.row.seg, -1);
    CHECK_NEAR(s.row.frameMs, 100.f, 1e-3);
}

TEST(PipBenchReplay, AttributionFollowsRenderedFrameNotCurrentState)
{
    BenchReplayRecorder rec;
    rec.Start();
    rec.OnCallback(0.f, 0, Snap(0), State(0, true, -1));                       // flash frame renders
    rec.OnCallback(0.016f, 1, Snap(1), State(1, false, 0));                    // play frame 0, no markers yet
    // Frame 2: the replay processes "seg:a" while preparing it; the delta reported at this
    // callback still belongs to frame 1 (outside any segment).
    CHECK(rec.OnMarker("seg:a") == BenchSegMarkerKind::Begin);
    auto s = rec.OnCallback(0.020f, 2, Snap(2), State(2, false, 1));
    CHECK(s.hasRow);
    CHECK_EQ(s.row.seg, -1);
    CHECK(!s.row.counted);
    CHECK_EQ(s.row.playFrame, 0);
    // Next callback: frame 2's delta is the first sample of segment a, with its marker.
    s = rec.OnCallback(0.030f, 3, Snap(3), State(3, false, 2));
    CHECK_EQ(s.row.seg, 0);
    CHECK_EQ(s.row.segName, std::string("a"));
    CHECK_EQ(s.row.marker, std::string("seg:a"));
    CHECK(s.row.counted);
    CHECK_NEAR(s.row.frameMs, 30.f, 1e-3);
    CHECK_NEAR(s.row.tMs, 0.f, 1e-4); // segment-relative, first row
    // seg_end on frame 4: frame 3 is still in a, frame 4 is outside.
    rec.OnMarker("seg_end");
    s = rec.OnCallback(0.040f, 4, Snap(4), State(4, false, 3));
    CHECK_EQ(s.row.seg, 0);
    CHECK(s.row.counted);
    CHECK_NEAR(s.row.tMs, 30.f, 1e-3);
    s = rec.OnCallback(0.050f, 5, Snap(5), State(5, false, 4));
    CHECK_EQ(s.row.seg, -1);
    CHECK(!s.row.counted);
    CHECK(s.row.marker.empty() || s.row.marker == "seg_end");
    CHECK_EQ(rec.segments().size(), 1u);
    CHECK_EQ(rec.segments()[0].frameMs.size(), 2u);
    CHECK_EQ(rec.segments()[0].discarded, 0u);
}

TEST(PipBenchReplay, SnapshotMismatchIsUncountedAndReportedAbsent)
{
    BenchReplayRecorder rec;
    rec.Start();
    rec.OnMarker("seg:a");
    rec.OnCallback(0.f, 0, Snap(0), State(0, false, 0));
    // Snapshot of frame 7 while frame 1 was measured (render skipped, snapshot stale).
    auto s = rec.OnCallback(0.016f, 1, Snap(7, true, true, 1.f, true, 4.f), State(1, false, 1));
    CHECK(s.hasRow);
    CHECK(!s.row.snapOk);
    CHECK(!s.row.counted);
    CHECK(!s.row.pip);
    CHECK(!s.row.pipRan);
    CHECK_NEAR(s.row.pipCpuMs, 0.f, 1e-6);
    CHECK_EQ(rec.segments()[0].discarded, 1u);
}

TEST(PipBenchReplay, InactiveAndPausedFramesAreNotCounted)
{
    BenchReplayRecorder rec;
    rec.Start();
    rec.OnMarker("seg:a");
    // Replay not delivering the frame (paused / between levels): no segment attribution at all.
    rec.OnCallback(0.f, 0, Snap(0), State(0, false, 0, false));
    auto s = rec.OnCallback(0.016f, 1, Snap(1), State(1, false, 1));
    CHECK_EQ(s.row.seg, -1);
    CHECK(!s.row.counted);
    s = rec.OnCallback(0.016f, 2, Snap(2), State(2, false, 2));
    CHECK_EQ(s.row.seg, 0);
    CHECK(s.row.counted);
}

TEST(PipBenchReplay, InvalidDeltaIsUncounted)
{
    BenchReplayRecorder rec;
    rec.Start();
    rec.OnMarker("seg:a");
    rec.OnCallback(0.f, 0, Snap(0), State(0, false, 0));
    auto s = rec.OnCallback(0.f, 1, Snap(1), State(1, false, 1));
    CHECK(!s.row.counted);
    s = rec.OnCallback(-1.f, 2, Snap(2), State(2, false, 2));
    CHECK(!s.row.counted);
    CHECK_NEAR(s.row.frameMs, 0.f, 1e-6);
}

TEST(PipBenchReplay, LastSampleUsesOwnSnapshotAndConsumesPending)
{
    BenchReplayRecorder rec;
    rec.Start();
    rec.OnMarker("seg:a");
    rec.OnCallback(0.f, 0, Snap(0), State(0, false, 0));
    rec.OnCallback(0.016f, 1, Snap(1), State(1, false, 1));
    CHECK(rec.hasPending());
    // Final frame 2 was rendered and presented; its dt is measured at the end of the present.
    auto s = rec.OnLastFrame(0.021f, 2, Snap(2, true, true, 1.f, true, 2.5f));
    CHECK(s.hasRow);
    CHECK(s.row.lastSample);
    CHECK(s.row.counted);
    CHECK_EQ(s.row.replayFrame, 1u);
    CHECK_NEAR(s.row.frameMs, 21.f, 1e-3);
    CHECK_NEAR(s.row.pipCpuMs, 2.5f, 1e-6);
    CHECK(!rec.hasPending());
    // A second finish has nothing left to write.
    CHECK(!rec.OnLastFrame(0.021f, 2, Snap(2)).hasRow);
    CHECK_EQ(rec.rows(), 2u);
    CHECK_EQ(rec.countedRows(), 2u);
    CHECK_EQ(rec.segments()[0].frameMs.size(), 2u);
}

TEST(PipBenchReplay, ZoomTransitionFramesAreCountedWithAimedAccounting)
{
    BenchReplayRecorder rec;
    rec.Start();
    rec.OnMarker("seg:zoom");
    rec.OnCallback(0.f, 0, Snap(0), State(0, false, 0));
    // Unzoomed (PiP pass not run), transitioning (zoomed but aimK < threshold), aimed.
    rec.OnCallback(0.010f, 1, Snap(1, true, false, 0.f, false), State(1, false, 1));
    rec.OnCallback(0.011f, 2, Snap(2, true, true, 0.5f, true), State(2, false, 2));
    rec.OnCallback(0.012f, 3, Snap(3, true, true, 1.f, true), State(3, false, 3));
    const BenchReplaySegment& seg = rec.segments()[0];
    CHECK_EQ(seg.frameMs.size(), 3u);   // transition frames are the point of this mode
    CHECK_EQ(seg.aimedFrames, 1u);
    CHECK_EQ(seg.pipRanFrames, 2u);
    CHECK_EQ(seg.discarded, 0u);
}

TEST(PipBenchReplay, SegmentsKeepSeparateStatsAndOrder)
{
    BenchReplayRecorder rec;
    rec.Start();
    rec.OnMarker("seg:a");
    rec.OnCallback(0.f, 0, Snap(0), State(0, false, 0));
    rec.OnCallback(0.010f, 1, Snap(1), State(1, false, 1));
    rec.OnMarker("seg:b");
    rec.OnMarker("note"); // plain marker: only copied to the marker column
    rec.OnCallback(0.010f, 2, Snap(2), State(2, false, 2));
    auto s = rec.OnCallback(0.020f, 3, Snap(3), State(3, false, 3));
    CHECK_EQ(s.row.seg, 1);
    CHECK_EQ(s.row.marker, std::string("seg:b+note"));
    rec.OnCallback(0.020f, 4, Snap(4), State(4, false, 4));
    CHECK_EQ(rec.segments().size(), 2u);
    CHECK_EQ(rec.segments()[0].name, std::string("a"));
    CHECK_EQ(rec.segments()[0].frameMs.size(), 2u);
    CHECK_EQ(rec.segments()[1].frameMs.size(), 2u);
    CHECK_NEAR(rec.segments()[1].elapsedMs, 40.0, 1e-3);
    // The same name twice makes two separate segments.
    rec.OnMarker("seg:a");
    rec.OnCallback(0.f, 5, Snap(5), State(5, false, 5));
    CHECK_EQ(rec.segments().size(), 3u);
}

TEST(PipBenchReplay, InvalidSegmentMarkerDoesNotChangeSegment)
{
    BenchReplayRecorder rec;
    rec.Start();
    rec.OnMarker("seg:a");
    CHECK(rec.OnMarker("seg:bad name") == BenchSegMarkerKind::Invalid);
    rec.OnCallback(0.f, 0, Snap(0), State(0, false, 0));
    auto s = rec.OnCallback(0.01f, 1, Snap(1), State(1, false, 1));
    CHECK_EQ(s.row.seg, 0);
    CHECK_EQ(rec.segments().size(), 1u);
}

TEST(PipBenchReplay, StatsFromSegmentMatchStaticBenchMath)
{
    BenchReplayRecorder rec;
    rec.Start();
    rec.OnMarker("seg:a");
    rec.OnCallback(0.f, 0, Snap(0), State(0, false, 0));
    for (std::uint32_t i = 1; i <= 4; ++i)
        rec.OnCallback(0.010f * static_cast<float>(i), i, Snap(i, true, true, 1.f, true, static_cast<float>(i)), State(i, false, static_cast<int>(i)));
    const BenchReplaySegment& seg = rec.segments()[0];
    const BenchStats st = BenchComputeStats(seg.frameMs, seg.pipCpuMs, seg.discarded);
    CHECK_EQ(st.frames, 4u);
    CHECK_NEAR(st.meanMs, 25.0, 1e-3);
    CHECK_NEAR(st.pipCpuMs, 2.5, 1e-6);
}

TEST(PipBenchReplay, ScenariosParseAndUseValidSegments)
{
    for (const char* name : {"scope_flick", "scope_walk", "scope_cycles"})
    {
        const std::string path = g_repoRoot + "/tools/immersion_test/scenarios/" + name + ".imr";
        std::ifstream input(path, std::ios::binary);
        CHECK(input.good());
        immersion_replay::Script script;
        std::string error;
        if (!immersion_replay::ParseScript(input, script, error))
        {
            mini::Fail(__FILE__, __LINE__, path + ": " + error);
            continue;
        }
        CHECK(script.fixedDt > 0.0);
        CHECK(!script.commands.empty());
        CHECK(script.commands[0].op == immersion_replay::Op::Console);
        CHECK(immersion_replay::IsPipBenchReplayCommand(script.commands[0].text));
        CHECK(script.commands.back().op == immersion_replay::Op::Quit);

        // Run the markers through the recorder: every seg: marker must be valid, at least one
        // segment exists, and the script closes the last one explicitly.
        BenchReplayRecorder rec;
        rec.Start();
        bool endSeen = false;
        for (const auto& c : script.commands)
        {
            if (c.op != immersion_replay::Op::Marker)
                continue;
            const BenchSegMarkerKind kind = rec.OnMarker(c.text);
            CHECK(kind != BenchSegMarkerKind::Invalid);
            endSeen = kind == BenchSegMarkerKind::End;
        }
        CHECK(!rec.segments().empty());
        CHECK(endSeen);

        // Segment length in frames at fixed_dt: statistics need a few hundred frames at least.
        double ms = 0.0;
        double segStart = -1.0;
        std::vector<double> lengths;
        for (const auto& c : script.commands)
        {
            std::string n;
            if (c.op == immersion_replay::Op::Marker)
            {
                const BenchSegMarkerKind kind = BenchParseSegmentMarker(c.text, n);
                if (kind == BenchSegMarkerKind::Begin || kind == BenchSegMarkerKind::End)
                {
                    if (segStart >= 0.0)
                        lengths.push_back(ms - segStart);
                    segStart = kind == BenchSegMarkerKind::Begin ? ms : -1.0;
                }
            }
            else if (c.op == immersion_replay::Op::Wait || c.op == immersion_replay::Op::Mouse || c.op == immersion_replay::Op::MouseSmooth)
                ms += c.ms;
        }
        CHECK(!lengths.empty());
        for (double len : lengths)
            CHECK(len / 1000.0 / script.fixedDt >= 200.0);
    }
}

TEST(PipBenchReplay, ReplayHooksAreWiredInEngineSources)
{
    // Guards the glue that cannot run offline: replay hooks in ImmersionReplay.cpp and the
    // leading-command gate in pip_bench.cpp.
    auto slurp = [](const std::string& path)
    {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        return ss.str();
    };
    const std::string replay = slurp(g_repoRoot + "/ogsr_engine/xrGame/ImmersionReplay.cpp");
    CHECK(replay.find("PipBench_ReplayStart(") != std::string::npos);
    CHECK(replay.find("PipBench_ReplayOnMarker(") != std::string::npos);
    CHECK(replay.find("PipBench_ReplayOnLastFrame(") != std::string::npos);
    CHECK(replay.find("PipBench_ReplayAbort(") != std::string::npos);
    CHECK(replay.find("firstPlayedFrame") != std::string::npos);
    const std::string bench = slurp(g_repoRoot + "/ogsr_engine/xrGame/pip_bench.cpp");
    CHECK(bench.find("InLeadingCommands()") != std::string::npos);
    CHECK(bench.find("BenchReplayCsvPath(") != std::string::npos);
}

TEST(PipBenchReplay, WriteLinesRoundTrip)
{
    // A recorded run formatted as the engine writes it: header + one line per row, same width.
    BenchReplayRecorder rec;
    rec.Start();
    rec.OnMarker("seg:a");
    std::vector<std::string> lines{BenchReplayCsvHeader()};
    rec.OnCallback(0.f, 0, Snap(0), State(0, true, -1));
    for (std::uint32_t i = 1; i <= 3; ++i)
    {
        auto s = rec.OnCallback(0.01f, i, Snap(i), State(i, false, static_cast<int>(i) - 1));
        if (s.hasRow)
            lines.push_back(BenchReplayCsvRow(s.row));
    }
    auto last = rec.OnLastFrame(0.02f, 3, Snap(3));
    lines.push_back(BenchReplayCsvRow(last.row));
    for (const auto& l : lines)
        CHECK_EQ(CountColumns(l), CountColumns(lines[0]));
    CHECK_EQ(lines.size(), 5u);
    CHECK(lines.back().size() >= 2 && lines.back().compare(lines.back().size() - 2, 2, ",1") == 0); // last_sample
}
