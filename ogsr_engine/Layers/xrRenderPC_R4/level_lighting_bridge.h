#pragma once
#include "../../Include/r5_diag_gate.h"
// N7 M1 lighting input producer (-level_light_inputs, exact argv switch).
// Included from R4 translation units after stdafx.h / r4.h only: through
// level_live_bridge.h for the commit path, directly by r2_R_calculate.cpp for
// the pinned sun gate and by r4_R_render.cpp for the once-per-view
// ExportLights site. Never include from a backend header.
//
// Scope: CPU lighting candidate collection for the same view on BOTH the N6
// native live no-import hands path and the matched R4 opaque control hands
// path. The exact case-sensitive -level_light_inputs switch requires a legal
// -level_hands combination (and therefore the whole frozen -level_skin /
// -level_rigid / live chain), an active ImmersionReplay reference at render
// time and no duplicate switch; an invalid request fails loudly with one
// LEVELLIGHT error row and poisons every later commit BEFORE dispatch, never
// falling back silently. Without the switch nothing in this file runs and no
// unarmed mode, byte, draw order or validator changes.
//
// Per armed view (main and PiP), CRender::Render calls beginLightView() right
// after r_main.wait_dynamic() and before the static graph; when it returns
// true the CRender member site runs the REAL ExportLights() exactly once for
// that view, synchronously on the render thread. No new async worker is
// created and no D3D11 submission or occlusion query is issued: ExportLights
// only walks the spatial space and fills Lights.package, and by the call site
// every calculation worker (static, dynamic, update_sectors) has been joined,
// so the capture runs race-free in the immediate context. The regular light
// tail (vis_prepare, occq, accumulation) stays skipped in both modes, so the
// package is the live candidate list BEFORE any GPU occlusion; nothing here
// claims or fabricates visibility.
//
// The pinned sun: both diagnostic modes skip the regular Lights.UpdateSun()
// in CalculateInternal, so updateSun() runs it exactly once per view there,
// ahead of the early returns, only for the armed mode actually running and
// only while a live environment descriptor exists. The full R4 path and every
// unarmed mode keep their original call untouched.
//
// level_live_bridge::commit calls prepare() after the hands stream and before
// any dispatch. prepare() captures, per the frozen contract
// (E:/Build/native-N0-20261213/n7-lighting.txt, v1): a real copy of the
// sorted light_Package (stable descending range inside v_shadowed, then
// v_point, then v_spot; all six OmniFace entries of a shadowed point light;
// SPOT retained as Spot), the adapted sun, the actual Device.mView /
// Device.mProject bit copies and the exact phase_combine float4 weather
// arguments (ambclr, envclr, sunclr, sundir, fogclr) plus rain, wetness and
// fog density, into view.lighting with generation = view.skin.generation.
// Per light: view-space position via Device.mView.transform_tiny; direction
// via transform_dir normalized and cosHalf = cosf(cone * 0.5f) for Spot and
// OmniFace, both zero for Point; invRange2 = 1.f / ((.95f * range) *
// (.95f * range)) in float32; lod = 1 for Point and get_LOD() for the others;
// color = the actual R4 Ldynamic_color.rgb (L->color.rgb times lod, the exact
// accum_point / accum_spot expressions) and specular = u_diffuse2s of that;
// the original range; shadow iff the entry came from v_shadowed. Colours are
// never clamped or transferred. The stream is validated with
// level_lighting::validate before it joins the view; an invalid capture
// fails the commit before dispatch.
//
// Boot exception (coordinator addendum, n6-ha12/ha4 dev29): the FIRST
// accepted main view of a generation can be a loading view whose
// Device.mProject is still exact identity while the LEVELIVE VP is a pure
// rotation with tail [3,7,11,15] = 0,0,0,1. For exactly that case - first
// accepted main view of the generation, play UINT32_MAX, sector -1,
// unsampled, affine VP tail and exact identity Device.mProject - the view
// keeps the disabled view.lighting{} and logs LEVELLIGHTBOOT <dev> main
// instead of LEVELLIGHT. No device number is hardcoded; if the actual
// Device.mProject is a valid perspective the regular path runs, and every
// other view must still validate.
//
// Rows of an accepted view, right after its LEVELHANDS (main) or LEVELSKIN
// (pip) row, in the frozen grammar of tools/renderer_research/level_lighting/
// inputs.py (decimal counters, lowercase hex digests and words):
//   LEVELLIGHT <dev> <pip|main> <point> <spot> <shadowed> <digest16>
// where point/spot/shadowed are the disjoint group counts (unshadowed Point,
// unshadowed Spot, all shadowed entries) summing to the receipt count, and
// the digest is level_lighting::digest over the validated stream. For SAMPLED
// views only, the full ordered receipt follows as
//   LEVELLIGHTDATA <dev> <pip|main> <wordOffset> <8hex> ...
// in contiguous 16-word chunks (only the last shorter), exactly the
// level_lighting::receipt words in order. No new sample file is written and
// no receipt is serialized for an unsampled view beyond the digest.
//
// The input mode alone never changes GPU shading; the gated graphics pass is
// a separate later milestone.
//
// N7 M2 sun shadow arm (-level_sun, exact argv switch, D): on top of an
// accepted -level_deferred request the exact case-sensitive -level_sun
// switch arms the R4 static shadow caster harvest for this run. A duplicate
// switch or a request without -level_deferred fails loudly with one
// LEVELLIGHT error row exactly like the input and deferred modes; without
// the switch every earlier mode stays byte identical. The harvest itself
// lives in level_shadow_bridge.h; this file only owns the arm.
//
// N7 M4 fx arm (-level_fx, exact argv switch, D): on top of an accepted
// -level_sun request the exact case-sensitive -level_fx switch arms the
// passive level wallmark harvest for this run. A duplicate switch or a
// request without -level_sun fails loudly with one LEVELLIGHT error row
// even when nothing else was requested, at its place in the established
// error precedence; without the switch every earlier mode stays byte
// identical. The harvest itself lives in level_wallmark_bridge.h; this file
// only owns the arm and exposes fx() for the later GPU-side pass.
//
// N7 M1 deferred arm (-level_deferred, exact argv switch): on top of an
// accepted -level_light_inputs request the exact case-sensitive -level_deferred
// switch arms deferred lighting for this run. It is native only: the request
// must carry the legal -level_live -level_live_no_import hands pairing, and
// the R4 opaque-control pairing, a missing -level_light_inputs, a duplicate
// switch or any other invalid pairing fails loudly with one LEVELLIGHT error
// token exactly like the input mode does - even when no -level_light_inputs
// was requested at all. No activation by substring, and no unarmed changes:
// without the switch every earlier mode, including -level_light_inputs alone,
// stays byte identical. When armed, prepare() sets view.deferred = true
// exclusively on a real validated lighting-enabled native view; the
// sanctioned boot case and every disabled stream keep false. The GPU backend
// (r5_native_live.h) only reads the flag; this producer owns it.
// Authors: Qwen3.8-Max (OpenAI, T3 Code); deferred arm by
// GLM 5.3 Flash (Z.ai, T3 Code); N7 M4 fx arm by GLM 5.3 Flash (Z.ai,
// T3 Code)

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <utility>
#include <vector>

#include <shellapi.h>
#include "level_recover_bridge.h"
#include "level_interactive.h"

#include "../../Include/level_lighting.h"
#include "../../Include/level_preview_lights.h"
#include "../../Include/level_live.h"
#include "../../Include/level_view.h"
#include "../../xrGame/ImmersionReplay.h"
#include "../../xr_3da/IGame_Persistent.h"
#include "level_hands_bridge.h"

namespace level_lighting_bridge
{

// Frozen active-stream light limit of level_lighting::validate. Checked
// before any candidate is built so a runaway package fails, not grows.
constexpr uint32_t kMaxLights = 1024u;
// Receipt words are logged in contiguous chunks of 16, only the last shorter.
constexpr size_t kChunkWords = 16u;

struct State
{
    bool parsed = false;
    bool enabled = false; // exact -level_light_inputs on a valid -level_hands mode
    bool deferred = false; // exact -level_deferred armed on the native input mode
    bool sun = false;      // exact -level_sun armed on the deferred mode (N7 M2 D)
    bool fx = false;       // exact -level_fx armed on the sun mode (N7 M4 D)
    bool failed = false;
    bool native = false;  // -level_live + -level_live_no_import
    bool control = false; // -level_live_control + -level_opaque_control
    bool viewOpen = false;      // ExportLights ran for this view, capture pending
    bool bootView = false;      // the pending accepted view logs LEVELLIGHTBOOT
    uint32_t viewDev = 0;
    bool viewPip = false;
    uint32_t viewGen = 0;              // skin generation captured for this view
    uint32_t firstMainGenDone = 0;     // generation whose first main view was accepted
};

inline State& state()
{
    static State s;
    return s;
}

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
    s.viewPip = false;
    s.viewGen = 0;
    Msg("LEVELLIGHT error %s", token ? token : "unknown");
}

// Exact case-sensitive switch parse on the main thread, once. The lighting
// request is only meaningful on the already accepted -level_hands path and in
// one of the two diagnostic modes, so anything else fails loudly instead of
// falling back to a narrower mode.
inline void initOnce()
{
    State& s = state();
    if (s.parsed)
        return;
    s.parsed = true;
    const level_recover::ParseGuard guard{s.failed};

    int argc = 0;
    LPWSTR* argv = r5_diag_gate::argv(&argc);
    if (!argv)
    {
        level_recover::latch().fatal();
        fail("command_line_parse_failed");
        return;
    }

    bool sawLight = false;
    bool sawDeferred = false;
    bool sawSun = false;
    bool sawFx = false;
    bool sawHands = false;
    bool sawLive = false;
    bool sawLiveControl = false;
    bool sawOpaque = false;
    bool sawNoImport = false;
    bool duplicate = false;
    bool duplicateDeferred = false;
    bool duplicateSun = false;
    bool duplicateFx = false;
    // Full scan: never stop at the first duplicate, the remaining tokens still
    // have to be seen so the whole request is judged at once.
    for (int i = 1; i < argc; ++i)
    {
        if (std::wcscmp(argv[i], L"-level_light_inputs") == 0)
        {
            if (sawLight)
                duplicate = true;
            sawLight = true;
        }
        else if (std::wcscmp(argv[i], L"-level_deferred") == 0)
        {
            if (sawDeferred)
                duplicateDeferred = true;
            sawDeferred = true;
        }
        else if (std::wcscmp(argv[i], L"-level_sun") == 0)
        {
            if (sawSun)
                duplicateSun = true;
            sawSun = true;
        }
        else if (std::wcscmp(argv[i], L"-level_fx") == 0)
        {
            if (sawFx)
                duplicateFx = true;
            sawFx = true;
        }
        else if (std::wcscmp(argv[i], L"-level_hands") == 0)
            sawHands = true;
        else if (std::wcscmp(argv[i], L"-level_live") == 0)
            sawLive = true;
        else if (std::wcscmp(argv[i], L"-level_live_control") == 0)
            sawLiveControl = true;
        else if (std::wcscmp(argv[i], L"-level_opaque_control") == 0)
            sawOpaque = true;
        else if (std::wcscmp(argv[i], L"-level_live_no_import") == 0)
            sawNoImport = true;
    }
    LocalFree(argv);

    if (!sawLight && !sawDeferred && !sawSun && !sawFx)
        return; // None requested: silent, every other mode is untouched.
    if (duplicate)
    {
        fail("duplicate_level_light_inputs_switch");
        return;
    }
    if (duplicateDeferred)
    {
        fail("duplicate_level_deferred_switch");
        return;
    }
    if (duplicateSun)
    {
        fail("duplicate_level_sun_switch");
        return;
    }
    if (duplicateFx)
    {
        fail("duplicate_level_fx_switch");
        return;
    }
    // The sun arm is meaningless without the deferred arm: reject loudly
    // instead of silently ignoring it, even though no older flag was
    // requested and the unarmed parse would otherwise stay silent.
    if (sawSun && !sawDeferred)
    {
        fail("level_sun_requires_level_deferred");
        return;
    }
    // The fx arm is meaningless without the sun arm: reject loudly instead
    // of silently ignoring it, even when requested completely alone.
    if (sawFx && !sawSun)
    {
        fail("level_fx_requires_level_sun");
        return;
    }
    // The deferred arm is meaningless without the input mode: reject loudly
    // instead of silently ignoring it, even though no older flag was
    // requested and the unarmed parse would otherwise stay silent.
    if (sawDeferred && !sawLight)
    {
        fail("level_deferred_requires_level_light_inputs");
        return;
    }
    if (!sawHands)
    {
        fail("level_light_requires_level_hands");
        return;
    }
    if (sawLive && sawLiveControl)
    {
        fail("level_light_mode_conflict");
        return;
    }
    // The native pairing is the no-import one; the opaque-control pairing is
    // R4 only. Mixing them is a conflicting request, never a silent choice.
    if (sawLive && sawOpaque)
    {
        fail("level_light_native_rejects_opaque_control");
        return;
    }
    s.native = sawLive;
    s.control = !sawLive && sawLiveControl && sawOpaque;
    if (s.native && !sawNoImport)
    {
        fail("level_light_native_requires_no_import");
        return;
    }
    if (!sawLive && sawNoImport)
    {
        fail("level_light_control_rejects_no_import");
        return;
    }
    if (!s.native && sawLiveControl && !sawOpaque)
    {
        fail("level_light_requires_opaque_control");
        return;
    }
    if (!s.native && !sawLiveControl)
    {
        fail("level_light_requires_mode");
        return;
    }
    // Deferred lighting is native only: the R4 opaque-control pairing can
    // never carry it, and an import pairing was already rejected above. Any
    // remaining non-native request shape fails here instead of arming.
    if (sawDeferred && !s.native)
    {
        fail("level_deferred_requires_native");
        return;
    }
    // The hands producer owns the frozen pairing checks down to the live
    // chain; a malformed hands combination is already a loud failure there,
    // and the lighting stream can never be prepared on top of it.
    if (!level_hands_bridge::enabled())
    {
        fail("level_light_requires_valid_hands");
        return;
    }

    s.deferred = sawDeferred;
    s.sun = sawSun;
    s.fx = sawFx;
    s.enabled = true;
}

// Armed for the whole run: the switch was accepted, independent of a later
// failure.
inline bool enabled()
{
    if (!state().parsed)
        initOnce();
    return state().enabled;
}

inline bool active()
{
    if (!state().parsed)
        initOnce();
    const State& s = state();
    return s.enabled && !s.failed;
}

inline bool failed()
{
    return state().failed;
}

// N7 M2 sun arm (D): accepted only on top of the deferred arm. Silent when
// absent, loud on duplicate or without -level_deferred (see initOnce).
inline bool sun()
{
    if (!state().parsed)
        initOnce();
    return state().sun;
}

// N7 M4 fx arm (D): accepted only on top of the sun arm. Silent when absent,
// loud on duplicate or without -level_sun (see initOnce). The wallmark
// producer reads this to arm its passive mapWmark harvest; the later
// GPU-side pass reads the same flag.
inline bool fx()
{
    if (!state().parsed)
        initOnce();
    return state().fx;
}

// True when this playback frame must carry the harvested shadow stream:
// the sun arm is accepted, lighting is active and deferred, and the play id
// is real. Mirrors the live adapter's shadowGate minus the sunActive word,
// which only the lighting prepare can fill.
inline bool isIdentityProjection(const Fmatrix& m);

// A replay's frames before the route starts have no play index, but they show the
// world: arm them like any other, or they present an unshadowed scene without
// emissive, particles and the other harvests. Precache and the identity camera
// stay unarmed, the same rule as renderFrameIndex() in interactive play.
inline bool sunArmed(uint32_t play)
{
    if (!state().parsed)
        initOnce();
    const State& s = state();
    return s.sun && s.enabled && !s.failed && s.deferred &&
        (play != level_live::kUnavailablePlay ||
            (!Device.dwPrecacheFrame && !isIdentityProjection(Device.mProject)));
}

// True from beginLightView until prepare, cancel, failure or unload: this
// view must be prepared or its commit fails.
inline bool requested()
{
    return state().viewOpen;
}

// Pinned separate sun, called from CalculateInternal ahead of its early
// returns: both diagnostic modes skip the regular Lights.UpdateSun() there,
// so an armed view updates the adapted sun exactly once per view. liveStatic
// and opaqueControl are the mode gates the caller already computes; a full
// R4 view (neither flag) never enters, keeping the original call untouched.
// A missing environment descriptor only skips the update: a committable view
// fails loudly on its capture instead, and a first-frame-after-reset view
// never commits at all.
inline void updateSun(CRender& renderer, bool liveStatic, bool opaqueControl)
{
    if (!state().parsed)
        initOnce();
    const State& s = state();
    if (!s.enabled || s.failed)
        return;
    const bool modeOk = (s.native && liveStatic) || (s.control && opaqueControl);
    if (!modeOk)
        return;
    if (!g_pGamePersistent)
        return;
    if (!g_pGamePersistent->Environment().CurrentEnv)
        return;
    renderer.Lights.UpdateSun();
}

// Opens one view at its render site (after r_main.wait_dynamic(), before the
// static graph). Returns true only when the caller - a CRender member, since
// ExportLights is protected - must run the real ExportLights() now. The
// reference replay must be active at render time, exactly like the hands
// producer's own draw-site check.
inline bool beginLightView(uint32_t dev, bool pip, bool nativeSite)
{
    if (!state().parsed)
        initOnce();
    State& s = state();
    if (!s.enabled || s.failed)
        return false;
    if (nativeSite != s.native)
    {
        fail("light_mode_mismatch");
        return false;
    }
    if (s.viewOpen)
    {
        fail("duplicate_light_view");
        return false;
    }
    if (!ImmersionReplay::ReferenceActive() && !level_interactive::enabled())
    {
        fail("reference_inactive");
        return false;
    }
    s.viewOpen = true;
    s.viewDev = dev;
    s.viewPip = pip;
    s.bootView = false;
    s.viewGen = 0;
    return true;
}

// Close the current view without publishing anything; a producer failure
// already cleared the open state, see fail().
inline void cancel()
{
    State& s = state();
    s.viewOpen = false;
    s.bootView = false;
    s.viewDev = 0;
    s.viewPip = false;
    s.viewGen = 0;
}

// Level replacement: the stream shares the skin generation (level_skin_bridge
// owns the one monotonic counter), so there is no second generation here.
// Only the open view state and the first-main boot bookkeeping are dropped.
// M4 1c: forget a recoverable failure (the live bridge decides when).
inline void recover()
{
    State& s = state();
    s.failed = false;
    cancel();
}

inline void onLevelLoad()
{
    if (!enabled())
        return;
    State& s = state();
    if (s.viewOpen)
    {
        fail("light_view_not_closed");
        return;
    }
    cancel();
    s.firstMainGenDone = 0;
}

inline void onLevelUnload()
{
    State& s = state();
    cancel();
    s.firstMainGenDone = 0;
}

// Exact identity test of the boot case's Device.mProject. Value comparison on
// the sixteen named members: no layout assumption, no tolerance.
inline bool isIdentityProjection(const Fmatrix& m)
{
    return m._11 == 1.0f && m._12 == 0.0f && m._13 == 0.0f && m._14 == 0.0f &&
        m._21 == 0.0f && m._22 == 1.0f && m._23 == 0.0f && m._24 == 0.0f &&
        m._31 == 0.0f && m._32 == 0.0f && m._33 == 1.0f && m._34 == 0.0f &&
        m._41 == 0.0f && m._42 == 0.0f && m._43 == 0.0f && m._44 == 1.0f;
}

// Only the renderer needs a view identifier. Precache and the initial
// identity camera keep the existing loading path, with no sun or FX packets.
inline int renderFrameIndex()
{
    if (!level_interactive::enabled())
        return ImmersionReplay::PlayFrameIndex();
    if (Device.dwPrecacheFrame || isIdentityProjection(Device.mProject))
        return -1;
    return static_cast<int>(Device.dwFrame & 0x7fffffffu);
}

// Pure-rotation VP tail of the boot case, matching the verifier's numeric
// check of the LEVELIVE viewProjection words [3,7,11,15].
inline bool affineVpTail(const float vp[16])
{
    return vp[3] == 0.0f && vp[7] == 0.0f && vp[11] == 0.0f && vp[15] == 1.0f;
}

// Interactive shadow budget by GPT-6.3 Astra (Codex). Use exactly the
// same boundary for local map allocation and the lighting packet.
inline level_preview_lights::Budget lightBudget()
{
    return level_preview_lights::viewBudget(level_interactive::enabled(), HW.nativeOnly, level_local::kMaxBatches);
}

// chosen is the boundary viewLights() reported.
inline bool shadowPrefix(const light_Package& sorted, size_t& keep, size_t chosen)
{
    if (!level_preview_lights::shadowPrefix(sorted.v_shadowed, level_interactive::enabled(),
            level_local::kMaxVolumes, IRender_Light::OMNIPART, IRender_Light::SPOT, keep, lightBudget().batches))
        return false;
    keep = std::min(keep, chosen);
    return true;
}

// The light lists both producers work from: the sorted package copy, in
// native-only interactive play without the lights that cannot reach a visible pixel (view
// frustum, then HOM) and with the most relevant shadow candidates first.
inline light_Package viewLights(CRender& renderer, size_t& chosen, const char* logView = nullptr, uint32_t dev = 0)
{
    chosen = static_cast<size_t>(-1);
    light_Package sorted = renderer.Lights.package;
    sorted.sort();
    if (!lightBudget().relevance)
        return sorted;

    CFrustum frustum;
    frustum.CreateFromMatrix(Device.mFullTransform, FRUSTUM_P_ALL);
    pipdlssg::PipFrustumPlane planes[FRUSTUM_MAXPLANES];
    const int planeCount = std::min<int>(static_cast<int>(frustum.p_count), FRUSTUM_MAXPLANES);
    for (int i = 0; i < planeCount; ++i)
        planes[i] = {frustum.planes[i].n.x, frustum.planes[i].n.y, frustum.planes[i].n.z, frustum.planes[i].d};
    const float camera[3] = {Device.vCameraPosition.x, Device.vCameraPosition.y, Device.vCameraPosition.z};

    const auto unseen = [&](const light* L) {
        if (L == nullptr)
            return false; // the producers report it
        if (level_preview_lights::cameraInRange(*L, camera))
            return false;
        if (!level_preview_lights::touchesView(*L, IRender_Light::POINT, camera, planes, planeCount))
            return true;
        // HOM answers TRUE for the PiP view and for anything it cannot test.
        float low[3], high[3];
        level_preview_lights::occlusionBox(level_preview_lights::lightBounds(*L, IRender_Light::POINT), low, high);
        sPoly box;
        for (int i = 0; i < 8; ++i)
            box.push_back(Fvector{(i & 1) ? high[0] : low[0], (i & 2) ? high[1] : low[1], (i & 4) ? high[2] : low[2]});
        return !renderer.HOM.visible(box);
    };

    const size_t requested = sorted.v_shadowed.size();
    const size_t unshadowed = sorted.v_point.size() + sorted.v_spot.size();
    std::erase_if(sorted.v_shadowed, unseen);
    std::erase_if(sorted.v_point, unseen);
    std::erase_if(sorted.v_spot, unseen);
    chosen = level_preview_lights::orderByRelevance(sorted.v_shadowed, level_local::kMaxVolumes,
        IRender_Light::OMNIPART, camera, level_local::kMaxBatches);

    if (logView != nullptr)
    {
        static uint32_t last[4] = {};
        const uint32_t now[4] = {static_cast<uint32_t>(requested), static_cast<uint32_t>(sorted.v_shadowed.size()),
            static_cast<uint32_t>(unshadowed),
            static_cast<uint32_t>(sorted.v_point.size() + sorted.v_spot.size())};
        if (std::memcmp(now, last, sizeof(now)) != 0)
        {
            std::memcpy(last, now, sizeof(now));
            if (r5_diag_gate::frameLog())
                Msg("N8LIGHTCULL %u %s shadowed=%u seen=%u unshadowed=%u seen=%u", dev, logView, now[0], now[1], now[2],
                now[3]);
        }
    }
    return sorted;
}

// Captures this view's lighting input into view.lighting, before any
// dispatch. Fails closed: any missing precondition, unexpected package
// content or invalid stream reports one LEVELLIGHT error token and returns
// false, failing the commit. The single sanctioned boot case returns true
// with the disabled stream and the LEVELLIGHTBOOT disposition.
inline bool prepare(
    CRender& renderer,
    level_view::View& view,
    uint32_t dev,
    bool pip,
    uint32_t play,
    int64_t sector,
    bool sampled)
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
    if (dev != s.viewDev || pip != s.viewPip)
    {
        s.viewOpen = false;
        fail("light_view_mismatch");
        return false;
    }
    s.viewOpen = false;
    s.bootView = false;
    s.viewGen = 0;
    if (!ImmersionReplay::ReferenceActive() && !level_interactive::enabled())
    {
        fail("reference_inactive");
        return false;
    }
    // The lighting stream shares the skin level generation and is defined on
    // top of the same view's active skin stream; the two can never be mixed.
    if (!view.skin.active || view.skin.generation == 0)
    {
        fail("light_requires_skin");
        return false;
    }
    const uint32_t generation = view.skin.generation;

    // Boot exception (see the header): the first accepted main view of the
    // generation, still in the loading state - play unavailable, sector
    // unknown, unsampled, pure-rotation VP and an exact identity projection -
    // keeps the disabled stream and logs LEVELLIGHTBOOT. Never hardcoded to a
    // device number; a valid perspective projection takes the regular path.
    if (!pip && s.firstMainGenDone != generation &&
        play == level_live::kUnavailablePlay &&
        sector == level_live::kUnknownSector &&
        !sampled &&
        affineVpTail(view.viewProjection) &&
        isIdentityProjection(Device.mProject))
    {
        view.lighting = level_lighting::Stream{};
        // N7 M1 deferred: the sanctioned boot view keeps the disabled stream
        // and never arms deferred lighting, whatever the run requested.
        view.deferred = false;
        s.viewGen = generation;
        s.bootView = true;
        return true;
    }

    level_lighting::Stream stream{};
    stream.active = true;
    stream.generation = generation;

    // Actual view matrices: bit copies of the row-vector matrices of THIS
    // view; the pip pass restores the main matrices only after its commit.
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
    const float minamb = ps_pnv_mode == 1 ? 0.005f : 0.001f;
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
    float sunSpec = u_diffuse2s(sunClr.x, sunClr.y, sunClr.z);
    if (HW.nativeOnly && !(sunSpec > EPS)) {
        static bool floored = false;
        if (!floored)
            Msg("R5OMIT %u limit name=zero_gloss_sun_kept value=%g", Device.dwFrame, sunSpec);
        floored = true;
        sunSpec = level_gloss::nativeSunSpec(sunSpec, EPS);
    }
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
    // sort the full R4 light tail runs, captured BEFORE any GPU occlusion.
    size_t chosen = 0;
    const light_Package sorted = viewLights(renderer, chosen);
    const size_t total = sorted.v_shadowed.size() + sorted.v_point.size() + sorted.v_spot.size();
    if (total > kMaxLights)
    {
        fail("light_count_limit");
        return false;
    }
    size_t keep = 0;
    if (!shadowPrefix(sorted, keep, chosen))
    {
        fail("invalid_shadow_group");
        return false;
    }
    stream.lights.reserve(total);

    // One candidate per package entry, exact R4 source formulae (accum_point
    // for Point, accum_spot for Spot/OmniFace). Fails closed on a null entry
    // or a type that cannot appear in its vector.
    bool ok = true;
    auto appendLight = [&](light* L, level_lighting::Kind kind, uint32_t shadow, bool fromCube = false) {
        if (!ok)
            return;
        if (!L)
        {
            fail("null_light");
            ok = false;
            return;
        }
        const uint32_t expected = !fromCube && kind == level_lighting::Kind::Point
            ? static_cast<uint32_t>(IRender_Light::POINT)
            : fromCube || kind == level_lighting::Kind::OmniFace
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
    for (size_t index = 0; index < keep; ++index)
    {
        light* L = sorted.v_shadowed[index];
        // Refused by the local harvest of this view: both producers leave it out.
        if (L && std::ranges::find(level_recover::droppedLights(), static_cast<const void*>(L)) != level_recover::droppedLights().end())
            continue;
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
    // Refused lights leave fewer shadow rows than keep.
    const size_t shadowRows = stream.lights.size();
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
    if (ok && !level_preview_lights::appendOverflow(sorted.v_shadowed, keep,
            IRender_Light::OMNIPART, stream, appendLight, shadowRows))
    {
        fail("invalid_direct_light_tail");
        return false;
    }
    if (!ok)
        return false;

    std::string lightError;
    if (!level_lighting::validate(stream, lightError))
    {
        fail(lightError.empty() ? "light_stream_validate_failed" : lightError.c_str());
        return false;
    }

    level_recover::droppedLights().clear();
    view.lighting = std::move(stream);
    // N7 M1 deferred: only a real validated lighting-enabled view of the
    // armed native run carries the flag; the parse already rejected the
    // control pairing, so a control capture keeps false here.
    view.deferred = s.deferred;
    s.viewGen = generation;
    return true;
}

// LEVELLIGHT <dev> <pip|main> <point> <spot> <shadowed> <digest16>: the
// disjoint frozen group counts (shadow iff shadowed, Point and Spot among the
// unshadowed) and the digest of the validated stream, lowercase hex.
inline std::string formatLine(uint32_t dev, bool pip, const level_lighting::Stream& stream)
{
    uint32_t point = 0;
    uint32_t spot = 0;
    uint32_t shadowed = 0;
    for (const level_lighting::Light& l : stream.lights)
    {
        if (l.shadow != 0u)
            ++shadowed;
        else if (l.kind == level_lighting::Kind::Point)
            ++point;
        else
            ++spot;
    }
    std::string line = "LEVELLIGHT ";
    level_live::appendU32(line, dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    line.push_back(' ');
    level_live::appendU32(line, point);
    line.push_back(' ');
    level_live::appendU32(line, spot);
    line.push_back(' ');
    level_live::appendU32(line, shadowed);
    line.push_back(' ');
    level_live::appendDigest(line, level_lighting::digest(stream));
    return line;
}

// The ordered receipt of a SAMPLED view only, in contiguous 16-word chunks
// (only the last shorter), exactly the level_lighting::receipt words:
// LEVELLIGHTDATA <dev> <pip|main> <wordOffset> <8hex> ... No sample file.
inline void logReceipt(uint32_t dev, bool pip, const level_lighting::Stream& stream)
{
    const std::vector<uint32_t> words = level_lighting::receipt(stream);
    char hex[9];
    for (size_t offset = 0; offset < words.size(); offset += kChunkWords)
    {
        std::string line = "LEVELLIGHTDATA ";
        level_live::appendU32(line, dev);
        line.push_back(' ');
        line += pip ? "pip" : "main";
        line.push_back(' ');
        level_live::appendU32(line, static_cast<uint32_t>(offset));
        const size_t end = std::min(offset + kChunkWords, words.size());
        for (size_t i = offset; i < end; ++i)
        {
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(words[i]));
            line.push_back(' ');
            line += hex;
        }
        Msg("%s", line.c_str());
    }
}

// One summary row per accepted view, directly after that view's LEVELHANDS
// (main) or LEVELSKIN (pip) row; the boot case logs LEVELLIGHTBOOT instead.
// Sampled views then emit their receipt chunks. The first-main bookkeeping
// advances here, only after the view was really accepted.
inline void logAccepted(uint32_t dev, bool pip, const level_lighting::Stream& stream, bool sampled)
{
    State& s = state();
    if (s.failed)
        return;
    if (!pip && s.viewGen != 0)
        s.firstMainGenDone = s.viewGen;
    const bool boot = s.bootView;
    s.bootView = false;
    s.viewGen = 0;
    if (boot)
    {
        std::string line = "LEVELLIGHTBOOT ";
        level_live::appendU32(line, dev);
        line += " main";
        Msg("%s", line.c_str());
        return;
    }
    if (r5_diag_gate::frameLog())
        Msg("%s", formatLine(dev, pip, stream).c_str());
    if (sampled)
        logReceipt(dev, pip, stream);
}

} // namespace level_lighting_bridge
