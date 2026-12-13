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

namespace immersion_sim
{
constexpr unsigned MinFlashFrames = 3;   // matches the wall-clock replay (ImmersionReplay FlashFrames)
constexpr double MinFlashMs = 100.0;     // matches the wall-clock replay's 100 ms minimum
constexpr std::uint32_t Seed = 0x51D0C10Cu;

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

    // Begin the fixed timeline at the value the engine shows for rawMs now (no jump).
    void Start(std::uint32_t rawMs, double dtSec)
    {
        baseMs_ = Adjust(rawMs);
        lastMs_ = baseMs_;
        ticks_ = 0;
        dtSec_ = dtSec;
        mode_ = Mode::Fixed;
    }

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
