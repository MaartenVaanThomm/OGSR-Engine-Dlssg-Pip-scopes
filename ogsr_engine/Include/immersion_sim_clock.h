#pragma once

// Pure logic (std only, no engine, no graphics API) for the opt-in fixed simulation clock of
// ImmersionReplay (launch flag -immersion_sim). The engine applies it to Device.dwTimeGlobal,
// fTimeGlobal, dwTimeDelta, fTimeDelta, dwTimeContinual and TimerAsync(); see ImmersionReplay.cpp.
//
// Author: Claude Sonnet 5.5 (claude-sonnet-5-5)

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

namespace immersion_sim
{
constexpr unsigned MinFlashFrames = 3;   // matches the wall-clock replay (ImmersionReplay FlashFrames)
constexpr double MinFlashMs = 100.0;     // matches the wall-clock replay's 100 ms minimum
constexpr std::uint32_t Seed = 0x51D0C10Cu;

// Reference mode (launch flag -immersion_reference, N0 reproducible R4 reference). It needs
// -immersion_sim and -immersion_replay, a script with fixed_dt 0.01, and then removes the wall-time
// leaks that remain in plain -immersion_sim: the fixed clock runs from the first frame instead of
// from the first playable frame, starting at a constant value.
constexpr std::uint32_t ReferenceBaseMs = 10000u;                // clock value before the first tick
constexpr double ReferenceDt = 0.01;                             // the only step the reference accepts
constexpr std::uint32_t ReferenceCameraSeed = Seed ^ 0xCA3E7A00u; // dedicated camera-effect stream
constexpr std::uint32_t ReferenceLuaSeed = Seed ^ 0x1AA50000u;    // math.randomseed of the game script VM
constexpr std::uint32_t ReferenceQuickStepSeed = Seed ^ 0x71E50000u; // ODE SOR constraint-shuffle order
constexpr std::uint32_t ReferenceOsTimeBase = 1700000000u;        // os.time() = base + simulated seconds
constexpr std::uint32_t ReferenceAlifeObjectBudget = 512u;       // objects per ALife level-registry pass

// M4 B10: reference rain draws from its own stream, so the number of values it takes (and the
// thread that runs it, r_mt_rain) never moves the game's generator.
constexpr std::uint32_t ReferenceRainSeed = Seed ^ 0x4A110000u;

// Puts `own` in place of the calling thread's generator for one scope and puts both back on every
// exit; `own` keeps the advanced state. The caller serialises access to `own`.
template <class Generator>
class StreamExchange
{
public:
    StreamExchange(Generator& own, Generator& thread) : m_own(own), m_thread(thread) { std::swap(m_own, m_thread); }
    ~StreamExchange() { std::swap(m_own, m_thread); }
    StreamExchange(const StreamExchange&) = delete;
    StreamExchange& operator=(const StreamExchange&) = delete;

private:
    Generator& m_own;
    Generator& m_thread;
};

// The reference stream: built from the fixed seed on first use and again on every new generation.
template <class Generator>
struct ReferenceStream
{
    std::optional<Generator> stream;
    std::uint32_t generation{std::numeric_limits<std::uint32_t>::max()};

    bool Prepare(std::uint32_t wanted)
    {
        if (stream && generation == wanted)
            return false;
        generation = wanted;
        stream.emplace(ReferenceRainSeed);
        return true;
    }
};

// What the renderer's once-per-device-frame guard did with one rain call.
enum class RainCall : std::uint32_t
{
    none,
    duplicate,
    dry,
    compute
};

inline RainCall ClassifyRainCall(std::uint32_t& lastFrame, std::uint32_t frame, float density, float eps)
{
    if (lastFrame == frame)
        return RainCall::duplicate;
    lastFrame = frame;
    return density < eps ? RainCall::dry : RainCall::compute;
}

// FNV-1a.
struct Digest
{
    std::uint32_t value{2166136261u};
    void add(const void* data, std::size_t size)
    {
        for (std::size_t i = 0; i < size; ++i)
            value = (value ^ static_cast<const unsigned char*>(data)[i]) * 16777619u;
    }
    template <class T>
    void add(const T& item)
    {
        add(&item, sizeof(item));
    }
};

// Digest of a generator's whole state (its stream form), stable between runs of one build.
template <class Generator>
std::uint32_t StateDigest(const Generator& generator)
{
    std::ostringstream text;
    text << generator;
    const auto state = text.str();
    Digest digest;
    digest.add(state.data(), state.size());
    return digest.value;
}

inline bool IsReferenceStep(double dtSec) { return std::fabs(dtSec - ReferenceDt) < 1e-9; }

// What the command line asked for. Matching is exact and case-sensitive, like the engine flags.
struct Launch
{
    bool sim{};
    bool reference{};
    bool replay{};

    bool referenceReady() const { return reference && sim && replay; }
    const char* referenceProblem() const
    {
        if (!reference)
            return nullptr;
        if (!sim)
            return "-immersion_reference needs -immersion_sim";
        if (!replay)
            return "-immersion_reference needs -immersion_replay <file>";
        return nullptr;
    }
};

inline Launch ParseLaunch(const std::vector<std::string_view>& args)
{
    Launch launch;
    for (const auto arg : args)
    {
        if (arg == "-immersion_sim")
            launch.sim = true;
        else if (arg == "-immersion_reference")
            launch.reference = true;
        else if (arg == "-immersion_replay")
            launch.replay = true;
    }
    return launch;
}

// ceil(ms / step) with a tolerance for the binary representation of the step (10 ms -> exact).
inline unsigned CeilFrames(double ms, double dtSec)
{
    if (!(dtSec > 0.0) || !(ms > 0.0))
        return 0;
    const double frames = std::ceil(ms / (dtSec * 1000.0) - 1e-9);
    if (frames <= 0.0)
        return 0;
    if (frames >= static_cast<double>(std::numeric_limits<unsigned>::max()))
        return std::numeric_limits<unsigned>::max();
    return static_cast<unsigned>(frames);
}

// Frames the replay waits after the level is playable (the wall-clock replay waits settle ms).
inline unsigned SettleFrames(std::uint32_t settleMs, double dtSec) { return CeilFrames(settleMs, dtSec); }

// Flash frames: at least MinFlashFrames and MinFlashMs of simulated time.
inline unsigned FlashFramesFor(double dtSec) { return std::max(MinFlashFrames, CeilFrames(MinFlashMs, dtSec)); }

struct Sample
{
    std::uint32_t valueMs{};
    std::uint32_t deltaMs{};
    float valueSec{};
    float deltaSec{};
};

// One millisecond timeline. Real: the raw engine clock passes through unchanged (offset 0).
// Fixed: advances by exactly dt per Tick, whatever the raw clock does. Continued: after Stop the
// raw clock passes through shifted by a constant so the value continues from where Fixed ended
// and never moves backwards, whether the simulation ran faster or slower than real time.
// All arithmetic is modulo 2^32 like the engine's u32 time.
class Clock
{
public:
    enum class Mode { Real, Fixed, Continued };

    Mode mode() const { return mode_; }
    bool Fixed() const { return mode_ == Mode::Fixed; }
    std::uint64_t ticks() const { return ticks_; }
    std::uint32_t offsetMs() const { return offsetMs_; }
    double dtSec() const { return dtSec_; }

    // Value shown for a raw clock reading while not Fixed.
    std::uint32_t Adjust(std::uint32_t rawMs) const { return rawMs + offsetMs_; }

    // Begin the fixed timeline at an explicit value (reference mode: a constant, no raw reading).
    void StartAt(std::uint32_t baseMs, double dtSec)
    {
        baseMs_ = baseMs;
        lastMs_ = baseMs;
        ticks_ = 0;
        dtSec_ = dtSec;
        mode_ = Mode::Fixed;
    }

    // Begin the fixed timeline at the value the engine shows for rawMs now (no jump).
    void Start(std::uint32_t rawMs, double dtSec) { StartAt(Adjust(rawMs), dtSec); }

    // One simulated step. The first Tick after Start reports exactly one step of delta.
    Sample Tick()
    {
        ++ticks_;
        const double ms = static_cast<double>(baseMs_) + static_cast<double>(ticks_) * dtSec_ * 1000.0;
        const std::uint32_t value = static_cast<std::uint32_t>(static_cast<std::uint64_t>(std::floor(ms + 1e-6)));
        Sample s;
        s.valueMs = value;
        s.deltaMs = value - lastMs_;
        s.valueSec = static_cast<float>(static_cast<double>(value) / 1000.0);
        s.deltaSec = static_cast<float>(dtSec_);
        lastMs_ = value;
        return s;
    }

    // Paused or inactive: same value, zero delta, no tick.
    Sample Hold() const
    {
        Sample s;
        s.valueMs = lastMs_;
        s.valueSec = static_cast<float>(static_cast<double>(lastMs_) / 1000.0);
        return s;
    }

    // End the fixed timeline. rawMs is the latest raw reading (it may be a frame old).
    void Stop(std::uint32_t rawMs)
    {
        if (mode_ != Mode::Fixed)
            return;
        offsetMs_ = lastMs_ - rawMs;
        mode_ = Mode::Continued;
    }

private:
    Mode mode_{Mode::Real};
    std::uint32_t baseMs_{};
    std::uint32_t lastMs_{};
    std::uint32_t offsetMs_{};
    std::uint64_t ticks_{};
    double dtSec_{};
};
} // namespace immersion_sim
