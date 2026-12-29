// N8 M4 A11 (leads 389, 390): peak demand of every capped draw list, per level and view.
// Demand is noted before the cap is tested, so a refused list is in the table too.
// No cap is changed here. std only.
// Author: Claude Sonnet 5.6 (claude-sonnet-5-6, Claude Code).
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string>

namespace level_peaks {
// Static draws one native view accepts (lead item A11, raised from 4096).
inline constexpr std::size_t kMaxStaticViewDraws = 8192;
constexpr bool staticViewFits(std::size_t draws) noexcept { return draws <= kMaxStaticViewDraws; }

// Row identities: append only, the names are what the tables are keyed by.
#define LEVEL_PEAK_LISTS(X) \
    X(static_view) X(surface_rigid) X(surface_skin) X(surface_hands) X(equipment) X(rigid) X(skin) \
    X(emissive) X(emissive_visit) X(forward) X(particle) X(wallmark) X(wallmark_visit) \
    X(transparent_sorted) X(transparent_hud) X(transparent_distort) X(transparent_priority) \
    X(transparent_ordinal) X(transparent_sum) X(reticle) X(ui) X(shadow_cascade) X(local_total) \
    X(hands_draw) X(equipment_draw) X(shadow_ordinal) X(hud_ordinal) X(priority_demand) X(priority_ordinal) \
    X(lod_groups) X(grass_batches) X(particle_visit)

enum class List : unsigned {
#define LEVEL_PEAK_ENUM(n) n,
    LEVEL_PEAK_LISTS(LEVEL_PEAK_ENUM)
#undef LEVEL_PEAK_ENUM
    count
};

inline constexpr const char* kNames[] = {
#define LEVEL_PEAK_NAME(n) #n,
    LEVEL_PEAK_LISTS(LEVEL_PEAK_NAME)
#undef LEVEL_PEAK_NAME
};

// A peak above this is logged at once (lead 389: such a cap is raised in build 2).
inline constexpr size_t kWatch = 2048;

struct Row {
    const char* list;
    bool pip;
    size_t demand, cap;
    bool over, final;
    const char* level;
};

struct Slot {
    std::atomic<size_t> peak{0}, cap{0}, reported{0};
    std::atomic<bool> watched{false}, refused{false};
};

struct State {
    Slot slots[2][static_cast<unsigned>(List::count)];
    void (*sink)(const Row&) = nullptr;
    bool (*pip)() = nullptr;
    // Copied while the level is alive: the unload flush runs inside ~IGame_Level,
    // where the level's virtual name() is already gone.
    std::string level = "none";
};

inline State& state() {
    static State s;
    return s;
}

inline void setLevel(const char* name) {
    state().level = name != nullptr && name[0] != '\0' ? name : "none";
}

// A null sink turns collection and rows off (every mode but native-only).
// -1: ask the renderer. A packet-side counter knows its own view.
inline int& viewOverride() {
    static thread_local int v = -1;
    return v;
}
struct ViewScope {
    int before = viewOverride();
    explicit ViewScope(bool pip) { viewOverride() = pip ? 1 : 0; }
    ~ViewScope() { viewOverride() = before; }
    ViewScope(const ViewScope&) = delete;
    ViewScope& operator=(const ViewScope&) = delete;
};

inline void configure(void (*sink)(const Row&), bool (*pip)()) {
    state().sink = sink;
    state().pip = pip;
}

inline void emit(Slot& slot, unsigned list, bool pip, bool final) {
    const size_t demand = slot.peak.load(), cap = slot.cap.load();
    slot.reported.store(demand);
    if (state().sink)
        state().sink(Row{kNames[list], pip, demand, cap, demand > cap, final, state().level.c_str()});
}

// demand: entries the list would hold if nothing were refused (a push site passes size + 1).
inline void note(List list, size_t demand, size_t cap) {
    State& s = state();
    if (!s.sink)
        return;
    const bool pip = viewOverride() >= 0 ? viewOverride() == 1 : (s.pip && s.pip());
    const unsigned i = static_cast<unsigned>(list);
    Slot& slot = s.slots[pip ? 1 : 0][i];
    size_t seen = slot.peak.load(std::memory_order_relaxed);
    while (demand > seen && !slot.peak.compare_exchange_weak(seen, demand)) {
    }
    slot.cap.store(cap, std::memory_order_relaxed);
    // Once each: the watch mark and the first refusal. The stop that follows a refusal
    // must not take the row with it.
    bool now = demand > cap && !slot.refused.exchange(true);
    now = (demand > kWatch && !slot.watched.exchange(true)) || now;
    if (now)
        emit(slot, i, pip, false);
}

// Per frame (final = false): rows for peaks that grew by a quarter since their last row.
// At level unload (final = true): every list seen, then the table starts again.
inline void flush(bool final) {
    State& s = state();
    for (unsigned v = 0; v < 2; ++v)
        for (unsigned i = 0; i < static_cast<unsigned>(List::count); ++i) {
            Slot& slot = s.slots[v][i];
            const size_t peak = slot.peak.load(), reported = slot.reported.load();
            if (peak == 0)
                continue;
            if (final || peak >= reported + reported / 4 + 1)
                emit(slot, i, v == 1, final);
            if (final) {
                slot.peak.store(0);
                slot.reported.store(0);
                slot.watched.store(false);
                slot.refused.store(false);
            }
        }
}

} // namespace level_peaks
