#pragma once
#include "../../Include/r5_diag_gate.h"
// N6 M3 first-person hand producer (-level_hands, exact argv switch).
// Included from the engine PCH context (r__dsgraph_render.cpp directly,
// level_live_bridge.h for the R4 translation units); never from a backend
// header.
//
// Scope: the real main HUD map of the same view, i.e. exactly the visual set
// the ordinary HUD pass (R_dsgraph_structure::r_dsgraph_render_hud) renders:
// every item of mapHUD in its traverse_left_right order, with the original
// calcLOD(item.first) and the same mesh windows. One item belongs to the
// hands stream only when its visual is a hardware skinned CSkeletonX part
// whose IKinematics parent is a live player hand, resolved by the frozen
// identity API levelHandSlot (G): slot 1 (m_model) or slot 2 (m_model_2) with
// a nonzero pair lifetime. Object identity of a hands draw is that slot in a
// namespace scoped to hands; a hand pair load, a level reload and every
// address/id reuse get a new lifetime, so continuity can never leak across a
// replacement. Everything else in mapHUD is excluded from this milestone and
// is never drawn or packed here (no attached item, no name filter, no
// invented attachment).
//
// The switch is exact opt-in on the frozen -level_skin path and fails closed
// otherwise: -level_hands requires -level_skin (so the whole -level_rigid /
// level_live chain is already valid) and either the native live no-import
// pairing (-level_live with the exact -level_live_no_import switch; stream
// only, no draw) or the R4 live control mode with -level_opaque_control (real
// hand draws, and only inside an active reference replay). A duplicate switch,
// a missing dependency, native combined with -level_opaque_control,
// -level_live_no_import outside native live, or a control request without
// -level_opaque_control fails loudly with one LEVELHANDS error row and never
// falls back silently. The renderer identity, catalog and replay prerequisites
// of each mode stay owned by level_live_bridge / level_opaque_control, which
// already fail loudly; this gate only adds the hands-specific exact pairing on
// top of them.
//
// The reference-replay requirement of the R4 control path is checked at the
// first actual render, never at init: ImmersionReplay state is not final when
// the command line is first read, and the existing level_opaque_control gate
// already refuses a well-formed opaque request outside an active reference.
// The hands producer repeats the check at its own draw site so its contract
// never depends on that other module staying as it is.
//
// Stream and continuity reuse the frozen M2 machinery instead of a second
// packing implementation: the immutable geometry goes through the world skin
// cache (level_skin_bridge::geometryForHands, same per-generation cache, same
// replica-keyed entries, same packRow/core::packVertex quantization and
// residual rule), the palette is the real current CPU row block read from the
// same LL_GetTransform_R the engine uploads (level_skin_bridge::fillPalette),
// and validate/digest/keyDigest are the frozen level_skin helpers over a
// level_skin::Stream. Continuity is a separate level_skin::History instance,
// main view only, so hands never share the world skin counters, history or the
// R4 observer session.
//
// Each accepted main view logs exactly one row after its LEVELSKIN row:
//   LEVELHANDS <dev> main <selected> <history> <digest16> <keyDigest16>
//              <16 hex8 words of handsProjection>
// where selected is that view's hand draw count (zero on a hidden or preplay
// frame), history counts the draws that reused the previous world/palette,
// and handsProjection is copied bit for bit from Device.mFullTransform_hud.
// Pip views, unarmed runs and failures never log a row; a failure is loud
// (LEVELHANDS error) and fails the commit instead of publishing a view
// without its hands.
//
// Author: DeepSeek V4.1 Flash 1017 (deepseek)

#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string>
#include <utility>

#include <shellapi.h>

#include "../../Include/level_recover.h"
#include "../../Include/level_hands.h"
#include "../../Include/level_live.h"
#include "../../Include/level_skin.h"
#include "../../Include/level_view.h"
#include "level_skin_bridge.h"

class R_dsgraph_structure;

namespace level_hands_bridge
{

// Frozen draw-list limit of level_hands::validate (draws per view, empty
// included). Checked before any allocation so a runaway list fails, not grows.
constexpr uint32_t kMaxDraws = 4096u;

struct State
{
    bool parsed = false;
    bool enabled = false; // exact -level_hands on a valid -level_skin mode
    bool failed = false;
    bool native = false;  // -level_live + -level_live_no_import: stream only, no draw
    bool control = false; // -level_live_control with -level_opaque_control
    bool open = false;    // a main view is being harvested
    bool viewRequested = false; // that view must be prepared or its commit fails
    uint32_t viewDev = 0;
    uint32_t offered = 0;  // registered hand leaves offered in this view
    uint32_t selected = 0; // draws built from them
    float projection[16]{}; // Device.mFullTransform_hud of this view, bit for bit
    // Rest-of-M1: previous view's HUD projection for per-object
    // velocity (the hands stream had no previous projection anywhere).
    float prevProjection[16]{};
    bool hasPrevProjection = false;
    level_skin::Stream stream;
    level_skin::History history; // separate from the world skin history
};

inline State& state()
{
    static State s;
    return s;
}

inline void clearView(State& s)
{
    s.stream = level_skin::Stream{};
    s.offered = 0;
    s.selected = 0;
    s.viewDev = 0;
    s.open = false;
    s.viewRequested = false;
}

inline void fail(const char* token)
{
    State& s = state();
    if (s.failed)
        return;
    s.failed = true;
    s.open = false;
    // A view that already began a harvest stays requested: its commit must
    // fail before dispatch instead of publishing a hand-free view.
    s.stream = level_skin::Stream{};
    s.offered = 0;
    s.selected = 0;
    Msg("LEVELHANDS error %s", token ? token : "unknown");
}

// Exact case-sensitive switch parse on the main thread, once. The hands
// request is only meaningful on the already accepted -level_skin path and in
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

    bool sawHands = false;
    bool sawSkin = false;
    bool sawLive = false;
    bool sawLiveControl = false;
    bool sawOpaque = false;
    bool sawNoImport = false;
    bool duplicate = false;
    bool duplicateNoImport = false;
    // Full scan: never stop at the first duplicate, the remaining tokens still
    // have to be seen so the whole request is judged at once.
    for (int i = 1; i < argc; ++i)
    {
        if (std::wcscmp(argv[i], L"-level_hands") == 0)
        {
            if (sawHands)
                duplicate = true;
            sawHands = true;
        }
        else if (std::wcscmp(argv[i], L"-level_skin") == 0)
            sawSkin = true;
        else if (std::wcscmp(argv[i], L"-level_live") == 0)
            sawLive = true;
        else if (std::wcscmp(argv[i], L"-level_live_control") == 0)
            sawLiveControl = true;
        else if (std::wcscmp(argv[i], L"-level_opaque_control") == 0)
            sawOpaque = true;
        else if (std::wcscmp(argv[i], L"-level_live_no_import") == 0)
        {
            if (sawNoImport)
                duplicateNoImport = true;
            sawNoImport = true;
        }
    }
    LocalFree(argv);

    if (!sawHands)
        return; // Not requested: silent, every other mode is untouched.
    if (duplicate)
    {
        fail("duplicate_level_hands_switch");
        return;
    }
    if (duplicateNoImport)
    {
        fail("duplicate_level_live_no_import_switch");
        return;
    }
    if (!sawSkin)
    {
        fail("level_hands_requires_level_skin");
        return;
    }
    if (sawLive && sawLiveControl)
    {
        fail("level_hands_mode_conflict");
        return;
    }
    // The native live pairing is the no-import one, exact switch included; the
    // opaque-control pairing is R4 only. Mixing them is a conflicting request,
    // never a silent choice of either backend.
    if (sawLive && sawOpaque)
    {
        fail("level_hands_native_rejects_opaque_control");
        return;
    }
    s.native = sawLive;
    s.control = !sawLive && sawLiveControl && sawOpaque;
    if (s.native && !sawNoImport)
    {
        fail("level_hands_native_requires_no_import");
        return;
    }
    // The no-import switch only exists inside native live mode; carrying it
    // into the R4 control pairing is a mispaired command line, not a mode.
    if (!sawLive && sawNoImport)
    {
        fail("level_hands_control_rejects_no_import");
        return;
    }
    if (!s.native && sawLiveControl && !sawOpaque)
    {
        fail("level_hands_requires_opaque_control");
        return;
    }
    if (!s.native && !sawLiveControl)
    {
        fail("level_hands_requires_mode");
        return;
    }
    // The skin producer owns the generation and the frozen pairing checks; a
    // malformed skin chain is already a loud failure there, and the hands
    // stream can never be prepared on top of it.
    if (!level_skin_bridge::enabled())
    {
        fail("level_hands_requires_valid_skin");
        return;
    }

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

// True from beginMain until prepare, cancel, failure or unload: this view must
// be prepared or its commit fails.
inline bool requested()
{
    return state().viewRequested;
}

// Called per main mapHUD item of the armed view only; never parses the command
// line and never runs on a deferred worker.
inline bool collecting()
{
    const State& s = state();
    return s.open && !s.failed;
}

// Level replacement: the stream shares the skin generation (level_skin_bridge
// owns the one monotonic counter, and its own level-load hook drops the shared
// geometry cache), so there is no second generation here. Only the continuity
// and the open view state are dropped, and no visual pointer is ever retained.
// M4 1c: forget a recoverable failure (the live bridge decides when).
inline void recover()
{
    State& s = state();
    s.failed = false;
    clearView(s);
    s.history.clear();
}

inline void onLevelLoad()
{
    if (!enabled())
        return;
    State& s = state();
    if (s.open || s.viewRequested)
    {
        fail("hands_view_not_closed");
        return;
    }
    clearView(s);
    s.history.clear();
}

inline void onLevelUnload()
{
    State& s = state();
    clearView(s);
    s.history.clear();
}

// Opens one main view. Called from the producer entry at the end of the
// immediate priority-0 normal dynamic traversal, after r_main.wait_dynamic and
// before the view commit, with the real Device.mFullTransform_hud of the frame.
inline bool beginMain(uint32_t dev, const float* hudProjection)
{
    if (!active())
        return false;
    State& s = state();
    if (s.open || s.viewRequested)
    {
        fail("duplicate_hands_view");
        return false;
    }
    if (!hudProjection)
    {
        fail("missing_hands_projection");
        return false;
    }
    s.stream = level_skin::Stream{};
    s.offered = 0;
    s.selected = 0;
    s.viewDev = dev;
    std::memcpy(s.projection, hudProjection, sizeof(s.projection));
    s.open = true;
    s.viewRequested = true;
    return true;
}

// Close the current view without publishing anything: drops the request too, so
// the next view starts clean. A producer failure keeps the request instead, see
// fail().
inline void cancel()
{
    clearView(state());
}

// Close the current view and install its stream in the view that is about to
// be dispatched. Continuity is resolved here, before anything is published; a
// rejected resolve publishes nothing and fails the commit.
inline bool prepare(level_view::View& view, uint32_t dev, bool pip)
{
    State& s = state();
    s.open = false;
    if (!s.viewRequested)
        return false;
    if (s.failed)
        return false;
    if (pip)
    {
        fail("hands_pip_view");
        return false;
    }
    if (dev != s.viewDev)
    {
        fail("hands_view_mismatch");
        return false;
    }
    // Active hands are defined on top of the same view's active skin stream and
    // share its nonzero generation; the two streams can never be mixed.
    if (!view.skin.active || view.skin.generation == 0)
    {
        fail("hands_requires_skin");
        return false;
    }

    level_skin::Stream& stream = s.stream;
    stream.active = true;
    stream.generation = view.skin.generation;

    if (!level_skin::validate(stream))
    {
        fail("hands_validate_failed");
        return false;
    }
    if (!s.history.resolve(stream, false, dev))
    {
        fail("hands_history_rejected");
        return false;
    }
    if (!level_skin::validate(stream))
    {
        fail("hands_history_validate_failed");
        return false;
    }
    if (static_cast<uint64_t>(s.selected) != static_cast<uint64_t>(stream.draws.size()))
    {
        fail("hands_selected_count_mismatch");
        return false;
    }
    if (s.selected != s.offered)
    {
        fail("hands_offered_count_mismatch");
        return false;
    }

    view.hands = std::move(stream);
    std::memcpy(view.handsProjection, s.projection, sizeof(view.handsProjection));
    // Rest-of-M1: previous HUD projection for velocity; the first
    // hands view reuses the current one (the no-history rule).
    if (s.hasPrevProjection)
        std::memcpy(view.prevHandsProjection, s.prevProjection,
            sizeof(view.prevHandsProjection));
    else
        std::memcpy(view.prevHandsProjection, s.projection,
            sizeof(view.prevHandsProjection));
    std::memcpy(s.prevProjection, s.projection, sizeof(s.prevProjection));
    s.hasPrevProjection = true;
    s.viewRequested = false;
    return true;
}

// LEVELHANDS <dev> main <selected> <history> <digest16> <keyDigest16>
// <16 hex8 words of handsProjection>. Same LE grammar as LEVELSKY for the
// projection words: the float's IEEE bit pattern printed lowercase, eight hex
// digits, in handsProjection order.
inline std::string formatLine(
    uint32_t dev,
    uint32_t selected,
    uint32_t history,
    uint64_t digest,
    uint64_t keyDigest,
    const float projection[16])
{
    std::string line = "LEVELHANDS ";
    level_live::appendU32(line, dev);
    line += " main ";
    level_live::appendU32(line, selected);
    line.push_back(' ');
    level_live::appendU32(line, history);
    line.push_back(' ');
    level_live::appendDigest(line, digest);
    line.push_back(' ');
    level_live::appendDigest(line, keyDigest);
    line.push_back(' ');
    level_live::appendVp(line, projection);
    return line;
}

// One row per accepted main view, directly after that view's LEVELSKIN row.
// Arms are main-only, so a pip view never logs. The counters are cleared here
// afterwards.
inline void logAccepted(uint32_t dev, bool pip, const level_skin::Stream& hands, const float projection[16])
{
    State& s = state();
    if (s.failed)
        return;
    if (pip)
        return;
    uint32_t history = 0;
    for (const level_skin::Draw& d : hands.draws)
    {
        if (d.history)
            ++history;
    }
    const uint32_t selected = static_cast<uint32_t>(hands.draws.size());
    if (r5_diag_gate::frameLog())
        Msg("%s", formatLine(dev, selected, history, level_skin::digest(hands), level_skin::keyDigest(hands), projection).c_str());
    s.stream = level_skin::Stream{};
    s.offered = 0;
    s.selected = 0;
}

// Implemented in Layers/xrRender/r__dsgraph_render.cpp, the only translation
// unit that owns the actual main mapHUD traversal (render_item). Called at the
// end of the immediate priority-0 normal dynamic traversal, main view only,
// after r_main.wait_dynamic and before the view commit: harvests this frame's
// complete mapHUD in its real traverse_left_right order and, on the R4
// opaque-control path, issues the real hand draws under CHUDTransformHelper
// (true, true) and rmNear. draw must match the parsed mode (the native live
// path never draws). Consumes and clears mapHUD in this mode.
void onMainDynamicEnd(R_dsgraph_structure& dsgraph, bool draw);

} // namespace level_hands_bridge
