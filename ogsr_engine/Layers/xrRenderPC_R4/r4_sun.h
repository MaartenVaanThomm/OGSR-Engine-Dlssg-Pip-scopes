#pragma once
#include <cstdint>

// One record per view. Workers write distinct fields; futures/pool joins publish them.
// Output is delayed until all 256 PiP/main pairs have completed. Zero or invalid
// ticks and unsupported/missing views suppress the entire capture. Cascade enqueue,
// begin and end cover shadow-map recording in render(), not calculation or GPU time.
// ready follows task joins and any inline draw; finish/execute bracket D3D calls.
// GPU markers are outside CPU execute ticks. Inline work uses enqueue = begin.
namespace r4sun {
using Tick = std::uint64_t;
struct Cascade { Tick enqueue = 0, begin = 0, end = 0, finish_begin = 0, finish_end = 0, execute_begin = 0, execute_end = 0; };
struct View { Tick calc_enqueue = 0, calc_begin = 0, calc_end = 0, draw_enqueue = 0, draw_begin = 0, draw_end = 0, sync_begin = 0, ready = 0, flush_begin = 0, flush_end = 0; Cascade cas[3]; };
inline bool valid(const View& v) {
    if (!v.calc_enqueue || v.calc_enqueue > v.calc_begin || v.calc_begin > v.calc_end ||
        v.calc_end > v.draw_enqueue || v.draw_enqueue > v.draw_begin || v.draw_begin > v.draw_end ||
        !v.sync_begin || v.calc_enqueue > v.sync_begin || v.draw_end > v.ready || v.sync_begin > v.ready || v.ready > v.flush_begin || v.flush_begin > v.flush_end) return false;
    for (const auto& c : v.cas)
        if (!c.enqueue || c.enqueue > c.begin || c.begin > c.end || c.enqueue < v.draw_begin || c.end > v.draw_end ||
            c.finish_begin < v.flush_begin || c.finish_begin > c.finish_end || c.finish_end > c.execute_begin ||
            c.execute_begin > c.execute_end || c.execute_end > v.flush_end) return false;
    for (unsigned i = 1; i < 3; ++i)
        if (v.cas[i - 1].execute_end > v.cas[i].finish_begin) return false;
    return true;
}
inline bool shouldEmit(unsigned completed, unsigned offset, bool& emitted) {
    if (emitted || completed != 512 || offset < 263 || offset >= 0x80000000u) return false;
    emitted = true;
    return true;
}
}
