#include "stdafx.h"
#include "r4_capture.h"
#include "../../Include/r4_stationary.h"

#if defined(NDEBUG) && defined(_WIN64)
#include "../xrRender/HW.h"
#include "../../../tools/renderer_research/queries/timestamp_collector.h"
#include "../../../tools/renderer_research/copies/copies.h"
#include <cctype>
#include <memory>

namespace r4capture {
namespace {
using namespace timestamp11;
constexpr unsigned capacity = 8;
struct Copies {
    renderer_copies::Record records[3]{};
    D3D11_TEXTURE2D_DESC source[3]{}, destination[3]{};
    unsigned count = 0, observed = 0, skipped = 0;
    bool invalid = false;
};
std::unique_ptr<Collector> collector;
bool checked = false, enabled = false, recording = false, waitingMain = false, inView = false, droppedPair = false;
bool switchesChecked = false, captureSwitch = false, windowMode = false, windowStarted = false, windowDone = false;
bool windowHasFrame = false, suppressMain = false, stationaryMode = false, gapMode = false, sunMode = false;
unsigned windowFrame = 0, windowAttempts = 0;
constexpr unsigned windowSize = 256;
unsigned currentFrame = 0, nextMarker = 0;
uint64_t invocation = 0, currentInvocation = 0, mainInvocation = 0;
View currentView = View::Main;
Copies copies;
uint64_t pending = 0, dropped = 0, invalid = 0, errors = 0, cancelled = 0, skipped = 0;

bool hasSwitch(const char* token) {
    const char* p = Core.Params;
    if (!p) return false;
    const size_t n = strlen(token);
    while ((p = strstr(p, token)) != nullptr) {
        if ((p == Core.Params || isspace(static_cast<unsigned char>(p[-1]))) &&
            (p[n] == 0 || isspace(static_cast<unsigned char>(p[n])))) return true;
        p += n;
    }
    return false;
}
void event(const char* reason, unsigned frame, unsigned detail = 0) {
    Msg("R4CAP event reason=%s frame=%u detail=%u", reason, frame, detail);
}
bool init() {
    if (checked) return enabled;
    checked = true;
    if (!captureSwitch) return false;
#ifdef TRACY_ENABLE
    event("tracy_conflict", 0);
    return false;
#else
    if (!HW.pDevice) { ++errors; event("no_device", 0); return false; }
    collector.reset(new Collector());
    const HRESULT hr = collector->initialize(HW.pDevice, HW.get_context(CHW::IMM_CTX_ID), capacity, gapMode, sunMode);
    if (FAILED(hr)) {
        ++errors; Msg("R4CAP event reason=initialize frame=0 hr=%08X", static_cast<unsigned>(hr));
        collector.reset(); return false;
    }
    enabled = true; event("enabled", 0, capacity); return true;
#endif
}
void cancelActive(const char* reason) {
    if (windowMode && recording && waitingMain) suppressMain = true;
    if (recording) {
        const Result result = collector->cancelFrame();
        if (result != Result::Ready) { ++errors; event("cancel_error", currentFrame, static_cast<unsigned>(result)); }
        ++cancelled;
        event(reason, currentFrame);
    }
    recording = waitingMain = inView = false;
}
bool descriptor(ID3D11Resource* resource, D3D11_TEXTURE2D_DESC& desc) {
    if (!resource) return false;
    ID3D11Texture2D* texture = nullptr;
    const HRESULT hr = resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&texture));
    if (FAILED(hr) || !texture) return false;
    texture->GetDesc(&desc); texture->Release(); return true;
}
void finishCopies() {
    using namespace renderer_copies;
    renderer_copies::Result result = account(copies.records, copies.count, copies.observed);
    if (copies.invalid && result.error == Error::none) result.error = Error::invalid_descriptor;
    if (result.error != Error::none) ++invalid;
    Msg("R4CAP copies frame=%u view=%s invocation=%llu observed=%u skipped=%u issued=%llu read_bytes=%llu write_bytes=%llu error=%u independent=unavailable",
        currentFrame, currentView == timestamp11::View::Pip ? "pip" : "main", currentInvocation,
        copies.observed, copies.skipped, result.issued, result.read_bytes, result.write_bytes, static_cast<unsigned>(result.error));
}
void poll() {
    for (unsigned i = 0; i < capacity; ++i) {
        FrameSample sample{}; HRESULT hr = S_OK;
        const timestamp11::Result result = collector->pollFrame(sample, hr);
        if (result == timestamp11::Result::Pending) break;
        if (pending) --pending;
        if (result != timestamp11::Result::Ready) {
            if (result == timestamp11::Result::Error) ++errors; else ++invalid;
            Msg("R4CAP event reason=poll frame=0 detail=%u hr=%08X", static_cast<unsigned>(result), static_cast<unsigned>(hr));
            continue;
        }
        for (unsigned v = 0; v < sample.count; ++v) {
            const auto& s = sample.views[v];
            Msg("R4CAP sample frame=%llu view=%s invocation=%llu frequency=%llu t0=%llu t1=%llu t2=%llu t3=%llu t4=%llu t5=%llu t6=%llu t7=%llu",
                s.key.frame, s.key.view == View::Pip ? "pip" : "main", s.key.invocation, s.frequency,
                s.ticks[0], s.ticks[1], s.ticks[2], s.ticks[3], s.ticks[4], s.ticks[5], s.ticks[6], s.ticks[7]);
            if (s.hasGap)
                Msg("R4GAP %llu %s %llu %llu %llu %llu %llu %llu %llu %llu",
                    s.key.frame, s.key.view == View::Pip ? "pip" : "main", s.key.invocation,
                    s.gap[0], s.gap[1], s.gap[2], s.gap[3], s.gap[4], s.gap[5], s.gap[6]);
            if (s.hasSun)
                Msg("R4SUNGPU %llu %s %llu %llu %llu %llu %llu %llu %llu",
                    s.key.frame, s.key.view == View::Pip ? "pip" : "main", s.key.invocation,
                    s.sun[0], s.sun[1], s.sun[2], s.sun[3], s.sun[4], s.sun[5]);
        }
    }
}
}
void begin(unsigned frame, bool pip) {
    if (!switchesChecked) {
        switchesChecked = true;
        captureSwitch = hasSwitch("-r4_capture");
        windowMode = captureSwitch && hasSwitch("-r4_capture_pip_window");
        stationaryMode = windowMode && hasSwitch("-r4_stationary");
        gapMode = stationaryMode && hasSwitch("-r4_gap");
        sunMode = gapMode && hasSwitch("-r4_sun");
    }
    if (windowMode) {
        if (windowDone || (!windowStarted && (!pip || (stationaryMode &&
            (!r4_stationary::startFrame || frame != r4_stationary::startFrame + 64u))))) return;
        if (windowHasFrame && frame == windowFrame) {
            if (waitingMain && recording && !inView && !pip) {
                // The second view belongs to the already-counted attempt.
            } else if (suppressMain && !pip) {
                suppressMain = false;
                return;
            } else {
                ++invalid; event("duplicate_begin", frame);
                if (recording) cancelActive("duplicate_begin");
                suppressMain = false;
                return;
            }
        } else {
            if (windowAttempts == windowSize) {
                if (recording) { ++invalid; cancelActive("incomplete"); }
                return;
            }
            windowStarted = windowHasFrame = true;
            windowFrame = frame; suppressMain = false;
            ++windowAttempts;
        }
    }
    if (!init()) return;
    if (droppedPair && frame == currentFrame) return;
    droppedPair = false;
    if (waitingMain && recording && !inView && !pip && frame == currentFrame) {
        waitingMain = false; inView = true; currentView = View::Main;
        currentInvocation = mainInvocation; nextMarker = 0; copies = {}; return;
    }
    if (recording) cancelActive("incomplete");
    currentFrame = frame; currentView = pip ? View::Pip : View::Main;
    currentInvocation = ++invocation;
    Key first{frame, currentView, currentInvocation};
    Key second{frame, View::Main, 0};
    if (pip) { mainInvocation = ++invocation; second.invocation = mainInvocation; }
    const Result result = collector->beginFrame(first, pip ? &second : nullptr);
    if (result != Result::Ready) {
        if (result == Result::Dropped) { ++dropped; droppedPair = pip; } else ++errors;
        if (windowMode && pip) suppressMain = true;
        event("begin", frame, static_cast<unsigned>(result)); return;
    }
    recording = inView = true; waitingMain = pip; nextMarker = 0; copies = {};
}
void mark(unsigned marker) {
    if (!enabled || !recording || !inView) return;
    if (marker != nextMarker || marker >= 8 || collector->mark(static_cast<Marker>(marker)) != Result::Ready) {
        ++invalid; cancelActive("marker"); return;
    }
    ++nextMarker;
    if (nextMarker == 8) {
        finishCopies(); inView = false;
        if (!waitingMain) { recording = false; ++pending; }
    }
}
void gap(unsigned index) {
    if (!enabled || !recording || !inView || !gapMode) return;
    if (collector->markGap(index) != Result::Ready) {
        ++invalid; cancelActive("gap");
    }
}
void sun(unsigned index) {
    if (!enabled || !recording || !inView || !sunMode) return;
    if (collector->markSun(index) != Result::Ready) {
        ++invalid; cancelActive("sun");
    }
}
void cancel() { if (enabled && recording) cancelActive("cancelled"); }
void depth(unsigned site, ID3D11Resource* source, ID3D11Resource* destination) {
    if (!enabled || !recording || !inView) return;
    ++copies.observed;
    if (site > 2 || copies.count == 3) { copies.invalid = true; ++invalid; event("copy_overflow_or_site", currentFrame, site); return; }
    const unsigned i = copies.count++;
    const bool src = descriptor(source, copies.source[i]);
    const bool dst = descriptor(destination, copies.destination[i]);
    copies.records[i] = {{currentFrame, currentView == View::Pip ? renderer_copies::View::pip : renderer_copies::View::main, currentInvocation},
        static_cast<renderer_copies::Site>(site), renderer_copies::Decision::issued, renderer_copies::Reason::issued,
        src ? &copies.source[i] : nullptr, dst ? &copies.destination[i] : nullptr};
}
void skipDepth() {
    if (!enabled || !recording || !inView) return;
    ++skipped; ++copies.skipped;
    if (copies.count == 3) { copies.invalid = true; ++invalid; event("skip_overflow", currentFrame); return; }
    copies.records[copies.count++] = {{currentFrame, currentView == View::Pip ? renderer_copies::View::pip : renderer_copies::View::main, currentInvocation},
        renderer_copies::Site::zbuffer, renderer_copies::Decision::skipped, renderer_copies::Reason::pip_dead_copy, nullptr, nullptr};
}
void printSummary() {
    Msg("R4CAP summary pending_estimate=%llu dropped=%llu invalid=%llu errors=%llu cancelled=%llu skipped=%llu", pending, dropped, invalid, errors, cancelled, skipped);
}
void endFrame() {
    if (!enabled) return;
    if (recording) cancelActive("end_incomplete");
    droppedPair = false;
    poll();
    if (windowMode && windowAttempts == windowSize && pending == 0) {
        printSummary();
        windowDone = true;
        enabled = false;
    }
}
void shutdown() {
    if (enabled) {
        if (recording) cancelActive("shutdown_incomplete");
        poll();
        if (windowMode && windowStarted && (windowAttempts < windowSize || pending != 0)) {
            ++invalid; event("incomplete", currentFrame, windowSize - windowAttempts);
        }
        printSummary();
    }
    collector.reset(); checked = enabled = recording = waitingMain = inView = droppedPair = false;
    switchesChecked = captureSwitch = windowMode = windowStarted = windowDone = false;
    windowHasFrame = suppressMain = stationaryMode = gapMode = sunMode = false; windowFrame = windowAttempts = 0;
    pending = dropped = invalid = errors = cancelled = skipped = 0;
}
}
#else
namespace r4capture {
void begin(unsigned, bool) {} void mark(unsigned) {} void gap(unsigned) {} void sun(unsigned) {} void cancel() {}
void depth(unsigned, ID3D11Resource*, ID3D11Resource*) {} void skipDepth() {}
void endFrame() {} void shutdown() {}
}
#endif
