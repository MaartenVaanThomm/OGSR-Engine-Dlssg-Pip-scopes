#pragma once
// N7 M1 lighting input producer, Vulkan N6 adaptation of the DX12
// level_lighting_bridge.h at fcef15e26 (DX12 producer by Qwen3.8-Max, OpenAI,
// T3 Code). Engine-bound half for the opt-in -level_light_inputs switch on the
// existing hands modes only: the CPU-only Vulkan route (-vk_skin -level_hands)
// and the matched R4 opaque control (-r4_skin -r4_rigid_control -level_hands).
// vk_startup::Select owns the switch and its pairing rules; this header owns
// the per-run state, the per-view capture and the LEVELLIGHT rows.
//
// Scope: CPU lighting candidate collection for the same single main view on
// BOTH paths, with NO D3D renderer creation on Vulkan - the producer only reads
// the live CLight_DB package, the Cordon camera matrices, the environment
// descriptor and level_lighting::Stream; nothing here creates a device,
// context, query or submission. The real CRender::ExportLights() site of each
// backend fills Lights.package (spatial walk, all calculation workers joined
// at the call site), so the capture below is the live candidate list BEFORE
// any GPU occlusion; nothing here claims or fabricates visibility.
//
// The pinned sun: on the diagnostic modes the regular CLight_DB::UpdateSun()
// call is skipped, so updateSun() runs it exactly once per armed view, only
// while a live environment descriptor exists. The full R4 path and every
// unarmed mode keep their original call untouched.
//
// Per armed view, commit() calls prepare() after the hands half and before any
// dispatch. prepare() captures, per the frozen lighting input contract v1
// (level_lighting.h): a real copy of the sorted light_Package (stable
// descending range inside v_shadowed, then v_point, then v_spot; all six
// OmniFace entries of a shadowed point light; SPOT retained as Spot), the
// adapted sun, the actual Device.mView / Device.mProject bit copies and the
// exact phase_combine float4 weather arguments plus rain, wetness and fog
// density, into the output stream with generation = the rigid/skin level
// generation. Per
// light: view-space position via Device.mView.transform_tiny; direction via
// transform_dir normalized and cosHalf = cosf(cone * 0.5f) for Spot and
// OmniFace, both zero for Point; invRange2 = 1.f / ((.95f * range) *
// (.95f * range)) in float32; lod = 1 for Point and get_LOD() for the others;
// color = the actual Ldynamic_color.rgb (L->color.rgb times lod) and
// specular = u_diffuse2s of that; the original range; shadow iff the entry
// came from v_shadowed. Colours are never clamped or transferred. The stream
// is validated with level_lighting::validate before it joins the view; an
// invalid capture fails the commit before dispatch (sticky fail closed: one
// LEVELLIGHT error row, then every later view fails).
//
// N6 Vulkan has a single main view (no PiP): every row is "main" and a pip
// site fails closed with light_pip_unsupported instead of logging a pip row.
//
// Boot exception (same as DX12): the FIRST accepted main view of a generation
// can be a loading view whose Device.mProject is still exact identity while
// the LEVELIVE VP is a pure rotation with tail [3,7,11,15] = 0,0,0,1. For
// exactly that case the view keeps the disabled output stream and logs
// LEVELLIGHTBOOT <dev> main instead of LEVELLIGHT. No device number is
// hardcoded; if the actual Device.mProject is a valid perspective the regular
// path runs.
//
// Rows of an accepted view, right after its LEVELHANDS row, in the frozen
// grammar of tools/renderer_research/level_lighting/inputs.py (decimal
// counters, lowercase hex digests and words):
//   LEVELLIGHT <dev> main <point> <spot> <shadowed> <digest16>
//   LEVELLIGHTDATA <dev> main <wordOffset> <8hex> ...   (sampled views only,
//                                                         contiguous 16-word chunks)
// The boot view logs exactly two rows and nothing else (no LEVELSKIN, no
// LEVELHANDS, no LEVELRIGID): its LEVELIVE view row (play UINT32_MAX, sector
// -1, main, real generation, size, draw count, digest and VP of the same
// CORDONLIVE sample; vk_lighting::bootViewLine) immediately followed by
// LEVELLIGHTBOOT <dev> main. Both come from logBoot() as one pair, so the
// validator never sees an orphan boot row.
// On the new mode each sampled (play >= 0) view also logs the strict DX12
//   LEVELIVE view <dev> <play> main <sector> <generation> <w> <h> <draws>
//                  <digest16> <16 hex8 VP words>
// immediately before LEVELRIGID (emitted by cordon_rigid::commit from the same
// CORDONLIVE sample; the real CORDONLIVE markers stay untouched). The LEVELIVE
// row exists only on the new mode; every earlier mode logs no LEVELIVE.
//
// The committed stream stays accessible through attach() for the later ABI
// integration. The input mode alone never changes GPU shading.
// Author: Mistral Vibe (mistral-large-4-0), engine worker A, Vulkan N7 M1 first
// slice, 14 December 2026; IGame_Persistent include fix by Gemini 4 Hydrogen (Medium). Contract and DX12 original: Qwen3.8-Max (OpenAI,
// T3 Code).
// N7.1 boot fixes by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026: the
// boot view's LEVELIVE row + LEVELLIGHTBOOT pair (logBoot), first-main consumption by an
// accepted unlogged preplay view (consumeFirstMain) and no stale committed stream after a
// boot (the boot branch of prepare() clears it).
// N7.2 by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026: the first stream
// rejected for its projection logs one bounded, pathless diagnosis row (projectionDiagLine).
//
// N71Submit one-use successful-boot receipt, 15 December 2026 (Mistral Vibe, mistral-large-4-0):
// the deferred submission's sole sanctioned handsFrame boot view is identified by an explicit
// receipt carrying dev+generation, set only by a successful logBoot() and consumed once by
// takeBootReceipt(). It is cleared on every ordinary commit (a successful non-boot prepare()),
// on every generation change (onLevelLoad/onLevelUnload), on every error (fail()) and on
// consumption, so a stale dev/generation can never survive. cancel() runs after a valid commit
// before dispatch too and must not discard the receipt or the successful committed packet, so
// cancel() touches neither.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "../../Include/level_lighting.h"
#include "../../Include/level_live.h"
#include "../../Include/level_view.h"
#include "../../Include/vk_lighting.h"
#include "../../xr_3da/vk_startup.h"
#include "../../xrGame/ImmersionReplay.h"
#include "../../xr_3da/IGame_Persistent.h"
#include "r4.h" // CRender, CLight_DB (read-only use)
#include "level_interactive.h"
#include "../../Include/level_backend.h"

namespace vk_lighting_bridge {

using vk_lighting::kMaxLights;

struct State
{
    bool failed = false;
    bool viewOpen = false;  // beginView opened this view, capture pending
    bool bootView = false;  // the pending accepted view logs LEVELLIGHTBOOT
    uint32_t viewDev = 0;
    uint32_t viewGen = 0;          // skin generation captured for this view
    uint32_t firstMainGenDone = 0; // generation whose first main view was accepted
    level_lighting::Stream committed; // last accepted stream, for attach()
    bool committedValid = false;
    uint32_t committedDev = 0;
    bool projectionDiagLogged = false; // [N7.2] one diagnosis row per run
    // [N71Submit] one-use successful-boot receipt: set only by a successful
    // logBoot(), cleared on every ordinary commit, generation change, error
    // and consumption. Never read as a heuristic: dev+generation must match.
    bool bootReceiptValid = false;
    uint32_t bootReceiptDev = 0;
    uint32_t bootReceiptGen = 0;
};

inline State& state()
{
    static State s;
    return s;
}

// Armed for the whole run: vk_startup::Select accepted the exact
// -level_light_inputs switch on a legal hands pairing.
inline bool armed() { return vk_startup::options.lightInputs; }
inline bool healthy() { return armed() && !state().failed; }

// One loud LEVELLIGHT error row, then poison: every later prepare() fails, so
// no view dispatches with a missing or invalid lighting stream.
inline void fail(const char* token)
{
    State& s = state();
    if (s.failed)
        return;
    s.failed = true;
    s.viewOpen = false;
    s.bootView = false;
    s.viewDev = 0;
    s.viewGen = 0;
    s.bootReceiptValid = false; // [N71Submit] an error clears the boot receipt
    s.bootReceiptDev = 0;
    s.bootReceiptGen = 0;
    Msg("%s", vk_lighting::errorLine(token).c_str());
}

// Pinned separate sun, called from the CalculateInternal-equivalent site ahead
// of its early returns: the diagnostic modes skip the regular
// CLight_DB::UpdateSun() there, so an armed view updates the adapted sun
// exactly once per view. nativeSite/controlSite are the mode gates the caller
// already computes; a full R4 view (neither flag) never enters, keeping the
// original call untouched. A missing environment descriptor only skips the
// update: a committable view fails loudly on its capture instead.
inline void updateSun(CRender& renderer, bool nativeSite, bool controlSite)
{
    if (!healthy())
        return;
    if (!nativeSite && !controlSite)
        return;
    if (!g_pGamePersistent)
        return;
    if (!g_pGamePersistent->Environment().CurrentEnv)
        return;
    renderer.Lights.UpdateSun();
}

// Opens one main view at its render site. N6 Vulkan has no PiP: a pip site
// fails closed. The reference replay must be active at render time, exactly
// like the hands producer's own draw-site check. Returns true when the caller
// must let the real ExportLights() run for this view (the package this
// prepare() later captures).
inline bool beginView(uint32_t dev, bool pip)
{
    State& s = state();
    if (!healthy())
        return false;
    if (pip)
    {
        fail("light_pip_unsupported");
        return false;
    }
    if (s.viewOpen)
    {
        fail("duplicate_light_view");
        return false;
    }
    if (!ImmersionReplay::ReferenceActive())
    {
        fail("reference_inactive");
        return false;
    }
    s.viewOpen = true;
    s.viewDev = dev;
    s.bootView = false;
    s.viewGen = 0;
    return true;
}

// Close the current view without publishing anything. [N71Submit] cancel() also runs
// after a valid commit, before dispatch: it must not discard the successful committed
// packet or the one-use boot receipt, so it touches neither committed* nor
// bootReceipt*.
inline void cancel()
{
    State& s = state();
    s.viewOpen = false;
    s.bootView = false;
    s.viewDev = 0;
    s.viewGen = 0;
}

// Level replacement: the stream shares the skin generation (cordon_rigid owns
// the one monotonic counter), so only the open view state and the first-main
// boot bookkeeping are dropped.
inline void onLevelLoad()
{
    if (!armed())
        return;
    State& s = state();
    if (s.viewOpen)
    {
        fail("light_view_not_closed");
        return;
    }
    cancel();
    s.firstMainGenDone = 0;
    s.committedValid = false;
    s.committedDev = 0;
    s.committed = level_lighting::Stream{};
    s.bootReceiptValid = false; // [N71Submit] generation change clears the receipt
    s.bootReceiptDev = 0;
    s.bootReceiptGen = 0;
}

inline void onLevelUnload()
{
    State& s = state();
    cancel();
    s.firstMainGenDone = 0;
    s.committedValid = false;
    s.committedDev = 0;
    s.committed = level_lighting::Stream{};
    s.bootReceiptValid = false; // [N71Submit] generation change clears the receipt
    s.bootReceiptDev = 0;
    s.bootReceiptGen = 0;
}

// Exact identity test of the boot case's Device.mProject (value comparison on
// the sixteen named members: no layout assumption, no tolerance).
inline bool isIdentityProjection(const Fmatrix& m)
{
    return m._11 == 1.0f && m._12 == 0.0f && m._13 == 0.0f && m._14 == 0.0f &&
        m._21 == 0.0f && m._22 == 1.0f && m._23 == 0.0f && m._24 == 0.0f &&
        m._31 == 0.0f && m._32 == 0.0f && m._33 == 1.0f && m._34 == 0.0f &&
        m._41 == 0.0f && m._42 == 0.0f && m._43 == 0.0f && m._44 == 1.0f;
}

// Pure-rotation VP tail of the boot case, matching the verifier's numeric
// check of the LEVELIVE viewProjection words [3,7,11,15].
inline bool affineVpTail(const float vp[16])
{
    return vp[3] == 0.0f && vp[7] == 0.0f && vp[11] == 0.0f && vp[15] == 1.0f;
}

// Captures this view's lighting input into `out`, before any dispatch. The
// interface takes the level generation, the VP words and the output stream
// directly instead of a level_view::View, so no mesh stream is deep-copied
// for metadata. Fails closed: any missing precondition, unexpected package
// content or invalid stream reports one LEVELLIGHT error token and returns
// false, failing the commit. The single sanctioned boot case returns true
// with the disabled stream and the LEVELLIGHTBOOT disposition.
inline bool prepare(
    CRender& renderer,
    uint32_t dev,
    uint32_t generation,
    const float viewProjection[16],
    uint32_t play,
    int64_t sector,
    bool sampled,
    level_lighting::Stream& out)
{
    State& s = state();
    if (s.failed)
    {
        s.viewOpen = false;
        return false;
    }
    if (!s.viewOpen)
    {
        fail("light_export_missing");
        return false;
    }
    if (dev != s.viewDev)
    {
        s.viewOpen = false;
        fail("light_view_mismatch");
        return false;
    }
    s.viewOpen = false;
    s.bootView = false;
    s.viewGen = 0;
    if (!ImmersionReplay::ReferenceActive())
    {
        fail("reference_inactive");
        return false;
    }
    // The lighting stream shares the rigid/skin level generation (the one
    // monotonic counter cordon_rigid owns); the two can never be mixed.
    if (generation == 0)
    {
        fail("light_requires_skin");
        return false;
    }

    // Boot exception (see the header): the first accepted main view of the
    // generation, still in the loading state, keeps the disabled stream and
    // logs LEVELLIGHTBOOT. Never hardcoded to a device number; a valid
    // perspective projection takes the regular path.
    if (vk_lighting::bootCandidate(s.firstMainGenDone, generation, play, sector, sampled,
            affineVpTail(viewProjection), isIdentityProjection(Device.mProject)))
    {
        out = level_lighting::Stream{};
        // [N7.1] the boot view publishes no stream: nothing from an earlier
        // view or generation may stay reachable through attach().
        s.committed = level_lighting::Stream{};
        s.committedValid = false;
        s.committedDev = 0;
        // [N71Submit] a pending boot invalidates any unconsumed receipt, so a
        // stale dev/generation can never reach the deferred submission; the
        // successful logBoot() below sets the fresh one.
        s.bootReceiptValid = false;
        s.bootReceiptDev = 0;
        s.bootReceiptGen = 0;
        s.viewGen = generation;
        s.bootView = true;
        return true;
    }

    level_lighting::Stream stream{};
    stream.active = true;
    stream.generation = generation;

    // Actual view matrices: bit copies of the row-vector matrices of THIS
    // view (the Cordon camera), no D3D involved on the Vulkan route.
    static_assert(sizeof(Fmatrix) == sizeof(stream.view), "view matrix copy must be the full row-vector matrix");
    std::memcpy(stream.view, &Device.mView, sizeof(stream.view));
    std::memcpy(stream.projection, &Device.mProject, sizeof(stream.projection));

    // Live weather and the exact phase_combine float4 arguments. A missing
    // environment fails the view closed, never a fabricated default.
    if (!g_pGamePersistent || !g_pGamePersistent->Environment().CurrentEnv)
    {
        fail("null_environment");
        return false;
    }
    CEnvDescriptorMixer& envdesc = *g_pGamePersistent->Environment().CurrentEnv;
    const float minamb = level_interactive::packedPnvMode(ps_pnv_mode, level_backend::collecting()) == 1 ? 0.005f : 0.001f;
    Fvector4 ambclr = {std::max(envdesc.ambient.x * 2, minamb), std::max(envdesc.ambient.y * 2, minamb), std::max(envdesc.ambient.z * 2, minamb), 0};
    ambclr.mul(ps_r2_sun_lumscale_amb);

    Fvector4 envclr;
    if (g_pGamePersistent->Environment().USED_COP_WEATHER)
        envclr = {envdesc.hemi_color_unmodded.x * 2 + EPS, envdesc.hemi_color_unmodded.y * 2 + EPS, envdesc.hemi_color_unmodded.z * 2 + EPS, envdesc.weight};
    else
        envclr = {envdesc.sky_color.x * 2 + EPS, envdesc.sky_color.y * 2 + EPS, envdesc.sky_color.z * 2 + EPS, envdesc.weight};
    envclr.x *= 2 * ps_r2_sun_lumscale_hemi;
    envclr.y *= 2 * ps_r2_sun_lumscale_hemi;
    envclr.z *= 2 * ps_r2_sun_lumscale_hemi;

    const Fvector4 fogclr = {envdesc.fog_color.x, envdesc.fog_color.y, envdesc.fog_color.z, 0};

    stream.ambient[0] = ambclr.x;
    stream.ambient[1] = ambclr.y;
    stream.ambient[2] = ambclr.z;
    stream.ambient[3] = ambclr.w;
    stream.environment[0] = envclr.x;
    stream.environment[1] = envclr.y;
    stream.environment[2] = envclr.z;
    stream.environment[3] = envclr.w; // blend weight
    stream.fog[0] = fogclr.x;
    stream.fog[1] = fogclr.y;
    stream.fog[2] = fogclr.z;
    stream.fog[3] = fogclr.w;
    stream.rain = envdesc.rain_density;
    stream.wetness = g_pGamePersistent->Environment().wetness_factor;
    stream.fogDensity = envdesc.fog_density;

    // Adapted sun: the exact phase_combine sun-params block over the light
    // pinned by updateSun() for this view, plus the actual bSUN of Render().
    light* sun = smart_cast<light*>(renderer.Lights.sun_adapted._get());
    if (!sun)
    {
        fail("null_sun");
        return false;
    }
    Fvector sunClr, sunDir;
    sunClr.set(sun->color.r, sun->color.g, sun->color.b);
    const float sunSpec = u_diffuse2s(sunClr.x, sunClr.y, sunClr.z);
    Device.mView.transform_dir(sunDir, sun->direction);
    sunDir.normalize();
    stream.sunColor[0] = sunClr.x;
    stream.sunColor[1] = sunClr.y;
    stream.sunColor[2] = sunClr.z;
    stream.sunColor[3] = sunSpec;
    stream.sunDirection[0] = sunDir.x;
    stream.sunDirection[1] = sunDir.y;
    stream.sunDirection[2] = sunDir.z;
    stream.sunDirection[3] = 0.0f; // view space, w = 0
    stream.sunActive = (ps_r2_ls_flags.test(R2FLAG_SUN) && (sunSpec > EPS)) ? 1u : 0u;

    // Real sorted package copy: the same light_Package copy + stable range
    // sort the full light tail runs, captured BEFORE any GPU occlusion.
    light_Package sorted = renderer.Lights.package;
    sorted.sort();
    const size_t total = sorted.v_shadowed.size() + sorted.v_point.size() + sorted.v_spot.size();
    if (total > kMaxLights)
    {
        fail("light_count_limit");
        return false;
    }
    stream.lights.reserve(total);

    // One candidate per package entry, exact R4 source formulae. Fails closed
    // on a null entry or a type that cannot appear in its vector.
    bool ok = true;
    auto appendLight = [&](light* L, level_lighting::Kind kind, uint32_t shadow) {
        if (!ok)
            return;
        if (!L)
        {
            fail("null_light");
            ok = false;
            return;
        }
        const uint32_t expected = kind == level_lighting::Kind::Point
            ? static_cast<uint32_t>(IRender_Light::POINT)
            : kind == level_lighting::Kind::OmniFace
                ? static_cast<uint32_t>(IRender_Light::OMNIPART)
                : static_cast<uint32_t>(IRender_Light::SPOT);
        if (static_cast<uint32_t>(L->flags.type) != expected)
        {
            fail("light_type_mismatch");
            ok = false;
            return;
        }

        level_lighting::Light out{};
        Fvector pos;
        Device.mView.transform_tiny(pos, L->position);
        out.position[0] = pos.x;
        out.position[1] = pos.y;
        out.position[2] = pos.z;
        out.range = L->range;
        const float att = L->range * 0.95f;
        out.invRange2 = 1.f / (att * att);

        float lod = 1.f;
        if (kind != level_lighting::Kind::Point)
        {
            lod = L->get_LOD();
            Fvector dir;
            Device.mView.transform_dir(dir, L->direction);
            dir.normalize();
            out.direction[0] = dir.x;
            out.direction[1] = dir.y;
            out.direction[2] = dir.z;
            out.cosHalf = cosf(L->cone * 0.5f);
        }
        out.lod = lod;

        Fvector clr;
        clr.set(L->color.r, L->color.g, L->color.b);
        clr.mul(lod);
        out.color[0] = clr.x;
        out.color[1] = clr.y;
        out.color[2] = clr.z;
        out.specular = u_diffuse2s(clr.x, clr.y, clr.z);
        out.kind = kind;
        out.shadow = shadow;
        stream.lights.push_back(out);
    };

    // v_shadowed first: all six OmniFace entries of a shadowed point light
    // and every shadowed SPOT, then v_point, then v_spot - the frozen group
    // order the stable per-group range sort already produced.
    for (light* L : sorted.v_shadowed)
    {
        if (!L)
        {
            fail("null_light");
            ok = false;
            break;
        }
        if (L->flags.type == IRender_Light::OMNIPART)
            appendLight(L, level_lighting::Kind::OmniFace, 1u);
        else if (L->flags.type == IRender_Light::SPOT)
            appendLight(L, level_lighting::Kind::Spot, 1u);
        else
        {
            fail("light_unexpected_type");
            ok = false;
        }
        if (!ok)
            break;
    }
    if (ok)
        for (light* L : sorted.v_point)
        {
            appendLight(L, level_lighting::Kind::Point, 0u);
            if (!ok)
                break;
        }
    if (ok)
        for (light* L : sorted.v_spot)
        {
            appendLight(L, level_lighting::Kind::Spot, 0u);
            if (!ok)
                break;
        }
    if (!ok)
        return false;

    std::string lightError;
    if (!level_lighting::validate(stream, lightError))
    {
        // [N7.2] First bad projection: say why the boot exception did not apply
        // (actual sector, first-main bookkeeping, generation, play, sampled, VP tail,
        // identity projection and the projection words). Once per run, no paths.
        if (!s.projectionDiagLogged && lightError.compare(0, 11, "projection_") == 0)
        {
            s.projectionDiagLogged = true;
            Msg("%s", vk_lighting::projectionDiagLine(dev, lightError.c_str(), generation, s.firstMainGenDone,
                play, sector, sampled, affineVpTail(viewProjection), isIdentityProjection(Device.mProject),
                stream.projection).c_str());
        }
        fail(lightError.empty() ? "light_stream_validate_failed" : lightError.c_str());
        return false;
    }

    out = std::move(stream);
    s.viewGen = generation;
    s.committed = out;
    s.committedValid = true;
    s.committedDev = dev;
    // [N71Submit] an ordinary commit clears the one-use boot receipt: only a
    // successful logBoot() may set it.
    s.bootReceiptValid = false;
    s.bootReceiptDev = 0;
    s.bootReceiptGen = 0;
    return true;
}

// One summary row per accepted play view (play >= 0), directly after that
// view's LEVELHANDS row. Sampled views then emit their receipt chunks. The
// first-main bookkeeping advances here, only after the view was really
// accepted. The boot view never comes here (it has no play): logBoot() owns it,
// and a pending boot at this site is an internal error that fails closed.
// Returns false after failing.
inline bool logAccepted(uint32_t dev, const level_lighting::Stream& stream, bool sampled)
{
    State& s = state();
    if (s.failed)
        return false;
    if (s.bootView)
    {
        fail("light_boot_on_play");
        return false;
    }
    if (s.viewGen != 0)
        s.firstMainGenDone = s.viewGen;
    s.viewGen = 0;
    Msg("%s", vk_lighting::lightLine(dev, stream).c_str());
    if (sampled)
        for (const std::string& line : vk_lighting::dataLines(dev, stream))
            Msg("%s", line.c_str());
    return true;
}

// [N7.1] The sanctioned boot view: its LEVELIVE view row (built by the caller
// from the real sample with vk_lighting::bootViewLine) immediately followed by
// LEVELLIGHTBOOT, as one pair; nothing else is logged for this view. Advances
// the first-main bookkeeping. Returns false (after failing) when no boot view is
// pending, so an orphan boot row can never be written.
inline bool logBoot(uint32_t dev, const std::string& viewLine)
{
    State& s = state();
    if (s.failed)
        return false;
    if (!s.bootView || s.viewGen == 0 || viewLine.empty())
    {
        fail("light_boot_missing");
        return false;
    }
    s.firstMainGenDone = s.viewGen;
    // [N71Submit] the successful boot sets the one-use receipt for exactly
    // this dev+generation; only this site may set it.
    s.bootReceiptValid = true;
    s.bootReceiptDev = dev;
    s.bootReceiptGen = s.viewGen;
    s.bootView = false;
    s.viewGen = 0;
    Msg("%s", viewLine.c_str());
    Msg("%s", vk_lighting::bootLine(dev).c_str());
    return true;
}

// [N71Submit] True while a successful-boot receipt is pending. The receipt is
// not a heuristic: callers must match dev+generation exactly.
inline bool hasBootReceipt()
{
    return state().bootReceiptValid;
}

// [N71Submit] One-use consumption of the successful-boot receipt. Returns true
// only when a receipt exists and its dev+generation match exactly; the receipt
// is dropped either way, so a mismatched (stale) receipt can never be reused.
inline bool takeBootReceipt(uint32_t dev, uint32_t generation)
{
    State& s = state();
    if (!s.bootReceiptValid)
        return false;
    const bool match = s.bootReceiptDev == dev && s.bootReceiptGen == generation;
    s.bootReceiptValid = false;
    s.bootReceiptDev = 0;
    s.bootReceiptGen = 0;
    return match;
}

// [N7.1] An accepted regular view that logs no lighting row (a preplay view,
// play < 0) still ends the generation's boot window: the first accepted main
// view consumes firstMainGenDone whether or not it is logged, so a later
// loading-state view can never be taken for the boot view of this generation.
inline void consumeFirstMain()
{
    State& s = state();
    if (s.failed || s.bootView)
        return;
    if (s.viewGen != 0)
        s.firstMainGenDone = s.viewGen;
    s.viewGen = 0;
}

// The committed stream for this device frame, for the later ABI integration
// and the R4 diagnostic view (same role as cordon_hands::attach).
inline bool attach(level_lighting::Stream& out, uint32_t dev)
{
    const State& s = state();
    if (!s.committedValid || s.committedDev != dev || s.failed)
        return false;
    out = s.committed;
    return true;
}

} // namespace vk_lighting_bridge
