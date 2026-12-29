#pragma once
#include "../../Include/r5_diag_gate.h"
#include "level_recover_bridge.h"
#include "../xrRenderDX10/r5_native_sampler.h"
#include "../xrRender/r5_options.h"
#include <psapi.h>
// N3 live producer. Included from R4 translation units after stdafx.h / r4.h.
// Collects the already-sorted immediate G-buffer static list and publishes one
// level_view::View per main or PiP world view. M2 also records the pass-0
// progressive slide windows (all shaders) and emits one LEVELLOD line for
// every accepted view, sampled or not.
// N4 M2 surface mode: with the exact -level_surface switch together with M1
// -level_materials and a valid N3 live or R4 live_control mode, the selected
// list extends to type 0 all materials and interleaves the type 2 actual
// nonempty windows exactly per the existing traversal. The mode is
// level_surface::instance().ready; a valid surface request without a ready
// surface catalog fails the view loudly once (LEVELIVE error) instead of
// silently falling back to the N3 scope. The six-word LEVELLOD digest,
// including zero-triangle windows, is unchanged.
// N4 M3 foliage: with the exact -level_foliage switch on top of a valid
// -level_surface pairing and a foliage-flagged surface catalog, the pass-0
// static harvest extends to the actual per-shader tree batches: one dense
// draw plus one level_view::TreeBatch per nonempty tree draw, harvested right
// after the normal items of the same shader and before the native-live clear.
// Selected ST/PM windows come from FTreeVisual::treeSelection cross-checked
// against the level catalog; instance payloads are the first 16 FloraVertData
// floats in batch order, no padding. Zero-triangle window decisions are
// counted per view and skipped, so no draw and no batch is appended. Every
// committed view gains one LEVELTREE line after LEVELLOD (even when empty);
// the view is validated with level_foliage::validate just before dispatch.
// N4 M4 atmosphere: with the exact -level_atmosphere switch on top of the
// -level_foliage pairing (and therefore -level_surface, -level_materials and
// an existing native live or R4 live_control mode), every committed view is
// filled from the actual live environment descriptor
// (*g_pGamePersistent->Environment().CurrentEnv: sky_color fog_near
// fog_color fog_far sun_color sun_dir ambient), validated with
// level_atmosphere::validate and marked lit. A null descriptor or an invalid
// sample fails the view closed (LEVELIVE error, no submission, never a
// fabricated default and never a clamped value); the LEVELSKY row of an
// accepted view confirms the real environment ranges on the first game run.
// Each accepted view logs one LEVELSKY row right after its LEVELTREE row.
// LEVELIVE, LEVELLOD and LEVELTREE formats, all actual R4 submissions and the
// unlit view bytes are unchanged.
// N6 M1 rigid objects: the exact -level_rigid switch (level_rigid_bridge.h)
// extends this producer with the pass-0 dynamic list of the same view and
// emits the LEVELRIGID/LEVELRIGIDKEY rows after the view's LEVELSKY row. The
// sampled-view directory stays owned here, so the rigid adapter writes its
// file into the same per-play directory and never re-derives it. Without the
// switch nothing in this file changes.
// N6 M2 skin objects: the exact -level_skin switch on top of that rigid
// pairing (level_skin_bridge.h) adds the skinned stream of the same view:
// every non-RM_SINGLE skeleton of the same pass-0 list is packed from its CPU
// replicas with the real current palette, the prepared stream joins
// level_view::View::skin before dispatch and each accepted view logs its
// LEVELSKIN row right after LEVELRIGIDKEY. Without the switch nothing in this
// file changes.
// N6 M3 first-person hands: the exact -level_hands switch on top of a valid
// -level_skin path (level_hands_bridge.h) adds the main HUD hand stream of the
// same view, harvested from the real mapHUD after the dynamic traversal and
// before this commit. The prepared stream joins level_view::View::hands with
// handsProjection, the view is validated with level_hands::validate before
// dispatch and each accepted main view logs its LEVELHANDS row right after
// LEVELSKIN. Without the switch nothing in this file changes.
// N7 M1 lighting inputs: the exact -level_light_inputs switch on top of a
// valid -level_hands combination (level_lighting_bridge.h) captures the CPU
// lighting candidates of the same view - the real sorted light_Package copy
// taken before GPU occlusion, the pinned adapted sun, the actual view
// matrices and the live phase_combine weather - into level_view::View::lighting
// with the skin generation, validated with level_lighting::validate before
// dispatch. Each accepted view logs its LEVELLIGHT row right after LEVELHANDS
// (main) or LEVELSKIN (pip); sampled views also log the ordered receipt as
// LEVELLIGHTDATA chunks, and the single sanctioned loading boot view logs
// LEVELLIGHTBOOT instead. Without the switch nothing in this file changes.
// N7 M1 deferred static material: with the exact -level_deferred arm live
// (level_lighting_bridge::active() && state().deferred), every group's pass-0
// static harvest is bracketed by the dense draw count and each NEW accepted
// draw - normal items, progressive windows and tree batches alike - takes
// one L_material word from the group's own SPass: the portable
// level_view::selectStaticMaterial rule over the pass's real PS cName and
// exactly one stage-0 sbase texture. A missing or ambiguous resource, an
// unsupported shader family or a nonfinite word outside [0, 4/3] fails the
// view closed. The scratch resets at view start, on every failed commit and
// at level unload, and joins level_view::View::staticMaterial only on a real
// deferred view once the lighting prepare is known (the sanctioned boot view
// keeps deferred=false and discards it), sized exactly like the draws;
// sampled deferred views log ordered LEVELGBMAT chunks after their lighting
// rows. Without the arm nothing in this file changes.
// N7 M1 deferred gloss: the same arm and the same accepted groups carry one
// level_gloss::Binding per draw (from level_gloss_loader::bind over the
// group's own SPass), joined to the view alongside staticMaterial and logged
// as sampled-only LEVELGBGLOSS rows after LEVELGBMAT, followed by one
// sampled-only LEVELGBLEAF row per Foliage draw in ascending draw order,
// one sampled-only LEVELGBDETAIL row per draw with a detail image in
// ascending draw order and one sampled-only LEVELGBPOM row per non-None
// parallax draw in ascending draw order. Without the arm nothing in this
// file changes.
// Authors: Grok 4.7 (Cursor); surface additions by GLM 5.3 Flash (Z.ai);
// foliage additions by GLM 5.3 Flash (Z.ai); atmosphere additions by
// Qwen4 35B-A3B UD-Q6_K_XL (Modal, T3 Code); rigid-producer hooks by
// DeepSeek V4.1 Flash (deepseek); skin-producer hooks by
// DeepSeek V4.1 Flash 1017 (deepseek); hands-producer hooks by
// DeepSeek V4.1 Flash 1017 (deepseek); lighting-producer hooks by
// Qwen3.8-Max (OpenAI, T3 Code); deferred static-material producer by
// GLM 5.3 Flash (Z.ai, T3 Code); gloss rows by Muse Spark (Meta, T3 Code);
// detail rows by Muse Spark (Meta MSL, T3 Code);
// parallax rows by Muse Spark (Meta MSL, T3 Code);
// direct-BRDF rows by Muse Spark (Meta, T3 Code)
// N7 M2 sun dynamic models (D): the same SunInput harvest carries one model
// draw per pass-0 matrix item of every cascade; the live bridge only drops
// the shadow mesh cache on failure, load and unload. Without the sun arm
// nothing in this file changes.
// sun-model cache drops by Muse Spark (Meta, T3 Code)
// N7 M1 weather (D): with the deferred arm live, commit fills View::weather
// after the lighting prepare (dxEnvironmentRender CPU packet, generation
// from lighting, validated fail-closed) and logs sampled-only LEVELWEATHER /
// LEVELWEATHERWVP rows after LEVELGBPOM plus one sampled-only LEVELENV row
// after the last WVP; the G image cache resets on load/unload/failure.
// Without the arm nothing in this file changes.
// weather rows by Muse Spark (Meta, T3 Code)
// N7 M1 deferred direct light (D): with the same deferred arm live, commit
// fills View::direct after the weather packet - response.xy from the live
// ps_ssfx_lightsetup_1.xy, response.zw from the live ps_ssfx_florafixes_2.xy
// and sun.xyz from the UNSCALED CurrentEnv->sun_color exactly like the
// L_sun_color recorder binding (sun.w = 0, never the adapted light color) -
// validated fail-closed with level_lighting::validateDirect. Each accepted
// deferred view logs one sampled-only LEVELBRDF row after its LEVELENV row.
// Without the arm nothing in this file changes.
// direct rows by Muse Spark (Meta, T3 Code)
// N7 M1 deferred animated models (D): with the same deferred arm live, the
// accepted rigid/skin draws of the pass-0 dynamic harvest plus the accepted
// main-hand draws each grow one level_model_surface::Binding from their own
// SPass (exact PS classification, pixel-stage image resolves, hemi weights,
// replica-identity geometry), joined to View::modelSurface after the lighting
// prepare with an exact rigid/skin/hands size match and logged as
// sampled-only LEVELMODEL rows after LEVELBRDF plus one LEVELMODELGEOM row
// per new geometry. Without the arm nothing in this file changes.
// model rows by Muse Spark (Meta, T3 Code)
// N7 M1 animated alpha (D): the same sampled deferred views also log one
// LEVELMODELCUT row per Mode::Aref binding right after their LEVELMODEL
// rows - dense in the original rigid then skin order, the ordinal is the
// binding's own stream ordinal and the threshold is the live
// ps_r_alphatest_threshold word harvested with the binding. LEVELMODEL
// rows and every existing marker stay byte-identical.
// alpha-cut rows by GLM 5.3 Flash (Z.ai, T3 Code)
// N7 M1 animated PN (D): the same sampled deferred views also log one
// LEVELMODELPN row per PN (BumpPN/DetailPN/HudPN) binding right after their
// LEVELMODELCUT rows - dense in the original rigid then skin then hands
// order, the ordinal is the stream ordinal of the binding and the words are
// the harvest lod, the level_model_surface::tessFactor(tessLod) factor and
// the 16 row-major projection words captured with the binding (world
// Device.mProject, hands Device.mProject_hud, never a combined VP).
// LEVELMODEL and LEVELMODELCUT rows stay byte-identical.
// PN rows by GLM 5.3 Flash (Z.ai, T3 Code)
// N7 M4 level receiver (C): the same SunInput harvest also carries the
// level_receiver::Stream of the adapted sun - volume[c] is
// X.D[c].combine * Device.mInvView and shadow[c] the final accum_direct_cascade
// m_shadow - filled by the same consume at the pinned stock settings. Commit
// re-checks active, generation and level_receiver::validate before the stream
// joins level_view::View::receiver next to View::shadows, and sampled views log
// one LEVELRECV row per cascade and matrix after their LEVELSUNWIND row. Without
// the sun arm nothing in this file changes.
// receiver rows by DeepSeek V4.1 Flash (opencode, T3 Code)
// N7 M4 fx wallmarks (D): with the exact -level_fx arm live (accepted only on
// top of -level_sun), r4_R_render.cpp passively harvests this playback view's
// immediate mapWmark in its real front-to-back order after the sun consume,
// strictly read-only (never cleared, never rendered there), into the
// caller-local SunInput. Commit joins it as level_view::View::wallmarks only
// next to an active shadow stream of the same generation, after re-validating
// the whole stream with level_wallmark::validate; any absence or invalid
// stream fails closed. Sampled views then log one LEVELWMARK row and one
// LEVELWMARKDRAW row per draw after their LEVELRECV rows. Without the fx arm
// nothing in this file changes.
// fx wallmark rows by GLM 5.3 Flash (Z.ai, T3 Code)
// N7 M4 fx priority-one static forward (D): with the same exact -level_fx arm
// live, r4_R_render.cpp passively harvests the real priority-one normal static
// pass input after the particle harvest into the caller-local SunInput: raw
// CurrentEnv ambient/hemi_color/sun_dir XYZ, the live height-fog flag and one
// level_forward::Draw per pass-ordered static item. Commit joins it as
// level_view::View::forward only when it is active exactly iff wallmarks are
// active with the same generation, re-validating the whole stream with
// level_forward::validateMaterials(..., false); any mismatch fails closed. Sampled views log one
// LEVELFORWARD row and one LEVELFORWARDDRAW row per draw after all LEVELPART
// rows. Without the fx arm nothing in this file changes.
// Forward rows by DeepSeek V4.1 Flash (OpenCode Go)
// Water rows by Claude Haiku 5.5

#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <shellapi.h>
#include "level_flare_bridge.h"
#include "level_storm_bridge.h"

#include "../../Include/level_atmosphere.h"
#include "../../Include/level_emissive.h" // N7 M4 D fx emissive stream
#include "../../Include/level_transparent.h" // N7 M4 D fx transparent stream
#include "../../Include/level_meadow.h" // N7 M4 D fx meadow stream
#include "../../Include/level_local.h" // N7 M4 D fx local-light stream
#include "../../Include/level_hands.h"
#include "../../Include/level_live.h"
#include "../xrRenderDX10/level_live_mode.h" // N8 M1 legacy N7 regression token
#include "../../Include/level_receiver.h" // N7 M4 C level receiver stream
#include "../../Include/level_wallmark.h" // N7 M4 D fx wallmark stream
#include "../../Include/level_particles.h" // N7 M4 A particle stream
#include "../../Include/level_forward.h" // N7 M4 fx forward static stream
#include "../../Include/level_equipment.h" // N7 M4 B primary HUD equipment stream + validator
#include "../../Include/level_surface.h"
#include "../../xr_3da/IGame_Level.h"
#include "../../Include/level_peaks.h"
#include "../../Include/level_flare.h"
#include "../../Include/level_setting_rows.h"
#include "../../Include/level_pip_cutout.h"
#include "../../Include/level_static_aref.h"
#include "../../Include/level_foliage.h"
#include "../../xrGame/ImmersionReplay.h"
#include "../../xr_3da/IGame_Persistent.h"
#include "../xrRenderDX10/r5_level_upload.h"
#include "../xrRenderDX10/r5_level_draw.h"
#include "../xrRenderDX10/r5_texture_upload.h"
#include "r4_level_diagnostic.h"
#include "level_rigid_bridge.h"
#include "level_skin_bridge.h"
#include "level_hands_bridge.h"
#include "level_lighting_bridge.h"
#include "../../Include/level_gloss.h"
#include "level_gloss_loader.h"
#include "level_weather_images.h"
#include "level_model_bridge.h"
#include "level_preview_bridge.h"
#include "level_reflection_images.h" // N7 M4 D transparent reflection cube cache
#include "level_shadow_model_bridge.h" // N7 M2 D shadow mesh cache drops
#include "level_equipment_bridge.h" // N7 M4 B primary HUD equipment producer
#include "../xrRender/dxEnvironmentRender.h"
#include "../xrRender/PipEyecup.h" // Rest-of-M1: lens disc producer
#include "../xrRender/xrRender_console.h"
#include "level_grass_bridge.h" // N7 M4 D sibling grass producer
#include "level_reticle_bridge.h" // Live per-view 3DSS reticle export for DX12 composition

extern ENGINE_API bool g_r5_native;
extern ENGINE_API int g_current_renderer;

// N7 M4 transparent (D): the shared normal-table identity cache, defined
// here so fail/load/unload drop it next to the reflection cube cache in
// every translation unit. Keyed by the owned mesh shared_ptr, so a freed
// block can never collide with a later unrelated allocation. The pin is a
// type-erased replica-block retainer owned by the harvest header: no
// CSkeletonX leakage here.
namespace level_transparent_bridge {
struct NormalKey
{
    std::shared_ptr<const level_shadow_model::Mesh> mesh;
};
struct NormalKeyHash
{
    size_t operator()(const NormalKey& key) const noexcept
    {
        return std::hash<const void*>{}(static_cast<const void*>(key.mesh.get()));
    }
};
struct NormalKeyEq
{
    bool operator()(const NormalKey& a, const NormalKey& b) const noexcept
    {
        return a.mesh.get() == b.mesh.get();
    }
};
struct NormalEntry
{
    std::shared_ptr<const level_transparent::Normals> normals;
    std::shared_ptr<const void> pin;
};
struct NormalState
{
    std::unordered_map<NormalKey, NormalEntry, NormalKeyHash, NormalKeyEq> normals;
    uint64_t bytes = 0;
};
inline NormalState& normalState()
{
    static NormalState s;
    return s;
}
inline void clearCaches()
{
    normalState() = NormalState{};
}
}

namespace level_live_bridge {

// Shared with the R4 combine diagnostic so both producers report the same inputs.
level_post_dof::Inputs capturePostDof(const CRenderTarget* target, bool pip, int pnvMode);
void logPostDof(const level_post_dof::Inputs& inputs, bool native, bool pip,
    std::uint32_t frame, int play, bool sampled);

struct Binding {
    uint32_t visual = 0;
    uint32_t generation = 0;
    uint32_t type = 0;
    uint32_t shaderId = 0;
    level_geometry::GeometryRef normal{};
    level_geometry::GeometryRef alternate{};
};

struct State {
    bool parsed = false;
    bool enabled = false;
    bool native = false;
    bool gradePresent = false;
    bool failed = false;
    bool collecting = false;
    bool open = false;
    bool rootCreated = false;
    uint32_t generation = 0;
    uint32_t frames[level_live::kMaxSampleFrames]{};
    uint32_t frameCount = 0;
    uint32_t createdPlays[level_live::kMaxSampleFrames]{};
    uint32_t createdCount = 0;
    std::wstring root;
    std::vector<level_view::Draw> draws;
    std::vector<level_view::TreeBatch> trees; // foliage mode: one batch per nonempty tree draw
    std::vector<float> staticMaterial; // deferred arm: one word per accepted draw, in draw order
    std::vector<level_gloss::Binding> staticGloss; // gloss arm: one binding per accepted draw, in draw order
    std::vector<std::string_view> staticArefPasses; // canonical PS names at accepted static draw ordinals
    level_catalog::Fnv1a64 progressive{};
    uint32_t progressiveCount = 0;
    uint32_t zeroTriangles = 0; // foliage: zero-triangle window decisions, counted not drawn
    bool surfaceRequested = false; // valid -level_surface pairing parsed
    bool surfaceActive = false;    // latched per view while collecting
    bool foliageRequested = false; // valid -level_foliage pairing parsed
    bool foliageActive = false;    // latched per view while collecting
    bool atmosphereRequested = false; // valid -level_atmosphere pairing parsed
    bool atmosphereActive = false;    // latched per view while collecting
    std::unordered_map<const void*, Binding> visuals;
    // N8 M1 1C: previous view-projection per view (0=main, 1=PiP) for the
    // motion record. hasPrev is false on the first view of each kind, so
    // velocity starts as the zero-motion path instead of a guess.
    float prevViewProjection[2][16]{};
    bool hasPrevViewProjection[2] = { false, false };
    // N8 M1 1D: per-view frame Sequencer now owns generation, jitter
    // phase, history slot and history validity for the live producer.
    // A bridge generation change (reload/resize proxy) cuts both views.
    level_frame::Sequencer frameSequencer;
    uint32_t sequencerBridgeGeneration = 0xffffffffu;
#if defined(OGSR_PRIVATE_FAULT)
    // Private fault build only (never defined for the shipped
    // candidate): main views committed so far, for the frame-112
    // material-binding fault below.
    uint32_t faultMainViews = 0;
#endif
};

#if defined(OGSR_PRIVATE_FAULT)
// Private fault build only: armed by the -level_fault token. The
// shipped candidate is compiled without OGSR_PRIVATE_FAULT, so this
// code and the token have no effect there.
inline bool faultArmed() {
    static const bool armed = [] {
        return r5_diag_gate::has("-level_fault");
    }();
    return armed;
}
#endif

inline State& state() {
    static State s;
    return s;
}

inline level_recover::Retry& retry() {
    static level_recover::Retry value;
    return value;
}

inline void lose(const char* token, level_recover::Cause cause) {
    State& s = state();
    if (level_recover::parseDepth())
        cause = level_recover::Cause::fatal; // a refused command line
    if (cause == level_recover::Cause::fatal)
        level_recover::latch().fatal(); // also when the view is already lost
    if (s.failed) return;
    const bool again = level_recover::latch().lose(cause) && level_recover::policy();
    s.failed = true;
    s.collecting = false;
    // N7 M1 weather (D): any poisoned run drops the shared weather image
    // cache too, so a failed view never leaves stale sky/cloud bytes behind.
    level_weather_images::clear();
    // N7 M1 deferred animated models (D): terminal poison drops the model
    // scratch, every cached geometry with its retained replica pin and the
    // shared image cache too, never silently recovering stale state.
    level_model_bridge::clearCaches();
    // N7 M2 sun dynamic models (D): a poisoned run drops every cached shadow
    // mesh with its retained replica pins too.
    level_shadow_model_bridge::clearCaches();
    // N7 M4 primary HUD equipment (B): the same poison drops the equipment
    // scratch and every cached rigid mesh with its retained replica pins.
    level_equipment_bridge::clearCaches();
    // N7 M4 transparent (D): a poisoned run drops every cached normal table
    // with its retained replica pins and every cached reflection cube too.
    level_transparent_bridge::clearCaches();
    level_reflection_images::clear();
    // N7 M4 meadow grass (D): the same poison drops the sibling grass cache too.
    level_grass_bridge::clear();
    level_reticle_bridge::onFailure();
    r5::discardOrphanLiveViews();
    // Anything but refused content keeps its error row, retried or not.
    if (cause != level_recover::Cause::content || !again)
        Msg("LEVELIVE error %s", token ? token : "unknown");
    if (again) {
        retry().lose(Device.dwTimeContinual);
        Msg("R5DROP %u view family=live reason=%s retry_ms=%u count=%u", Device.dwFrame,
            token ? token : "unknown", retry().waitMs, retry().losses);
        return;
    }
    retry().clear();
    if (level_recover::policy() && !level_recover::latch().terminal)
        Msg("R5DROP %u view family=live reason=off_until_level_load count=%u", Device.dwFrame, retry().losses);
}

// The default: the view is thrown away and, under the policy, built again a few times per level.
inline void fail(const char* token) {
    lose(token, level_recover::Cause::view);
}

// Never retried: device and backend loss, submission, resources, exceptions, command line.
inline void fatal(const char* token) {
    lose(token, level_recover::Cause::fatal);
}

// Content native cannot build into a view: only this view is lost and tried again later.
inline void refuseView(const char* token) {
    lose(token, level_recover::Cause::content);
}

// M4 1c: forget a recoverable failure so the next view is built from scratch.
inline void recover() {
    State& s = state();
    s.failed = false;
    s.collecting = false;
    s.open = false;
    s.draws.clear();
    s.trees.clear();
    s.staticMaterial.clear();
    s.staticGloss.clear();
    s.staticArefPasses.clear();
    s.sequencerBridgeGeneration = 0xffffffffu; // history is stale: the next view cuts it
    s.hasPrevViewProjection[0] = s.hasPrevViewProjection[1] = false;
    level_rigid_bridge::recover();
    level_skin_bridge::recover();
    level_hands_bridge::recover();
    level_equipment_bridge::recover();
    level_lighting_bridge::recover();
}

// R4 resets its temporal history on a frame that renders no scene; the native
// sequencer has to drop its own, or the next frame blends the old image.
inline void dropHistory() {
    State& s = state();
    s.frameSequencer.dropHistory(level_frame::ViewId::Main);
    s.frameSequencer.dropHistory(level_frame::ViewId::Pip);
}

// Called once per device frame, before anything collects.
inline void pollRecovery() {
    if (!level_recover::policy() || level_recover::latch().terminal || !retry().due(Device.dwTimeContinual))
        return;
    recover();
    Msg("R5DROP %u view family=live reason=retry count=%u", Device.dwFrame, retry().losses);
}

inline void initOnce() {
    State& s = state();
    if (s.parsed) return;
    s.parsed = true;
    const level_recover::ParseGuard guard{s.failed};

    int argc = 0;
    LPWSTR* argv = r5_diag_gate::argv(&argc);
    if (!argv) {
        fatal("command_line_parse_failed");
        return;
    }

    bool live = false;
    bool control = false;
    bool sawCatalog = false;
    bool sawDir = false;
    bool sawFrames = false;
    bool sawSurface = false;
    bool sawMaterials = false;
    bool sawFoliage = false;
    bool sawAtmosphere = false;
    bool dirError = false;
    bool framesError = false;
    bool modeError = false;
    bool surfaceError = false;
    bool foliageError = false;
    bool atmosphereError = false;
    std::wstring directory;
    std::wstring framesText;

    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"-level_live_full_mesh_check") == 0) {
            level_mesh_check::forceFull = true;
            Msg("LEVELMESHCHECK full=1");
        }
    }

    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], L"-level_grade_present") == 0) {
            s.gradePresent = true;
        } else if (std::wcscmp(argv[i], L"-level_live") == 0) {
            if (live || control) {
                modeError = true;
                break;
            }
            live = true;
        } else if (std::wcscmp(argv[i], L"-level_live_control") == 0) {
            if (live || control) {
                modeError = true;
                break;
            }
            control = true;
        } else if (std::wcscmp(argv[i], L"-level_catalog") == 0) {
            sawCatalog = true;
        } else if (std::wcscmp(argv[i], L"-level_surface") == 0) {
            if (sawSurface) {
                surfaceError = true;
                break;
            }
            sawSurface = true;
        } else if (std::wcscmp(argv[i], L"-level_foliage") == 0) {
            if (sawFoliage) {
                foliageError = true;
                break;
            }
            sawFoliage = true;
        } else if (std::wcscmp(argv[i], L"-level_atmosphere") == 0) {
            if (sawAtmosphere) {
                atmosphereError = true;
                break;
            }
            sawAtmosphere = true;
        } else if (std::wcscmp(argv[i], L"-level_materials") == 0) {
            sawMaterials = true;
        } else if (std::wcscmp(argv[i], L"-level_live_dir") == 0) {
            if (sawDir || i + 1 >= argc || !argv[i + 1][0] || argv[i + 1][0] == L'-') {
                dirError = true;
                break;
            }
            sawDir = true;
            directory = argv[++i];
        } else if (std::wcscmp(argv[i], L"-level_live_frames") == 0) {
            if (sawFrames || i + 1 >= argc || !argv[i + 1][0] || argv[i + 1][0] == L'-') {
                framesError = true;
                break;
            }
            sawFrames = true;
            framesText = argv[++i];
        }
    }
    LocalFree(argv);

    if (modeError) {
        fail("invalid_level_live_switch");
        return;
    }
    if (dirError) {
        fail("invalid_level_live_dir");
        return;
    }
    if (framesError) {
        fail("invalid_level_live_frames");
        return;
    }
    if (surfaceError) {
        fail("invalid_level_surface_switch");
        return;
    }
    if (foliageError) {
        fail("invalid_level_foliage_switch");
        return;
    }
    if (atmosphereError) {
        fail("invalid_level_atmosphere_switch");
        return;
    }
    if (sawSurface && !sawMaterials) {
        fail("level_surface_requires_level_materials");
        return;
    }
    if (sawSurface && !live && !control) {
        fail("level_surface_requires_mode");
        return;
    }
    if (sawFoliage && !sawSurface) {
        fail("level_foliage_requires_surface");
        return;
    }
    // N4 M4: -level_atmosphere requires the exact -level_foliage pairing (and
    // therefore -level_surface, -level_materials and an existing mode through
    // the checks above); a bare atmosphere request fails loudly, never falls
    // back silently.
    if (sawAtmosphere && !sawFoliage) {
        fail("level_atmosphere_requires_foliage");
        return;
    }
    if (sawAtmosphere && !sawSurface) {
        fail("level_atmosphere_requires_surface");
        return;
    }
    if (!live && !control) {
        if (sawDir || sawFrames) fail("level_live_args_require_mode");
        return;
    }
    if (live && !g_r5_native) {
        fail("level_live_requires_r5");
        return;
    }
    if (control && (g_r5_native || g_current_renderer == 5)) {
        fail("level_live_control_requires_r4");
        return;
    }
    if (control && !sawCatalog) {
        fail("level_live_control_requires_level_catalog");
        return;
    }
    if (sawDir != sawFrames) {
        fail("level_live_sample_requires_dir_and_frames");
        return;
    }

    if (sawFrames) {
        std::string narrow;
        narrow.reserve(framesText.size());
        for (wchar_t ch : framesText) {
            if (ch > 127) {
                fail("invalid_level_live_frames");
                return;
            }
            narrow.push_back(static_cast<char>(ch));
        }
        std::string error;
        if (!level_live::parseSampleFrames(narrow.c_str(), s.frames, level_live::kMaxSampleFrames, s.frameCount, error)) {
            fail(error.c_str());
            return;
        }
        s.root = std::move(directory);
    }

    s.native = live;
    s.enabled = true;
    s.surfaceRequested = sawSurface;
    s.foliageRequested = sawFoliage;
    s.atmosphereRequested = sawAtmosphere;
}

inline bool enabled() {
    initOnce();
    const State& s = state();
    return s.enabled && !s.failed;
}

inline bool collecting() {
    return state().collecting;
}

inline level_setting_rows::Seen& settingRowsSeen()
{
    static level_setting_rows::Seen seen;
    return seen;
}

// N8 M4 A11: one R5PEAK row. Demand above cap is a refused list.
inline void logPeakRow(const level_peaks::Row& row)
{
    Msg("R5PEAK %u level=%s view=%s list=%s demand=%zu cap=%zu over=%d final=%d", Device.dwFrame,
        row.level, row.pip ? "pip" : "main", row.list, row.demand,
        row.cap, row.over ? 1 : 0, row.final ? 1 : 0);
}

inline void logSettingRows(u32 frame);

inline void onLevelLoad() {
    level_peaks::configure(HW.nativeOnly ? &logPeakRow : nullptr,
        [] { return !!RImplementation.m_bRenderingPipScope; });
    level_peaks::setLevel(g_pGameLevel ? g_pGameLevel->name().c_str() : nullptr);
    level_flare::sharedCache<level_post_pp::NoiseImage>().forgetFailures();
    settingRowsSeen().reset();
    // Also at load, so a level that stops before its first main view has them.
    if (HW.nativeOnly)
        logSettingRows(Device.dwFrame);
    initOnce();
    State& s = state();
    // A level load always starts over after a recoverable failure.
    if (level_recover::policy() && s.failed && !level_recover::latch().terminal)
        recover();
    level_recover::latch().levelLoaded();
    retry().clear();
    level_recover::omissionRows().reset();
    level_recover::detailRows().reset();
    level_preview::rows().reset();
    if (!s.enabled || s.failed) return;
    if (!level_catalog::instance().active) {
        fail("catalog_not_active");
        return;
    }
    if (!s.visuals.empty()) {
        fail("visual_map_not_cleared");
        return;
    }
    if (s.generation == UINT32_MAX) {
        fail("generation_exhausted");
        return;
    }
    ++s.generation;
    // N6 M1: one generation for the rigid stream too, no continuity across
    // the replacement.
    level_rigid_bridge::onLevelLoad();
    // N6 M2: the skin stream gets its own generation, drops its geometry cache
    // and its continuity at the same boundary.
    level_skin_bridge::onLevelLoad();
    // N7 M1 weather (D): the shared weather image cache never survives a
    // level replacement.
    level_weather_images::clear();
    // N7 M1 deferred animated models (D): the model scratch, the geometry
    // cache with its retained replica pins and the shared image cache never
    // survive a level replacement either.
    level_model_bridge::clearCaches();
    // N7 M2 sun dynamic models (D): the shadow mesh cache with its retained
    // replica pins never survives a level replacement either.
    level_shadow_model_bridge::clearCaches();
    // N7 M4 transparent (D): the normal table cache with its retained
    // replica pins and the shared reflection cube cache never survive a
    // level replacement either.
    level_transparent_bridge::clearCaches();
    level_reflection_images::clear();
    // N7 M4 meadow grass (D): the sibling grass cache never survives a level
    // replacement either.
    level_grass_bridge::clear();
    level_reticle_bridge::onLevelLoad();
    // N6 M3: the hand stream shares the skin generation; only its continuity
    // and its open view state are dropped at the boundary.
    level_hands_bridge::onLevelLoad();
    // N7 M4 primary HUD equipment (B): the equipment stream shares the hands
    // generation too; only its open view state and its rigid mesh cache are
    // dropped at the same boundary.
    level_equipment_bridge::onLevelLoad();
    // N7 M1: the lighting stream shares the skin generation too; only its
    // open view state and its first-main boot bookkeeping are dropped at the
    // same boundary.
    level_lighting_bridge::onLevelLoad();
}

inline level_setting_rows::Silent silentSettings()
{
    level_setting_rows::Silent s;
    s.dlssg = ps_r_dlssg_mode != DLSSG_MODE_OFF;
    s.dlssgMode = ps_r_dlssg_mode == DLSSG_MODE_4X ? "4x" : ps_r_dlssg_mode == DLSSG_MODE_3X ? "3x" : "2x";
    s.sunDetails = !!ps_r2_ls_flags.test(R2FLAG_SUN_DETAILS);
    const auto copy = [](float (&out)[4], const Fvector4& in) {
        out[0] = in.x, out[1] = in.y, out[2] = in.z, out[3] = in.w;
    };
    copy(s.grassShadows, ps_ssfx_grass_shadows);
    s.bloomThreshold = ps_r2_ls_bloom_threshold;
    s.bloomThresholdDefault = FS.path_exist(fsgame::game_weathers) ? 1e-5f : 1.f;
    s.bloomSpeed = ps_r2_ls_bloom_speed;
    s.parallaxRange = ps_r2_df_parallax_range;
    s.smapLowLod = !!ps_r2_ls_flags_ext.test(R2FLAGEXT_SMAP_LOW_LOD);
    s.wireframe = !!ps_r2_ls_flags_ext.test(R2FLAGEXT_WIREFRAME);
    s.anisoSmap = ps_r__tf_Anisotropic_SMAP;
    s.tessellation = !!ps_r2_ls_flags_ext.test(R2FLAGEXT_ENABLE_TESSELLATION);
    s.dlssSelected = ps_r_pp_aa_mode == DLSS;
    s.fsr3Selected = ps_r_pp_aa_mode == FSR3;
    s.dlssQuality = ps_r_dlss_quality;
    s.dlssQualityNative = ps_r_dlss_quality == DLSS_QUALITY_DLAA;
    s.fsr3Quality = ps_r_fsr3_quality;
    s.fsr3QualityNative = ps_r_fsr3_quality == FSR3_QUALITY_NATIVE_AA;
    s.dlssPreset = ps_r_dlss_preset;
    s.dlssPresetDefault = ps_r_dlss_preset == 0; // NVSDK_NGX_DLSS_Hint_Render_Preset_Default
    s.scale3dss = ps_r_dlss_3dss_scale_factor;
    s.hudRaindrops = !!psDeviceFlags.test(rs_SSFX_HUD_RAINDROPS);
    copy(s.hudDrops1, ps_ssfx_hud_drops_1_cfg);
    copy(s.hudDrops2, ps_ssfx_hud_drops_2_cfg);
    return s;
}

// Lead items 202 and 203: one row per substituted setting and per named limit,
// the first time it is seen. checkrun fails a run with a "setting" row unless the
// run declares that setting deliberate; "limit" rows are notes.
inline void logSettingRows(u32 frame)
{
    auto& seen = settingRowsSeen();
    const auto setting = [&](bool active, const char* name, double value, double used) {
        if (seen.due(name, active && r5_options::substitute(), level_setting_rows::text(value)))
            Msg("R5OMIT %u setting option=%s value=%g used=%g", frame, name, value, used);
    };
    const auto limit = [&](bool active, const char* name) {
        if (seen.due(name, active, {}))
            Msg("R5OMIT %u limit name=%s", frame, name);
    };
    level_setting_rows::silent(silentSettings(), [&](const char* command, bool active, const std::string& value) {
        // The key is apart from the setting rows above: a command may have both.
        if (seen.due((std::string("ignored:") + command).c_str(), active, value))
            Msg("R5OMIT %u limit name=%s_not_applied value=%s", frame, command, value.c_str());
    });
    // Lead item 224: the bias each grade and post pass was built with.
    static unsigned seenGrade = 0, seenPostPp = 0;
    const auto built = [frame](const r5_sampler::Built& pass, unsigned& seen, const char* name) {
        if (pass.count == seen)
            return;
        seen = pass.count;
        Msg("R5SAMPLER %u pass=%s mip_bias=%g", frame, name, pass.bias);
    };
    built(r5_sampler::gradeBuilt, seenGrade, "grade");
    built(r5_sampler::postPpBuilt, seenPostPp, "post_pp");

    const auto flag = [](u64 which) { return !!ps_r2_ls_flags.test(which); };
    const auto extra = [](u64 which) { return !!ps_r2_ls_flags_ext.test(which); };

    setting(ps_r_3dss_pip_share_sun != 0, "r_3dss_pip_share_sun", ps_r_3dss_pip_share_sun, 0);
    setting(ps_r2_sun_depth_near_scale != 1.f, "r2_sun_depth_near_scale", ps_r2_sun_depth_near_scale, 1);
    setting(ps_r2_sun_depth_far_scale != 1.f, "r2_sun_depth_far_scale", ps_r2_sun_depth_far_scale, 1);
    setting(!flag(R2FLAG_SMAP_2SIDE), "r_smap_2side", 0, 1);
    setting(flag(R2FLAG_SMAP_LIGHTS_2SIDE), "r_smap_lights_2side", 1, 0);
    setting(ps_r2_ls_depth_scale != r5_options::kDepthScale, "r2_ls_depth_scale", ps_r2_ls_depth_scale, r5_options::kDepthScale);
    setting(ps_r2_ls_depth_bias != r5_options::kDepthBias, "r2_ls_depth_bias", ps_r2_ls_depth_bias, r5_options::kDepthBias);
    setting(flag(R2FLAG_LIGHT_DETAILS), "r2_light_details", 1, 0);
    setting(ps_ssfx_pom_refine != 0, "ssfx_pom_refine", 1, 0); // lead item 255
    setting(ps_ssfx_shadows.x < static_cast<float>(level_local::kPreviewMinEdge), "ssfx_shadows.x",
        ps_ssfx_shadows.x, level_local::kPreviewMinEdge);
    setting(ps_ssfx_shadows.y > static_cast<float>(level_local::kPreviewMaxEdge) &&
            RImplementation.o.lights_smapsize > level_local::kPreviewMaxEdge,
        "ssfx_shadows.y", ps_ssfx_shadows.y, level_local::kPreviewMaxEdge);

    const auto& sampler = level_texture::instance().sampler;
    limit(ps_r_sun_quality != 0, "local_shadows_ignore_sun_quality");
    limit(flag(R2FLAG_VOLUMETRIC_LIGHTS), "volumetric_lights_not_drawn");
    limit(ps_r_ao_quality != 0, "ambient_occlusion_not_drawn");
    // The volumetric sun and ss_manowar are native-only paths.
    limit(!HW.nativeOnly &&
            ((ps_r_sunshafts_mode & SS_VOLUMETRIC) != 0 || (ps_r_sunshafts_mode & SS_SS_MASK) == SS_SS_MANOWAR),
        "sunshafts_mode_not_drawn");
    limit(flag(R2FLAG_SSFX_SKY_DEBANDING), "ssfx_sky_debanding_not_applied");
    limit(flag(R2FLAG_SSFX_INDIRECT_LIGHT), "ssfx_indirect_light_not_applied");
    limit(flag(R2FLAGEXT_SSFX_SHADOWS), "ssfx_shadow_bias_not_applied");
    limit(flag(R2FLAGEXT_SSFX_SSS), "ssfx_sss_not_drawn");
    limit(ps_ssfx_lut.x > 0.f, "ssfx_lut_not_applied");
    limit(ps_ssfx_wpn_dof_2 > 0.f, "ssfx_wpn_dof_2_not_applied");
    limit(extra(R2FLAGEXT_MOTION_BLUR) && ps_r2_mblur > 0.f, "motion_blur_not_drawn");
    limit(extra(R2FLAGEXT_VISOR_REFL), "visor_reflection_not_drawn");
    limit(extra(R2FLAGEXT_MASK), "mask_not_drawn");
    limit(extra(R2FLAGEXT_RAIN_DROPS), "screen_rain_drops_not_drawn");
    limit(ps_pnv_mode != 0, "night_vision_not_drawn");
    limit(extra(R2FLAGEXT_SSFX_INTER_BRANCHES), "ssfx_inter_branches_not_bent"); // lead item 185
    limit(ps_r_3dss_pip_smaa != 0, "pip_smaa_not_applied");
    limit(ps_r_pp_aa_mode == SMAA, "smaa_not_applied");
    limit(extra(R2FLAGEXT_LENS_FLARE) && r_lens_flare_mode == old_style_flare, "old_style_flare_not_drawn");
    limit(ps_r__tf_Mipbias_SMAP != 0.f, "smap_mipbias_not_applied"); // lead item 224
    // Developer overlays that draw through D3D11 are skipped at their draw sites in native.
    limit(HW.nativeOnly && psDeviceFlags.test(rsOcclusionDraw), "rs_occ_draw_not_drawn");
    limit(HW.nativeOnly && g_stats_flags.is(st_sound), "snd_stats_not_drawn");
    limit(true, "fixed_sampler_ui_puddle_storm_wet_reticle");
    // The sampler is only known once the level's textures are built.
    limit(level_texture::instance().ready &&
            (sampler.anisotropy != static_cast<uint32_t>(std::clamp(ps_r__tf_Anisotropic, 1, 16)) ||
                sampler.mipBias != ps_r__tf_Mipbias),
        "sampler_change_applies_at_next_level_load");
}

// Drops every cache keyed to live world objects, CPU and GPU, keeping the level
// catalog and textures. For same-level reloads: the objects are recreated, so
// without this each reload adds another copy of their geometry. Motion history
// restarts with the next view.
inline void releaseDynamicCaches()
{
    // Native only: hybrid keeps its M1 behaviour on a quickload.
    if (!level_catalog::instance().nativeMode || !HW.nativeOnly)
        return;
    // GPU first: it must be idle before the CPU copies it was fed from go away.
    if (!r5::releaseLiveCaches())
    {
        fatal("release_caches_failed");
        return;
    }
    level_model_bridge::clearCaches();
    level_shadow_model_bridge::clearCaches();
    level_equipment_bridge::clearCaches();
    level_transparent_bridge::clearCaches();
    level_rigid_bridge::onLevelUnload();
    level_skin_bridge::onLevelUnload();
    level_hands_bridge::onLevelUnload();
    Msg("LEVELCACHE release frame=%u", Device.dwFrame);
}

inline void onLevelUnload() {
    level_peaks::flush(true);
    State& s = state();
    s.visuals.clear();
    s.trees.clear();
    s.staticMaterial.clear();
    s.staticGloss.clear();
    s.staticArefPasses.clear();
    // N7 M1 weather (D): the shared weather image cache never survives an
    // unload either.
    level_weather_images::clear();
    // N7 M1 deferred animated models (D): the model scratch, the geometry
    // cache with its retained replica pins and the shared image cache never
    // survive an unload either.
    level_model_bridge::clearCaches();
    // N7 M2 sun dynamic models (D): the shadow mesh cache with its retained
    // replica pins never survives an unload either.
    level_shadow_model_bridge::clearCaches();
    // N7 M4 transparent (D): the normal table cache with its retained
    // replica pins and the shared reflection cube cache never survive an
    // unload either.
    level_transparent_bridge::clearCaches();
    level_reflection_images::clear();
    // N7 M4 meadow grass (D): the sibling grass cache never survives an unload either.
    level_grass_bridge::clear();
    level_reticle_bridge::onLevelUnload();
    // N6 M1 rigid producer: drop the rigid continuity on unload.
    level_rigid_bridge::onLevelUnload();
    // N6 M2 skin producer: drop the skin continuity and its immutable geometry.
    level_skin_bridge::onLevelUnload();
    // N6 M3 hands producer: drop the hand continuity and its open view state.
    level_hands_bridge::onLevelUnload();
    // N7 M4 primary HUD equipment (B): drop the open view state and the
    // rigid mesh cache with its retained replica pins.
    level_equipment_bridge::onLevelUnload();
    // N7 M1 lighting producer: drop the open view state and the first-main
    // boot bookkeeping.
    level_lighting_bridge::onLevelUnload();
}

inline void noteVisual(
    const void* key,
    uint32_t visual,
    uint32_t type,
    uint32_t shaderId,
    const level_geometry::GeometryRef& normal,
    const level_geometry::GeometryRef& alternate) {
    initOnce();
    State& s = state();
    if (!s.enabled || s.failed) return;
    if (!key) {
        fail("null_visual_key");
        return;
    }
    if (s.generation == 0) {
        fail("invalid_generation");
        return;
    }
    if (s.visuals.find(key) != s.visuals.end()) {
        fail("duplicate_visual_key");
        return;
    }
    Binding binding{};
    binding.visual = visual;
    binding.generation = s.generation;
    binding.type = type;
    binding.shaderId = shaderId;
    binding.normal = normal;
    binding.alternate = alternate;
    s.visuals.emplace(key, binding);
}

inline void rejectScope() {
    fail("unexpected_gbuffer_scope");
}

inline void consider(const level_live::Candidate& in) {
    if (state().collecting && level_recover::inject(level_recover::Step::draw)) {
        level_recover::report("draw", "static", "injected");
        return;
    }
    const auto refuse = [](const char* token) {
        if (!level_recover::dropDraw("static", token))
            fail(token);
    };
    State& s = state();
    if (!s.collecting || s.failed) return;

    level_live::Identity identity{};
    level_view::Draw draw{};
    std::string error;
    const level_live::Outcome outcome =
        level_live::classify(level_catalog::instance(), in, identity, draw, error, s.surfaceActive);
    if (outcome == level_live::Outcome::Error) {
        refuse(error.empty() ? "classify_failed" : error.c_str());
        return;
    }
    if (outcome != level_live::Outcome::Selected) return;

    if (identity.world != level_live::World::StaticIdentity ||
        identity.submesh != 0 ||
        identity.pass != 0 ||
        identity.set != level_geometry::GeomSet::normal ||
        identity.object != draw.visual ||
        identity.generation != s.generation ||
        identity.generation == 0) {
        fail("identity_mismatch");
        return;
    }
    if (s.draws.size() >= static_cast<size_t>(UINT32_MAX)) {
        refuse("ordinal_overflow");
        return;
    }
    draw.ordinal = static_cast<uint32_t>(s.draws.size());
    s.draws.push_back(draw);
}

inline void considerProgressive(const void* key, level_live::ProgressiveQuery query) {
    const auto refuse = [](const char* token) {
        if (!level_recover::dropDraw("static", token))
            fail(token);
    };
    State& s = state();
    if (!s.collecting || s.failed) return;
    if (!key) {
        refuse("null_visual");
        return;
    }

    const auto it = s.visuals.find(key);
    if (it != s.visuals.end()) {
        const Binding& binding = it->second;
        query.hasBinding = true;
        query.object = binding.visual;
        query.generation = binding.generation;
        query.boundType = binding.type;
        query.boundShader = binding.shaderId;
        query.boundNormal = binding.normal;
    }

    level_live::ProgressiveDraw chosen{};
    std::string error;
    if (!level_live::selectProgressive(level_catalog::instance(), query, chosen, error, s.surfaceActive)) {
        if (error == "invalid_generation" || error == "catalog_not_ready")
            fail(error.c_str());
        else
            refuse(error.empty() ? "progressive_select_failed" : error.c_str());
        return;
    }
    if (query.generation != s.generation || s.generation == 0) {
        fail("identity_mismatch");
        return;
    }
    if (s.progressiveCount == UINT32_MAX) {
        refuse("progressive_overflow");
        return;
    }
    level_live::hashProgressiveDraw(s.progressive, chosen);
    ++s.progressiveCount;

    // Surface mode: the actual nonempty window joins the selected list right
    // here, so type 0 and type 2 rows interleave exactly per the existing
    // traversal. Zero-triangle decisions stay LEVELLOD-only.
    if (s.surfaceActive && chosen.indexCount != 0) {
        if (s.draws.size() >= static_cast<size_t>(UINT32_MAX)) {
            refuse("ordinal_overflow");
            return;
        }
        level_view::Draw draw = level_live::progressiveSurfaceDraw(query, chosen);
        draw.ordinal = static_cast<uint32_t>(s.draws.size());
        s.draws.push_back(draw);
    }
}

inline bool foliageActive() {
    return state().foliageActive;
}

// N7 M1 deferred static materials: the exact arm the producer rides on - a
// live collecting view while the lighting bridge is active AND the run was
// armed with the exact -level_deferred switch. Deferred lighting is native
// only, so R4 live_control runs never enter this producer.
inline bool staticMaterialActive() {
    State& s = state();
    return s.collecting && !s.failed &&
        level_lighting_bridge::active() && level_lighting_bridge::state().deferred;
}

inline bool treeParityEligible(bool deferred, bool foliage) {
    return deferred && foliage && state().native && !r5::legacyN7Mode();
}

inline wchar_t treeParityOverride(const wchar_t* name) {
    wchar_t value[2]{};
    return r5_diag_gate::envW(name, value, 2) == 1 ? value[0] : L'\0';
}

inline bool staticArefRequested(bool pip, bool deferred) {
    static const wchar_t overrideValue = treeParityOverride(L"OGSR_N8_STATIC_AREF");
    static const bool syntheticPost = r5_diag_gate::has("-level_post_trace_test") ||
        r5_diag_gate::has("-ptt");
    return level_static_aref::enabled(pip, state().native, deferred, state().gradePresent,
        r5::legacyN7Mode(), overrideValue, r5::liveStaticMode(), syntheticPost);
}

inline bool treeWindRequested(bool pip, bool deferred, bool foliage) {
    const bool eligible = treeParityEligible(deferred, foliage);
    if (pip) {
        static const wchar_t overrideValue = treeParityOverride(L"OGSR_N8_PIP_WIND");
        return level_view::pipTreeParityEnabled(eligible, state().gradePresent, overrideValue);
    }
    static const wchar_t overrideValue = treeParityOverride(L"OGSR_N8_MAIN_WIND");
    return level_view::mainTreeParityEnabled(eligible, state().gradePresent, overrideValue);
}

inline bool treeCutoutRequested(bool pip, bool deferred, bool foliage) {
    const bool eligible = treeParityEligible(deferred, foliage);
    if (pip) {
        static const wchar_t overrideValue = treeParityOverride(L"OGSR_N8_PIP_CUTOUT");
        return level_view::pipTreeParityEnabled(eligible, state().gradePresent, overrideValue);
    }
    static const wchar_t overrideValue = treeParityOverride(L"OGSR_N8_MAIN_CUTOUT");
    return level_view::mainTreeParityEnabled(eligible, state().gradePresent, overrideValue);
}

inline level_pip_wind::Binding captureTreeWind(const SPass* pass) {
    level_pip_wind::Binding binding{};
    const SVS* vs = pass ? pass->vs._get() : nullptr;
    if (!vs || !vs->cName.c_str())
        return binding;
    binding.vertexShader = vs->cName.c_str();
    binding.variant = level_pip_wind::classify(binding.vertexShader);
    if (!level_pip_wind::moving(binding.variant))
        return binding;

    binding.currentConstants = vs->constants.get("wind_params")._get() &&
        vs->constants.get("ssfx_wind_anim")._get() &&
        vs->constants.get("ssfx_wsetup_trees")._get();
    if (binding.variant == level_pip_wind::Variant::Branch) {
        const auto waves = vs->constants.get("s_waves");
        if (waves._get() && waves->destination == RC_dest_sampler &&
            waves->type == RC_dx10texture &&
            waves->samp.index >= static_cast<uint32_t>(CTexture::rstVertex) &&
            waves->samp.index < static_cast<uint32_t>(CTexture::rstGeometry)) {
            binding.wavesStage = waves->samp.index;
            const CTexture* texture = nullptr;
            using namespace level_gloss_loader::detail;
            if (findStage(pass, binding.wavesStage, texture) == StageError::None &&
                texture->cName.c_str()) {
                binding.wavesName = level_gloss_loader::normalizeName(texture->cName.c_str());
                if (!appendImageName(binding.wavesName, false, binding.wavesImage))
                    binding.wavesImage = level_pip_wind::unused;
            }
        }
    }
    return binding;
}

// Foliage pass-0 proposal for one actual tree batch, filled by
// r__dsgraph_render.cpp from the same _TreeItem the engine renders. key is
// the visual pointer registered by the loader (pointer -> catalog id), geom
// is FTreeVisual::tree_geom, selection is FTreeVisual::treeSelection(ctx)
// output (normal set only), instances are the first 16 FloraVertData floats
// of each batch entry in batch order.
struct TreeCandidate {
    const void* key = nullptr;
    uint32_t type = 0;
    uint32_t shaderId = 0;
    level_geometry::GeometryRef geom{};
    level_geometry::Selection selection{};
    std::vector<level_view::TreeInstance> instances;
};

// Level visual types of the static tree family (fmesh.h MT_TREE_ST/MT_TREE_PM).
constexpr uint32_t kTreeStType = 7u;
constexpr uint32_t kTreePmType = 11u;

// Catalog-verified foliage batch for one nonempty tree draw of the pass-0
// static harvest. Geometry identity comes from the level catalog normal ref,
// never from an Fvisual cast (tree visuals are FTreeVisual); the selected
// window is cross-checked against that catalog entry; the appended draw is
// exactly the dense row the adapters issue: full ranges for ST, the selected
// slide window (absolute start iBase + offset, real num_verts/num_tris) for
// PM. Zero-triangle window decisions only bump zeroTriangles. Fails closed.
inline void considerTree(TreeCandidate in, const level_pip_wind::Binding& wind) {
    const auto refuse = [](const char* token) {
        if (!level_recover::dropDraw("tree", token))
            fail(token);
    };
    State& s = state();
    if (!s.collecting || s.failed || !s.foliageActive) return;
    if (!in.key) {
        refuse("null_visual");
        return;
    }
    const auto found = s.visuals.find(in.key);
    if (found == s.visuals.end()) {
        refuse("unmapped_level_visual");
        return;
    }
    const Binding& binding = found->second;
    if (binding.generation != s.generation || s.generation == 0) {
        fail("identity_mismatch");
        return;
    }
    if (in.type != binding.type || in.shaderId != binding.shaderId) {
        refuse("visual_meta_mismatch");
        return;
    }
    if (in.type != kTreeStType && in.type != kTreePmType) {
        refuse("not_tree_visual");
        return;
    }

    const level_catalog::Catalog& catalog = level_catalog::instance();
    if (!catalog.ready) {
        fail("catalog_not_ready");
        return;
    }
    const level_catalog::VisualEntry* entry = catalog.findVisual(binding.visual);
    if (!entry) {
        refuse("visual_not_in_catalog");
        return;
    }
    if (entry->levelIndex != binding.visual ||
        entry->type != in.type ||
        entry->shaderId != in.shaderId) {
        refuse("visual_meta_mismatch");
        return;
    }
    if (!catalog.getShader(entry->shaderId)) {
        refuse("shader_not_in_catalog");
        return;
    }

    const level_geometry::GeometryRef& ref = entry->normal.ref;
    if (!ref.valid) {
        refuse("invalid_normal_geometry_ref");
        return;
    }
    if (ref.vbId == level_geometry::unknown ||
        ref.ibId == level_geometry::unknown ||
        ref.vCount == 0) {
        refuse("incomplete_geometry_ids_or_verts");
        return;
    }
    if (!level_view::geometryRefsMatch(ref, in.geom)) {
        refuse("tree_geom_mismatch");
        return;
    }

    const level_catalog::VertexBufferMeta* vbMeta = catalog.getVertexBuffer(false, ref.vbId);
    if (!vbMeta) {
        refuse("vb_not_in_catalog");
        return;
    }
    if (vbMeta->layout.stride < 12u) {
        refuse("vb_stride_mismatch");
        return;
    }
    const uint64_t refEndVertex = static_cast<uint64_t>(ref.vBase) + static_cast<uint64_t>(ref.vCount);
    if (refEndVertex > static_cast<uint64_t>(vbMeta->layout.vertexCount) ||
        static_cast<uint64_t>(vbMeta->layout.vertexCount) * static_cast<uint64_t>(vbMeta->layout.stride) >
            static_cast<uint64_t>(vbMeta->byteSize)) {
        refuse("vb_vertex_bounds_exceeded");
        return;
    }
    const level_catalog::IndexBufferMeta* ibMeta = catalog.getIndexBuffer(false, ref.ibId);
    if (!ibMeta) {
        refuse("ib_not_in_catalog");
        return;
    }
    if (static_cast<uint64_t>(ibMeta->indexCount) * sizeof(uint16_t) > static_cast<uint64_t>(ibMeta->byteSize)) {
        refuse("ib_index_bounds_exceeded");
        return;
    }

    const level_geometry::Selection& sel = in.selection;
    if (!sel.valid || sel.set != level_geometry::GeomSet::normal) {
        refuse("tree_selection_invalid");
        return;
    }
    if (in.instances.empty()) {
        refuse("empty_tree_batch");
        return;
    }

    uint32_t firstIndex = 0;
    uint32_t vertexCount = 0;
    uint32_t indexCount = 0;
    int32_t lod = -1;

    if (in.type == kTreePmType) {
        if (ref.lodCount == 0) {
            refuse("tree_without_windows");
            return;
        }
        if (sel.lodCount != ref.lodCount) {
            refuse("tree_lod_count_mismatch");
            return;
        }
        if (sel.lodId < 0 || static_cast<uint32_t>(sel.lodId) >= ref.lodCount) {
            refuse("tree_lod_out_of_range");
            return;
        }
        uint32_t winCount = 0;
        const level_catalog::SlideWindow* windows = catalog.getWindows(entry->normal, winCount);
        if (!windows || winCount != ref.lodCount) {
            refuse("windows_missing");
            return;
        }
        const level_catalog::SlideWindow& window = windows[static_cast<uint32_t>(sel.lodId)];
        if (sel.windowOffset != window.offset ||
            sel.windowVerts != window.num_verts ||
            sel.windowTris != window.num_tris) {
            refuse("tree_window_mismatch");
            return;
        }
        if (static_cast<uint64_t>(window.num_verts) > ref.vCount) {
            refuse("tree_window_verts_out_of_range");
            return;
        }
        const uint64_t windowEnd = static_cast<uint64_t>(window.offset) + static_cast<uint64_t>(window.num_tris) * 3u;
        if (windowEnd > ref.iCount ||
            static_cast<uint64_t>(ref.iBase) + windowEnd > static_cast<uint64_t>(ibMeta->indexCount)) {
            refuse("ib_index_bounds_exceeded");
            return;
        }
        if (window.num_tris == 0) {
            ++s.zeroTriangles; // counted separately, no draw and no batch
            return;
        }
        lod = sel.lodId;
        firstIndex = ref.iBase + window.offset;
        vertexCount = window.num_verts;
        indexCount = window.num_tris * 3u;
    } else { // ST: full geometry, not progressive
        if (sel.lodId != -1 || sel.lodCount != 0 ||
            sel.windowOffset != 0 || sel.windowVerts != 0 || sel.windowTris != 0) {
            refuse("tree_st_selection_invalid");
            return;
        }
        if (ref.lodCount != 0) {
            refuse("unexpected_lod_count_on_st");
            return;
        }
        if (ref.iCount == 0) {
            ++s.zeroTriangles; // counted separately, no draw and no batch
            return;
        }
        const uint64_t drawEnd = static_cast<uint64_t>(ref.iBase) + static_cast<uint64_t>(ref.iCount);
        if (drawEnd > static_cast<uint64_t>(ibMeta->indexCount)) {
            refuse("ib_index_bounds_exceeded");
            return;
        }
        lod = -1;
        firstIndex = ref.iBase;
        vertexCount = ref.vCount;
        indexCount = ref.iCount;
    }

    if (s.draws.size() >= static_cast<size_t>(UINT32_MAX)) {
        refuse("ordinal_overflow");
        return;
    }
    level_view::Draw draw{};
    draw.ordinal = static_cast<uint32_t>(s.draws.size());
    draw.visual = entry->levelIndex;
    draw.material = entry->shaderId;
    draw.vb = ref.vbId;
    draw.ib = ref.ibId;
    draw.stride = vbMeta->layout.stride;
    draw.baseVertex = ref.vBase;
    draw.vertexCount = vertexCount;
    draw.firstIndex = firstIndex;
    draw.indexCount = indexCount;
    level_view::TreeBatch batch{};
    batch.ordinal = draw.ordinal;
    batch.lod = lod;
    batch.instances = std::move(in.instances);
    batch.wind = wind;
    s.draws.push_back(draw);
    s.trees.push_back(std::move(batch));
}

// N7 M1 deferred: one material word for each draw the just-harvested group
// appended since first - the caller only calls this for a nonempty accepted
// range. The value arrives validated from level_view::selectStaticMaterial;
// the bridge re-checks the bound at this boundary and grows the scratch once
// per accepted draw, in the exact order the draws were appended.
// A static group whose material, gloss or alpha reference is refused leaves the view as a whole.
inline bool& staticGroupRefused() {
    static bool refused = false;
    return refused;
}

inline void refuseStaticGroup(const char* token) {
    if (level_recover::dropDraw("static_material", token))
        staticGroupRefused() = true;
    else
        fail(token);
}

// Takes back the draws, tree batches and per-draw words appended since first.
inline void dropStaticGroup(size_t first) {
    State& s = state();
    if (!std::exchange(staticGroupRefused(), false) || first > s.draws.size())
        return;
    s.draws.resize(first);
    while (!s.trees.empty() && s.trees.back().ordinal >= first)
        s.trees.pop_back();
    if (s.staticMaterial.size() > first) s.staticMaterial.resize(first);
    if (s.staticGloss.size() > first) s.staticGloss.resize(first);
    if (s.staticArefPasses.size() > first) s.staticArefPasses.resize(first);
}

inline void considerStaticMaterial(size_t first, float value) {
    State& s = state();
    if (!s.collecting || s.failed) return;
    if (first > s.draws.size()) {
        fail("static_material_ordinal_range");
        return;
    }
    if (!std::isfinite(value) || value < level_view::kStaticMaterialMin || value > level_view::kStaticMaterialMax) {
        refuseStaticGroup("static_material_value_range");
        return;
    }
    for (size_t i = first; i < s.draws.size(); ++i)
        s.staticMaterial.push_back(value);
}

// N7 M1 deferred gloss: one binding for each draw the just-harvested group
// appended since first - the caller only calls this for a nonempty accepted
// range. The value arrives validated from level_gloss_loader::bind over the
// group's own SPass; the bridge re-checks the bound at this boundary and
// grows the scratch once per accepted draw, in the exact order the draws
// were appended.
inline void considerStaticGloss(size_t first, const level_gloss::Binding& value) {
    State& s = state();
    if (!s.collecting || s.failed) return;
    if (first > s.draws.size()) {
        fail("static_gloss_ordinal_range");
        return;
    }
    for (size_t i = first; i < s.draws.size(); ++i)
        s.staticGloss.push_back(value);
}

// Called before the group's accepted tree batches are appended.
inline void considerStaticAref(size_t first, const SPass* pass) {
    const auto* ps = pass ? pass->ps._get() : nullptr;
    const char* psName = ps ? ps->cName.c_str() : nullptr;
    const auto confirmed = psName ? level_static_aref::confirmedPass(psName) : std::string_view{};
    if (confirmed.empty())
        return; // Normal deferred gloss/material validation handles unsupported passes.

    auto& s = state();
    const auto& surfaces = level_surface::instance().materials;
    const auto& textures = level_texture::instance();
    std::optional<std::string> passBase;
    for (size_t i = first; i < s.draws.size(); ++i) {
        const auto& draw = s.draws[i];
        if (draw.material >= surfaces.size() || draw.material >= textures.materials.size()) {
            refuseStaticGroup("static_aref_material_missing");
            return;
        }
        const auto& surface = surfaces[draw.material];
        if (!level_static_aref::candidate(textures.materials[draw.material].family, surface.kind))
            continue;

        // Kind 3 samples the catalog's base image. Check that the selected
        // pass binds the same image at stage zero before enabling its clip.
        if (!passBase) {
            const CTexture* base = nullptr;
            if (level_gloss_loader::detail::findStage(pass, 0, base) != level_gloss_loader::detail::StageError::None) {
                refuseStaticGroup("static_aref_base_stage_invalid");
                return;
            }
            passBase = level_gloss_loader::normalizeName(base->cName.c_str());
            s.staticArefPasses.resize(s.draws.size());
        }
        const auto image = surface.images[0];
        if (passBase->empty() || image >= textures.names.size() || textures.names[image] != *passBase) {
            refuseStaticGroup("static_aref_base_mismatch");
            return;
        }
        s.staticArefPasses[i] = confirmed;
    }
}

inline void logStaticAref(const level_view::View& view) {
    const auto& packet = *view.staticAref;
    for (const auto& draw : view.draws) {
        const auto ps = packet.pixelShaders[draw.ordinal];
        if (!ps.empty())
            Msg("LEVELSTATICAREF frame=%u play=%u view=main ordinal=%u visual=%u material=%u ps=%.*s kind=3 alpha_ref=%.9g status=accepted",
                view.frame, view.play, draw.ordinal, draw.visual, draw.material,
                static_cast<int>(ps.size()), ps.data(), packet.threshold);
    }
}

inline void logTreeWind(const level_view::View& view, const level_view::TreeBatch& tree,
    uint32_t visual, const char* status) {
    const auto& binding = tree.wind;
    Msg("%s frame=%u play=%u view=%s ordinal=%u visual=%u vs=%s "
        "wind=%s current=%u s_waves_stage=%u s_waves=%s s_waves_image=%u wind_image=%u status=%s",
        view.pip ? "LEVELPIPWIND" : "LEVELMAINWIND", view.frame, view.play,
        view.pip ? "pip" : "main", tree.ordinal, visual,
        binding.vertexShader.empty() ? "missing" : binding.vertexShader.c_str(),
        level_pip_wind::variantName(binding.variant), static_cast<unsigned>(binding.currentConstants),
        binding.wavesStage, binding.wavesName.empty() ? "none" : binding.wavesName.c_str(),
        binding.wavesImage, view.shadows.wind.image, status);
}

inline bool traceMainFoliage() {
    static const bool trace = treeParityOverride(L"OGSR_N8_STATIC_TRACE") == L'1';
    return trace;
}

inline void logMainFoliage(const level_view::View& view) {
    using level_pip_wind::Variant;
    const bool trace = traceMainFoliage();
    // Leave room for each selected wind family, with and without alpha clip.
    constexpr unsigned maxPerKind = 2;
    unsigned samples[static_cast<unsigned>(Variant::Branch) + 1][2]{};
    for (const auto& tree : view.trees) {
        const auto& draw = view.draws[tree.ordinal];
        const level_surface::Binding* surface = nullptr;
        uint32_t uvOffset = 0;
        if (!level_surface::resolve(draw, surface, uvOffset))
            continue;
        const bool cutout = surface->kind == level_surface::Kind::Cutout;
        if (!trace && !view.mainWind && !cutout)
            continue;
        const auto& wind = tree.wind;
        auto& count = samples[static_cast<unsigned>(wind.variant)][cutout];
        if (!trace && count >= maxPerKind)
            continue;
        const auto alphaRef = level_pip_cutout::selectAlphaRef(view, draw, &tree, *surface);
        if (!alphaRef)
            continue;
        ++count;
        Msg("LEVELMAINFOLIAGE frame=%u play=%u view=main ordinal=%u visual=%u vs=%s "
            "wind=%s current=%u s_waves_stage=%u s_waves=%s s_waves_image=%u wind_image=%u "
            "cutout=%u live_cutoff=%u material_alpha_ref=%.9g applied_alpha_ref=%.9g status=accepted",
            view.frame, view.play, draw.ordinal, draw.visual,
            wind.vertexShader.empty() ? "none" : wind.vertexShader.c_str(),
            view.mainWind ? level_pip_wind::variantName(wind.variant) : "off",
            static_cast<unsigned>(wind.currentConstants), wind.wavesStage,
            wind.wavesName.empty() ? "none" : wind.wavesName.c_str(),
            wind.wavesImage, view.shadows.wind.image, static_cast<unsigned>(cutout),
            static_cast<unsigned>(cutout && view.mainTreeAlphaRef.has_value()),
            surface->alphaRef, *alphaRef);
    }
}

// LEVELTREE <dev> <pip|main> <batches> <instances> <hash16> <zeroTriangles>.
// Digest fields come from the shared portable level_foliage helpers so the
// producer, adapters and observer agree byte for byte.
inline std::string formatTreeLine(uint32_t dev, bool pip, uint32_t zeroTriangles,
                                  const std::vector<level_view::TreeBatch>& trees) {
    std::string line = "LEVELTREE ";
    level_live::appendU32(line, dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    line.push_back(' ');
    level_live::appendU32(line, static_cast<uint32_t>(trees.size()));
    line.push_back(' ');
    level_live::appendU32(line, level_foliage::count(trees));
    line.push_back(' ');
    level_live::appendDigest(line, level_foliage::hash(trees));
    line.push_back(' ');
    level_live::appendU32(line, zeroTriangles);
    return line;
}

// LEVELSKY <dev> <pip|main> <17 uint32 lowercase hex8 words in
// sky[3] fogNear fog[3] fogFar sun[3] direction[3] ambient[3] order, pad
// fields excluded>, one row per accepted -level_atmosphere view, logged right
// after that view's LEVELTREE row. Each word is the float's IEEE bit pattern
// printed as %08x, the big-endian bit string the observer decodes with
// struct.unpack(">f", bytes.fromhex(word)). The values are the actual
// validated environment sample, never a fabricated default.
inline std::string formatSkyLine(uint32_t dev, bool pip, const level_view::Atmosphere& atmosphere) {
    const float* words[17] = {
        &atmosphere.sky[0], &atmosphere.sky[1], &atmosphere.sky[2],
        &atmosphere.fogNear,
        &atmosphere.fog[0], &atmosphere.fog[1], &atmosphere.fog[2],
        &atmosphere.fogFar,
        &atmosphere.sun[0], &atmosphere.sun[1], &atmosphere.sun[2],
        &atmosphere.direction[0], &atmosphere.direction[1], &atmosphere.direction[2],
        &atmosphere.ambient[0], &atmosphere.ambient[1], &atmosphere.ambient[2],
    };
    std::string line = "LEVELSKY ";
    level_live::appendU32(line, dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    for (const float* word : words) {
        uint32_t bits = 0;
        std::memcpy(&bits, word, sizeof(bits));
        char hex[9];
        std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
        line.push_back(' ');
        line += hex;
    }
    return line;
}

// LEVELGBMAT <dev> <pip|main> <firstOrdinal> <up to 16 space-separated hex8
// lower-case float words>: the ordered static material words of one sampled
// deferred view, chunked in dense draw-ordinal order (firstOrdinal is the
// draw ordinal of the chunk's first word). A word is the float's IEEE bit
// pattern printed as %08x, the same encoding the LEVELSKY and
// LEVELLIGHTDATA rows use.
constexpr size_t kStaticMaterialChunkWords = 16u;

inline void logStaticMaterial(uint32_t dev, bool pip, const std::vector<float>& words) {
    char hex[9];
    for (size_t offset = 0; offset < words.size(); offset += kStaticMaterialChunkWords) {
        std::string line = "LEVELGBMAT ";
        level_live::appendU32(line, dev);
        line.push_back(' ');
        line += pip ? "pip" : "main";
        line.push_back(' ');
        level_live::appendU32(line, static_cast<uint32_t>(offset));
        const size_t end = std::min(offset + kStaticMaterialChunkWords, words.size());
        for (size_t i = offset; i < end; ++i) {
            uint32_t bits = 0;
            std::memcpy(&bits, &words[i], sizeof(bits));
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
            line.push_back(' ');
            line += hex;
        }
        Msg("%s", line.c_str());
    }
}

// LEVELGBGLOSS <dev> <pip|main> <firstOrdinal> <records>: the ordered gloss
// bindings of one sampled deferred view, chunked in dense draw-ordinal order
// (firstOrdinal is the draw ordinal of the chunk's first record, decimal,
// 1..4 consecutive draw records per line). Each record is 8 lowercase hex8
// words - the mode word, the four image words, then the IEEE bit patterns of
// scale, dry and wet - space separated with no other tokens.
constexpr size_t kStaticGlossChunkDraws = 4u;

inline void logStaticGloss(uint32_t dev, bool pip, const std::vector<level_gloss::Binding>& bindings) {
    static_assert(sizeof(float) == sizeof(uint32_t), "gloss float words require 32-bit float");
    char hex[9];
    for (size_t offset = 0; offset < bindings.size(); offset += kStaticGlossChunkDraws) {
        std::string line = "LEVELGBGLOSS ";
        level_live::appendU32(line, dev);
        line.push_back(' ');
        line += pip ? "pip" : "main";
        line.push_back(' ');
        level_live::appendU32(line, static_cast<uint32_t>(offset));
        const size_t end = std::min(offset + kStaticGlossChunkDraws, bindings.size());
        for (size_t i = offset; i < end; ++i) {
            const level_gloss::Binding& b = bindings[i];
            uint32_t words[8] = {
                static_cast<uint32_t>(b.mode),
                b.images[0], b.images[1], b.images[2], b.images[3],
                0u, 0u, 0u,
            };
            std::memcpy(&words[5], &b.scale, sizeof(words[5]));
            std::memcpy(&words[6], &b.dry, sizeof(words[6]));
            std::memcpy(&words[7], &b.wet, sizeof(words[7]));
            for (uint32_t word : words) {
                std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(word));
                line.push_back(' ');
                line += hex;
            }
        }
        Msg("%s", line.c_str());
    }
}

// LEVELGBLEAF <dev> <main|pip> <drawOrdinal> <foliageNormal>: the foliage
// surface-normal image id of one Foliage gloss draw, both numbers unsigned
// decimal. One row per Foliage draw only, ascending draw-ordinal order.
inline void logStaticLeaf(uint32_t dev, bool pip, const std::vector<level_gloss::Binding>& bindings) {
    for (size_t i = 0; i < bindings.size(); ++i) {
        if (bindings[i].mode != level_gloss::Mode::Foliage)
            continue;
        std::string line = "LEVELGBLEAF ";
        level_live::appendU32(line, dev);
        line.push_back(' ');
        line += pip ? "pip" : "main";
        line.push_back(' ');
        level_live::appendU32(line, static_cast<uint32_t>(i));
        line.push_back(' ');
        level_live::appendU32(line, bindings[i].foliageNormal);
        Msg("%s", line.c_str());
    }
}

// LEVELGBDETAIL <dev> <pip|main> <drawOrdinal> <detailImage>
// <detailCorrection> <flatDetailScaleBits>: the static detail inputs of one
// gloss draw whose detailImage is not the unused sentinel, ascending
// draw-ordinal order. detailImage and detailCorrection are unsigned decimal
// (the unused sentinel prints as 4294967295); flatDetailScaleBits is the
// float's IEEE bit pattern printed as lowercase hex8.
inline void logStaticDetail(uint32_t dev, bool pip, const std::vector<level_gloss::Binding>& bindings) {
    static_assert(sizeof(float) == sizeof(uint32_t), "detail float word requires 32-bit float");
    char hex[9];
    for (size_t i = 0; i < bindings.size(); ++i) {
        const level_gloss::Binding& b = bindings[i];
        if (b.detailImage == level_gloss::unused)
            continue;
        uint32_t bits = 0;
        std::memcpy(&bits, &b.flatDetailScale, sizeof(bits));
        std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
        std::string line = "LEVELGBDETAIL ";
        level_live::appendU32(line, dev);
        line.push_back(' ');
        line += pip ? "pip" : "main";
        line.push_back(' ');
        level_live::appendU32(line, static_cast<uint32_t>(i));
        line.push_back(' ');
        level_live::appendU32(line, b.detailImage);
        line.push_back(' ');
        level_live::appendU32(line, b.detailCorrection);
        line.push_back(' ');
        line += hex;
        Msg("%s", line.c_str());
    }
}

// LEVELGBPOM <dev> <pip|main> <drawOrdinal> <mode> <heightImage>
// <parallaxHeightBits> <pomXBits> <pomYBits> <pomZBits> <pomWBits>: the
// static parallax inputs of one gloss draw whose parallax class is not
// None, in ascending draw-ordinal order. mode is the decimal parallax word
// (1 Classic, 2 Steep) and heightImage the decimal height catalog id; the
// five float words are IEEE bit patterns printed as lowercase hex8.
inline void logStaticPom(uint32_t dev, bool pip, const std::vector<level_gloss::Binding>& bindings) {
    static_assert(sizeof(float) == sizeof(uint32_t), "parallax float words require 32-bit float");
    char hex[9];
    for (size_t i = 0; i < bindings.size(); ++i) {
        const level_gloss::Binding& b = bindings[i];
        if (b.parallax == level_gloss::Parallax::None)
            continue;
        uint32_t bits[5];
        std::memcpy(&bits[0], &b.parallaxHeight, sizeof(bits[0]));
        for (int k = 0; k < 4; ++k)
            std::memcpy(&bits[1 + k], &b.pom[k], sizeof(bits[1 + k]));
        std::string line = "LEVELGBPOM ";
        level_live::appendU32(line, dev);
        line.push_back(' ');
        line += pip ? "pip" : "main";
        line.push_back(' ');
        level_live::appendU32(line, static_cast<uint32_t>(i));
        line.push_back(' ');
        level_live::appendU32(line, static_cast<uint32_t>(b.parallax));
        line.push_back(' ');
        level_live::appendU32(line, b.heightImage);
        for (uint32_t word : bits) {
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(word));
            line.push_back(' ');
            line += hex;
        }
        Msg("%s", line.c_str());
    }
}

// N7 M1 weather (D), sampled deferred views only, logged after LEVELGBPOM:
// LEVELWEATHER <dev> <main|pip> <generation> <clouds0or1> <timeHex> <windHex>
// <skyColorHex> <cloudColorHex> <skyHash0> <skyHash1> <cloudHash0> <cloudHash1>
// <domeVertexCount> <domeIndexCount>. Single spaces; unsigned decimal except
// lowercase hex8 words and hex16 hashes; absent cloud fields zero. No texture
// names or pointers are logged.
inline std::string formatWeatherLine(uint32_t dev, bool pip, const level_weather::Stream& stream) {
    static_assert(sizeof(float) == sizeof(uint32_t), "weather float words require 32-bit float");
    char hex[17];
    std::string line = "LEVELWEATHER ";
    level_live::appendU32(line, dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    line.push_back(' ');
    level_live::appendU32(line, stream.generation);
    line.push_back(' ');
    level_live::appendU32(line, stream.clouds ? 1u : 0u);
    uint32_t timeBits = 0;
    std::memcpy(&timeBits, &stream.time, sizeof(timeBits));
    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(timeBits));
    line.push_back(' ');
    line += hex;
    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(stream.wind));
    line.push_back(' ');
    line += hex;
    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(stream.sky.color));
    line.push_back(' ');
    line += hex;
    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(stream.dome.color));
    line.push_back(' ');
    line += hex;
    for (int i = 0; i < 2; ++i) {
        line.push_back(' ');
        if (stream.sky.images[i]) {
            std::snprintf(hex, sizeof(hex), "%016llx",
                static_cast<unsigned long long>(stream.sky.images[i]->hash));
            line += hex;
        } else {
            line += "0000000000000000";
        }
    }
    for (int i = 0; i < 2; ++i) {
        line.push_back(' ');
        if (stream.clouds && stream.dome.images[i]) {
            std::snprintf(hex, sizeof(hex), "%016llx",
                static_cast<unsigned long long>(stream.dome.images[i]->hash));
            line += hex;
        } else {
            line += "0000000000000000";
        }
    }
    line.push_back(' ');
    level_live::appendU32(line, static_cast<uint32_t>(stream.dome.vertices.size()));
    line.push_back(' ');
    level_live::appendU32(line, static_cast<uint32_t>(stream.dome.indices.size()));
    return line;
}

// LEVELWEATHERWVP <dev> <main|pip> <sky|clouds> <16 hex8 float words>: the
// row-vector WVP of one weather layer, sky then clouds when active.
// LEVELENV <dev> <pip|main> <env0hash16> <env1hash16>: the FNV-1a64 hashes
// of the two ambient environment cubes, 16 lowercase hex words exactly as in
// LEVELWEATHER. Sampled deferred views only, one row right after the last
// LEVELWEATHERWVP row of the same view. No texture names or pointers.
// N7 M1 deferred env (D) by Muse Spark (Meta, T3 Code).
inline std::string formatEnvLine(uint32_t dev, bool pip, const level_weather::Stream& stream) {
    char hex[17];
    std::string line = "LEVELENV ";
    level_live::appendU32(line, dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    for (int i = 0; i < 2; ++i) {
        line.push_back(' ');
        if (stream.environment[i]) {
            std::snprintf(hex, sizeof(hex), "%016llx",
                static_cast<unsigned long long>(stream.environment[i]->hash));
            line += hex;
        } else {
            line += "0000000000000000";
        }
    }
    return line;
}

// LEVELBRDF <dev> <pip|main> <8 lowercase hex8 words: response[4] then
// sun[4]>. Each word is the float's IEEE bit pattern printed as %08x. One
// row per accepted deferred view, sampled views only, logged right after
// that view's LEVELENV row. No new marker in any other mode.
// N7 M1 deferred direct (D) by Muse Spark (Meta, T3 Code).
inline std::string formatBrdfLine(uint32_t dev, bool pip, const level_lighting::Direct& direct) {
    static_assert(sizeof(float) == sizeof(uint32_t), "direct float words require 32-bit float");
    const float* words[8] = {
        &direct.response[0], &direct.response[1], &direct.response[2], &direct.response[3],
        &direct.sun[0], &direct.sun[1], &direct.sun[2], &direct.sun[3],
    };
    std::string line = "LEVELBRDF ";
    level_live::appendU32(line, dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    char hex[9];
    for (const float* word : words) {
        uint32_t bits = 0;
        std::memcpy(&bits, word, sizeof(bits));
        std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
        line.push_back(' ');
        line += hex;
    }
    return line;
}

inline void logWeatherWvp(uint32_t dev, bool pip, const char* layer, const float wvp[16]) {
    static_assert(sizeof(float) == sizeof(uint32_t), "weather WVP words require 32-bit float");
    char hex[9];
    std::string line = "LEVELWEATHERWVP ";
    level_live::appendU32(line, dev);
    line.push_back(' ');
    line += pip ? "pip" : "main";
    line.push_back(' ');
    line += layer;
    for (int i = 0; i < 16; ++i) {
        uint32_t bits = 0;
        std::memcpy(&bits, &wvp[i], sizeof(bits));
        std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
        line.push_back(' ');
        line += hex;
    }
    Msg("%s", line.c_str());
}

inline void beginGBuffer() {
    initOnce();
    State& s = state();
    s.draws.clear();
    s.trees.clear();
    s.staticMaterial.clear();
    s.staticGloss.clear();
    s.staticArefPasses.clear();
    level_model_bridge::resetView();
    // N7 M4 primary HUD equipment (B): the equipment scratch resets at the
    // same view start.
    level_equipment_bridge::resetView();
    s.progressive.reset();
    s.progressiveCount = 0;
    s.zeroTriangles = 0;
    s.collecting = false;
    s.open = false;
    s.surfaceActive = false;
    s.foliageActive = false;
    s.atmosphereActive = false;
    if (!s.enabled || s.failed) return;
    if (s.surfaceRequested && !level_surface::instance().ready) {
        fail("level_surface_not_ready");
        return;
    }
    if (s.foliageRequested && !level_surface::instance().foliage) {
        fail("level_foliage_catalog_missing");
        return;
    }
    s.surfaceActive = s.surfaceRequested;
    s.foliageActive = s.foliageRequested;
    s.atmosphereActive = s.atmosphereRequested;
    s.open = true;
    s.collecting = true;
}

inline bool ensureSampleDirectory(uint32_t play, std::wstring& full) {
    State& s = state();
    if (!s.rootCreated) {
        if (!CreateDirectoryW(s.root.c_str(), nullptr)) {
            char token[64];
            std::snprintf(token, sizeof(token), "create_directory_failed_%u", static_cast<unsigned>(GetLastError()));
            fail(token);
            return false;
        }
        s.rootCreated = true;
    }

    for (uint32_t i = 0; i < s.createdCount; ++i) {
        if (s.createdPlays[i] == play) {
            full = s.root + L"\\f" + std::to_wstring(play);
            return true;
        }
    }

    full = s.root + L"\\f" + std::to_wstring(play);
    if (!CreateDirectoryW(full.c_str(), nullptr)) {
        char token[64];
        std::snprintf(token, sizeof(token), "create_directory_failed_%u", static_cast<unsigned>(GetLastError()));
        fail(token);
        return false;
    }
    if (s.createdCount >= level_live::kMaxSampleFrames) {
        fail("sample_directory_overflow");
        return false;
    }
    s.createdPlays[s.createdCount++] = play;
    return true;
}

// N7 M2 sun harvest handoff (D): per-view result built by
// level_shadow_bridge::harvest and moved into commit. pending counts the
// unbatched tree-shader singleton leaves per cascade: counted, never
// submitted, consuming no ordinal.
struct SunInput {
    level_shadow::Stream stream{};
    uint32_t pending[3] = {};
    // N7 M4 level receiver (C): the adapted sun matrices of the same view,
    // filled by the same consume after the genuine cascades were calculated.
    level_receiver::Stream receiver{};
    // N7 M4 fx wallmarks (D): the passive mapWmark harvest of the same view,
    // filled after the same consume when the exact -level_fx arm is live.
    level_wallmark::Stream wallmarks{};
    level_particles::Stream particles{};
    // N7 M4 fx priority-one static forward: passive harvest of the same view.
    level_forward::Stream forward{};
    // N7 M4 emissive: passive mapEmissive harvest of the same view.
    level_emissive::Stream emissive{};
    // N7 M4 transparent: passive mapSorted/mapDistort harvest of the same view.
    level_transparent::Stream transparent{};
    // N7 M4 meadow: LOD replicas plus sibling grass batches of the same view.
    level_meadow::Stream meadow{};
    // N7 M4 local lights: one volume per shadowed local light of the same
    // view, harvested after the meadow stream by level_local_bridge.h.
    level_local::Stream local{};
};

// N7 M2 sun rows (D): after a successful enqueue, an armed playback view
// with an active stream logs exactly three LEVELSUN rows, cascades 0..2 in
// order, decimal counters then the 16 raw transform words as lowercase hex.
// A sampled view then logs one LEVELSUNWIND row after the three: the stream wind image id in
// decimal followed by the 9 raw wind words (direction, velocity, anim xyz, setup xyzw) as lowercase hex, in that order.
// N7 M4 level receiver (C): the same sampled view then logs the LEVELRECV
// rows of its receiver stream - cascades 0..2 in order, the volume matrix then
// the shadow matrix of each cascade, each row carrying the 16 raw matrix words
// as lowercase hex8 exactly like LEVELSUN.
inline void logSunAccepted(
    uint32_t dev,
    uint32_t play,
    bool pip,
    const level_shadow::Stream& stream,
    const level_receiver::Stream& receiver,
    const uint32_t pending[3],
    const level_wallmark::Stream& wallmarks,
    const level_particles::Stream& particles,
    const level_forward::Stream& forward,
    const level_emissive::Stream& emissive,
    const level_transparent::Stream& transparent,
    const level_meadow::Stream& meadow,
    const level_local::Stream& local,
    const level_skin::Stream& equipment,
    bool sampled) {
    for (uint32_t c = 0; r5_diag_gate::frameLog() && c < 3u; ++c) {
        const level_shadow::Cascade& cascade = stream.cascades[c];
        std::string line = "LEVELSUN ";
        level_live::appendU32(line, dev);
        line.push_back(' ');
        level_live::appendU32(line, play);
        line.push_back(' ');
        line += pip ? "pip" : "main";
        line.push_back(' ');
        level_live::appendU32(line, c);
        line.push_back(' ');
        level_live::appendU32(line, static_cast<uint32_t>(cascade.statics.size()));
        line.push_back(' ');
        level_live::appendU32(line, cascade.treeBatches);
        line.push_back(' ');
        level_live::appendU32(line, cascade.treeInstances);
        line.push_back(' ');
        level_live::appendU32(line, cascade.dynamic);
        line.push_back(' ');
        level_live::appendU32(line, pending[c]);
        uint32_t words[16] = {};
        static_assert(sizeof(words) == sizeof(cascade.transform), "sun row must copy 16 transform words");
        std::memcpy(words, cascade.transform, sizeof(words));
        char hex[9];
        for (uint32_t w = 0; w < 16u; ++w) {
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(words[w]));
            line.push_back(' ');
            line += hex;
        }
        Msg("%s", line.c_str());
    }
    if (sampled) {
        std::string windLine = "LEVELSUNWIND ";
        level_live::appendU32(windLine, dev);
        windLine.push_back(' ');
        level_live::appendU32(windLine, play);
        windLine.push_back(' ');
        windLine += pip ? "pip" : "main";
        windLine.push_back(' ');
        level_live::appendU32(windLine, stream.wind.image);
        const float windWords[9] = {
            stream.wind.direction, stream.wind.velocity,
            stream.wind.anim[0], stream.wind.anim[1], stream.wind.anim[2],
            stream.wind.setup[0], stream.wind.setup[1], stream.wind.setup[2], stream.wind.setup[3],
        };
        char hex[9];
        for (uint32_t w = 0; w < 9u; ++w) {
            uint32_t bits = 0;
            static_assert(sizeof(bits) == sizeof(windWords[w]), "wind row must copy one word at a time");
            std::memcpy(&bits, &windWords[w], sizeof(bits));
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
            windLine.push_back(' ');
            windLine += hex;
        }
        Msg("%s", windLine.c_str());
        // N7 M4 level receiver (C): one LEVELRECV row for the volume matrix and
        // one for the final shadow matrix of every cascade, cascade order, right
        // after this view's LEVELSUNWIND row.
        for (uint32_t c = 0; c < 3u; ++c) {
            for (uint32_t row = 0; row < 2u; ++row) {
                const float* words = row == 0u ? receiver.volume[c] : receiver.shadow[c];
                std::string matrixLine = "LEVELRECV ";
                level_live::appendU32(matrixLine, dev);
                matrixLine.push_back(' ');
                level_live::appendU32(matrixLine, play);
                matrixLine.push_back(' ');
                matrixLine += pip ? "pip" : "main";
                matrixLine.push_back(' ');
                level_live::appendU32(matrixLine, c);
                matrixLine.push_back(' ');
                matrixLine += row == 0u ? "volume" : "shadow";
                for (uint32_t w = 0; w < 16u; ++w) {
                    uint32_t bits = 0;
                    static_assert(sizeof(bits) == sizeof(words[w]), "receiver row must copy one word at a time");
                    std::memcpy(&bits, &words[w], sizeof(bits));
                    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
                    matrixLine.push_back(' ');
                    matrixLine += hex;
                }
                Msg("%s", matrixLine.c_str());
            }
        }
    }
    // N7 M4 fx wallmarks (D): one sampled-only LEVELWMARK row after this
    // view's LEVELRECV rows - dev, play, main|pip, draw count and the six
    // raw eye/direction float words as lowercase hex8 - then one
    // LEVELWMARKDRAW row per draw in Draw order with the 14 raw words:
    // ordinal visual material vb ib stride baseVertex vertexCount firstIndex
    // indexCount image uvOffset, the raw distance2 bits and the raw signed
    // lod bits. Without the fx arm the stream stays inactive and no row
    // appears; every other grammar is unchanged.
    if (sampled && wallmarks.active) {
        std::string wmarkLine = "LEVELWMARK ";
        level_live::appendU32(wmarkLine, dev);
        wmarkLine.push_back(' ');
        level_live::appendU32(wmarkLine, play);
        wmarkLine.push_back(' ');
        wmarkLine += pip ? "pip" : "main";
        wmarkLine.push_back(' ');
        level_live::appendU32(wmarkLine, static_cast<uint32_t>(wallmarks.draws.size()));
        char hex[9];
        const float eyeWords[6] = {
            wallmarks.eye[0], wallmarks.eye[1], wallmarks.eye[2],
            wallmarks.direction[0], wallmarks.direction[1], wallmarks.direction[2],
        };
        for (uint32_t w = 0; w < 6u; ++w) {
            uint32_t bits = 0;
            static_assert(sizeof(bits) == sizeof(eyeWords[w]), "wmark row must copy one word at a time");
            std::memcpy(&bits, &eyeWords[w], sizeof(bits));
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
            wmarkLine.push_back(' ');
            wmarkLine += hex;
        }
        Msg("%s", wmarkLine.c_str());
        for (const level_wallmark::Draw& d : wallmarks.draws) {
            std::string drawLine = "LEVELWMARKDRAW ";
            level_live::appendU32(drawLine, dev);
            drawLine.push_back(' ');
            level_live::appendU32(drawLine, play);
            drawLine.push_back(' ');
            drawLine += pip ? "pip" : "main";
            const uint32_t fields[12] = {
                d.ordinal, d.visual, d.material, d.vb, d.ib, d.stride,
                d.baseVertex, d.vertexCount, d.firstIndex, d.indexCount,
                d.image, d.uvOffset,
            };
            for (uint32_t w = 0; w < 12u; ++w) {
                std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(fields[w]));
                drawLine.push_back(' ');
                drawLine += hex;
            }
            uint32_t distanceBits = 0;
            static_assert(sizeof(distanceBits) == sizeof(d.distance2), "wmark draw row must copy the distance word");
            std::memcpy(&distanceBits, &d.distance2, sizeof(distanceBits));
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(distanceBits));
            drawLine.push_back(' ');
            drawLine += hex;
            uint32_t lodBits = 0;
            static_assert(sizeof(lodBits) == sizeof(d.lod), "wmark draw row must copy the signed lod word");
            std::memcpy(&lodBits, &d.lod, sizeof(lodBits));
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(lodBits));
            drawLine.push_back(' ');
            drawLine += hex;
            Msg("%s", drawLine.c_str());
        }
    }
    if (sampled && particles.active) {
        std::string particleLine = "LEVELPART ";
        level_live::appendU32(particleLine, dev);
        particleLine.push_back(' ');
        level_live::appendU32(particleLine, play);
        particleLine.push_back(' ');
        particleLine += pip ? "pip" : "main";
        particleLine.push_back(' ');
        level_live::appendU32(
            particleLine, static_cast<uint32_t>(particles.draws.size()));
        char hex[9];
        for (const float word : particles.fogPlane) {
            uint32_t bits = 0;
            static_assert(sizeof(bits) == sizeof(word), "particle fog row must copy one word");
            std::memcpy(&bits, &word, sizeof(bits));
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
            particleLine.push_back(' ');
            particleLine += hex;
        }
        Msg("%s", particleLine.c_str());
        for (const level_particles::Draw& draw : particles.draws) {
            std::string drawLine = "LEVELPARTDRAW ";
            level_live::appendU32(drawLine, dev);
            drawLine.push_back(' ');
            level_live::appendU32(drawLine, play);
            drawLine.push_back(' ');
            drawLine += pip ? "pip" : "main";
            drawLine.push_back(' ');
            level_live::appendU32(
                drawLine, static_cast<uint32_t>(draw.phase));
            drawLine.push_back(' ');
            level_live::appendU32(drawLine, draw.ordinal);
            drawLine.push_back(' ');
            level_live::appendU32(
                drawLine, static_cast<uint32_t>(draw.blend));
            drawLine.push_back(' ');
            level_live::appendU32(
                drawLine, static_cast<uint32_t>(draw.vertices.size() / 4u));
            drawLine.push_back(' ');
            const uint64_t imageHash = draw.image->hash;
            std::snprintf(hex, sizeof(hex), "%08x",
                static_cast<unsigned>(imageHash >> 32));
            drawLine += hex;
            std::snprintf(hex, sizeof(hex), "%08x",
                static_cast<unsigned>(imageHash));
            drawLine += hex;
            drawLine.push_back(' ');
            const uint64_t vertexHash = level_particles::hashVertices(draw.vertices);
            std::snprintf(hex, sizeof(hex), "%08x",
                static_cast<unsigned>(vertexHash >> 32));
            drawLine += hex;
            std::snprintf(hex, sizeof(hex), "%08x",
                static_cast<unsigned>(vertexHash));
            drawLine += hex;
            Msg("%s", drawLine.c_str());
        }
    }
    // N7 M4 fx priority-one static forward (D): one sampled-only LEVELFORWARD
    // row after all LEVELPART rows of this view - dev, play, main|pip, draw
    // count, heightFog and the nine raw lighting words (ambient[3],
    // hemi[3], sunDirection[3]) as lowercase hex8 in field order - followed by
    // one LEVELFORWARDDRAW row per draw in Draw order: dev play view ordinal
    // kind visual material vb ib stride baseVertex vertexCount firstIndex
    // indexCount image uvOffset and the signed decimal lod. Without the fx arm
    // the stream stays inactive and no row appears; every other grammar is
    // unchanged.
    if (sampled && forward.active) {
        std::string forwardLine = "LEVELFORWARD ";
        level_live::appendU32(forwardLine, dev);
        forwardLine.push_back(' ');
        level_live::appendU32(forwardLine, play);
        forwardLine.push_back(' ');
        forwardLine += pip ? "pip" : "main";
        forwardLine.push_back(' ');
        level_live::appendU32(forwardLine, static_cast<uint32_t>(forward.draws.size()));
        forwardLine.push_back(' ');
        level_live::appendU32(forwardLine, forward.heightFog ? 1u : 0u);
        char hex[9];
        const float words[9] = {
            forward.ambient[0], forward.ambient[1], forward.ambient[2],
            forward.hemi[0], forward.hemi[1], forward.hemi[2],
            forward.sunDirection[0], forward.sunDirection[1], forward.sunDirection[2],
        };
        for (const float word : words) {
            uint32_t bits = 0;
            static_assert(sizeof(bits) == sizeof(word), "forward row must copy one word");
            std::memcpy(&bits, &word, sizeof(bits));
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
            forwardLine.push_back(' ');
            forwardLine += hex;
        }
        Msg("%s", forwardLine.c_str());
        for (const level_forward::Draw& d : forward.draws) {
            std::string drawLine = "LEVELFORWARDDRAW ";
            level_live::appendU32(drawLine, dev);
            drawLine.push_back(' ');
            level_live::appendU32(drawLine, play);
            drawLine.push_back(' ');
            drawLine += pip ? "pip" : "main";
            drawLine.push_back(' ');
            const uint32_t fields[13] = {
                d.geometry.ordinal, static_cast<uint32_t>(d.kind), d.geometry.visual,
                d.geometry.material, d.geometry.vb, d.geometry.ib, d.geometry.stride,
                d.geometry.baseVertex, d.geometry.vertexCount, d.geometry.firstIndex,
                d.geometry.indexCount, d.geometry.image, d.geometry.uvOffset,
            };
            for (uint32_t w = 0; w < 13u; ++w) {
                level_live::appendU32(drawLine, fields[w]);
                drawLine.push_back(' ');
            }
            drawLine += std::to_string(static_cast<long long>(d.geometry.lod));
            Msg("%s", drawLine.c_str());
        }
        // N7 M4 water inputs (sampled, after every LEVELFORWARDDRAW row): one
        // LEVELWATER row - dev, play, main|pip, underground 0|1 and the Water
        // draw count - then one LEVELWATERDRAW row per Water draw in Draw order:
        // dev play view original-ordinal and the FNV-1a64 hashes of t6..t9
        // (normal, noise, rain, caustics) as lowercase hex16 digests.
        uint32_t waterCount = 0;
        for (const level_forward::Draw& d : forward.draws) {
            if (d.kind == level_forward::Kind::Water)
                ++waterCount;
        }
        std::string waterLine = "LEVELWATER ";
        level_live::appendU32(waterLine, dev);
        waterLine.push_back(' ');
        level_live::appendU32(waterLine, play);
        waterLine.push_back(' ');
        waterLine += pip ? "pip" : "main";
        waterLine.push_back(' ');
        level_live::appendU32(waterLine, forward.underground ? 1u : 0u);
        waterLine.push_back(' ');
        level_live::appendU32(waterLine, waterCount);
        Msg("%s", waterLine.c_str());
        for (const level_forward::Draw& d : forward.draws) {
            if (d.kind != level_forward::Kind::Water)
                continue;
            std::string waterDraw = "LEVELWATERDRAW ";
            level_live::appendU32(waterDraw, dev);
            waterDraw.push_back(' ');
            level_live::appendU32(waterDraw, play);
            waterDraw.push_back(' ');
            waterDraw += pip ? "pip" : "main";
            waterDraw.push_back(' ');
            level_live::appendU32(waterDraw, d.geometry.ordinal);
            for (const auto& image : d.waterImages) {
                waterDraw.push_back(' ');
                level_live::appendDigest(waterDraw, image ? image->hash : 0u);
            }
            Msg("%s", waterDraw.c_str());
        }
        // N7 M4 sky rotation (sampled): one LEVELWATERSKY row after this view's
        // complete LEVELWATERDRAW series, zero draws included - dev, play,
        // main|pip and the raw forward.skyRotation float bits as lowercase hex8.
        std::string skyLine = "LEVELWATERSKY ";
        level_live::appendU32(skyLine, dev);
        skyLine.push_back(' ');
        level_live::appendU32(skyLine, play);
        skyLine.push_back(' ');
        skyLine += pip ? "pip" : "main";
        skyLine.push_back(' ');
        uint32_t skyBits = 0;
        static_assert(sizeof(skyBits) == sizeof(forward.skyRotation), "sky row must copy one word");
        std::memcpy(&skyBits, &forward.skyRotation, sizeof(skyBits));
        char skyHex[9];
        std::snprintf(skyHex, sizeof(skyHex), "%08x", static_cast<unsigned>(skyBits));
        skyLine += skyHex;
        Msg("%s", skyLine.c_str());
        // N7 M4 emissive (D): one sampled-only LEVEL_EMIT row after this view's
        // LEVELWATERSKY row - dev, play, main|pip, draw count and the raw
        // affects bits as lowercase hex8 - followed by one LEVEL_EMIT_DRAW row
        // per draw in Draw order: dev play view ordinal mode influences type
        // child firstIndex indexCount vertices vbRows ibIndices, the raw lod
        // bits as lowercase hex8 and the mesh and base hashes as lowercase
        // hex16. Decimal counters, no paths.
        if (emissive.active) {
            std::string emitLine = "LEVEL_EMIT ";
            level_live::appendU32(emitLine, dev);
            emitLine.push_back(' ');
            level_live::appendU32(emitLine, play);
            emitLine.push_back(' ');
            emitLine += pip ? "pip" : "main";
            emitLine.push_back(' ');
            level_live::appendU32(emitLine, static_cast<uint32_t>(emissive.draws.size()));
            emitLine.push_back(' ');
            uint32_t affectsBits = 0;
            static_assert(sizeof(affectsBits) == sizeof(emissive.affects), "emit row must copy one word");
            std::memcpy(&affectsBits, &emissive.affects, sizeof(affectsBits));
            char emitHex[9];
            std::snprintf(emitHex, sizeof(emitHex), "%08x", static_cast<unsigned>(affectsBits));
            emitLine += emitHex;
            Msg("%s", emitLine.c_str());
            for (const level_emissive::Draw& d : emissive.draws) {
                const level_shadow_model::Draw& g = d.geometry;
                std::string drawLine = "LEVEL_EMIT_DRAW ";
                level_live::appendU32(drawLine, dev);
                drawLine.push_back(' ');
                level_live::appendU32(drawLine, play);
                drawLine.push_back(' ');
                drawLine += pip ? "pip" : "main";
                drawLine.push_back(' ');
                level_live::appendU32(drawLine, g.ordinal);
                drawLine.push_back(' ');
                level_live::appendU32(drawLine, static_cast<uint32_t>(d.mode));
                drawLine.push_back(' ');
                level_live::appendU32(drawLine, g.mesh->influences);
                drawLine.push_back(' ');
                level_live::appendU32(drawLine, g.type);
                drawLine.push_back(' ');
                level_live::appendU32(drawLine, g.child);
                drawLine.push_back(' ');
                level_live::appendU32(drawLine, g.first);
                drawLine.push_back(' ');
                level_live::appendU32(drawLine, g.count);
                drawLine.push_back(' ');
                level_live::appendU32(drawLine, g.vertices);
                drawLine.push_back(' ');
                level_live::appendU32(drawLine, static_cast<uint32_t>(g.mesh->vb.size()));
                drawLine.push_back(' ');
                level_live::appendU32(drawLine, static_cast<uint32_t>(g.mesh->ib.size()));
                drawLine.push_back(' ');
                uint32_t lodBits = 0;
                static_assert(sizeof(lodBits) == sizeof(g.lod), "emit draw row must copy one word");
                std::memcpy(&lodBits, &g.lod, sizeof(lodBits));
                char hex[9];
                std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(lodBits));
                drawLine += hex;
                drawLine.push_back(' ');
                level_live::appendDigest(drawLine, g.mesh->hash);
                drawLine.push_back(' ');
                level_live::appendDigest(drawLine, d.base ? d.base->hash : 0u);
                Msg("%s", drawLine.c_str());
            }
        }
        // N7 M4 transparent (D): one sampled-only LEVELTRANS row after this
        // view's LEVEL_EMIT_DRAW rows - dev, play, main|pip, the sorted and
        // distort draw counts and the raw affects bits as lowercase hex8 -
        // followed by one LEVELTRANSDRAW row per draw in list order: dev,
        // play, view, phase 2|3, ordinal, family, type, influences,
        // child-or-visual, firstIndex, indexCount, vertices, the raw lod bits
        // as lowercase hex8, the mesh/normal/base/cube hashes as lowercase
        // hex16 with 0 when absent, and the raw hemi/sun bits as lowercase
        // hex8. The Lightmap type is the catalog entry type of its level
        // visual, never the material word; lodBits is always the outer draw
        // word, never the wallmark window. No paths appear in any row.
        if (sampled && transparent.active) {
            std::string transLine = "LEVELTRANS ";
            level_live::appendU32(transLine, dev);
            transLine.push_back(' ');
            level_live::appendU32(transLine, play);
            transLine.push_back(' ');
            transLine += pip ? "pip" : "main";
            transLine.push_back(' ');
            level_live::appendU32(transLine, static_cast<uint32_t>(transparent.sorted.size()));
            transLine.push_back(' ');
            level_live::appendU32(transLine, static_cast<uint32_t>(transparent.distort.size()));
            transLine.push_back(' ');
            uint32_t transAffects = 0;
            static_assert(sizeof(transAffects) == sizeof(transparent.affects), "trans row must copy one word");
            std::memcpy(&transAffects, &transparent.affects, sizeof(transAffects));
            char transHex[9];
            std::snprintf(transHex, sizeof(transHex), "%08x", static_cast<unsigned>(transAffects));
            transLine += transHex;
            Msg("%s", transLine.c_str());
            const level_catalog::Catalog& transCat = level_catalog::instance();
            auto logTransList = [&](const std::vector<level_transparent::Draw>& draws, uint32_t phase) {
                for (const level_transparent::Draw& d : draws) {
                    const bool lightmap = (d.family == level_transparent::Family::Lightmap);
                    const level_shadow_model::Draw& g = d.model;
                    uint32_t type = g.type;
                    uint32_t influences = 0;
                    uint32_t childOrVisual = 0;
                    uint32_t firstIndex = 0;
                    uint32_t indexCount = 0;
                    uint32_t vertices = 0;
                    uint64_t meshHash = 0;
                    uint64_t normalHash = 0;
                    uint64_t baseHash = 0;
                    uint64_t cubeHash = 0;
                    if (lightmap) {
                        const level_catalog::VisualEntry* visual = transCat.findVisual(d.level.visual);
                        type = (visual != nullptr) ? visual->type : 0u;
                        childOrVisual = d.level.visual;
                        firstIndex = d.level.firstIndex;
                        indexCount = d.level.indexCount;
                        vertices = d.level.vertexCount;
                    } else {
                        influences = g.mesh ? g.mesh->influences : 0u;
                        childOrVisual = g.child;
                        firstIndex = g.first;
                        indexCount = g.count;
                        vertices = g.vertices;
                        meshHash = g.mesh ? g.mesh->hash : 0u;
                        normalHash = d.normals ? d.normals->hash : 0u;
                        baseHash = d.base ? d.base->hash : 0u;
                        cubeHash = d.cube ? d.cube->hash : 0u;
                    }
                    std::string transDraw = "LEVELTRANSDRAW ";
                    level_live::appendU32(transDraw, dev);
                    transDraw.push_back(' ');
                    level_live::appendU32(transDraw, play);
                    transDraw.push_back(' ');
                    transDraw += pip ? "pip" : "main";
                    transDraw.push_back(' ');
                    level_live::appendU32(transDraw, phase);
                    transDraw.push_back(' ');
                    level_live::appendU32(transDraw, d.ordinal);
                    transDraw.push_back(' ');
                    level_live::appendU32(transDraw, static_cast<uint32_t>(d.family));
                    transDraw.push_back(' ');
                    level_live::appendU32(transDraw, type);
                    transDraw.push_back(' ');
                    level_live::appendU32(transDraw, influences);
                    transDraw.push_back(' ');
                    level_live::appendU32(transDraw, childOrVisual);
                    transDraw.push_back(' ');
                    level_live::appendU32(transDraw, firstIndex);
                    transDraw.push_back(' ');
                    level_live::appendU32(transDraw, indexCount);
                    transDraw.push_back(' ');
                    level_live::appendU32(transDraw, vertices);
                    transDraw.push_back(' ');
                    uint32_t lodBits = 0;
                    static_assert(sizeof(lodBits) == sizeof(d.lod), "trans draw row must copy one word");
                    std::memcpy(&lodBits, &d.lod, sizeof(lodBits));
                    char hex[9];
                    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(lodBits));
                    transDraw += hex;
                    transDraw.push_back(' ');
                    level_live::appendDigest(transDraw, meshHash);
                    transDraw.push_back(' ');
                    level_live::appendDigest(transDraw, normalHash);
                    transDraw.push_back(' ');
                    level_live::appendDigest(transDraw, baseHash);
                    transDraw.push_back(' ');
                    level_live::appendDigest(transDraw, cubeHash);
                    transDraw.push_back(' ');
                    uint32_t hemiBits = 0;
                    static_assert(sizeof(hemiBits) == sizeof(d.hemi), "trans draw row must copy one word");
                    std::memcpy(&hemiBits, &d.hemi, sizeof(hemiBits));
                    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(hemiBits));
                    transDraw += hex;
                    transDraw.push_back(' ');
                    uint32_t sunBits = 0;
                    static_assert(sizeof(sunBits) == sizeof(d.sun), "trans draw row must copy one word");
                    std::memcpy(&sunBits, &d.sun, sizeof(sunBits));
                    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(sunBits));
                    transDraw += hex;
                    Msg("%s", transDraw.c_str());
                }
            };
            logTransList(transparent.sorted, 2u);
            logTransList(transparent.distort, 3u);
        }
    }
    // N7 M4 meadow (D): one sampled-only LEVELMEADOW row after this view's
    // LEVELTRANSDRAW rows - dev, play, main|pip, the lod group and grass
    // batch counts and the raw alphaRef/gloss/align bits as lowercase hex8 -
    // followed by one LEVELMLOD row per lod group (dev, main|pip, ordinal,
    // quads, the FNV-1a64 of the tight vertex words and the base/hemi image
    // hashes as lowercase hex16) and one LEVELMGRASS row per grass batch
    // (dev, main|pip, ordinal, object, mesh vertex/index counts, instance
    // count, the FNV-1a64 of the tight instance words and the mesh/base image
    // hashes as lowercase hex16). No paths appear in any row.
    if (sampled && meadow.active) {
        std::string meadowLine = "LEVELMEADOW ";
        level_live::appendU32(meadowLine, dev);
        meadowLine.push_back(' ');
        level_live::appendU32(meadowLine, play);
        meadowLine.push_back(' ');
        meadowLine += pip ? "pip" : "main";
        meadowLine.push_back(' ');
        level_live::appendU32(meadowLine, static_cast<uint32_t>(meadow.lods.size()));
        meadowLine.push_back(' ');
        level_live::appendU32(meadowLine, static_cast<uint32_t>(meadow.batches.size()));
        char hex[9];
        const float scalarWords[3] = {meadow.alphaRef, meadow.gloss, meadow.align};
        for (const float word : scalarWords) {
            uint32_t bits = 0;
            static_assert(sizeof(bits) == sizeof(word), "meadow row must copy one word");
            std::memcpy(&bits, &word, sizeof(bits));
            std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
            meadowLine.push_back(' ');
            meadowLine += hex;
        }
        Msg("%s", meadowLine.c_str());
        constexpr std::uint64_t kMeadowFnvBasis = 14695981039346656037ULL;
        constexpr std::uint64_t kMeadowFnvPrime = 1099511628211ULL;
        auto hashFloat = [&](std::uint64_t state, float word) {
            std::uint32_t bits = 0;
            std::memcpy(&bits, &word, sizeof(bits));
            for (int b = 0; b < 4; ++b) {
                state ^= static_cast<std::uint64_t>((bits >> (8 * b)) & 0xFFu);
                state *= kMeadowFnvPrime;
            }
            return state;
        };
        auto hashWord32 = [&](std::uint64_t state, std::uint32_t word) {
            for (int b = 0; b < 4; ++b) {
                state ^= static_cast<std::uint64_t>((word >> (8 * b)) & 0xFFu);
                state *= kMeadowFnvPrime;
            }
            return state;
        };
        const char* meadowView = pip ? "pip" : "main";
        for (size_t li = 0; li < meadow.lods.size(); ++li) {
            const level_meadow::Lod& lod = meadow.lods[li];
            std::uint64_t vs = kMeadowFnvBasis;
            for (const level_meadow::LodVertex& v : lod.vertices) {
                for (float w : v.p0) vs = hashFloat(vs, w);
                for (float w : v.p1) vs = hashFloat(vs, w);
                for (float w : v.n0) vs = hashFloat(vs, w);
                for (float w : v.n1) vs = hashFloat(vs, w);
                vs = hashWord32(vs, v.sunAf);
                for (float w : v.t0) vs = hashFloat(vs, w);
                for (float w : v.t1) vs = hashFloat(vs, w);
                vs = hashWord32(vs, v.rgbh0);
                vs = hashWord32(vs, v.rgbh1);
            }
            std::string lodLine = "LEVELMLOD ";
            level_live::appendU32(lodLine, dev);
            lodLine.push_back(' ');
            lodLine += meadowView;
            lodLine.push_back(' ');
            level_live::appendU32(lodLine, static_cast<uint32_t>(li));
            lodLine.push_back(' ');
            level_live::appendU32(lodLine, static_cast<uint32_t>(lod.vertices.size() / 4u));
            lodLine.push_back(' ');
            level_live::appendDigest(lodLine, vs);
            lodLine.push_back(' ');
            level_live::appendDigest(lodLine, lod.base ? lod.base->hash : 0u);
            lodLine.push_back(' ');
            level_live::appendDigest(lodLine, lod.hemi ? lod.hemi->hash : 0u);
            Msg("%s", lodLine.c_str());
        }
        for (size_t bi = 0; bi < meadow.batches.size(); ++bi) {
            const level_meadow::Grass& batch = meadow.batches[bi];
            std::uint64_t is = kMeadowFnvBasis;
            for (const level_meadow::Instance& in : batch.instances) {
                for (float w : in.data) is = hashFloat(is, w);
            }
            std::string grassLine = "LEVELMGRASS ";
            level_live::appendU32(grassLine, dev);
            grassLine.push_back(' ');
            grassLine += meadowView;
            grassLine.push_back(' ');
            level_live::appendU32(grassLine, static_cast<uint32_t>(bi));
            grassLine.push_back(' ');
            level_live::appendU32(grassLine, batch.object);
            grassLine.push_back(' ');
            level_live::appendU32(grassLine, batch.mesh ? static_cast<uint32_t>(batch.mesh->vertices.size()) : 0u);
            grassLine.push_back(' ');
            level_live::appendU32(grassLine, batch.mesh ? static_cast<uint32_t>(batch.mesh->indices.size()) : 0u);
            grassLine.push_back(' ');
            level_live::appendU32(grassLine, static_cast<uint32_t>(batch.instances.size()));
            grassLine.push_back(' ');
            level_live::appendDigest(grassLine, is);
            grassLine.push_back(' ');
            level_live::appendDigest(grassLine, batch.mesh ? batch.mesh->hash : 0u);
            grassLine.push_back(' ');
            level_live::appendDigest(grassLine, batch.base ? batch.base->hash : 0u);
            Msg("%s", grassLine.c_str());
        }
    }
    // N7 M4 local lights (D): one sampled-only LEVELLOCAL row after this
    // view's meadow rows - dev, play, main|pip, volume count and the shared
    // cookie hash as lowercase hex16 (sixteen zeroes when none), plus for a
    // two-cookie view only the cookie2 hash hex16 and the mask hex16 - followed by
    // one LEVELLOCALVOL row per volume (dev, play, view, ordinal, edge,
    // statics, tree batches, tree instances, models, then the 16 transform
    // words as lowercase hex8) and two LEVELLOCALMAT rows per volume
    // (dev, play, view, ordinal, shadow then 16 words, then a second row
    // dev, play, view, ordinal, lmap then 16 words, all lowercase hex8).
    // Single- and zero-cookie views keep the exact 6-token row. All words
    // are exact memcpy with no prefixes. Without the fx arm the
    // stream stays inactive and no row appears; every other grammar is
    // unchanged.
    // Local rows by Muse Spark 1.3 (Meta, T3 Code).
    // LEVELOG grammar correction by Muse Code powered by muse-ember-1.0
    // (Meta, T3 Code).
    if (sampled && local.active) {
        std::string localLine = "LEVELLOCAL ";
        level_live::appendU32(localLine, dev);
        localLine.push_back(' ');
        level_live::appendU32(localLine, play);
        localLine.push_back(' ');
        localLine += pip ? "pip" : "main";
        localLine.push_back(' ');
        level_live::appendU32(localLine, static_cast<uint32_t>(local.volumes.size()));
        localLine.push_back(' ');
        level_live::appendDigest(localLine, local.cookie ? local.cookie->hash : 0u);
        if (local.cookie2 != nullptr) {
            localLine.push_back(' ');
            level_live::appendDigest(localLine, local.cookie2->hash);
            localLine.push_back(' ');
            level_live::appendDigest(localLine, level_local::maskLow(local.cookie2Mask));
            // Bits 64 and up: a second word, only when set.
            if (level_local::maskHigh(local.cookie2Mask) != 0u) {
                localLine.push_back(' ');
                level_live::appendDigest(localLine, level_local::maskHigh(local.cookie2Mask));
            }
        }
        Msg("%s", localLine.c_str());
        const char* localView = pip ? "pip" : "main";
        char hex[9];
        for (size_t i = 0; i < local.volumes.size(); ++i) {
            const level_local::Volume& volume = local.volumes[i];
            std::string volLine = "LEVELLOCALVOL ";
            level_live::appendU32(volLine, dev);
            volLine.push_back(' ');
            level_live::appendU32(volLine, play);
            volLine.push_back(' ');
            volLine += localView;
            volLine.push_back(' ');
            level_live::appendU32(volLine, volume.ordinal);
            volLine.push_back(' ');
            level_live::appendU32(volLine, volume.edge);
            volLine.push_back(' ');
            level_live::appendU32(volLine, static_cast<uint32_t>(volume.graph.statics.size()));
            volLine.push_back(' ');
            level_live::appendU32(volLine, volume.graph.treeBatches);
            volLine.push_back(' ');
            level_live::appendU32(volLine, volume.graph.treeInstances);
            volLine.push_back(' ');
            level_live::appendU32(volLine, volume.graph.dynamic);
            uint32_t transform[16] = {};
            static_assert(sizeof(transform) == sizeof(volume.graph.transform),
                "local vol row must copy 16 transform words");
            std::memcpy(transform, volume.graph.transform, sizeof(transform));
            for (uint32_t w = 0; w < 16u; ++w) {
                std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(transform[w]));
                volLine.push_back(' ');
                volLine += hex;
            }
            Msg("%s", volLine.c_str());
            const struct { const char* name; const float* receiver; } mats[2] = {
                {"shadow", volume.shadow}, {"lmap", volume.lmap}};
            for (const auto& mat : mats) {
                std::string matLine = "LEVELLOCALMAT ";
                level_live::appendU32(matLine, dev);
                matLine.push_back(' ');
                level_live::appendU32(matLine, play);
                matLine.push_back(' ');
                matLine += localView;
                matLine.push_back(' ');
                level_live::appendU32(matLine, volume.ordinal);
                matLine.push_back(' ');
                matLine += mat.name;
                for (uint32_t w = 0; w < 16u; ++w) {
                    uint32_t bits = 0;
                    static_assert(sizeof(bits) == sizeof(mat.receiver[w]),
                        "local mat row must copy one word at a time");
                    std::memcpy(&bits, &mat.receiver[w], sizeof(bits));
                    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
                    matLine.push_back(' ');
                    matLine += hex;
                }
                Msg("%s", matLine.c_str());
            }
        }
    }
    // The HUD item as drawn (-level_equip_names), once per change.
    if (const level_equipment_bridge::DrawnItem& drawn = level_equipment_bridge::drawnItem(); drawn.parts && drawn.frame == Device.dwFrame) {
        static std::string lastRow;
        char tail[160];
        std::snprintf(tail, sizeof tail, " parts=%u partset=%016llx bones=%016llx%016llx", drawn.parts,
            static_cast<unsigned long long>(drawn.partSet), static_cast<unsigned long long>(drawn.bones[1]),
            static_cast<unsigned long long>(drawn.bones[0]));
        const std::string row = "model=" + drawn.model + " section=" + drawn.section + " addons=" +
            (drawn.addons.empty() ? "-" : drawn.addons) + tail;
        if (row != lastRow) {
            lastRow = row;
            Msg("LEVELEQUIPITEM frame=%u %s", Device.dwFrame, row.c_str());
        }
    }
    // Upload arena high-water: one row per new page or each further MiB.
    {
        static unsigned long long loggedBytes = 0;
        static unsigned loggedPages = 0;
        unsigned long long bytes = 0;
        unsigned pages = 0;
        r5::levelArenaPeak(bytes, pages);
        if (pages > loggedPages || bytes >= loggedBytes + (1ull << 20))
        {
            loggedBytes = bytes;
            loggedPages = pages;
            Msg("LEVELARENA frame=%u peak=%llu pages=%u", Device.dwFrame, bytes, pages);
        }
        // Memory over time: a leak shows as values that keep rising.
        static unsigned nextRow = 0;
        if (Device.dwFrame >= nextRow)
        {
            nextRow = Device.dwFrame + 200;
            PROCESS_MEMORY_COUNTERS_EX memory{};
            memory.cb = sizeof memory;
            K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof memory);
            Msg("LEVELMEM frame=%u arena=%llu pages=%u private_mb=%llu working_mb=%llu", Device.dwFrame, r5::levelArenaLast(), pages,
                static_cast<unsigned long long>(memory.PrivateUsage >> 20), static_cast<unsigned long long>(memory.WorkingSetSize >> 20));
        }
    }
    // N7 M4 primary HUD equipment (B): one sampled-only LEVELEQUIP row after
    // this view's LEVELWMARK rows - dev, play, main, the draw count and the
    // existing level_skin digest/keyDigest pair over the equipment stream.
    // Equipment is main-only and armed only with the fx wallmarks, so an
    // inactive or pip stream never logs a row and every other grammar is
    // unchanged.
    if (sampled && equipment.active) {
        std::string equipLine = "LEVELEQUIP ";
        level_live::appendU32(equipLine, dev);
        equipLine.push_back(' ');
        level_live::appendU32(equipLine, play);
        equipLine += " main ";
        level_live::appendU32(equipLine, static_cast<uint32_t>(equipment.draws.size()));
        equipLine.push_back(' ');
        level_live::appendDigest(equipLine, level_skin::digest(equipment));
        equipLine.push_back(' ');
        level_live::appendDigest(equipLine, level_skin::keyDigest(equipment));
        Msg("%s", equipLine.c_str());
    }
}

// Last CPU-side guard for optional effects (GPT-6.3 Astra, Codex).
// Retry the same check once on an empty payload. The backend still
// validates every accepted stream, and the next view starts fresh.
template<class Validate, class... Lists>
inline bool checkEffect(const char* family, Validate validate, Lists&... lists)
{
    bool injected = !(lists.empty() && ...) && level_recover::inject(level_recover::Step::stream);
    return level_preview::validateOptional(level_interactive::enabled(), [&] {
        return !std::exchange(injected, false) && validate();
    }, [=] {
        if (level_recover::policy())
            level_recover::report("stream", family, "invalid_payload");
        level_preview::omit(level_preview::Issue::OptionalStream, family, "invalid_effect_payload");
    }, lists...);
}

inline void commit(
    CRender& renderer,
    bool pip,
    uint32_t frame,
    uint32_t width,
    uint32_t height,
    const float viewProjection[16],
    int64_t sector,
    SunInput* sunShadow = nullptr) {
    initOnce();
    State& s = state();
    auto staticArefPasses = std::move(s.staticArefPasses);
    s.staticArefPasses.clear();
    const bool wasOpen = s.open;
    s.open = false;
    s.collecting = false;
    if (!wasOpen || !s.enabled || s.failed) {
        s.draws.clear();
        s.trees.clear();
        s.staticMaterial.clear();
        s.staticGloss.clear();
        level_model_bridge::resetView();
        level_equipment_bridge::cancel(pip);
        // A lost view's producers must not carry a half-open view into the next one.
        if (s.failed && level_recover::policy() && !level_recover::latch().terminal) {
            level_rigid_bridge::recover();
            level_skin_bridge::recover();
            level_hands_bridge::recover();
            level_lighting_bridge::recover();
        }
        return;
    }

    const int playIdx = level_lighting_bridge::renderFrameIndex();
    const uint32_t play = playIdx < 0 ? level_live::kUnavailablePlay : static_cast<uint32_t>(playIdx);
    if (!level_catalog::instance().active) {
        s.draws.clear();
        s.trees.clear();
        s.staticMaterial.clear();
        s.staticGloss.clear();
        level_model_bridge::resetView();
        level_equipment_bridge::cancel(pip);
        return;
    }
    if (!level_catalog::instance().ready) {
        s.draws.clear();
        s.trees.clear();
        s.staticMaterial.clear();
        s.staticGloss.clear();
        level_model_bridge::resetView();
        level_equipment_bridge::cancel(pip);
        fail("catalog_not_ready");
        return;
    }
    if (s.generation == 0) {
        s.draws.clear();
        s.trees.clear();
        s.staticMaterial.clear();
        s.staticGloss.clear();
        level_model_bridge::resetView();
        level_equipment_bridge::cancel(pip);
        fail("invalid_generation");
        return;
    }

    if (!viewProjection) {
        s.draws.clear();
        s.trees.clear();
        s.staticMaterial.clear();
        s.staticGloss.clear();
        level_model_bridge::resetView();
        level_equipment_bridge::cancel(pip);
        fail("missing_view_projection");
        return;
    }

    level_view::View view{};
    view.pip = pip;
    view.frame = frame;
    view.play = play;
    view.width = width;
    view.height = height;
    std::memcpy(view.viewProjection, viewProjection, sizeof(view.viewProjection));
    view.draws = std::move(s.draws);
    s.draws.clear();
    view.trees = std::move(s.trees);
    s.trees.clear();
    view.foliage = s.foliageActive;

    // N4 M4: fill the lit atmosphere from the actual live environment
    // descriptor, never a fabricated default. CurrentEnv is a
    // CEnvDescriptorMixer (fog_near/fog_far); sky_color, fog_color, sun_color,
    // sun_dir and ambient come from its CEnvDescriptor base. direction is the
    // incoming actual sun_dir, copied as is; nothing is clamped or rescaled,
    // so the LEVELSKY row confirms the real environment ranges on the first
    // game run. Any null pointer or invalid sample fails the view closed
    // before submission and before any log row.
    if (s.atmosphereActive) {
        if (!g_pGamePersistent || !g_pGamePersistent->Environment().CurrentEnv) {
            fail("null_environment");
            return;
        }
        const CEnvDescriptorMixer& env = *g_pGamePersistent->Environment().CurrentEnv;
        level_view::Atmosphere& atm = view.atmosphere;
        atm.sky[0] = env.sky_color.x;
        atm.sky[1] = env.sky_color.y;
        atm.sky[2] = env.sky_color.z;
        atm.fogNear = env.fog_near;
        atm.fog[0] = env.fog_color.x;
        atm.fog[1] = env.fog_color.y;
        atm.fog[2] = env.fog_color.z;
        atm.fogFar = env.fog_far;
        atm.sun[0] = env.sun_color.x;
        atm.sun[1] = env.sun_color.y;
        atm.sun[2] = env.sun_color.z;
        atm.direction[0] = env.sun_dir.x;
        atm.direction[1] = env.sun_dir.y;
        atm.direction[2] = env.sun_dir.z;
        atm.ambient[0] = env.ambient.x;
        atm.ambient[1] = env.ambient.y;
        atm.ambient[2] = env.ambient.z;
        // The pads keep their zero initialization from the value-initialized
        // view; the LEVELSKY row excludes them.
        std::string atmosphereError;
        if (!level_atmosphere::validate(atm, atmosphereError)) {
            fail(atmosphereError.empty() ? "atmosphere_validation_failed" : atmosphereError.c_str());
            return;
        }
        view.lit = true;
    }

    const bool sampled = level_live::containsFrame(s.frames, s.frameCount, play);
    if (sampled) {
        std::wstring directory;
        if (!ensureSampleDirectory(play, directory)) return;
        view.directory = std::move(directory);
    }

    std::string error;
    if (!level_live::validateLiveHeader(view, sampled, error)) {
        fail(error.c_str());
        return;
    }
    if (s.foliageActive && !level_foliage::validate(view)) {
        fail("foliage_validation_failed");
        return;
    }

    // N6 M1: exactly one rigid view must be prepared for a view that began a
    // harvest. A request that cannot be prepared or whose collection failed
    // fails this commit before any dispatch, never a static-only view.
    bool rigid = false;
    if (level_rigid_bridge::requested()) {
        if (!level_rigid_bridge::prepare(view, view.frame, view.pip)) {
            fail("rigid_prepare_failed");
            return;
        }
        rigid = true;
    }

    // N6 M2: the skinned stream of the same view is prepared after the rigid
    // stream it is paired with, before any dispatch. A skin request that
    // cannot be prepared, or a producer that already failed, fails this commit
    // instead of publishing a view without its skin rows. Without the exact
    // -level_skin switch both calls are no-ops.
    bool skin = false;
    if (level_skin_bridge::requested() || level_skin_bridge::failed()) {
        if (!level_skin_bridge::prepare(view, view.frame, view.pip)) {
            fail("skin_prepare_failed");
            return;
        }
        skin = true;
    }

    // N6 M3: the hand stream of the same main view is prepared after the skin
    // stream it is paired with and validated with level_hands::validate before
    // any dispatch. An armed main view always carries an active hands stream
    // (zero draws included); a PiP view keeps it inactive and never logs a row.
    // Without the exact -level_hands switch this whole block is dead.
    bool hands = false;
    if (level_hands_bridge::enabled() || level_hands_bridge::failed()) {
        if (level_hands_bridge::failed() || (!view.pip && level_hands_bridge::requested())) {
            if (!level_hands_bridge::prepare(view, view.frame, view.pip)) {
                fail("hands_prepare_failed");
                return;
            }
        }
        if (!view.pip && !view.hands.active) {
            fail("hands_not_active_on_main");
            return;
        }
        if (!level_hands::validate(view)) {
            level_hands_bridge::fail("hands_view_validation_failed");
            fail("hands_view_validation_failed");
            return;
        }
        hands = !view.pip;
    }

    // N7 M1: the lighting input stream of the same view is captured after the
    // hands stream and before any dispatch: the real sorted light_Package
    // copy (before GPU occlusion), the pinned adapted sun, the actual view
    // matrices and the live weather join view.lighting with the skin
    // generation and are validated with level_lighting::validate. The single
    // sanctioned boot case (first accepted main view of a generation, play
    // UINT32_MAX, sector -1, unsampled, affine VP tail and an exact identity
    // Device.mProject) keeps view.lighting disabled and logs LEVELLIGHTBOOT
    // instead. A request that cannot be captured, or a producer that already
    // failed, fails this commit instead of publishing a light-free view.
    // Without the exact -level_light_inputs switch this whole block is dead.
    bool lighting = false;
    if (level_lighting_bridge::enabled() || level_lighting_bridge::failed()) {
        if (!level_lighting_bridge::prepare(renderer, view, view.frame, view.pip, play, sector, sampled)) {
            fail("lighting_prepare_failed");
            return;
        }
        if (!level_lighting::validate(view.lighting)) {
            level_lighting_bridge::fail("lighting_view_validation_failed");
            fail("lighting_view_validation_failed");
            return;
        }
        lighting = true;
    }
    // N7 M2 sun (D): the R4-harvested static shadow stream joins the view
    // here, after lighting (its generation must track the lighting one, with
    // an active adapted sun) and before any dispatch. Presence is required
    // exactly when the sun arm is live for this playback frame; the stream
    // validates against the live catalog and the live texture image count.
    // Any failure poisons and returns before enqueue; the caller still runs
    // its existing cleanup.
    const bool sunArmed = level_lighting_bridge::sunArmed(play);
    if (sunArmed && (sunShadow == nullptr || !sunShadow->stream.active)) {
        fail("shadow_stream_inactive");
        return;
    }
    if (sunArmed != (sunShadow != nullptr)) {
        fail("shadow_presence_mismatch");
        return;
    }
    uint32_t sunPending[3] = {};
    if (sunArmed) {
        if (sunShadow->stream.active &&
            (!view.deferred || !view.lighting.active || view.lighting.sunActive != 1u ||
                sunShadow->stream.generation != view.lighting.generation)) {
            fail("shadow_generation_mismatch");
            return;
        }
        const uint32_t imageCount = static_cast<uint32_t>(level_texture::instance().names.size());
        // N7 M2 sun shadows (D): committed streams were fully rehashed at
        // publication, so the per-frame commit check takes the published
        // O(1) model path over the same words.
        if (!level_shadow::validatePublished(sunShadow->stream, level_catalog::instance(), imageCount)) {
            fail("shadow_validation_failed");
            return;
        }
        sunPending[0] = sunShadow->pending[0];
        sunPending[1] = sunShadow->pending[1];
        sunPending[2] = sunShadow->pending[2];
        view.shadows = std::move(sunShadow->stream);
        // N7 M4 level receiver (C): the receiver stream of the same view must be
        // active, carry the stream and lighting generation and pass the portable
        // validation - the producer already proved all three on its own words -
        // before it joins the view next to the shadow stream. A missing or
        // mismatched receiver poisons the commit before any enqueue.
        if (!sunShadow->receiver.active ||
            sunShadow->receiver.generation == 0 ||
            sunShadow->receiver.generation != view.shadows.generation ||
            sunShadow->receiver.generation != view.lighting.generation ||
            !level_receiver::validate(sunShadow->receiver)) {
            fail("receiver_validation_failed");
            return;
        }
        view.receiver = sunShadow->receiver;
        // N7 M4 fx wallmarks (D): with the exact -level_fx arm live, the
        // passive mapWmark harvest of the same view joins level_view::View::
        // wallmarks next to the receiver: active, the shadow generation,
        // re-validated whole with level_wallmark::validate against the live
        // catalogs. Any absence or invalid stream fails closed before
        // dispatch; the backend gate requires the same three invariants.
        // Without the fx arm nothing in this file changes.
        if (level_lighting_bridge::fx()) {
            if (!sunShadow->wallmarks.active) {
                fail("wallmark_stream_inactive");
                return;
            }
            if (sunShadow->wallmarks.generation != view.shadows.generation) {
                fail("wallmark_generation_mismatch");
                return;
            }
            if (!checkEffect("wallmark", [&] {
                    return level_wallmark::validate(sunShadow->wallmarks,
                        level_catalog::instance(), level_texture::instance());
                }, sunShadow->wallmarks.draws)) {
                fail("wallmark_validation_failed");
                return;
            }
            view.wallmarks = std::move(sunShadow->wallmarks);
        }
        if (level_lighting_bridge::fx()) {
            if (!sunShadow->particles.active ||
                sunShadow->particles.generation != view.wallmarks.generation ||
                !view.wallmarks.active ||
                !checkEffect("particles", [&] {
                    return level_particles::validate(sunShadow->particles, false);
                }, sunShadow->particles.draws)) {
                fail("particle_validation_failed");
                return;
            }
            view.particles = std::move(sunShadow->particles);
        }
        // N7 M4 fx priority-one static forward (D): joins level_view::View::
        // forward only when active exactly iff wallmarks are active, with the
        // wallmark generation, re-validated whole against the live catalogs.
        if (level_lighting_bridge::fx()) {
            if (sunShadow->forward.active != view.wallmarks.active) {
                fail("forward_activity_mismatch");
                return;
            }
            if (sunShadow->forward.generation != view.wallmarks.generation) {
                fail("forward_generation_mismatch");
                return;
            }
            if (!checkEffect("forward", [&] {
                    return level_forward::validateMaterials(sunShadow->forward,
                        level_catalog::instance(), level_texture::instance(), false);
                }, sunShadow->forward.draws)) {
                fail("forward_validation_failed");
                return;
            }
            view.forward = std::move(sunShadow->forward);
        }
        // N7 M4 transparent (D): joins level_view::View::transparent only
        // when it is active exactly iff emissive is active, with the shared
        // emissive generation, re-validated whole with
        // level_transparent::validate(..., false) against the live
        // viewProjection, the live catalogs and the current view matrices.
        // Any mismatch fails closed before dispatch. Without the fx arm
        // nothing in this block runs.
        if (level_lighting_bridge::fx()) {
            if (sunShadow->transparent.active != sunShadow->emissive.active) {
                fail("transparent_activity_mismatch");
                return;
            }
            if (sunShadow->transparent.generation != sunShadow->emissive.generation) {
                fail("transparent_generation_mismatch");
                return;
            }
            if (!level_transparent::withDrawLists(sunShadow->transparent, [&](auto&... lists) {
                    return checkEffect("transparent", [&] {
                        return level_transparent::validate(sunShadow->transparent, view.viewProjection,
                            level_catalog::instance(), level_texture::instance(), false);
                    }, lists...);
                })) {
                fail("transparent_validation_failed");
                return;
            }
            view.transparent = std::move(sunShadow->transparent);
        }
        // N7 M4 meadow (D): joins level_view::View::meadow only when it is
        // active exactly iff transparent is active, with the transparent
        // generation, re-validated whole with level_meadow::validate(...,
        // false). Any mismatch fails closed before dispatch. Without the fx
        // arm nothing in this block runs.
        if (level_lighting_bridge::fx()) {
            if (sunShadow->meadow.active != view.transparent.active) {
                fail("meadow_activity_mismatch");
                return;
            }
            if (sunShadow->meadow.active &&
                sunShadow->meadow.generation != view.transparent.generation) {
                fail("meadow_generation_mismatch");
                return;
            }
            if (!checkEffect("meadow", [&] {
                    return level_meadow::validate(sunShadow->meadow, false);
                }, sunShadow->meadow.lods, sunShadow->meadow.batches)) {
                fail("meadow_validation_failed");
                return;
            }
            view.meadow = std::move(sunShadow->meadow);
        }
        // N7 M4 local lights (D): joins level_view::View::local only when it
        // is active exactly iff meadow is active, with the meadow
        // generation, re-validated whole with level_local::validate(...,
        // false) against the live lighting stream and catalogs, even when
        // inactive. Any mismatch fails closed before dispatch. Without the
        // fx arm nothing in this block runs.
        // Local join by Muse Spark 1.3 (Meta, T3 Code).
        if (level_lighting_bridge::fx()) {
            if (sunShadow->local.active != view.meadow.active) {
                fail("local_activity_mismatch");
                return;
            }
            if (sunShadow->local.active &&
                sunShadow->local.generation != view.meadow.generation) {
                fail("local_generation_mismatch");
                return;
            }
            const uint32_t localImages = static_cast<uint32_t>(level_texture::instance().names.size());
            level_local::Diagnosis localDiag;
            if (!level_local::validate(sunShadow->local, view.lighting,
                    level_catalog::instance(), localImages, false, localDiag)) {
                // N7 M4 local-light failure diagnosis (D): one brief
                // LEVELLOCALFAIL row (dev, play, view, stable reason token,
                // offending index or none, volume and light counts,
                // generation, both cookie hashes hex16, mask hex16), then for
                // a valid offending index the bounded detail rows: the volume
                // edge with its 16 transform words, shadow/lmap 16-word rows,
                // the light position/direction/kind and lighting.view, every
                // word exact memcpy hex8. Failure-only; the fail token below
                // is unchanged.
                // Failure rows by Muse Spark 1.3 (Meta, T3 Code).
                const level_local::Stream& failedLocal = sunShadow->local;
                const char* localView = pip ? "pip" : "main";
                std::string localFailLine = "LEVELLOCALFAIL ";
                level_live::appendU32(localFailLine, view.frame);
                localFailLine.push_back(' ');
                level_live::appendU32(localFailLine, view.play);
                localFailLine.push_back(' ');
                localFailLine += localView;
                localFailLine.push_back(' ');
                localFailLine += localDiag.reason;
                localFailLine.push_back(' ');
                if (localDiag.index == level_local::kNoIndex) {
                    localFailLine += "none";
                } else {
                    char localIndexBuf[24];
                    std::snprintf(localIndexBuf, sizeof(localIndexBuf), "%llu",
                        static_cast<unsigned long long>(localDiag.index));
                    localFailLine += localIndexBuf;
                }
                localFailLine.push_back(' ');
                level_live::appendU32(localFailLine,
                    static_cast<uint32_t>(failedLocal.volumes.size()));
                localFailLine.push_back(' ');
                level_live::appendU32(localFailLine,
                    static_cast<uint32_t>(view.lighting.lights.size()));
                localFailLine.push_back(' ');
                level_live::appendU32(localFailLine, failedLocal.generation);
                localFailLine.push_back(' ');
                level_live::appendDigest(localFailLine,
                    failedLocal.cookie ? failedLocal.cookie->hash : 0u);
                localFailLine.push_back(' ');
                level_live::appendDigest(localFailLine,
                    failedLocal.cookie2 ? failedLocal.cookie2->hash : 0u);
                localFailLine.push_back(' ');
                level_live::appendDigest(localFailLine, level_local::maskLow(failedLocal.cookie2Mask));
                if (level_local::maskHigh(failedLocal.cookie2Mask) != 0u) {
                    localFailLine.push_back(' ');
                    level_live::appendDigest(localFailLine, level_local::maskHigh(failedLocal.cookie2Mask));
                }
                Msg("%s", localFailLine.c_str());
                if (localDiag.index != level_local::kNoIndex) {
                    std::string localHead;
                    level_live::appendU32(localHead, view.frame);
                    localHead.push_back(' ');
                    level_live::appendU32(localHead, view.play);
                    localHead.push_back(' ');
                    localHead += localView;
                    localHead.push_back(' ');
                    char localHex[9];
                    const auto appendLocalWords = [&localHex](
                        std::string& line, const float words[16]) {
                        for (uint32_t w = 0; w < 16u; ++w) {
                            uint32_t bits = 0;
                            static_assert(sizeof(bits) == sizeof(words[w]),
                                "local fail row must copy one word at a time");
                            std::memcpy(&bits, &words[w], sizeof(bits));
                            std::snprintf(localHex, sizeof(localHex), "%08x",
                                static_cast<unsigned>(bits));
                            line.push_back(' ');
                            line += localHex;
                        }
                    };
                    if (localDiag.index < failedLocal.volumes.size()) {
                        const level_local::Volume& volume =
                            failedLocal.volumes[localDiag.index];
                        std::string volLine = "LEVELLOCALFAILVOL ";
                        volLine += localHead;
                        level_live::appendU32(volLine, volume.ordinal);
                        volLine.push_back(' ');
                        level_live::appendU32(volLine, volume.edge);
                        appendLocalWords(volLine, volume.graph.transform);
                        Msg("%s", volLine.c_str());
                        const struct { const char* name; const float* receiver; } mats[2] = {
                            {"shadow", volume.shadow}, {"lmap", volume.lmap}};
                        for (const auto& mat : mats) {
                            std::string matLine = "LEVELLOCALFAILMAT ";
                            matLine += localHead;
                            level_live::appendU32(matLine, volume.ordinal);
                            matLine.push_back(' ');
                            matLine += mat.name;
                            appendLocalWords(matLine, mat.receiver);
                            Msg("%s", matLine.c_str());
                        }
                    }
                    if (localDiag.index < view.lighting.lights.size()) {
                        const level_lighting::Light& light =
                            view.lighting.lights[localDiag.index];
                        std::string lightLine = "LEVELLOCALFAILLIGHT ";
                        lightLine += localHead;
                        level_live::appendU32(lightLine, static_cast<uint32_t>(light.kind));
                        for (uint32_t w = 0; w < 3u; ++w) {
                            uint32_t bits = 0;
                            static_assert(sizeof(bits) == sizeof(light.position[w]),
                                "local fail light row must copy one word at a time");
                            std::memcpy(&bits, &light.position[w], sizeof(bits));
                            std::snprintf(localHex, sizeof(localHex), "%08x",
                                static_cast<unsigned>(bits));
                            lightLine.push_back(' ');
                            lightLine += localHex;
                        }
                        for (uint32_t w = 0; w < 3u; ++w) {
                            uint32_t bits = 0;
                            static_assert(sizeof(bits) == sizeof(light.direction[w]),
                                "local fail light row must copy one word at a time");
                            std::memcpy(&bits, &light.direction[w], sizeof(bits));
                            std::snprintf(localHex, sizeof(localHex), "%08x",
                                static_cast<unsigned>(bits));
                            lightLine.push_back(' ');
                            lightLine += localHex;
                        }
                        Msg("%s", lightLine.c_str());
                    }
                    std::string viewLine = "LEVELLOCALFAILVIEW ";
                    viewLine += localHead;
                    appendLocalWords(viewLine, view.lighting.view);
                    Msg("%s", viewLine.c_str());
                }
                fail("local_validation_failed");
                return;
            }
            view.local = std::move(sunShadow->local);
        }
        // N7 M4 emissive (D): joins level_view::View::emissive only when it
        // is active exactly iff wallmarks are active, with the wallmark
        // generation, re-validated whole with level_emissive::validate(..., false)
        // against the live viewProjection. Any mismatch fails closed before
        // dispatch. Without the fx arm nothing in this block runs.
        if (level_lighting_bridge::fx()) {
            if (sunShadow->emissive.active != view.wallmarks.active) {
                fail("emissive_activity_mismatch");
                return;
            }
            if (sunShadow->emissive.generation != view.wallmarks.generation) {
                fail("emissive_generation_mismatch");
                return;
            }
            if (!checkEffect("emissive", [&] {
                    return level_emissive::validate(sunShadow->emissive, view.viewProjection, false);
                }, sunShadow->emissive.draws)) {
                fail("emissive_validation_failed");
                return;
            }
            view.emissive = std::move(sunShadow->emissive);
        }
    }

    // N7 M4 meadow (D): the frozen portable validator gates the published
    // view on every mode, joined or disabled alike; the inactive path is the
    // cheap empty check every earlier run already satisfies.
    const auto meadowValid = [&] { return level_meadow::validate(view.meadow, false); };
    if (!(level_recover::policy() ? checkEffect("meadow", meadowValid, view.meadow.lods, view.meadow.batches)
                                  : meadowValid())) {
        fail("meadow_view_validation_failed");
        return;
    }



    if (treeCutoutRequested(view.pip, view.deferred, view.foliage)) {
        // R4 calc_alpha_test clips against the binder's m_taa_jitter.w.
        (view.pip ? view.pipTreeAlphaRef : view.mainTreeAlphaRef) = level_gloss::alphaRef(ps_r_alphatest_threshold);
    }

    const bool windRequested = treeWindRequested(view.pip, view.deferred, view.foliage);
    if (view.pip)
        view.pipWind = windRequested;
    else
        view.mainWind = level_view::mainTreeWindEnabled(windRequested, level_lighting_bridge::sun(),
            level_lighting_bridge::sunArmed(play));
    if (level_view::treeWindEnabled(view)) {
        const uint32_t imageCount = static_cast<uint32_t>(level_texture::instance().names.size());
        const bool currentWind = view.shadows.active &&
            level_shadow::validWind(view.shadows.wind, imageCount);
        for (const auto& tree : view.trees) {
            if (tree.ordinal >= view.draws.size() || view.draws[tree.ordinal].ordinal != tree.ordinal) {
                fail(view.pip ? "pip_wind_tree_ordinal" : "main_wind_tree_ordinal");
                return;
            }
            if (const char* error = level_pip_wind::bindingError(
                    tree.wind, currentWind, view.shadows.wind.image)) {
                logTreeWind(view, tree, view.draws[tree.ordinal].visual, error);
                fail(view.pip ? error : "main_wind_binding");
                return;
            }
        }
    }

    // N7 M1 weather (D): after the lighting prepare, deferred views only
    // (main and PiP; never boot, legacy or R4). The CPU packet comes from the
    // live engine via dxEnvironmentRender (no R4 draw and no GPU access), the
    // generation is the lighting generation, and the stream is validated with
    // rehash on sampled views. Any invalid step fails closed with one
    // LEVELWEATHER error row and the existing poison; the G cache is reset.
    // Without the deferred arm nothing in this file changes.
    if (view.deferred) {
        if (!view.lighting.active || view.lighting.generation == 0) {
            level_weather_images::clear();
            Msg("LEVELWEATHER error weather_lighting_inactive");
            fail("weather_prepare_failed");
            return;
        }
        if (!g_pGamePersistent) {
            level_weather_images::clear();
            Msg("LEVELWEATHER error weather_null_environment");
            fail("weather_prepare_failed");
            return;
        }
        level_weather::Stream stream{};
        std::string weatherError;
        if (!dxEnvironmentRender::BuildWeatherStream(
                g_pGamePersistent->Environment(), stream, weatherError)) {
            level_weather_images::clear();
            Msg("LEVELWEATHER error %s", weatherError.empty() ? "build_failed" : weatherError.c_str());
            fail("weather_prepare_failed");
            return;
        }
        stream.generation = view.lighting.generation;
        if (!level_weather::validate(stream, sampled)) {
            level_weather_images::clear();
            Msg("LEVELWEATHER error weather_stream_validate_failed");
            fail("weather_prepare_failed");
            return;
        }
        view.weather = std::move(stream);
    }

    // N7 M1 deferred direct light (D): on a real deferred view only, fill
    // view.direct from the live engine state - response.xy from
    // ps_ssfx_lightsetup_1.xy (dynamic specular response), response.zw from
    // ps_ssfx_florafixes_2.xy (flora SSS scales) and sun.xyz from the
    // UNSCALED CurrentEnv->sun_color exactly like the L_sun_color recorder
    // binding (sun.w = 0, never the adapted light color) - then validate it
    // fail-closed. Any missing environment or invalid sample fails the view
    // closed before dispatch. Without a deferred view nothing changes.
    if (view.deferred) {
        if (!g_pGamePersistent || !g_pGamePersistent->Environment().CurrentEnv) {
            fail("direct_null_environment");
            return;
        }
        const CEnvDescriptorMixer& directEnv = *g_pGamePersistent->Environment().CurrentEnv;
        level_lighting::Direct direct{};
        direct.active = true;
        direct.response[0] = ps_ssfx_lightsetup_1.x;
        direct.response[1] = ps_ssfx_lightsetup_1.y;
        direct.response[2] = ps_ssfx_florafixes_2.x;
        direct.response[3] = ps_ssfx_florafixes_2.y;
        direct.sun[0] = directEnv.sun_color.x;
        direct.sun[1] = directEnv.sun_color.y;
        direct.sun[2] = directEnv.sun_color.z;
        direct.sun[3] = 0.0f;
        if (!level_lighting::validateDirect(direct)) {
            fail("direct_validation_failed");
            return;
        }
        view.direct = direct;
    }

    // N7 M1 deferred: the static material scratch of this view joins the
    // view only once the lighting prepare is known to have confirmed a real
    // deferred view; the sanctioned boot view keeps deferred=false and
    // discards the scratch. The size must match the dense draws exactly.
    // The gloss scratch mirrors it: same real-deferred join, same boot
    // discard, same dense-draw size check.
    if (view.deferred) {
        if (s.staticMaterial.size() != view.draws.size()) {
            fail("static_material_size_mismatch");
            return;
        }
        if (s.staticGloss.size() != view.draws.size()) {
            fail("static_gloss_size_mismatch");
            return;
        }
        view.staticMaterial = std::move(s.staticMaterial);
        view.staticGloss = std::move(s.staticGloss);
        if (staticArefRequested(view.pip, view.deferred)) {
            // The R4 m_taa_jitter.w binder supplies this word to calc_alpha_test.
            const float threshold = level_gloss::alphaRef(ps_r_alphatest_threshold);
            if (!level_static_aref::validThreshold(threshold)) {
                fail("static_aref_threshold_invalid");
                return;
            }
            staticArefPasses.resize(view.draws.size());
            view.staticAref = level_view::StaticAref{threshold, std::move(staticArefPasses)};
        }
    }
    s.staticMaterial.clear();
    s.staticGloss.clear();

    // N7 M1 deferred animated models (D): the model scratch of this view
    // joins View::modelSurface only once the lighting prepare is known to
    // have confirmed a real deferred view; the sanctioned boot view keeps
    // deferred=false and discards the scratch. Every scratch stream must size
    // -match the view's own rigid/skin/hands streams exactly: one binding per
    // accepted animated draw, in the same order.
    if (view.deferred) {
        level_model_surface::Stream& scratch = level_model_bridge::scratch();
        if (scratch.rigid.size() != view.rigid.draws.size() ||
            scratch.skin.size() != view.skin.draws.size() ||
            scratch.hands.size() != view.hands.draws.size()) {
            fail("model_stream_size_mismatch");
            return;
        }
        view.modelSurface = std::move(scratch);
        // R4 omits get_taa_jitter for 3dss_base.vs. Save the original
        // per-view matrix before applying main scene jitter below.
        if (HW.nativeOnly)
            std::memcpy(view.modelSurface.worldLensVP, view.viewProjection, sizeof(view.viewProjection));
    }
    level_model_bridge::resetView();

    // N8 M1 1D: the Sequencer owns this view's frame record (generation,
    // jitter phase, history slot/validity). A repeated or backwards frame
    // falls back to the plain fill below so a producer quirk can never
    // poison the live path; the Sequencer path is the one parts 3-4 read.
    if (s.generation != s.sequencerBridgeGeneration) {
        s.frameSequencer.cut(level_frame::ViewId::Main);
        s.frameSequencer.cut(level_frame::ViewId::Pip);
        s.sequencerBridgeGeneration = s.generation;
    }
    // N8 M1 fix F3: camera-cut invalidation on the native path, using
    // the same thresholds as the R4 temporal-history reset that the
    // native branch returns before reaching (r4_R_render.cpp:528).
    // A cut bumps the main generation (history invalid, phase reset)
    // and, outside strict native, drops the previous view-projection, so
    // velocity starts from the zero-motion path instead of blending across.
    // R4's luminance adapts on through a cut, so native exposure does too.
    s.frameSequencer.keepExposure(HW.nativeOnly && !r5::legacyN7Mode());
    if (HW.nativeOnly && !pip) {
        logSettingRows(view.frame);
        level_peaks::setLevel(g_pGameLevel ? g_pGameLevel->name().c_str() : nullptr);
        level_peaks::flush(false);
    }
    if (!pip &&
        (Device.vCameraPosition.distance_to_sqr(Device.vCameraPositionSaved) > 25.f ||
         Device.vCameraDirection.dotproduct(Device.vCameraDirectionSaved) < 0.25f)) {
        s.frameSequencer.cameraCut(level_frame::ViewId::Main);
        // Native keeps the real motion of the cut frame: its resolve stores the
        // magnitude (level_temporal::Input::cameraCut) and drops the history itself.
        if (!HW.nativeOnly || r5::legacyN7Mode())
            s.hasPrevViewProjection[0] = false;
    }
    {
        level_frame::Record sequenced{};
        std::string sequencerError;
        const uint32_t displayWidth = renderer.Target
            ? renderer.Target->GetDisplayWidth() : view.width;
        const bool aaJitter = ps_r_pp_aa_mode == DLSS ||
            ps_r_pp_aa_mode == FSR3 || ps_r_pp_aa_mode == TAA;
        // Legacy N7 and PiP keep their original record sequence; native main AA-off does not.
        const bool aaSequence = pip || aaJitter || r5::legacyN7Mode();
        if (s.frameSequencer.begin(level_frame::viewId(pip), view.frame,
                view.width, view.height, sequenced, sequencerError, displayWidth, aaSequence)) {
            view.frameRecord = sequenced;
            view.frameRecord.play = view.play;
            // R4 applies jitter only for DLSS/FSR3/TAA (r4_R_render.cpp:535);
            // legacy N7 mode never jitters. PiP never jitters.
            if (pip || r5::legacyN7Mode() || !aaJitter) {
                view.frameRecord.jitterX = 0.f;
                view.frameRecord.jitterY = 0.f;
            }
        } else {
            view.frameRecord.viewId = level_frame::viewId(pip);
            view.frameRecord.frame = view.frame;
            view.frameRecord.play = view.play;
            view.frameRecord.generation = 1;
            view.frameRecord.exposureGeneration = 1;
            view.frameRecord.width = view.width;
            view.frameRecord.height = view.height;
            view.frameRecord.aaEnabled = aaSequence;
            view.frameRecord.jitterPhase =
                view.frame % view.frameRecord.jitterPeriod;
            level_frame::jitterOffset(view.frameRecord.jitterPhase,
                view.frameRecord.jitterPeriod, view.frameRecord.jitterX,
                view.frameRecord.jitterY);
            if (!aaSequence)
                view.frameRecord.jitterPhase = 0;
            if (pip || r5::legacyN7Mode() || !aaJitter) {
                view.frameRecord.jitterX = 0.f;
                view.frameRecord.jitterY = 0.f;
            }
            view.frameRecord.historySlot =
                view.frame % level_frame::kHistorySlotsPerView;
            view.frameRecord.historyValid = false;
        }
    }
    // Resolve equipment after the sequencer so camera cuts and resizes
    // break continuity as well as producer-level generation or frame gaps.
    // PiP has no equipment and does not replace the main view's history.
    if (level_lighting_bridge::fx() || level_equipment_bridge::failed()) {
        const auto history = level_equipment::historyAction(pip, false, s.native,
            r5::legacyN7Mode(), view.frameRecord.historyValid);
        if (level_equipment_bridge::failed() ||
            (history != level_equipment::HistoryAction::Skip && level_equipment_bridge::requested())) {
            const bool cut = history == level_equipment::HistoryAction::Restart;
            if (!level_equipment_bridge::prepare(view, view.frame, pip, cut)) {
                fail("equipment_prepare_failed");
                return;
            }
        }
    }
    level_equipment_bridge::resetView();

    // N7 M4 primary HUD equipment (B): the frozen portable validator gates
    // the published view before dispatch on every mode; the inactive path
    // is the cheap empty check every earlier run already satisfies.
    if (!level_equipment::validate(view)) {
        level_equipment_bridge::fail("equipment_view_validation_failed");
        fail("equipment_view_validation_failed");
        return;
    }

    // N8 M1 fix F3: apply the record's jitter to the raster
    // projection (main view only; PiP never jitters). The offset is
    // added in clip space through the w column, the matrix form of
    // R4's per-vertex m_taa_jitter. The previous matrix chained
    // below is last frame's jittered matrix, so velocity stays
    // consistent with both rasters. The lighting projection gets
    // the same adjustment: its reconstruction inverts this matrix's
    // translation row.
    if (!pip) {
        // Record jitter is in pixels; convert to NDC as R4 does
        // (r4_R_render.cpp:542-543), including the y negation.
        const float jx = view.width > 0
            ? 2.f * view.frameRecord.jitterX / static_cast<float>(view.width) : 0.f;
        const float jy = view.height > 0
            ? -2.f * view.frameRecord.jitterY / static_cast<float>(view.height) : 0.f;
        level_frame::jitterClip(view.viewProjection, jx, jy);
        if (view.lighting.active)
            level_frame::jitterClip(view.lighting.projection, jx, jy);
        // R4's HUD shaders jitter the raster and take velocity from the clips
        // before jitter: every HUD raster matrix moves, prevHandsProjection
        // stays unjittered and the HUD velocity writer removes this offset.
        level_frame::jitterClip(view.handsProjection, jx, jy);
        level_frame::jitterClip(view.emissive.hudViewProjection, jx, jy);
        level_frame::jitterClip(view.transparent.hudViewProjection, jx, jy);
        level_frame::jitterClip(view.particles.hudViewProjection, jx, jy);
        view.hudJitterNdc[0] = jx;
        view.hudJitterNdc[1] = jy;
        // The emissive/transparent gates recompute world * VP in
        // double and compare against each draw's stored wvp within
        // 1e-5. Patching the stored float wvp with the float clip
        // adjustment drifts past that bound on real draws (GA frame
        // 1711, emissive draw 5), so the product is recomputed in
        // double from world * jittered VP and stored once as float:
        // the closest float to the validator's own reference.
        auto recomputeWvp = [](float wvp[16], const float world[16], const float vp[16]) {
            for (int row = 0; row < 4; ++row)
                for (int col = 0; col < 4; ++col)
                {
                    double sum = 0.0;
                    for (int k = 0; k < 4; ++k)
                        sum += static_cast<double>(world[row * 4 + k]) *
                            static_cast<double>(vp[k * 4 + col]);
                    wvp[row * 4 + col] = static_cast<float>(sum);
                }
        };
        for (auto& draw : view.emissive.draws)
            recomputeWvp(draw.geometry.wvp, draw.geometry.world,
                draw.hud ? view.emissive.hudViewProjection : view.viewProjection);
        for (auto& draw : view.transparent.hud)
            recomputeWvp(draw.model.wvp, draw.model.world, view.transparent.hudViewProjection);
        for (auto& draw : view.transparent.sorted)
            recomputeWvp(draw.model.wvp, draw.model.world, view.viewProjection);
        for (auto& draw : view.transparent.distort)
            recomputeWvp(draw.model.wvp, draw.model.world, view.viewProjection);
        // S9: the priority list passes the same world * VP gate.
        for (auto& draw : view.transparent.priority)
            recomputeWvp(draw.model.wvp, draw.model.world, view.viewProjection);
        if (r5_diag_gate::frameLog())
            Msg("LEVELFRAME frame=%u play=%u view=main gen=%u phase=%u period=%u "
            "jx=%.6f jy=%.6f px=%.6f py=%.6f hist=%d prev=%d aa=%d",
            view.frameRecord.frame, view.frameRecord.play,
            view.frameRecord.generation, view.frameRecord.jitterPhase,
            view.frameRecord.jitterPeriod, jx, jy,
            view.frameRecord.jitterX, view.frameRecord.jitterY,
            view.frameRecord.historyValid ? 1 : 0,
            s.hasPrevViewProjection[0] ? 1 : 0,
            view.frameRecord.aaEnabled ? 1 : 0);
    }
    std::memcpy(view.frameRecord.viewProjection, view.viewProjection,
        sizeof(view.frameRecord.viewProjection));

    // N8 M1 1C: motion record for this view. Previous is the last
    // view-projection this same view presented; the two views never share
    // a previous matrix (a swapped previous must fail downstream).
    {
        const std::size_t vi = pip ? 1u : 0u;
        std::memcpy(view.motion.viewProjection.m, view.viewProjection,
            sizeof(view.motion.viewProjection.m));
        view.motion.pip = pip;
        view.motion.hasPrevious = s.hasPrevViewProjection[vi];
        if (s.hasPrevViewProjection[vi])
            std::memcpy(view.motion.prevViewProjection.m, s.prevViewProjection[vi],
                sizeof(view.motion.prevViewProjection.m));
        else
            std::memcpy(view.motion.prevViewProjection.m, view.viewProjection,
                sizeof(view.motion.prevViewProjection.m));
        std::memcpy(s.prevViewProjection[vi], view.viewProjection,
            sizeof(s.prevViewProjection[vi]));
        s.hasPrevViewProjection[vi] = true;
    }

    // Rest-of-M1: PiP producers. The sampling bounds are the PiP
    // render's own scissor rect (computed in RenderPipScopePass before
    // this commit); the lens circle comes from the previous frame's
    // projected lens discs (the same source R4's tight bounds use),
    // with the scissor rect as the formula fallback. Main views and
    // unzoomed frames keep both packets inactive, exactly as before.
    if (pip) {
        const Irect& rect = renderer.m_PipScissorRect;
        if (rect.x2 > rect.x1 && rect.y2 > rect.y1 &&
            rect.x1 >= 0 && rect.y1 >= 0 &&
            rect.x2 <= static_cast<int>(view.width) &&
            rect.y2 <= static_cast<int>(view.height)) {
            view.pipSampling.active = true;
            view.pipSampling.bounds.x = rect.x1;
            view.pipSampling.bounds.y = rect.y1;
            view.pipSampling.bounds.width = rect.x2 - rect.x1;
            view.pipSampling.bounds.height = rect.y2 - rect.y1;
        }
        view.lens.eyecupShade = 1.f; // no R4 surround-shade scalar exists
        bool haveCircle = false;
        {
            SPipLensDisc discs[kPipMaxLensDiscs];
            PipLensFrameStatus discStatus = PipLensFrameStatus::None;
            const u32 discCount = PipLensPrevDiscs(discs, discStatus);
            if (discStatus == PipLensFrameStatus::Ready && discCount > 0) {
                const Fmatrix& hud = Device.mFullTransform_hud;
                auto project = [&hud](const Fvector& p, float& u, float& v) {
                    const float w = p.x * hud._14 + p.y * hud._24 +
                        p.z * hud._34 + hud._44;
                    if (!(w > 1e-4f)) return false;
                    u = 0.5f + 0.5f * (p.x * hud._11 + p.y * hud._21 +
                        p.z * hud._31 + hud._41) / w;
                    v = 0.5f - 0.5f * (p.x * hud._12 + p.y * hud._22 +
                        p.z * hud._32 + hud._42) / w;
                    return std::isfinite(u) && std::isfinite(v);
                };
                Fvector center{};
                for (u32 d = 0; d < discCount; ++d) center.add(discs[d].center);
                center.div(static_cast<float>(discCount));
                float cu = 0.f, cv = 0.f;
                if (project(center, cu, cv)) {
                    const float aspect = view.height > 0
                        ? static_cast<float>(view.width) / static_cast<float>(view.height)
                        : 1.f;
                    float radius = 0.f;
                    bool ok = true;
                    for (u32 d = 0; d < discCount && ok; ++d) {
                        const SPipLensDisc& disc = discs[d];
                        const float s = 0.5f * disc.scaleK * disc.fit * disc.expMul;
                        const Fvector edges[4] = {
                            { disc.center.x + disc.axisV.x * s, disc.center.y + disc.axisV.y * s, disc.center.z + disc.axisV.z * s },
                            { disc.center.x - disc.axisV.x * s, disc.center.y - disc.axisV.y * s, disc.center.z - disc.axisV.z * s },
                            { disc.center.x + disc.axisU.x * s, disc.center.y + disc.axisU.y * s, disc.center.z + disc.axisU.z * s },
                            { disc.center.x - disc.axisU.x * s, disc.center.y - disc.axisU.y * s, disc.center.z - disc.axisU.z * s },
                        };
                        for (const Fvector& edge : edges) {
                            float eu = 0.f, ev = 0.f;
                            if (!project(edge, eu, ev)) { ok = false; break; }
                            const float ry = std::fabs(ev - cv);
                            const float rx = std::fabs(eu - cu) * aspect;
                            radius = (std::max)(radius, (std::max)(ry, rx));
                        }
                    }
                    if (ok && std::isfinite(radius) && radius > 0.f) {
                        view.lens.circle.centerX = cu;
                        view.lens.circle.centerY = cv;
                        view.lens.circle.radius = radius;
                        haveCircle = true;
                    }
                }
            }
        }
        if (!haveCircle && view.pipSampling.active) {
            const float w = static_cast<float>(view.width);
            const float h = static_cast<float>(view.height);
            view.lens.circle.centerX =
                (static_cast<float>(rect.x1) + static_cast<float>(rect.x2)) * 0.5f / w;
            view.lens.circle.centerY =
                (static_cast<float>(rect.y1) + static_cast<float>(rect.y2)) * 0.5f / h;
            view.lens.circle.radius =
                static_cast<float>(rect.y2 - rect.y1) * 0.5f / h;
            haveCircle = view.lens.circle.radius > 0.f;
        }
        view.lens.active = haveCircle && level_lens::validPacket(view.lens);
        // Deliberate-failure control: -lwm shifts
        // the circle centre a quarter frame, so the sampled lens
        // composite lands in the wrong place and the GA verifier
        // must reject it (mirroring would be invisible: the real
        // centre sits within 0.002 of the frame centre).
        if (view.lens.active &&
            r5_diag_gate::has("-lwm")) {
            view.lens.circle.centerX += 0.25f;
            view.lens.circle.centerY += 0.25f;
        }
        // N8 M1 scope audit: the native scissor/bounds and lens state
        // for this PiP view, logged every PiP frame so cadence (one
        // line per committed PiP frame) and bounds can be checked
        // against R4's R4LENS rect offline.
        if (r5_diag_gate::frameLog())
            Msg("LEVELPIP frame=%u play=%u active=%d rect=%d,%d %dx%d "
            "lens=%d circle=%.6f,%.6f r=%.6f shade=%.6f",
            view.frame, view.play, view.pipSampling.active ? 1 : 0,
            view.pipSampling.bounds.x, view.pipSampling.bounds.y,
            view.pipSampling.bounds.width, view.pipSampling.bounds.height,
            view.lens.active ? 1 : 0,
            static_cast<double>(view.lens.circle.centerX),
            static_cast<double>(view.lens.circle.centerY),
            static_cast<double>(view.lens.circle.radius),
            static_cast<double>(view.lens.eyecupShade));
    }

    // Live per-view 3DSS reticle draw export (main view only, inactive in legacy/unzoomed).
    if (!pip) {
        level_reticle_bridge::harvestMain(renderer, view, s.generation);
        // The values R4 binds as eye_position and L_sun_dir_w.
        if (view.reticle.active && g_pGamePersistent && g_pGamePersistent->Environment().CurrentEnv) {
            const auto& eye = Device.vCameraPosition;
            const auto& sun = g_pGamePersistent->Environment().CurrentEnv->sun_dir;
            view.reticle.eyeWorld = {eye.x, eye.y, eye.z};
            view.reticle.sunDirWorld = {sun.x, sun.y, sun.z};
        }
        if (view.reticle.active && r5_diag_gate::has("-lwm"))
            view.reticle.lensMaskControl = true;
    }

#if defined(OGSR_PRIVATE_FAULT)
    // Private fault build only: force the historical material-binding
    // failure from the 112th committed main view, so a strict replay
    // aborts with LEVELIVE error test_model_unbound and the last
    // successful present is 111. Interactive runs never reach here as
    // a proof; strict is the only gate that counts.
    if (!pip && faultArmed()) {
        ++s.faultMainViews;
        if (s.faultMainViews >= 112) {
            fail("test_model_unbound");
            return;
        }
    }
#endif
    if (s.native) {
        view.postDof = capturePostDof(renderer.Target, pip, ps_pnv_mode);
        // -s0omit: every effect that changes each frame, for comparisons with the old base.
        static const bool virtualHeightOmitted = r5_diag_gate::has("-vhomit") ||
            r5_diag_gate::has("-s0omit");
        static const bool terrainShiftOmitted = r5_diag_gate::has("-tpomit");
        // Lead 44A: off in hybrid (M1 depth and terrain samples).
        view.virtualHeight = {HW.nativeOnly && !virtualHeightOmitted,
            ps_r2_ls_flags_ext.test(R2FLAGEXT_TERRAIN_PARALLAX) != 0, !terrainShiftOmitted,
            {ps_ssfx_terrain_pom.x, ps_ssfx_terrain_pom.y, ps_ssfx_terrain_pom.z,
                ps_ssfx_terrain_pom_refine ? 1.f : 0.f},
            {ps_ssfx_terrain_offset.x, ps_ssfx_terrain_offset.y, ps_ssfx_terrain_offset.z,
                ps_ssfx_terrain_offset.w}};
        // Native only, as virtualHeight. -level_terrain_puddles_omit is the negative.
        static const bool terrainPuddlesOmitted =
            r5_diag_gate::has("-level_terrain_puddles_omit");
        view.terrainPuddles = {};
        // "Puddles and reflections" off: R4 compiles without SSFX_PUDDLES.
        if (HW.nativeOnly && !terrainPuddlesOmitted && ps_r2_ls_flags_ext.test(R2FLAGEXT_SSLR) &&
            g_pGamePersistent->Environment().CurrentEnv)
        {
            const auto& gloss = level_gloss_loader::state();
            view.terrainPuddles = {gloss.puddlePerlin, gloss.puddleNormal,
                g_pGamePersistent->Environment().CurrentEnv->rain_density, Device.fTimeGlobal, gloss.puddleSplash};
            // r_terrain_parallax_enable: the native near-terrain shader has no puddles.
            // count is the running number of wet views; logged at 1, 2, 4, 8...
            static uint64_t puddleOmits = 0;
            if (view.virtualHeight.on && view.virtualHeight.terrainParallax &&
                g_pGamePersistent->Environment().wetness_factor > 0.f &&
                std::has_single_bit(++puddleOmits))
                Msg("R5OMIT %u terrain_puddles reason=terrain_parallax count=%llu", Device.dwFrame, puddleOmits);
        }
        // Native only. -level_ssr_omit is the negative.
        static const bool ssrOmitted = r5_diag_gate::has("-level_ssr_omit");
        view.ssr = {};
        if (HW.nativeOnly && !ssrOmitted && view.deferred && ps_r2_ls_flags_ext.test(R2FLAGEXT_SSLR) &&
            g_pGamePersistent->Environment().CurrentEnv && !fis_zero(g_pGamePersistent->Environment().wetness_factor))
        {
            const CEnvDescriptorMixer& env = *g_pGamePersistent->Environment().CurrentEnv;
            auto& s = view.ssr;
            s.active = true;
            s.log = [](const char* line) { Msg("%s", line); };
            std::memcpy(s.setup, &ps_ssfx_ssr_1, sizeof(s.setup));
            std::memcpy(s.ssr2, &ps_ssfx_ssr_2, sizeof(s.ssr2));
            // ssfx_ssr_1 w: R4's ray noise, off by default, is not drawn.
            static uint64_t noiseOmits = 0;
            if (s.setup[3] > 0.f && std::has_single_bit(++noiseOmits))
                Msg("R5OMIT %u ssr_ray_noise reason=not_ported count=%llu", Device.dwFrame, noiseOmits);
            const float sky[3] = {env.sky_color.z, env.sky_color.y, env.sky_color.x};
            for (int i = 0; i < 3; ++i)
                s.skyColor[i] = std::clamp(sky[i] * 3.f, 0.f, 1.f);
            s.skyColor[3] = env.sky_rotation;
            s.skyWeight = env.weight;
            s.rain = env.rain_density;
            s.underground = ps_ssfx_is_underground ? 1.f : 0.f;
            s.fogScale = 1.f / (env.fog_far - env.fog_near);
            s.fogBias = -env.fog_near * s.fogScale;
        }
        // Last frame's wind and benders, from the words R4 binds as *_old. MAIN only:
        // the scope has no velocity target. -wmomit is the negative.
        static const bool windMotionOmitted = r5_diag_gate::has("-wmomit");
        view.windMotion.reset();
        if (HW.nativeOnly && !pip && !windMotionOmitted && !r5::legacyN7Mode() &&
            g_pGamePersistent->Environment().CurrentEnv)
        {
            const auto& environment = g_pGamePersistent->Environment();
            level_wind_motion::Previous previous{environment.CurrentEnv->wind_direction_old,
                environment.CurrentEnv->wind_velocity_old,
                {environment.wind_anim_old.x, environment.wind_anim_old.y, environment.wind_anim_old.z}};
            if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SSFX_INTER_GRASS))
            {
                static_assert(sizeof(grass_shader_data_old.pos) + sizeof(grass_shader_data_old.dir) == sizeof(previous.benders));
                std::memcpy(previous.benders, &grass_shader_data_old.pos, sizeof(grass_shader_data_old.pos));
                std::memcpy(previous.benders + 16, &grass_shader_data_old.dir, sizeof(grass_shader_data_old.dir));
            }
            if (!level_wind_motion::valid(previous))
            {
                fail("wind_motion_finite");
                return;
            }
            view.windMotion = previous;
        }
        const level_post_bloom::ImageCorrections imageCorrections{
            ps_r2_img_exposure, ps_r2_img_gamma, ps_r2_img_saturation,
            {ps_r2_img_cg.x, ps_r2_img_cg.y, ps_r2_img_cg.z}};
        const level_post_bloom::ColorGrade grade{imageCorrections.exposure, imageCorrections.saturation,
            imageCorrections.color, ps_r2_ls_flags.test(R2FLAGEXT_USE_ACES) != 0};
        if (level_view::parityCapturedForView(pip, HW.nativeOnly, s.gradePresent, r5::legacyN7Mode())) {
            static const bool syntheticParity = r5_diag_gate::has("-level_post_trace_test") ||
                r5_diag_gate::has("-ptt");
            if (!syntheticParity && view.deferred) {
                view.mainParity = level_view::MainParity{
                    ps_r2_ls_flags.test(R2FLAG_SSFX_HEIGHT_FOG) != 0, grade};
            }
        }
        if (!pip) {
            view.postBloomGates = {shader_exports.get_hud_params().x, scope_fake_radius, ps_pnv_mode};
            if (s.gradePresent && !r5::legacyN7Mode()) {
                static const bool syntheticPost = r5_diag_gate::has("-level_post_trace_test") ||
                    r5_diag_gate::has("-ptt");
                if (auto* target = renderer.Target) {
                    const bool heatvision = level_post_dof::isHeatvision(ps_pnv_mode);
                    auto& shafts = view.postShafts;
                    shafts.display = {target->GetDisplayWidth(), target->GetDisplayHeight()};
                    shafts.manowarSelected = (ps_r_sunshafts_mode & SS_SS_MASK) == SS_SS_MANOWAR;
                    if (heatvision || !ps_r_sun_shafts ||
                        (g_pGamePersistent && g_pGamePersistent->Environment().CurrentEnv &&
                         renderer.Lights.sun_adapted._get())) {
                        shafts.decision = level_post_shafts::r4Decision(heatvision,
                            !heatvision && target->need_to_render_sunshafts(),
                            (ps_r_sunshafts_mode & SS_SS_MASK) == SS_SS_OGSE,
                            (ps_r_sunshafts_mode & SS_SS_MASK) == SS_SS_MANOWAR);
                    }
                    if (HW.nativeOnly && ps_r_sun_shafts && (ps_r_sunshafts_mode & SS_VOLUMETRIC) != 0) {
                        // R4 accum_direct_volumetric and its far cascade inputs.
                        auto& volumetric = shafts.volumetric;
                        volumetric.selected = true;
                        volumetric.quality = ps_r_sun_shafts;
                        const light* sun = smart_cast<light*>(renderer.Lights.sun_adapted._get());
                        if (sun && g_pGamePersistent && g_pGamePersistent->Environment().CurrentEnv &&
                            target->need_to_render_sunshafts()) {
                            const auto& env = *g_pGamePersistent->Environment().CurrentEnv;
                            Fvector direction;
                            Device.mView.transform_dir(direction, sun->direction);
                            direction.normalize();
                            volumetric.intensity = env.m_fSunShaftsIntensity;
                            volumetric.sunColor = {sun->color.r, sun->color.g, sun->color.b};
                            volumetric.sunDirection = {direction.x, direction.y, direction.z};
                            volumetric.fogNear = env.fog_near;
                            volumetric.fogFar = env.fog_far;
                            volumetric.draw = env.fog_far > env.fog_near;
                        }
                    }
                    if (shafts.decision == level_post_shafts::Decision::ogse ||
                        shafts.decision == level_post_shafts::Decision::manowar) {
                        const auto& env = *g_pGamePersistent->Environment().CurrentEnv;
                        const auto& eye = Device.vCameraPosition;
                        const auto& forward = Device.vCameraDirection;
                        auto& blur = shafts.blur;
                        // R4 uploads the unjittered Fmatrix transposed to shader rows.
                        for (std::size_t row = 0; row < 4; ++row)
                            for (std::size_t col = 0; col < 4; ++col)
                                blur.viewProjection[row * 4 + col] = viewProjection[col * 4 + row];
                        blur.eyePosition = {eye.x, eye.y, eye.z, 1.f};
                        blur.eyeDirection = {forward.x, forward.y, forward.z, 0.f};
                        blur.sunDirection = {env.sun_dir.x, env.sun_dir.y, env.sun_dir.z, 0.f};
                        blur.intensity = env.m_fSunShaftsIntensity * 3.3f;
                        blur.length = ps_r_ss_sunshafts_length;
                        blur.radius = ps_r_ss_sunshafts_radius;
                        shafts.manowar = {ps_r_prop_ss_radius, ps_r_prop_ss_blend, ps_r_prop_ss_sample_step_phase0,
                            ps_r_prop_ss_sample_step_phase1, env.m_fSunShaftsIntensity};
                        if (!syntheticPost) {
                            // Match the R4 L_sun_color recorder and E4 Lua texture binding.
                            shafts.final.sunColor = {env.sun_color.x, env.sun_color.y, env.sun_color.z, 0.f};
                            if (const auto* resources = Device.m_pRender->GetResourceManager()) {
                                // Nothing creates a surface for this name, so R4 binds a null SRV.
                                // Native-only loads no sunshaft blender and never registers it.
                                const auto textures = resources->FindTexture("$user$jitter_hq");
                                const auto* texture = textures.empty()
                                    ? nullptr : static_cast<const CTexture*>(textures.front());
                                shafts.final.jitterHq = texture && texture->get_SRView()
                                    ? level_post_shafts::JitterHq::bound : level_post_shafts::JitterHq::nullSrv;
                            }
                        }
                    }
                }
                view.imageCorrections = imageCorrections;
                if (!syntheticPost && view.deferred && r5::liveStaticMode()) {
                    auto& exposure = view.exposureInputs;
                    static const bool deviceDt = level_exposure::liveOptionEnabled(
                        treeParityOverride(L"OGSR_N8_EXPOSURE_DT"));
                    static const bool resetAtStart = level_exposure::liveOptionEnabled(
                        treeParityOverride(L"OGSR_N8_EXPOSURE_START"));
                    if (deviceDt)
                        exposure.deviceDt = Device.fTimeDelta;
                    if (HW.nativeOnly) // lead item 202: hybrid keeps its M1 output
                        exposure.params = level_exposure::r4Params(ps_r2_ls_flags.test(R2FLAG_TONEMAP),
                            ps_r2_tonemap_middlegray, ps_r2_tonemap_amount, ps_r2_tonemap_adaptation,
                            ps_r2_tonemap_low_lum);
                    if (resetAtStart) {
                        using level_exposure::StartupPhase;
                        exposure.startup = StartupPhase::ordinary;
                        if (play == level_live::kUnavailablePlay && !view.shadows.active)
                            exposure.startup = StartupPhase::preplay;
                        else if (play != level_live::kUnavailablePlay && view.shadows.active)
                            exposure.startup = StartupPhase::shadowed;
                    }
                }
                // Keep the synthetic post-chain control independent of the live PP clock.
                if (!syntheticPost && r5::liveStaticMode() && renderer.Target)
                {
                    view.postPp = renderer.Target->capturePostPp();
                    view.flare = level_flare_bridge::capture(view.frame, view.play, view.pip);
                    // M3 S6/S7 are native only: hybrid keeps its M1 output.
                    if (HW.nativeOnly)
                    {
                        view.lensFlare = level_flare_bridge::captureLens(view.viewProjection);
                        view.sunDisc = level_flare_bridge::captureSun(view.frame);
                        view.storm = level_storm_bridge::capture(view.frame, view.play, view.pip);
                    }
                    view.cas = ps_r_cas;
                }
            }
        }

        // M3 lead item 49 E: R4's scope view draws the sky's sun/moon sprite and
        // render_forward's rain, bolt, wet surfaces and puddles too. Native only.
        // The shader lens flare is captured so its PiP omission row can log.
        if (level_view::sceneEffectsCapturedForPip(pip, HW.nativeOnly, s.gradePresent, r5::legacyN7Mode()) &&
            r5::liveStaticMode() && renderer.Target)
        {
            static const bool syntheticScope = r5_diag_gate::has("-level_post_trace_test") ||
                r5_diag_gate::has("-ptt");
            if (!syntheticScope)
            {
                view.lensFlare = level_flare_bridge::captureLens(view.viewProjection);
                view.sunDisc = level_flare_bridge::captureSun(view.frame);
                view.storm = level_storm_bridge::capture(view.frame, view.play, view.pip);
            }
        }

        // Snapshot the live flag and the same effective settings as the R4
        // ssfx_bloom_1 binder. Each submitted view owns its snapshot.
        if (ps_r2_ls_flags.test(R2FLAG_SSFX_BLOOM)) {
            using level_post_bloom::SettingsSource;
            if (!ps_ssfx_bloom_use_presets) {
                view.postBloom = {SettingsSource::console, ps_ssfx_bloom_1.x,
                    ps_ssfx_bloom_1.y, ps_ssfx_bloom_1.w};
            } else if (g_pGamePersistent && g_pGamePersistent->Environment().CurrentEnv) {
                const auto& env = *g_pGamePersistent->Environment().CurrentEnv;
                view.postBloom = {SettingsSource::environment, env.bloom_threshold,
                    env.bloom_exposure, env.bloom_sky_intensity};
            } else {
                view.postBloom.source = SettingsSource::missingEnvironment;
            }
            view.postBloom.downsampleRadius = ps_ssfx_bloom_2.x;
            view.postBloom.vibrance = ps_ssfx_bloom_2.y;
            // R4 has ended temporal upscale input before bloom, so the
            // screen_res binder uses the display extent even for a smaller G-buffer.
            view.postBloom.screenRes = renderer.Target
                ? level_post_bloom::Extent{renderer.Target->GetDisplayWidth(), renderer.Target->GetDisplayHeight()}
                : level_post_bloom::Extent{Device.dwWidth, Device.dwHeight};
            view.postBloom.maskEnabled = ps_r2_ls_flags_ext.test(R2FLAGEXT_MASK);
            view.postBloom.maskControl = ps_r2_ls_flags_ext.test(R2FLAGEXT_MASK_CONTROL);
            view.postBloom.grade = grade;
        }
        r5::textureTime(Device.dwTimeContinual); // animated level textures: the frame R4 binds this frame
        if (level_recover::inject(level_recover::Step::view)) {
            fail("injected_view");
            return;
        }
        if (level_recover::inject(level_recover::Step::terminal)) {
            fatal("injected_terminal");
            return;
        }
        if (!r5::enqueueLiveView(view)) {
            const char* guard = "";
            int ordinal = -1;
            long hr = 0;
            r5::liveRejectInfo(&guard, &ordinal, &hr);
            Msg("LEVELIVE reject frame=%u play=%u view=%s guard=%s "
                "ordinal=%d hr=0x%08lx",
                view.frame, view.play, pip ? "pip" : "main",
                guard && guard[0] ? guard : "none", ordinal,
                static_cast<unsigned long>(hr));
            fatal(FAILED(hr) ? "backend_broken" : pip ? "backend_rejected_pip" : "backend_rejected_main");
            return;
        }
        // N8 M1 1D: only an actually enqueued view arms its history for
        // the next frame; a skipped present must never commit.
        s.frameSequencer.commitPresented(level_frame::viewId(pip),
            view.frameRecord.aaEnabled);
        if (!s.root.empty())
            logPostDof(view.postDof, true, pip, frame, playIdx, sampled);
    } else if (sampled) {
        if (!r4diag::submit(view, renderer)) {
            fatal(pip ? "backend_rejected_pip" : "backend_rejected_main");
            return;
        }
    }

    if (sunArmed && view.shadows.active)
        logSunAccepted(view.frame, view.play, view.pip, view.shadows, view.receiver, sunPending,
            view.wallmarks, view.particles, view.forward, view.emissive, view.transparent,
            view.meadow, view.local, view.equipment, sampled);

    if (r5_diag_gate::frameLog()) {
        const std::string line = level_live::formatViewLine(
            view.frame, view.play, view.pip, sector, s.generation, view.width, view.height,
            view.draws.data(), view.draws.size(), view.viewProjection);
        Msg("%s", line.c_str());
        const std::string lodLine = level_live::formatLodLine(
            view.frame, view.pip, s.progressiveCount, s.progressive.state);
        Msg("%s", lodLine.c_str());
    }
    if (s.foliageActive && r5_diag_gate::frameLog())
        Msg("%s", formatTreeLine(view.frame, view.pip, s.zeroTriangles, view.trees).c_str());
    if (view.pipWind && sampled)
        for (const auto& tree : view.trees)
            logTreeWind(view, tree, view.draws[tree.ordinal].visual, "accepted");
    if (!view.pip && sampled && (view.mainWind || view.mainTreeAlphaRef || traceMainFoliage()))
        logMainFoliage(view);
    if (s.atmosphereActive && r5_diag_gate::frameLog())
        Msg("%s", formatSkyLine(view.frame, view.pip, view.atmosphere).c_str());
    // N6 M1: accepted-view rows follow the view's LEVELSKY row exactly.
    if (rigid)
        level_rigid_bridge::logAccepted(view.frame, view.pip, view.rigid);
    // N6 M2: the LEVELSKIN row follows the same view's LEVELRIGIDKEY row.
    if (skin)
        level_skin_bridge::logAccepted(view.frame, view.pip, view.skin);
    // N6 M3: the LEVELHANDS row follows the same main view's LEVELSKIN row, in
    // the accepted-view order, including preplay and zero-draw frames.
    if (hands)
        level_hands_bridge::logAccepted(view.frame, view.pip, view.hands, view.handsProjection);
    // N7 M1: the LEVELLIGHT row (or the single boot case's LEVELLIGHTBOOT
    // row) follows the same view's LEVELHANDS row on main and its LEVELSKIN
    // row on pip; sampled views then emit their ordered LEVELLIGHTDATA
    // receipt chunks. No new sample file is written.
    if (lighting)
        level_lighting_bridge::logAccepted(view.frame, view.pip, view.lighting, sampled);
    // N7 M1 deferred: the LEVELGBMAT chunks follow this view's lighting rows
    // without interrupting the illumination sequence, and only after the
    // enqueue/submit above succeeded; sampled deferred views only.
    if (view.deferred && sampled)
        logStaticMaterial(view.frame, view.pip, view.staticMaterial);
    // N7 M1 deferred gloss: the LEVELGBGLOSS chunks follow this view's
    // LEVELGBMAT chunks, sampled deferred views only, prior grammar unchanged.
    if (view.deferred && sampled)
        logStaticGloss(view.frame, view.pip, view.staticGloss);
    // N7 M1 D foliage normal: one LEVELGBLEAF row per Foliage draw only, in
    // ascending draw-ordinal order, after all LEVELGBGLOSS chunks of the same
    // sampled deferred view. The ordinal is the dense draw index into the
    // view's staticGloss bindings, both numbers unsigned decimal.
    if (view.deferred && sampled)
        logStaticLeaf(view.frame, view.pip, view.staticGloss);
    // N7 M1 D static detail: one LEVELGBDETAIL row per draw whose
    // detailImage is not the unused sentinel, in ascending draw-ordinal
    // order, after all LEVELGBLEAF rows of the same sampled deferred view.
    // Unsigned decimal throughout except the float scale bits (lowercase
    // hex8).
    if (view.deferred && sampled)
        logStaticDetail(view.frame, view.pip, view.staticGloss);
    // N7 M1 static parallax: one LEVELGBPOM row per draw whose parallax
    // class is not None, in ascending draw-ordinal order, after all
    // LEVELGBDETAIL rows of the same sampled deferred view. Unsigned
    // decimal throughout except the five float bit words (lowercase hex8).
    if (view.deferred && sampled)
        logStaticPom(view.frame, view.pip, view.staticGloss);
    // N7 M1 weather (D): the sampled-only LEVELWEATHER row follows the same
    // view's LEVELGBPOM rows, then one LEVELWEATHERWVP row per active layer
    // (sky, then clouds when present), then the sampled-only LEVELENV row.
    // Grammar unchanged otherwise.
    if (view.deferred && sampled) {
        Msg("%s", formatWeatherLine(view.frame, view.pip, view.weather).c_str());
        logWeatherWvp(view.frame, view.pip, "sky", view.weather.sky.wvp);
        if (view.weather.clouds)
            logWeatherWvp(view.frame, view.pip, "clouds", view.weather.dome.wvp);
        Msg("%s", formatEnvLine(view.frame, view.pip, view.weather).c_str());
        Msg("%s", formatBrdfLine(view.frame, view.pip, view.direct).c_str());
        // N7 M1 deferred animated models (D): one LEVELMODEL row per draw in
        // rigid, skin, hands order right after the LEVELBRDF row, sampled
        // deferred views only.
        level_model_bridge::logModel(view.frame, view.pip, view.modelSurface);
        // N7 M1 animated alpha (D): one LEVELMODELCUT row per Mode::Aref
        // binding right after those LEVELMODEL rows, dense in the original
        // rigid then skin order with the binding's own stream ordinal and
        // the live ps_r_alphatest_threshold word. Existing LEVELMODEL rows
        // stay byte-identical; every other mode stays row-free.
        level_model_bridge::logCut(view.frame, view.pip, view.modelSurface);
        // N7 M1 animated PN (D): one LEVELMODELPN row per PN binding right
        // after those LEVELMODELCUT rows, in rigid, skin, hands order with the
        // stream ordinal of the binding, its harvest lod word, the derived
        // hardware tessellation factor and the 16 row-major projection words.
        // Sampled deferred views only; earlier rows stay byte-identical.
        level_model_bridge::logPN(view.frame, view.pip, view.modelSurface);
    }
    if (sampled && view.staticAref)
        logStaticAref(view);
}

inline void fillBinding(const void* key, level_live::Candidate& candidate) {
    const State& s = state();
    const auto it = s.visuals.find(key);
    if (it == s.visuals.end()) return;
    const Binding& binding = it->second;
    candidate.hasBinding = true;
    candidate.object = binding.visual;
    candidate.generation = binding.generation;
    candidate.boundType = binding.type;
    candidate.boundShader = binding.shaderId;
    candidate.boundNormal = binding.normal;
}

} // namespace level_live_bridge
