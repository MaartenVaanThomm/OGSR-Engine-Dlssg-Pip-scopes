#include "../../ogsr_engine/Layers/xrRenderPC_R4/r4_sun.h"
#include <cassert>
int main() {
    r4sun::View v;
    v.calc_enqueue=1; v.calc_begin=2; v.calc_end=10;
    v.draw_enqueue=11; v.draw_begin=12; v.draw_end=14;
    v.sync_begin=5; v.ready=15; v.flush_begin=16; v.flush_end=40;
    for (unsigned i=0; i<3; ++i) {
        auto& c=v.cas[i];
        c.enqueue=12; c.begin=12; c.end=13;
        c.finish_begin=17+i*4; c.finish_end=18+i*4;
        c.execute_begin=19+i*4; c.execute_end=20+i*4;
    }
    assert(r4sun::valid(v));
    v.cas[1].begin=0; assert(!r4sun::valid(v)); v.cas[1].begin=12;
    v.draw_enqueue=9; assert(!r4sun::valid(v)); v.draw_enqueue=11;
    v.ready=13; assert(!r4sun::valid(v)); v.ready=15;
    v.cas[2].execute_begin=17; assert(!r4sun::valid(v)); v.cas[2].execute_begin=27;
    v.calc_enqueue=6; v.calc_begin=6; assert(!r4sun::valid(v)); v.calc_enqueue=1; v.calc_begin=2;
    v.cas[1].finish_begin=19; assert(!r4sun::valid(v)); v.cas[1].finish_begin=20;
    assert(r4sun::valid(v)); // Equal end and next begin are allowed.

    bool emitted=false;
    assert(!r4sun::shouldEmit(511, 263, emitted) && !emitted);
    assert(!r4sun::shouldEmit(512, 255, emitted) && !emitted);
    assert(!r4sun::shouldEmit(512, 262, emitted) && !emitted);
    assert(!r4sun::shouldEmit(512, 0xffffffffu, emitted) && !emitted);
    assert(r4sun::shouldEmit(512, 263, emitted) && emitted);
    assert(!r4sun::shouldEmit(512, 264, emitted));
}
