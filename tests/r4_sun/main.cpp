#include "../../ogsr_engine/Layers/xrRenderPC_R4/r4_sun.h"
#include <cassert>
int main() {
    r4sun::View v;
    v.calc_enqueue=1; v.calc_begin=2; v.calc_end=10;
    v.draw_enqueue=11; v.draw_begin=12; v.draw_end=14;
    v.sync_begin=5; v.ready=15; v.flush_begin=16; v.flush_end=30;
    for (auto& c : v.cas) { c.enqueue=12; c.begin=12; c.end=13; c.finish_begin=17; c.finish_end=18; c.execute_begin=19; c.execute_end=20; }
    assert(r4sun::valid(v));
    v.cas[1].begin=0; assert(!r4sun::valid(v)); v.cas[1].begin=12;
    v.draw_enqueue=9; assert(!r4sun::valid(v)); v.draw_enqueue=11;
    v.ready=13; assert(!r4sun::valid(v)); v.ready=15;
    v.cas[2].execute_begin=17; assert(!r4sun::valid(v));
}

