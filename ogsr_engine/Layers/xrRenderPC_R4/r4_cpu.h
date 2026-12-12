#pragma once

#include "../../Include/r4_stationary.h"
#include <Windows.h>
#include <cctype>
#include <cstdint>
#include <cstring>

// Include after the engine declarations of Core and Msg. All calls are on the engine thread.
namespace r4cpu {
enum class Detail { CalcWait, DrawWait, Inline, Flush, SwapWait };
enum class Span { Static, Dynamic, Light, RainSync, RainApply, SunSync, SunApply, Present };
namespace detail {
struct View { std::int64_t begin = 0, times[10] = {}, end = 0; std::int64_t detailTimes[6] = {}; const char *work = "none", *rain = nullptr, *sun = "off"; };
struct Frame { View views[2]; std::int64_t present[2] = {}, swap[2] = {}; };
inline Frame frames[256];
inline bool checked = false, enabled = false, done = false, inView = false, open = false, tracking = false;
inline bool detailEnabled = false, detailOpen = false, swapDone = false;
inline unsigned detailStage = 0;
inline Detail detailActive = Detail::CalcWait;
inline unsigned first = 0, index = 0, view = 0, stage = 0;
inline Span active = Span::Static;
inline std::int64_t frequency = 0, lastTick = 0;
inline const char* error = nullptr;
inline bool hasSwitch(const char* token) {
    const char* p = Core.Params;
    if (!p) return false;
    const auto n = std::strlen(token);
    while ((p = std::strstr(p, token))) {
        if ((p == Core.Params || std::isspace(static_cast<unsigned char>(p[-1]))) &&
            (!p[n] || std::isspace(static_cast<unsigned char>(p[n])))) return true;
        p += n;
    }
    return false;
}
inline void fail(const char* reason) { if (!error) error = reason; }
inline void init() {
    if (checked) return;
    checked = true;
    if (!hasSwitch("-r4_cpu")) return;
    enabled = true;
    detailEnabled = hasSwitch("-r4_cpu_detail");
    if (!hasSwitch("-r4_stationary")) fail("stationary_required");
    else if (hasSwitch("-r4_capture") || hasSwitch("-r4_draw_capture")) fail("capture_conflict");
    LARGE_INTEGER f;
    if (!error && (!QueryPerformanceFrequency(&f) || f.QuadPart <= 0)) fail("frequency_failed");
    else if (!error) frequency = f.QuadPart;
}
inline std::int64_t tick() {
    LARGE_INTEGER t;
    if (!QueryPerformanceCounter(&t) || t.QuadPart < 0 || t.QuadPart < lastTick) { fail("counter_failed"); return 0; }
    return lastTick = t.QuadPart;
}
inline bool measured(unsigned frame) {
    if (!first && r4_stationary::startFrame) first = r4_stationary::startFrame + 64u;
    return first && frame - first < 256u;
}
inline void emit() {
    if (done || !enabled) return;
    done = true;
    if (error) { Msg("R4CPU error %s", error); return; }
    if (index != 256 || inView || open) { Msg("R4CPU error incomplete"); return; }
    Msg("R4CPU begin %u %lld", first, static_cast<long long>(frequency));
    for (unsigned i = 0; i < 256; ++i) {
        const Frame& f = frames[i];
        for (unsigned v = 0; v < 2; ++v) {
            const View& x = f.views[v];
            Msg("R4CPU view %u %s %lld %lld %lld %lld %lld %lld %lld %s %lld %lld %s %lld %lld %lld",
                first+i, v ? "main" : "pip", static_cast<long long>(x.begin),
                static_cast<long long>(x.times[0]), static_cast<long long>(x.times[1]),
                static_cast<long long>(x.times[2]), static_cast<long long>(x.times[3]),
                static_cast<long long>(x.times[4]), static_cast<long long>(x.times[5]), x.rain,
                static_cast<long long>(x.times[6]), static_cast<long long>(x.times[7]), x.sun,
                static_cast<long long>(x.times[8]), static_cast<long long>(x.times[9]), static_cast<long long>(x.end));
            if (detailEnabled) Msg("R4CPU sun %u %s %lld %lld %s %lld %lld %lld %lld", first+i, v ? "main" : "pip",
                static_cast<long long>(x.detailTimes[0]), static_cast<long long>(x.detailTimes[1]), x.work,
                static_cast<long long>(x.detailTimes[2]), static_cast<long long>(x.detailTimes[3]),
                static_cast<long long>(x.detailTimes[4]), static_cast<long long>(x.detailTimes[5]));
        }
        if (detailEnabled) Msg("R4CPU swap %u %lld %lld", first+i, static_cast<long long>(f.swap[0]), static_cast<long long>(f.swap[1]));
        Msg("R4CPU present %u %lld %lld", first+i, static_cast<long long>(f.present[0]), static_cast<long long>(f.present[1]));
    }
    Msg("R4CPU end %u 256", first+255u);
}
}
inline void begin(unsigned frame, bool pip) {
    using namespace detail; init();
    if (!enabled || done || error || !measured(frame)) return;
    if (index >= 256 || frame != first + index || inView || open || view != (pip ? 0u : 1u)) { fail("view_order"); return; }
    tracking = true; inView = true; stage = 0; frames[index].views[view].begin = tick();
}
inline void start(Span span) {
    using namespace detail;
    if (!enabled || done || error || !tracking || index >= 256) return;
    if (open) { fail("span_overlap"); return; }
    if (span == Span::Present) {
        if (inView || view != 2 || stage != 0 || (detailEnabled && (!swapDone || detailOpen))) { fail("present_order"); return; }
        frames[index].present[0] = tick();
    } else {
        if (!inView) { fail("span_outside_view"); return; }
        const bool valid = (stage == 0 && span == Span::Static) || (stage == 1 && span == Span::Dynamic) ||
            (stage == 2 && span == Span::Light) || (stage == 3 && (span == Span::RainSync || span == Span::RainApply)) ||
            (stage == 4 && (span == Span::SunSync || span == Span::SunApply));
        if (!valid) { fail("span_order"); return; }
        View& x = frames[index].views[view];
        if (stage == 3) x.rain = span == Span::RainSync ? "sync" : "apply";
        if (stage == 4) x.sun = span == Span::SunSync ? "sync" : "apply";
        x.times[stage * 2] = tick();
    }
    active = span; open = true;
    if (span == Span::SunSync) detailStage = 0;
}
inline void stop(Span span) {
    using namespace detail;
    if (!enabled || done || error || !tracking || index >= 256) return;
    if (!open || span != active) { fail("span_mismatch"); return; }
    if (detailEnabled && span == Span::SunSync && (detailOpen || detailStage != 3)) { fail("sun_detail_incomplete"); return; }
    if (span == Span::Present) { frames[index].present[1] = tick(); stage = 1; }
    else { frames[index].views[view].times[stage * 2 + 1] = tick(); ++stage; }
    open = false;
}
inline void detailStart(Detail part) {
    using namespace detail;
    if (!detailEnabled || !enabled || done || error || !tracking || index >= 256) return;
    if (part == Detail::SwapWait) {
        if (inView || open || view != 2 || stage != 0 || swapDone || detailOpen) { fail("swap_order"); return; }
        frames[index].swap[0] = tick();
    } else {
        if (!open || active != Span::SunSync) return;
        if (detailOpen || !((part == Detail::CalcWait && detailStage == 0) ||
            ((part == Detail::DrawWait || part == Detail::Inline) && detailStage <= 1) ||
            (part == Detail::Flush && detailStage == 2))) { fail("sun_detail_order"); return; }
        View& x = frames[index].views[view];
        const unsigned offset = part == Detail::CalcWait ? 0 : part == Detail::Flush ? 4 : 2;
        if (part == Detail::DrawWait || part == Detail::Inline) x.work = part == Detail::DrawWait ? "draw" : "inline";
        x.detailTimes[offset] = tick();
    }
    detailActive = part; detailOpen = true;
}
inline void detailStop(Detail part) {
    using namespace detail;
    if (!detailEnabled || !enabled || done || error || !tracking || index >= 256) return;
    if (part != Detail::SwapWait && (!open || active != Span::SunSync)) return;
    if (!detailOpen || detailActive != part) { fail("detail_mismatch"); return; }
    if (part == Detail::SwapWait) { frames[index].swap[1] = tick(); swapDone = true; }
    else {
        const unsigned offset = part == Detail::CalcWait ? 1 : part == Detail::Flush ? 5 : 3;
        frames[index].views[view].detailTimes[offset] = tick();
        detailStage = part == Detail::CalcWait ? 1 : part == Detail::Flush ? 3 : 2;
    }
    detailOpen = false;
}
inline void finish() {
    using namespace detail;
    if (!enabled || done || error || !tracking || index >= 256) return;
    if (!inView || open || (stage != 4 && stage != 5)) { fail("unfinished_view"); return; }
    frames[index].views[view].end = tick(); inView = false; ++view; stage = 0;
}
inline void cancel() { using namespace detail; if (enabled && !done && tracking && index < 256) fail("cancelled"); }
inline void endFrame(unsigned frame) {
    using namespace detail; init();
    if (!enabled || done) return;
    const bool within = measured(frame);
    if (!error && within) {
        if (frame != first + index || inView || open || view != 2 || stage != 1) fail("incomplete_frame");
        else { ++index; view = stage = 0; tracking = false; swapDone = false; }
    } else if (!error && first && frame - first >= 256u && frame - first < 0x80000000u && index != 256) fail("missed_frame");
    if (first && frame - first >= 266u && frame - first < 0x80000000u) emit();
}
inline void shutdown() { using namespace detail; init(); if (enabled && !done) { if (!error && index != 256) fail("incomplete"); emit(); } }
}
