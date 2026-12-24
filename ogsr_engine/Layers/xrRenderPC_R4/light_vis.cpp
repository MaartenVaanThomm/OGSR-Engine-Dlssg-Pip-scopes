#include "StdAfx.h"
#include "../xrRender/light.h"
#include "../../xrCDB/cl_intersect.h"
#include "../../xrGame/ImmersionReplay.h"
#include "../../Include/immersion_sim_clock.h"

#include <cstring>

namespace
{
// -immersion_reference (docs/DX12_NATIVE_PLAN.md N0) must schedule light
// retests without ::Random, whose stream position depends on unrelated
// consumers, so that A/A captures test the same lights on the same frames.
// Uniform over [range_min, range_max), matching ::Random.randI(range_min,
// range_max), keyed by the frame and stable light properties. Without the
// reference flag the default ::Random stream is untouched.
u32 reference_vis_delay(const light& L, u32 frame, u32 range_min, u32 range_max)
{
    auto bits = [](float v) {
        u32 u{};
        memcpy(&u, &v, sizeof(u));
        return u;
    };
    // FNV-1a over the frame, the reference seed and stable light identity.
    u64 h = 1469598103934665603ull;
    auto mix = [&h](u64 w) {
        h ^= w;
        h *= 1099511628211ull;
    };
    mix(frame);
    mix(immersion_sim::Seed);
    mix((u64(L.flags.type) << 32) | (L.flags.bShadow ? 1ull : 0ull));
    mix((u64(bits(L.range)) << 32) | bits(L.position.x));
    mix((u64(bits(L.position.y)) << 32) | bits(L.position.z));
    mix((u64(bits(L.color.r)) << 32) | bits(L.color.g));
    mix(bits(L.color.b));
    // splitmix64 avalanche (same mixer as detail_reference_rng.h).
    u64 z = h + 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    z ^= z >> 31;
    return range_min + u32(z % (range_max - range_min));
}

u32 vis_retest_delay(const light& L, u32 frame, s32 range_min, s32 range_max)
{
    if (!ImmersionReplay::ReferenceActive())
        return u32(::Random.randI(range_min, range_max));
    if (range_max <= range_min)
        return u32(range_min);
    return reference_vis_delay(L, frame, u32(range_min), u32(range_max));
}
} // namespace

constexpr u32 delay_small_min = 1;
constexpr u32 delay_small_max = 3;

constexpr u32 delay_visible_min = 20;
constexpr u32 delay_visible_max = 40;

int delay_invisible_min{1}, delay_invisible_max{2};

constexpr u32 cullfragments = 4;

void light::vis_prepare(CBackend& cmd_list, float safe_area)
{
    //	. test is sheduled for future	= keep old result
    //	. test time comes :)
    //		. camera inside light volume	= visible,	shedule for 'small' interval
    //		. perform testing				= ???,		pending

    const u32 frame = Device.dwFrame;
    if (frame < vis.frame2test)
        return;

    // Msg	("sc[%f,%f,%f]/c[%f,%f,%f] - sr[%f]/r[%f]",VPUSH(spatial.center),VPUSH(position),spatial.radius,range);
    // Msg	("dist:%f, sa:%f",Device.vCameraPosition.distance_to(spatial.center),safe_area);
    bool skiptest = false;
    if (ps_r2_ls_flags.test(R2FLAG_EXP_DONT_TEST_UNSHADOWED) && !flags.bShadow)
        skiptest = true;
    if (ps_r2_ls_flags.test(R2FLAG_EXP_DONT_TEST_SHADOWED) && flags.bShadow)
        skiptest = true;

    vis.distance = Device.vCameraPosition.distance_to(spatial.sphere.P);
    if (skiptest || vis.distance <= (spatial.sphere.R * 1.01f + safe_area))
    {
        // small error
        vis.visible = true;
        vis.pending = false;

        vis.frame2test = frame + vis_retest_delay(*this, ImmersionReplay::ReferenceTick(), delay_small_min, delay_small_max);

        return;
    }

    // testing
    vis.pending = true;

    xform_calc();
    cmd_list.set_xform_world(m_xform);

    RImplementation.occq_begin(vis.query_id, cmd_list.context_id);
    //	Hack: Igor. Light is visible if it's frutum is visible. (Only for volumetric)
    //	Hope it won't slow down too much since there's not too much volumetric lights
    //	TODO: sort for performance improvement if this technique hurts
    if ((flags.type == IRender_Light::SPOT) && flags.bShadow && flags.bVolumetric)
        cmd_list.set_Stencil(FALSE);
    else
        cmd_list.set_Stencil(TRUE, D3DCMP_LESSEQUAL, 0x01, 0xff, 0x00);

    RImplementation.Target->geom_volume(cmd_list, this);
    RImplementation.Target->render_volume(cmd_list, this);
    RImplementation.occq_end(vis.query_id, cmd_list.context_id);
}

void light::vis_update()
{
    //	. not pending	->>> return (early out)
    //	. test-result:	visible:
    //		. shedule for 'large' interval
    //	. test-result:	invisible:
    //		. shedule for 'next-frame' interval

    if (!vis.pending)
        return;

    const auto fragments = RImplementation.occq_get(vis.query_id);
    if (fragments == R_occlusion::OCC_CONTINUE_WAIT)
    { // запрещаем vis_prepare, чтобы не создавались новые запросы, пока ждем текущий.
        vis.frame2test = u32(-1);
        return;
    }

    vis.visible = fragments > cullfragments;
    vis.pending = false;

    const u32 frame = Device.dwFrame;

    if (vis.visible)
    {
        vis.frame2test = frame + vis_retest_delay(*this, ImmersionReplay::ReferenceTick(), delay_visible_min, delay_visible_max);
    }
    else
    {
        vis.frame2test = frame + vis_retest_delay(*this, ImmersionReplay::ReferenceTick(), delay_invisible_min, delay_invisible_max);
    }
}
