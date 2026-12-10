#pragma once

// Pure, dependency-free helpers shared by the engine and the unit tests (tests/).
// Standard library only: no xrCore, no D3D, no Windows headers. Keep it that way,
// the test runner compiles this file without the engine.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace pipdlssg
{
// ---------------------------------------------------------------------------------------------
// DLSS-G pacing (dx11_dlssg_bridge.cpp)
// ---------------------------------------------------------------------------------------------

constexpr float kMinOutputFps = 30.f;
constexpr float kMaxOutputFps = 360.f;
constexpr float kFallbackAutoFps = 117.f; // used when the refresh rate could not be detected

// r_dlssg_fps = 0 (auto): ~97% of the display refresh rate, truncated to a whole fps.
inline float AutoOutputFps(unsigned refreshHz)
{
    return (refreshHz >= 30) ? static_cast<float>(static_cast<int>(refreshHz * 0.97f)) : kFallbackAutoFps;
}

// Output fps actually used by the pacer: r_dlssg_fps (or auto when <= 0), clamped to [30, 360].
inline float ResolveOutputFps(float consoleFps, unsigned refreshHz)
{
    const float fps = (consoleFps <= 0.f) ? AutoOutputFps(refreshHz) : consoleFps;
    return std::clamp(fps, kMinOutputFps, kMaxOutputFps);
}

// Period of one *rendered* frame in QPC ticks. In 2x mode the base rate is half the output rate,
// so the period is 2 / fps. Requires outputFps > 0 and qpcFreq > 0 (outputFps divides; a zero or
// negative qpcFreq would scale the result to zero or negative).
inline int64_t RenderedFramePeriodQpc(int64_t qpcFreq, float outputFps)
{
    return static_cast<int64_t>(static_cast<double>(qpcFreq) * 2.0 / static_cast<double>(outputFps));
}

// ---------------------------------------------------------------------------------------------
// PiP scope FOV (Weapon.cpp, PipScope_ScopeFov)
// ---------------------------------------------------------------------------------------------

constexpr float kPi = 3.1415926535897932384626433832795f;
constexpr float kHalfDegToRad = 0.5f * kPi / 180.f; // multiplies a full FOV in degrees -> half-angle in radians
constexpr float kMinScopeFovDeg = 2.f;

// FOV (deg) of a view magnified `zoom` times relative to `baseFovDeg`: the tangent of the half-angle is divided
// by the zoom, so this is a true optical zoom, not a linear FOV divide.
inline float FovFromOpticalZoom(float baseFovDeg, float zoom)
{
    return std::atan(std::tan(baseFovDeg * kHalfDegToRad) / zoom) / kHalfDegToRad;
}

inline float ClampScopeFov(float fovDeg, float baseFovDeg)
{
    // Same result as the engine's clampr (= std::clamp) for baseFovDeg >= 2. For baseFovDeg < 2 the
    // engine's clampr gets inverted bounds (min > max, undefined behaviour); this returns baseFovDeg
    // instead, keeping the scope FOV defined and continuous.
    return std::min(std::max(fovDeg, kMinScopeFovDeg), baseFovDeg);
}

// ---------------------------------------------------------------------------------------------
// pip_scopes.ltx (Weapon.cpp)
// ---------------------------------------------------------------------------------------------

constexpr float kLensScaleMin = 1.f, kLensScaleMax = 2.5f;
constexpr float kBodyMin = 0.f, kBodyMax = 1.f;
constexpr float kZOffsetMin = -0.15f, kZOffsetMax = 0.20f;

// ASCII-only by design: the old code used the locale-dependent tolower(), but section and key
// names in .ltx files are ASCII, so only 'A'..'Z' are folded and bytes >= 0x80 pass through
// untouched (no locale surprises for non-English text).
template <class Str>
Str ToLowerAscii(const char* s)
{
    Str r(s ? s : "");
    for (auto& ch : r)
        ch = (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
    return r;
}

// Strips spaces/tabs on the left and spaces/tabs/CR/LF on the right.
template <class Str>
Str TrimLtx(const Str& s)
{
    std::size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t'))
        ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r' || s[e - 1] == '\n'))
        --e;
    return s.substr(b, e - b);
}

// ---------------------------------------------------------------------------------------------
// PiP bench (docs/optimization/P0_SPEC.md, "Statistics (P0a)")
// ---------------------------------------------------------------------------------------------

constexpr float kBenchStartDelayS  = 8.f;
constexpr float kBenchWarmupS      = 5.f;
constexpr float kBenchSegmentS     = 20.f;
constexpr float kBenchSettleS      = 1.f;
constexpr int   kBenchSegments     = 6;      // off,on,off,on,off,on
constexpr int   kBenchMaxRetries   = 2;
constexpr float kBenchMinAimedFrac  = 0.9f;
constexpr float kBenchAimK         = 0.999f;
constexpr float kBenchArmTimeoutS = 60.f;   // R3: arming wait (real seconds) for actor + 3D scope weapon

inline bool BenchSegmentPipOn(int seg) { return (seg % 2) != 0; } // seg odd -> true

// Aimed frame: Is3dssZoomed && (!pipOn || g_3dss_pip_aim_k >= 0.999f)
inline bool BenchFrameAimed(bool zoomed, bool pipOn, float aimK)
{
    return zoomed && (!pipOn || aimK >= kBenchAimK);
}

// R5 counted rule: a segment frame is counted only when the sequencer already counts it
// (in a segment, past the settle time, aimed per the render snapshot) AND the render snapshot
// matches the frame the delta measures (snapOk) AND the PiP pass actually ran iff the segment
// wants PiP on (pipRan == segPipOn) - cvar-toggle/transition frames are excluded this way.
inline bool BenchFrameCounted(bool sequencerCounted, bool snapOk, bool pipRan, bool segPipOn)
{
    return sequencerCounted && snapOk && (pipRan == segPipOn);
}

struct BenchStats
{
    size_t frames = 0;      // counted frames
    size_t discarded = 0;   // not counted (settle or not aimed)
    double avgFps = 0, low1Fps = 0, meanMs = 0, p95Ms = 0, p99Ms = 0, pipCpuMs = 0;
};

// Nearest-rank percentile, p in [0,100]; empty -> 0. Takes a copy (sorts it).
inline double BenchPercentile(std::vector<float> v, double p)
{
    if (v.empty())
        return 0.0;
    std::sort(v.begin(), v.end());
    if (p <= 0.0)
        return v.front();
    if (p >= 100.0)
        return v.back();
    const double rank = std::ceil(p / 100.0 * static_cast<double>(v.size())); // >= 1 for p > 0
    return v[static_cast<size_t>(rank) - 1];
}

// 1% low FPS: 1000 / mean of the slowest ceil(1% of n) frame times (at least 1 frame); empty -> 0.
inline double BenchLow1Fps(const std::vector<float>& frameMs)
{
    const size_t n = frameMs.size();
    if (n == 0)
        return 0.0;
    std::vector<float> v(frameMs);
    std::sort(v.begin(), v.end());
    size_t k = static_cast<size_t>(std::ceil(0.01 * static_cast<double>(n)));
    if (k < 1)
        k = 1;
    double sum = 0.0;
    for (size_t i = n - k; i < n; ++i)
        sum += v[i];
    const double meanMs = sum / static_cast<double>(k);
    return meanMs > 0.0 ? 1000.0 / meanMs : 0.0;
}

// frameMs and pipCpuMs are the counted frames only (same length); discarded is passed through.
inline BenchStats BenchComputeStats(const std::vector<float>& frameMs, const std::vector<float>& pipCpuMs, size_t discarded)
{
    BenchStats s;
    s.frames = frameMs.size();
    s.discarded = discarded;
    if (!frameMs.empty())
    {
        double sum = 0.0;
        for (float ms : frameMs)
            sum += ms;
        s.meanMs = sum / static_cast<double>(frameMs.size());
        if (sum > 0.0)
            s.avgFps = 1000.0 * static_cast<double>(frameMs.size()) / sum;
        s.low1Fps = BenchLow1Fps(frameMs);
        s.p95Ms = BenchPercentile(frameMs, 95.0);
        s.p99Ms = BenchPercentile(frameMs, 99.0);
    }
    if (!pipCpuMs.empty())
    {
        double sum = 0.0;
        for (float ms : pipCpuMs)
            sum += ms;
        s.pipCpuMs = sum / static_cast<double>(pipCpuMs.size());
    }
    return s;
}

// PiP cost and noise from per-segment means of valid segments. Returns false if there is no
// valid on or no valid off segment.
inline bool BenchCostAndNoise(const std::vector<double>& offSegMeans, const std::vector<double>& onSegMeans, double& costMs, double& noiseMs)
{
    if (offSegMeans.empty() || onSegMeans.empty())
        return false;
    auto meanOf = [](const std::vector<double>& v)
    {
        double s = 0.0;
        for (double x : v)
            s += x;
        return s / static_cast<double>(v.size());
    };
    auto rangeOf = [](const std::vector<double>& v)
    {
        const auto mm = std::minmax_element(v.begin(), v.end());
        return *mm.second - *mm.first; // one segment -> 0
    };
    costMs = meanOf(onSegMeans) - meanOf(offSegMeans);
    noiseMs = std::max(rangeOf(onSegMeans), rangeOf(offSegMeans));
    return true;
}

// R8: the summary "cost" row is valid only for a run that completed all kBenchSegments segments
// (not stopped/aborted) and has a valid segment on each side (kBenchSegments/2 of each).
inline bool BenchCostRowValid(bool runCompleted, size_t validOffSegments, size_t validOnSegments)
{
    return runCompleted && validOffSegments == static_cast<size_t>(kBenchSegments / 2) &&
           validOnSegments == static_cast<size_t>(kBenchSegments / 2);
}

// Sequencer: pure state machine; the engine feeds it dt and the aimed flag each frame.
// The frame crossing a stage boundary belongs to the stage it started in; the next frame
// starts the next stage at t = 0. WantsPip() looks through a pending transition, so it already
// reports the pip of the *next* segment on the first frame of that segment (R5: the bench
// applies the r_3dss_pip toggle on the first frame of the new segment, before its render).
enum class BenchStage { Idle, StartDelay, Warmup, Segment, Done };

struct BenchFrameInfo
{
    BenchStage stage;   // stage this frame belongs to
    int seg;            // -1 outside segments
    int attempt;        // 0..kBenchMaxRetries
    bool pipOn;         // desired r_3dss_pip for this frame
    bool counted;       // segment frame after settle and aimed
    float tInStageS;    // time since stage/segment start, before adding dt
};

struct BenchRenderSnapshot
{
    std::uint32_t frame = 0;
    bool pipCvar = false;
    bool zoomed = false;
    float aimK = 0.f;
    bool ran = false;
    float cpuMs = 0.f;
    float fov = 0.f;
    bool screenshot = false; // the render contained a bench screenshot; its frame time is excluded
};

class BenchSequencer
{
public:
    void Start() // -> StartDelay, all counters reset
    {
        stage_ = BenchStage::StartDelay;
        tInStage_ = 0.0;
        seg_ = 0;
        attempt_ = 0;
        postSettle_ = 0;
        aimedPostSettle_ = 0;
        pendingTransition_ = false;
        segmentEnded_ = false;
        lastSeg_ = -1;
        lastAttempt_ = 0;
        lastValid_ = false;
        lastWillRepeat_ = false;
    }

    BenchFrameInfo Update(float dtS, bool aimed)
    {
        if (pendingTransition_)
        {
            pendingTransition_ = false;
            segmentEnded_ = false;
            advance_();
        }

        BenchFrameInfo info;
        info.stage = stage_;
        info.tInStageS = static_cast<float>(tInStage_);
        info.seg = -1;
        info.attempt = 0;
        info.pipOn = false;
        info.counted = false;
        if (stage_ == BenchStage::Segment)
        {
            info.seg = seg_;
            info.attempt = attempt_;
            info.pipOn = BenchSegmentPipOn(seg_);
            if (tInStage_ >= kBenchSettleS) // post-settle frame
            {
                ++postSettle_;
                if (aimed)
                    ++aimedPostSettle_;
                info.counted = aimed;
            }
        }

        tInStage_ += dtS;
        if (stage_ != BenchStage::Idle && stage_ != BenchStage::Done && tInStage_ >= stageDuration_())
        {
            if (stage_ == BenchStage::Segment)
            {
                const double frac = postSettle_ > 0 ? static_cast<double>(aimedPostSettle_) / static_cast<double>(postSettle_) : 0.0;
                lastSeg_ = seg_;
                lastAttempt_ = attempt_;
                lastValid_ = frac >= kBenchMinAimedFrac;
                lastWillRepeat_ = !lastValid_ && attempt_ < kBenchMaxRetries;
                segmentEnded_ = true;
            }
            pendingTransition_ = true; // takes effect on the next Update
        }
        return info;
    }

    BenchStage stage() const { return stage_; }
    bool segmentEnded() const { return segmentEnded_; } // a segment finished on the last Update
    int lastSegment() const { return lastSeg_; }
    int lastAttempt() const { return lastAttempt_; }
    bool lastSegmentValid() const { return lastValid_; }
    bool lastSegmentWillRepeat() const { return lastWillRepeat_; }

    // State that will be reported by the next Update. A pending transition is previewed
    // because that is the state of the render occurring after the current callback.
    BenchFrameInfo NextFrameInfo() const
    {
        BenchStage stage = stage_;
        int seg = seg_;
        int attempt = attempt_;
        double tInStage = tInStage_;
        if (pendingTransition_)
        {
            nextStage_(stage, seg);
            attempt = stage == BenchStage::Segment && stage_ == BenchStage::Segment
                ? (lastWillRepeat_ ? attempt_ + 1 : 0)
                : 0;
            tInStage = 0.0;
        }

        BenchFrameInfo info;
        info.stage = stage;
        info.seg = stage == BenchStage::Segment ? seg : -1;
        info.attempt = attempt;
        info.pipOn = stage == BenchStage::Segment && BenchSegmentPipOn(seg);
        info.counted = false;
        info.tInStageS = static_cast<float>(tInStage);
        return info;
    }

    // desired r_3dss_pip for the frame the last/next Update reports: when a stage transition is
    // pending (the previous Update crossed a boundary), the next Update starts the next stage,
    // so report that stage's pip. Warm-up -> true; segment -> its pip; otherwise unchanged
    // (Idle/StartDelay/Done -> returns false).
    bool WantsPip(bool& pipOn) const
    {
        BenchStage s = stage_;
        int seg = seg_;
        if (pendingTransition_)
            nextStage_(s, seg);
        if (s == BenchStage::Warmup)
        {
            pipOn = true;
            return true;
        }
        if (s == BenchStage::Segment)
        {
            pipOn = BenchSegmentPipOn(seg);
            return true;
        }
        return false;
    }

private:
    double stageDuration_() const
    {
        switch (stage_)
        {
        case BenchStage::StartDelay: return kBenchStartDelayS;
        case BenchStage::Warmup:     return kBenchWarmupS;
        case BenchStage::Segment:    return kBenchSegmentS;
        default:                     return 0.0;
        }
    }

    // The stage/segment the next Update starts (stage_ itself when no transition is pending;
    // a repeat keeps the same segment, only the attempt counter grows).
    void nextStage_(BenchStage& s, int& seg) const
    {
        s = stage_;
        seg = seg_;
        switch (stage_)
        {
        case BenchStage::StartDelay: s = BenchStage::Warmup; break;
        case BenchStage::Warmup:     s = BenchStage::Segment; seg = 0; break;
        case BenchStage::Segment:
            if (!lastWillRepeat_ && seg_ + 1 < kBenchSegments)
                ++seg; // s stays Segment
            else if (!lastWillRepeat_)
                s = BenchStage::Done;
            // lastWillRepeat_: same stage and segment (repeat)
            break;
        default:
            break;
        }
    }

    void advance_()
    {
        tInStage_ = 0.0;
        BenchStage s;
        int seg;
        nextStage_(s, seg);
        if (s == BenchStage::Segment)
        {
            if (stage_ == BenchStage::Segment && lastWillRepeat_)
                ++attempt_;  // repeat the same segment
            else
                attempt_ = 0; // enter the first or advance to the next segment
            resetSegmentCounters_();
        }
        stage_ = s;
        seg_ = seg;
    }

    void resetSegmentCounters_()
    {
        postSettle_ = 0;
        aimedPostSettle_ = 0;
    }

    BenchStage stage_ = BenchStage::Idle;
    double tInStage_ = 0.0;
    int seg_ = 0;
    int attempt_ = 0;
    size_t postSettle_ = 0;
    size_t aimedPostSettle_ = 0;
    bool pendingTransition_ = false;
    bool segmentEnded_ = false;
    int lastSeg_ = -1;
    int lastAttempt_ = 0;
    bool lastValid_ = false;
    bool lastWillRepeat_ = false;
};

struct BenchFrameRow
{
    BenchFrameInfo frame{};
    float frameMs = 0.f;
    bool aimed = false;
    bool counted = false;
    bool snapOk = false;
    bool pipRan = false;
    float pipCpuMs = 0.f;
    float pipFov = 0.f;
    float aimK = 0.f;
};

struct BenchDriverUpdate
{
    bool hasRow = false;
    BenchFrameRow row;
    BenchFrameInfo next{};
    bool setPip = false;
    bool pipOn = false;
};

// Pairs callback F's real delta and frame F-1 snapshot with the render state chosen at
// callback F-1. The returned next state/toggle is for render F, after this pairing completes.
class BenchFrameDriver
{
public:
    void Start()
    {
        seq_.Start();
        pendingFrame_ = seq_.NextFrameInfo();
        completed_ = false;
    }

    BenchDriverUpdate Update(float dtS, std::uint32_t measuredFrame, const BenchRenderSnapshot& snap)
    {
        const BenchFrameInfo renderFrame = pendingFrame_;
        const bool aimed = BenchFrameAimed(snap.zoomed, snap.pipCvar, snap.aimK);
        const bool snapOk = snap.frame == measuredFrame;
        const bool qualityOk = snapOk && aimed &&
            snap.ran == (renderFrame.stage == BenchStage::Segment && renderFrame.pipOn);

        const BenchFrameInfo finished = seq_.Update(dtS, qualityOk);
        // qualityOk above keeps the screenshot frame aimed for validity; only its frame time is
        // excluded from the statistics.
        const bool counted = finished.counted && !snap.screenshot;
        BenchDriverUpdate out;
        out.hasRow = finished.stage == BenchStage::Segment;
        if (out.hasRow)
        {
            out.row.frame = renderFrame;
            out.row.frame.counted = counted;
            out.row.frameMs = dtS * 1000.f;
            out.row.aimed = aimed;
            out.row.counted = counted;
            out.row.snapOk = snapOk;
            out.row.pipRan = snap.ran;
            out.row.pipCpuMs = snapOk ? snap.cpuMs : 0.f;
            out.row.pipFov = snap.fov;
            out.row.aimK = snap.aimK;
        }

        pendingFrame_ = seq_.NextFrameInfo();
        out.next = pendingFrame_;
        out.setPip = seq_.WantsPip(out.pipOn);
        if (seq_.segmentEnded() && !seq_.lastSegmentWillRepeat() && pendingFrame_.stage == BenchStage::Done)
            completed_ = true;
        return out;
    }

    BenchStage stage() const { return pendingFrame_.stage; }
    const BenchFrameInfo& nextFrame() const { return pendingFrame_; }
    bool completed() const { return completed_; }
    bool segmentEnded() const { return seq_.segmentEnded(); }
    int lastSegment() const { return seq_.lastSegment(); }
    int lastAttempt() const { return seq_.lastAttempt(); }
    bool lastSegmentValid() const { return seq_.lastSegmentValid(); }
    bool lastSegmentWillRepeat() const { return seq_.lastSegmentWillRepeat(); }
    bool WantsPip(bool& pipOn) const { return seq_.WantsPip(pipOn); }

private:
    BenchSequencer seq_;
    BenchFrameInfo pendingFrame_{};
    bool completed_ = false;
};

// Formatting helpers (pure, used for the CSV and log lines).
inline std::string BenchFrameCsvHeader() // "seg,attempt,pip,t_ms,frame_ms,pip_cpu_ms,aimed,counted,pip_fov,aim_k,snap_ok,pip_ran"
{
    return "seg,attempt,pip,t_ms,frame_ms,pip_cpu_ms,aimed,counted,pip_fov,aim_k,snap_ok,pip_ran";
}

inline std::string BenchSummaryCsvHeader() // "tag,row,pip,frames,discarded,valid,avg_fps,low1_fps,mean_ms,p95_ms,p99_ms,pip_cpu_ms"
{
    return "tag,row,pip,frames,discarded,valid,avg_fps,low1_fps,mean_ms,p95_ms,p99_ms,pip_cpu_ms";
}

inline std::string BenchFormatF4(double v) // floats with 4 decimals
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.4f", v);
    return buf;
}

inline std::string BenchSummaryCsvRow(const std::string& tag, const std::string& row, int pip, const BenchStats& s, bool valid)
{
    return tag + "," + row + "," + std::to_string(pip) + "," + std::to_string(s.frames) + "," + std::to_string(s.discarded) + "," + (valid ? "1" : "0") + "," +
           BenchFormatF4(s.avgFps) + "," + BenchFormatF4(s.low1Fps) + "," + BenchFormatF4(s.meanMs) + "," + BenchFormatF4(s.p95Ms) + "," + BenchFormatF4(s.p99Ms) + "," +
           BenchFormatF4(s.pipCpuMs);
}

inline bool BenchTagValid(const std::string& tag) // [A-Za-z0-9_-]{1,32}
{
    if (tag.empty() || tag.size() > 32)
        return false;
    for (char ch : tag)
    {
        const bool ok = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
        if (!ok)
            return false;
    }
    return true;
}
} // namespace pipdlssg
