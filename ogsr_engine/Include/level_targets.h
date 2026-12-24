#pragma once
// Portable per-view target/history slot policy (N8 M1 1B). Self-contained
// (C++ standard library only). This is the ownership contract the D3D12
// allocation follows: each view (main, PiP) owns its own slots, a slot is
// never overwritten before its fence retires, an invalidated generation is
// never reused, and one view can never acquire or read the other view's slot
// (poison isolation). The backend maps slot indices to real resources; the
// rules proven here are the rules those resources obey.

#include <cstdint>
#include <string>

#include "level_frame.h"

namespace level_targets {

constexpr uint32_t kViews = 2;
constexpr uint32_t kSlotsPerView = level_frame::kHistorySlotsPerView;

// Descriptor index of one view's history slot in a flat [view][slot] heap:
// main occupies 0..kSlotsPerView-1, PiP the next block. Locked by CPU tests
// so the GPU heap layout and the portable contract cannot drift apart.
inline uint32_t historyDescriptorIndex(level_frame::ViewId view, uint32_t slot) {
    return static_cast<uint32_t>(view) * kSlotsPerView + slot;
}

// The resource's optimized clear value and the diagnostic write-slot poison
// clear must be identical (D3D12 ID820 otherwise): main red, PiP green.
inline void historyClearColor(level_frame::ViewId view, float out[4]) {
    const bool pip = view == level_frame::ViewId::Pip;
    out[0] = pip ? 0.0f : 1.0f;
    out[1] = pip ? 1.0f : 0.0f;
    out[2] = 0.0f;
    out[3] = 1.0f;
}

struct Slot {
    int owner = -1; // level_frame::ViewId index, -1 = unbound, -2 = stale
    uint32_t generation = 0;
    bool inFlight = false;
    uint64_t fence = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    float poison = 0.f; // value written by the owning view; read-checked
};

class Pool {
public:
    // Binds (or rebinds after invalidation) all slots of one view to a size
    // and generation. Other views are untouched.
    void bind(level_frame::ViewId view, uint32_t generation, uint32_t width, uint32_t height) {
        for (uint32_t i = 0; i < kSlotsPerView; ++i) { Slot& s = slots(view)[i];
            s.owner = static_cast<int>(view);
            s.generation = generation;
            s.inFlight = false;
            s.fence = 0;
            s.width = width;
            s.height = height;
            s.poison = 0.f;
        }
    }

    // Returns a free slot index for this view+generation, or -1 when every
    // slot is in flight or the generation is stale. Never returns a slot
    // owned by the other view.
    int acquire(level_frame::ViewId view, uint32_t generation) {
        for (uint32_t i = 0; i < kSlotsPerView; ++i) {
            const Slot& s = slots(view)[i];
            if (s.owner == static_cast<int>(view) && s.generation == generation && !s.inFlight)
                return static_cast<int>(i);
        }
        return -1;
    }

    bool submit(level_frame::ViewId view, int slot, uint64_t fence, std::string& error) {
        Slot* s = owned(view, slot, error);
        if (!s) return false;
        if (s->inFlight) { error = "target_slot_already_in_flight"; return false; }
        s->inFlight = true;
        s->fence = fence;
        return true;
    }

    // Frees in-flight slots whose fence has completed. A slot still in
    // flight is never freed early, so it cannot be overwritten.
    void retireCompleted(uint64_t completedFence) {
        for (uint32_t v = 0; v < kViews; ++v)
            for (uint32_t i = 0; i < kSlotsPerView; ++i) {
                Slot& s = all_[v][i];
                if (s.inFlight && s.fence <= completedFence) { s.inFlight = false; s.fence = 0; }
            }
    }

    // Invalidation (cut/resize/reload): the view's slots become stale and
    // can never be acquired again until bind() with the new generation.
    void invalidate(level_frame::ViewId view) {
        for (uint32_t i = 0; i < kSlotsPerView; ++i) { Slot& s = slots(view)[i]; s.owner = -2; s.inFlight = false; s.fence = 0; }
    }

    bool writePoison(level_frame::ViewId view, int slot, float value, std::string& error) {
        Slot* s = owned(view, slot, error);
        if (!s) return false;
        s->poison = value;
        return true;
    }

    // Reading another view's slot (or a stale/unbound one) is rejected, so a
    // poisoned other view can never leak into this view's history.
    bool readPoison(level_frame::ViewId view, int slot, float& out, std::string& error) const {
        const Slot* s = nullptr;
        if (slot < 0 || slot >= static_cast<int>(kSlotsPerView)) { error = "target_slot_out_of_range"; return false; }
        s = &slots(view)[slot];
        if (s->owner != static_cast<int>(view)) { error = "target_slot_wrong_view"; return false; }
        out = s->poison;
        return true;
    }

private:
    Slot* owned(level_frame::ViewId view, int slot, std::string& error) {
        if (slot < 0 || slot >= static_cast<int>(kSlotsPerView)) { error = "target_slot_out_of_range"; return nullptr; }
        Slot& s = slots(view)[slot];
        if (s.owner != static_cast<int>(view)) { error = "target_slot_wrong_view"; return nullptr; }
        return &s;
    }
    Slot* slots(level_frame::ViewId v) { return all_[static_cast<size_t>(v)]; }
    const Slot* slots(level_frame::ViewId v) const { return all_[static_cast<size_t>(v)]; }

    Slot all_[kViews][kSlotsPerView]{};
};

} // namespace level_targets
