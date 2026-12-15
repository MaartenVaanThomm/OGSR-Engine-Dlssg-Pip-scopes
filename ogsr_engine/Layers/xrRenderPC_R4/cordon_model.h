#pragma once
// N71Armed / N71Armed2 / N71Armed3 live model + weather collector gate for the
// exact opt-in -level_model_inputs on both matched R4 and Vulkan routes (requires
// an accepted -level_static_inputs, so the inherited live hands routes; never a
// flat UI menu; no -level_deferred yet).
//
// Ordered lifetime: observations happen inside the dynamic walk and are keyed
// to the existing unique draw keys of the current view only; the final commit
// runs synchronously on the renderer thread after the jobs join; no object,
// visual, skeleton or pass pointer is retained beyond the join + commit (the
// OpenView below is emptied on every exit of commit(), on cancel() and on every
// failure; Committed holds typed values, immutable hashes and shared owners).
//
// Model bindings are built via vk_model_material::buildBinding (and on R4
// matched control compared against level_model_harvest::buildBinding via
// vk_model_harvest::compareBindings), after deterministic per-draw
// CROS_impl::update_smooth(root) in canonical rigid, canonical skin, raw hands
// order (frame guarded; scoped to -level_model_inputs only). Every non-boot main
// view (precache and unsampled plays included) prepares and validates weather and
// an explicitly active Direct; only sampled views rehash the weather images and
// log, in exact DX12 order after the static POM rows: LEVELWEATHER (+WVP),
// LEVELENV, LEVELBRDF, then LEVELMODEL, LEVELMODELCUT, LEVELMODELPN.
//
// HUD quality: IRenderable::renderable_HUD() is raised by CHUDManager::Render_MAIN
// only while the HUD is inserted and cleared again before any hand list is
// traversed, so it cannot be read at acceptance or at commit. The flag that
// rimp_select_sh_dynamic receives is therefore recorded at r_dsgraph_insert_dynamic
// (noteHudInsert) and consumed when the same visual is accepted as a hand leaf.
// The HUD *shader* (Hud / HudPN modes) is a different thing: it comes from the
// resolved shader and the `hands` flag, never from this root flag.
//
// N71Armed by Mistral Vibe (mistral-large-4-0), 15 December 2026.
// N71Armed2 full implementation by Gemini 4 Hydrogen (Medium), 15 December 2026.
// N71Armed3 (Claude Sonnet 5.5, claude-sonnet-5-5), 15 December 2026: HUD flag
// captured at insertion, weather + Direct on every non-boot view, hands admission
// left to the N6 registered-hand filter, one orderly stop path, per-stream
// diagnostics, no partial committed view on any failure.
// N71Armed4 (Gemini 4 Hydrogen (Medium), 15 December 2026): pathless bounded
// LEVELMODELDIAG on first failure (family/class + R4 pass PS/HS/DS/prio/strict/wmark
// via normalized short token and FNV64) and once-per-family/class LEVELMODELOK
// positive receipt on live success.
// N71Armed5 (Gemini 4 Hydrogen (Medium), 15 December 2026): armed-only world
// forward rigid/skin leaf exclusion via immutable generation lookup, matched R4
// sh flag + pass confirmation before pmask early return, bounded LEVELMODELSKIP
// evidence and order-independent per-dev LEVELMODELSKIPCOUNT digest.
// N71Armed7 (Gemini 4 Hydrogen (Medium), 15 December 2026): call
// CROS_impl::update_smooth_hemi(root) in validateAndUpdateRos so model
// collector updates real static sky hemi and local lights without triggering
// dynamic rqtBoth calc_sun_value -> CCF_Skeleton::_RayQuery -> CalculateBones.
// Original credits of the reused bridges (Muse Spark, Meta, T3 Code; GLM 5.3
// Flash, Z.ai, T3 Code; Claude Sonnet 5.5, Anthropic) are preserved in
// level_model_bridge.h / level_model_harvest.h / vk_model_harvest.h /
// vk_model_material.h / vk_weather_bridge.h.

#include <cstdint>
#include <cstring>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "../../Include/cordon_model_align.h"
#include "../../Include/level_lighting.h"
#include "../../Include/level_live.h"
#include "../../Include/level_model_material.h"
#include "../../Include/level_model_surface.h"
#include "../../Include/level_weather.h"
#include "../../xr_3da/IGame_Persistent.h"
#include "../../xr_3da/vk_startup.h"
#include "../xrRender/xrRender_console.h"
#include "level_model_bridge.h"
#include "level_model_harvest.h"
#include "vk_model_harvest.h"
#include "vk_model_material.h"
#include "vk_weather_bridge.h"

extern float r_dtex_paralax_range;

namespace cordon_model
{

struct RigidCandidate
{
    cordon_model_align::RigidKey key{};
    IRenderable* root = nullptr;
    dxRender_Visual* visual = nullptr;
    CSkeletonX* skeleton = nullptr;
    SPass* r4Pass = nullptr;
    float ssa = 0.0f;
    float dist_sqr = 0.0f;
    uint32_t replicaRows = 0;
    int8_t r4Priority = -1;
    int8_t r4Strict = -1;
    int8_t r4Wmark = -1;
};

struct SkinCandidate
{
    cordon_model_align::SkinKey key{};
    IRenderable* root = nullptr;
    dxRender_Visual* visual = nullptr;
    CSkeletonX* skeleton = nullptr;
    SPass* r4Pass = nullptr;
    float ssa = 0.0f;
    float dist_sqr = 0.0f;
    uint32_t replicaRows = 0;
    int8_t r4Priority = -1;
    int8_t r4Strict = -1;
    int8_t r4Wmark = -1;
};

struct HandsCandidate
{
    cordon_model_align::SkinKey key{};
    IRenderable* root = nullptr;
    dxRender_Visual* visual = nullptr;
    CSkeletonX* skeleton = nullptr;
    SPass* r4Pass = nullptr;
    float hudKey = 0.0f;   // item.first == dist_sqr at insertion
    bool hudRoot = false;  // root->renderable_HUD() as read at insertion
    uint32_t replicaRows = 0;
    int8_t r4Priority = -1;
    int8_t r4Strict = -1;
    int8_t r4Wmark = -1;
};

struct SkippedWorldLeaf
{
    IRenderable* root = nullptr;
    dxRender_Visual* visual = nullptr;
    cordon_model_align::SkippedLeafKey key{};
    uint32_t shaderId = 0;
    std::string family;
    std::string scriptClass;
    bool r4Matched = false;
    int8_t r4Priority = -1;
    int8_t r4Strict = -1;
    int8_t r4Wmark = -1;
};

struct OpenView
{
    std::vector<RigidCandidate> rigid;
    std::vector<SkinCandidate> skin;
    std::vector<HandsCandidate> hands;
    std::vector<cordon_model_align::HudInsert> hudInserts;
    std::vector<SkippedWorldLeaf> skippedWorld;
    uint32_t excludedRigid = 0;
    uint32_t excludedSkin = 0;
    bool hudInsertOverflow = false;

    void clear()
    {
        rigid.clear();
        skin.clear();
        hands.clear();
        hudInserts.clear();
        skippedWorld.clear();
        excludedRigid = 0;
        excludedSkin = 0;
        hudInsertOverflow = false;
    }
};

struct Committed
{
    bool valid = false;
    uint32_t dev = 0;
    uint32_t generation = 0;
    bool sampled = false;              // only sampled views log
    uint32_t excludedRigid = 0;
    uint32_t excludedSkin = 0;
    uint64_t excludedDigest = 0;
    level_model_surface::Stream model; // typed values + immutable hashes + shared owners only
    level_weather::Stream weather;     // validated on every committed (non-boot) view
    level_lighting::Direct direct{};   // explicitly active on every committed (non-boot) view
};

struct State
{
    bool failed = false;
    bool frameOpen = false;
    bool stopRequested = false;
    uint32_t generation = 0;
    uint32_t dev = 0;
    int framePlay = -1;
    OpenView open;
    Committed committed;
    std::set<std::string> receiptedFamilies;
    std::set<std::string> excludedReceipts;
};

inline State g;
inline thread_local bool collecting = false;

inline bool armed() { return vk_startup::options.modelInputs; }
inline bool healthy() { return armed() && !g.failed; }

inline void clearOpen()
{
    g.open.clear();
}

inline void clearCaches()
{
    level_model_bridge::clearCaches();
    vk_weather_bridge::clear();
    g.receiptedFamilies.clear();
    g.excludedReceipts.clear();
}

namespace detail
{

struct BindingDiag
{
    uint32_t shaderId = 0;
    uint32_t modeWord = 0;
    std::string family;
    std::string scriptClass;
    std::string r4Ps;
    int8_t r4Hs = -1;
    int8_t r4Ds = -1;
    int8_t r4Priority = -1;
    int8_t r4Strict = -1;
    int8_t r4Wmark = -1;
};

inline uint64_t fnv64(std::string_view s)
{
    uint64_t h = 14695981039346656037ULL;
    for (const unsigned char c : s)
    {
        h ^= c;
        h *= 1099511628211ULL;
    }
    return h;
}

inline std::string formatHex64(uint64_t v)
{
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i)
    {
        out[static_cast<size_t>(i)] = kHex[v & 0xFu];
        v >>= 4;
    }
    return out;
}

inline std::string shortToken(std::string_view s, size_t maxLen)
{
    if (s.empty())
        return "-";
    std::string out;
    out.reserve(s.size() < maxLen ? s.size() : maxLen);
    for (const char ch : s)
    {
        if (out.size() >= maxLen)
            break;
        if (ch >= 'A' && ch <= 'Z')
            out.push_back(static_cast<char>(ch - 'A' + 'a'));
        else if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')
            out.push_back(ch);
        else
            out.push_back('_');
    }
    return out.empty() ? std::string("-") : out;
}

inline const char* flagOrDash(int8_t v, char buf[4])
{
    if (v < 0)
        return "-";
    buf[0] = static_cast<char>('0' + v);
    buf[1] = '\0';
    return buf;
}

inline void logDiagOnFail(const BindingDiag* diag)
{
    const std::string famTok = diag ? shortToken(diag->family, 32) : std::string("-");
    const std::string famFnv = (diag && !diag->family.empty()) ? formatHex64(fnv64(diag->family)) : std::string("-");
    const std::string clsTok = diag ? shortToken(diag->scriptClass, 16) : std::string("-");
    const std::string psTok = diag ? shortToken(diag->r4Ps, 48) : std::string("-");
    const std::string psFnv = (diag && !diag->r4Ps.empty()) ? formatHex64(fnv64(diag->r4Ps)) : std::string("-");
    char hsBuf[4]{}, dsBuf[4]{}, prioBuf[4]{}, strictBuf[4]{}, wmarkBuf[4]{};
    const char* hsStr = diag ? flagOrDash(diag->r4Hs, hsBuf) : "-";
    const char* dsStr = diag ? flagOrDash(diag->r4Ds, dsBuf) : "-";
    const char* prioStr = diag ? flagOrDash(diag->r4Priority, prioBuf) : "-";
    const char* strictStr = diag ? flagOrDash(diag->r4Strict, strictBuf) : "-";
    const char* wmarkStr = diag ? flagOrDash(diag->r4Wmark, wmarkBuf) : "-";
    Msg("LEVELMODELDIAG fam=%s fam_fnv=%s cls=%s ps=%s ps_fnv=%s hs=%s ds=%s prio=%s strict=%s wmark=%s",
        famTok.c_str(), famFnv.c_str(), clsTok.c_str(), psTok.c_str(), psFnv.c_str(),
        hsStr, dsStr, prioStr, strictStr, wmarkStr);
}

inline void recordReceipt(const BindingDiag& diag)
{
    if (diag.family.empty() || diag.scriptClass.empty())
        return;
    std::string key = diag.family;
    key += '\x1f';
    key += diag.scriptClass;
    if (!g.receiptedFamilies.insert(std::move(key)).second)
        return;
    const std::string famTok = shortToken(diag.family, 32);
    const std::string famFnv = formatHex64(fnv64(diag.family));
    const std::string clsTok = shortToken(diag.scriptClass, 16);
    Msg("LEVELMODELOK fam=%s fam_fnv=%s cls=%s mode=%u",
        famTok.c_str(), famFnv.c_str(), clsTok.c_str(), diag.modeWord);
}

inline void recordExcludedReceipt(const std::string& family, const std::string& scriptClass,
                                  int8_t prio, int8_t strict, int8_t wmark)
{
    if (family.empty() || scriptClass.empty())
        return;
    std::string key = family;
    key += '\x1f';
    key += scriptClass;
    key += '\x1f';
    key += std::to_string(static_cast<int>(prio));
    key += ',';
    key += std::to_string(static_cast<int>(strict));
    key += ',';
    key += std::to_string(static_cast<int>(wmark));
    if (!g.excludedReceipts.insert(std::move(key)).second)
        return;
    const std::string famTok = shortToken(family, 32);
    const std::string famFnv = formatHex64(fnv64(family));
    const std::string clsTok = shortToken(scriptClass, 16);
    char prioBuf[4]{}, strictBuf[4]{}, wmarkBuf[4]{};
    Msg("LEVELMODELSKIP fam=%s fam_fnv=%s cls=%s prio=%s strict=%s wmark=%s",
        famTok.c_str(), famFnv.c_str(), clsTok.c_str(),
        flagOrDash(prio, prioBuf), flagOrDash(strict, strictBuf), flagOrDash(wmark, wmarkBuf));
}

} // namespace detail

// Orderly shutdown request, once: disconnect first (tears the level down while
// the device and resources are alive), quit second. The same pair as
// cordon_live::failStatic and failStaticGate.
inline void requestStop()
{
    if (!armed() || g.stopRequested)
        return;
    g.stopRequested = true;
    if (Engine.Event.Peek("KERNEL:disconnect") == FALSE)
        Engine.Event.Defer("KERNEL:disconnect");
    if (Engine.Event.Peek("KERNEL:quit") == FALSE)
        Engine.Event.Defer("KERNEL:quit");
}

// Sticky, fail closed. One `LEVELMODEL error <token>` row and one bounded
// pathless `LEVELMODELFAIL <stream> <dev> <ordinal|-> <token> <shader|-> <mode|->`
// row, then the open view and every cache are dropped and the run is stopped in
// order (disconnect before quit). The lighting half and the other producers are
// closed by the caller (cordon_rigid::failFromModel), which owns them.
inline void failAt(cordon_model_align::StreamKind kind, bool hasOrdinal, uint32_t ordinal, const char* token,
                   uint32_t shaderId, uint32_t modeWord, const detail::BindingDiag* diag = nullptr)
{
    if (g.failed)
        return;
    g.failed = true;
    collecting = false;
    g.frameOpen = false;
    clearOpen();
    g.committed = Committed{};
    clearCaches();
    Msg("LEVELMODEL error %s", cordon_model_align::sanitizeToken(token).c_str());
    Msg("%s", cordon_model_align::formatFailure(kind, g.dev, hasOrdinal, ordinal, token, shaderId, modeWord).c_str());
    detail::logDiagOnFail(diag);
    requestStop();
}

inline void fail(const char* token)
{
    failAt(cordon_model_align::StreamKind::View, false, 0u, token, 0u, 0u);
}

// A view dropped because another producer failed (already logged there): not
// sticky here, nothing published, every pointer released.
inline void cancel()
{
    if (!armed())
        return;
    collecting = false;
    g.frameOpen = false;
    clearOpen();
    g.committed = Committed{};
    clearCaches();
}

inline void onLevelLoad()
{
    if (!armed())
        return;
    if (g.frameOpen)
    {
        fail("model_view_not_closed");
        return;
    }
    clearOpen();
    g.committed = Committed{};
    clearCaches();
}

inline void onLevelUnload()
{
    if (!armed())
        return;
    collecting = false;
    g.frameOpen = false;
    clearOpen();
    g.committed = Committed{};
    clearCaches();
}

inline bool beginFrame(uint32_t generation, uint32_t dev, int play)
{
    if (!healthy())
        return false;
    g.dev = dev;
    if (g.frameOpen)
    {
        fail("duplicate_model_view");
        return false;
    }
    if (generation == 0)
    {
        fail("model_invalid_generation");
        return false;
    }
    g.frameOpen = true;
    g.generation = generation;
    g.framePlay = play;
    clearOpen();
    g.committed = Committed{};
    level_model_bridge::resetView();
    return true;
}

inline bool classifyWorldLeaf(IRenderable* root, dxRender_Visual* visual, bool isRigid,
                              uint32_t objectId, uint32_t lifetime, uint64_t modelHash, uint32_t child,
                              bool& outSkip)
{
    outSkip = false;
    if (!collecting || !healthy() || !g.frameOpen)
        return false;
    level_model_material::SectionClassification sc{};
    std::string err;
    std::string famLower;
    if (!vk_model_material::classifyWorldVisual(visual, sc, err, &famLower))
    {
        detail::BindingDiag diag{};
        diag.shaderId = visual ? visual->getLevelShaderId() : 0u;
        diag.family = std::move(famLower);
        diag.scriptClass = std::move(sc.scriptClass);
        failAt(isRigid ? cordon_model_align::StreamKind::Rigid : cordon_model_align::StreamKind::Skin,
               false, 0u, err.empty() ? "model_world_classify_failed" : err.c_str(), diag.shaderId, 0u, &diag);
        return false;
    }
    if (sc.path == level_model_material::RenderPath::Deferred)
    {
        outSkip = false;
        return true;
    }
    outSkip = true;
    if (isRigid)
        ++g.open.excludedRigid;
    else
        ++g.open.excludedSkin;
    SkippedWorldLeaf skipped{};
    skipped.root = root;
    skipped.visual = visual;
    skipped.key = cordon_model_align::SkippedLeafKey{
        isRigid, detail::fnv64(sc.family), detail::fnv64(sc.scriptClass),
        objectId, lifetime, modelHash, child};
    skipped.shaderId = visual ? visual->getLevelShaderId() : 0u;
    skipped.family = std::move(sc.family);
    skipped.scriptClass = std::move(sc.scriptClass);
    g.open.skippedWorld.push_back(std::move(skipped));
    return true;
}

inline void observeRigid(const cordon_model_align::RigidKey& key, IRenderable* root, dxRender_Visual* visual,
                         CSkeletonX* skeleton, float ssa, float dist_sqr, uint32_t replicaRows)
{
    if (!collecting || !healthy() || !g.frameOpen)
        return;
    g.open.rigid.push_back(RigidCandidate{key, root, visual, skeleton, nullptr, ssa, dist_sqr, replicaRows});
}

inline void observeSkin(const cordon_model_align::SkinKey& key, IRenderable* root, dxRender_Visual* visual,
                        CSkeletonX* skeleton, float ssa, float dist_sqr, uint32_t replicaRows)
{
    if (!collecting || !healthy() || !g.frameOpen)
        return;
    g.open.skin.push_back(SkinCandidate{key, root, visual, skeleton, nullptr, ssa, dist_sqr, replicaRows});
}

// r_dsgraph_insert_dynamic, main view, immediate context, normal phase: the HUD
// flag of the root exactly where rimp_select_sh_dynamic reads it. Only a raised
// flag is recorded (HUD roots are the only ones that can reach a hand map), so a
// non-HUD insertion of the same visual is "missing" at acceptance. Dynamic job
// thread; the vector is read only after the join.
inline void noteHudInsert(IRenderable* root, dxRender_Visual* visual, float dist_sqr)
{
    if (!collecting || !healthy() || !g.frameOpen || !visual)
        return;
    const bool hudRoot = root ? root->renderable_HUD() : false;
    if (!hudRoot)
        return;
    if (g.open.hudInserts.size() >= cordon_model_align::kMaxHudInserts)
    {
        g.open.hudInsertOverflow = true;
        return;
    }
    g.open.hudInserts.push_back(cordon_model_align::HudInsert{visual, dist_sqr, hudRoot});
}

// An accepted hand leaf (registered player hand, already in the hands stream):
// requires the real root and the insertion record. Returns false after a sticky
// model failure. Main thread, after the dynamic job joined.
inline bool observeHands(const cordon_model_align::SkinKey& key, IRenderable* root, dxRender_Visual* visual,
                         CSkeletonX* skeleton, float hudKey, uint32_t replicaRows, SPass* r4Pass)
{
    if (!healthy() || !g.frameOpen)
        return false;
    const uint32_t ordinal = static_cast<uint32_t>(g.open.hands.size());
    const uint32_t shaderId = visual ? visual->getLevelShaderId() : 0u;
    if (!root)
    {
        failAt(cordon_model_align::StreamKind::Hands, true, ordinal, "model_object_missing", shaderId, 0u);
        return false;
    }
    bool hudRoot = false;
    if (const char* err = cordon_model_align::resolveHudInsert(
            g.open.hudInserts, g.open.hudInsertOverflow, visual, hudKey, hudRoot))
    {
        failAt(cordon_model_align::StreamKind::Hands, true, ordinal, err, shaderId, 0u);
        return false;
    }
    g.open.hands.push_back(HandsCandidate{key, root, visual, skeleton, r4Pass, hudKey, hudRoot, replicaRows});
    return true;
}

// R4 control only: attaches the actual pass 0 of the ShaderElement returned by
// rimp_select_sh_dynamic for the world candidate just observed. The candidate is
// found by its (root, visual) pair, which is unique per view (the visual marker).
inline void attachR4WorldPass(IRenderable* root, dxRender_Visual* visual, SPass* r4Pass,
                              int8_t prio = -1, int8_t strict = -1, int8_t wmark = -1)
{
    if (!collecting || !healthy() || !g.frameOpen)
        return;
    for (size_t i = g.open.rigid.size(); i > 0; --i)
    {
        RigidCandidate& c = g.open.rigid[i - 1];
        if (c.root == root && c.visual == visual)
        {
            c.r4Pass = r4Pass;
            c.r4Priority = prio;
            c.r4Strict = strict;
            c.r4Wmark = wmark;
            return;
        }
    }
    for (size_t i = g.open.skin.size(); i > 0; --i)
    {
        SkinCandidate& c = g.open.skin[i - 1];
        if (c.root == root && c.visual == visual)
        {
            c.r4Pass = r4Pass;
            c.r4Priority = prio;
            c.r4Strict = strict;
            c.r4Wmark = wmark;
            return;
        }
    }
    for (size_t i = g.open.skippedWorld.size(); i > 0; --i)
    {
        SkippedWorldLeaf& s = g.open.skippedWorld[i - 1];
        if (s.root == root && s.visual == visual)
        {
            detail::BindingDiag diag{};
            diag.shaderId = s.shaderId;
            diag.family = s.family;
            diag.scriptClass = s.scriptClass;
            diag.r4Priority = prio;
            diag.r4Strict = strict;
            diag.r4Wmark = wmark;
            const auto streamKind = s.key.isRigid
                ? cordon_model_align::StreamKind::Rigid
                : cordon_model_align::StreamKind::Skin;
            if (s.r4Matched)
            {
                failAt(streamKind, false, 0u, "model_skip_duplicate_r4_match", s.shaderId, 0u, &diag);
                return;
            }
            if (!r4Pass || prio < 0 || strict < 0 || wmark < 0)
            {
                failAt(streamKind, false, 0u, "model_skip_r4_pass_missing", s.shaderId, 0u, &diag);
                return;
            }
            if ((prio / 2) != 1 || strict != 1)
            {
                failAt(streamKind, false, 0u, "model_skip_r4_disagreed", s.shaderId, 0u, &diag);
                return;
            }
            s.r4Matched = true;
            s.r4Priority = prio;
            s.r4Strict = strict;
            s.r4Wmark = wmark;
            return;
        }
    }
}

inline void attachR4HandsFlags(dxRender_Visual* visual, int8_t prio, int8_t strict, int8_t wmark)
{
    if (!healthy() || !g.frameOpen)
        return;
    for (size_t i = g.open.hands.size(); i > 0; --i)
    {
        HandsCandidate& c = g.open.hands[i - 1];
        if (c.visual == visual)
        {
            c.r4Priority = prio;
            c.r4Strict = strict;
            c.r4Wmark = wmark;
            return;
        }
    }
}

inline void discardBootView()
{
    collecting = false;
    g.frameOpen = false;
    clearOpen();
    g.committed = Committed{};
    level_model_bridge::resetView();
}

// Caller-side live Direct response, matching fcef15e26 level_live_bridge.h:
// active = true, response.xy = ps_ssfx_lightsetup_1.xy, response.zw =
// ps_ssfx_florafixes_2.xy, sun.xyz = unscaled CurrentEnv->sun_color, sun.w = 0.
inline bool fillDirect(level_lighting::Direct& direct)
{
    direct = level_lighting::Direct{};
    if (!g_pGamePersistent || !g_pGamePersistent->Environment().CurrentEnv)
        return false;
    const CEnvDescriptorMixer& env = *g_pGamePersistent->Environment().CurrentEnv;
    cordon_model_align::fillDirectValues(
        ps_ssfx_lightsetup_1.x, ps_ssfx_lightsetup_1.y,
        ps_ssfx_florafixes_2.x, ps_ssfx_florafixes_2.y,
        env.sun_color.x, env.sun_color.y, env.sun_color.z,
        direct);
    return true;
}

namespace detail
{

// The real object ROS of one accepted draw: renderable_ROS() (the same source
// the engine uses), non-null, a CROS_impl, then the frame-guarded
// update_smooth_hemi that fills hemi_cube_smooth (get_hemi_cube() alone never
// updates it) without invoking dynamic rqtBoth calc_sun_value on skeletons.
inline CROS_impl* validateAndUpdateRos(IRenderable* root, const char*& errOut)
{
    if (!root)
    {
        errOut = "model_object_missing";
        return nullptr;
    }
    IRender_ObjectSpecific* rosBase = root->renderable_ROS();
    if (!rosBase)
    {
        errOut = "model_ros_missing";
        return nullptr;
    }
    CROS_impl* ros = smart_cast<CROS_impl*>(rosBase);
    if (!ros)
    {
        errOut = "model_ros_missing";
        return nullptr;
    }
    ros->update_smooth_hemi(root);
    return ros;
}

// `hudRoot` is the root flag rimp_select_sh_dynamic received at insertion (always
// false for world candidates, which observe() filters on the same flag; the
// captured value for hand leaves). It only picks the HQ/LQ element; the HUD
// shader (Hud / HudPN) comes from `hands` in the resolver.
inline const char* buildOneBinding(bool hudRoot, dxRender_Visual* visual, CSkeletonX* skeleton,
                                   SPass* r4Pass, CROS_impl* ros, bool hands,
                                   float distSqr, float tessLod, const float* tessProjection,
                                   uint32_t replicaRows, const level_model_material::LiveParams& live,
                                   bool r4Control, level_model_surface::Binding& out, BindingDiag& diag)
{
    if (!visual)
        return "model_visual_null";
    diag.shaderId = visual->getLevelShaderId();
    if (r4Control)
    {
        if (r4Pass)
        {
            if (r4Pass->ps && r4Pass->ps->cName.c_str())
                diag.r4Ps = r4Pass->ps->cName.c_str();
            diag.r4Hs = (r4Pass->hs && r4Pass->hs->cName.size() > 0) ? 1 : 0;
            diag.r4Ds = (r4Pass->ds && r4Pass->ds->cName.size() > 0) ? 1 : 0;
        }
    }
    else
    {
        diag.r4Priority = -1;
        diag.r4Strict = -1;
        diag.r4Wmark = -1;
    }
    const float radius = visual->getVisData().sphere.R;
    level_model_material::Quality quality{};
    if (!vk_model_material::select(hudRoot, distSqr, radius, r_dtex_paralax_range, quality))
        return "model_quality_select_failed";
    level_model_material::ResolveDiag resolveDiag;
    const char* err = vk_model_material::buildBinding(
        visual, quality, hands, live, skeleton, ros, replicaRows, tessLod, tessProjection,
        out, &diag.modeWord, &resolveDiag);
    diag.family = std::move(resolveDiag.family);
    diag.scriptClass = std::move(resolveDiag.scriptClass);
    if (err)
        return err;
    if (r4Control)
    {
        if (!r4Pass)
            return "model_r4_pass_missing";
        level_model_surface::Binding r4Binding{};
        if (const char* r4Err = level_model_harvest::buildBinding(
                r4Pass, skeleton, ros, hands, replicaRows, tessLod, tessProjection, r4Binding))
            return r4Err;
        const vk_model_harvest::CompareResult cmp = vk_model_harvest::compareBindings(out, r4Binding);
        if (!cmp.equal)
            return cmp.firstMismatch ? cmp.firstMismatch : "model_r4_mismatch";
    }
    return nullptr;
}

} // namespace detail

// Synchronous commit after the dynamic job has joined. Main/renderer thread only.
// Drops all open-view raw pointers before returning on every path and leaves no
// partial committed view behind on a failure.
inline bool commit(uint32_t dev, uint32_t generation, int play, bool sampled,
                   const level_rigid::Stream& rigidStream,
                   const level_skin::Stream& skinStream,
                   const level_skin::Stream& handsStream,
                   bool r4Control)
{
    using cordon_model_align::StreamKind;
    struct OpenGuard
    {
        ~OpenGuard() { clearOpen(); }
    } openGuard;

    if (!g.frameOpen)
        return false;
    g.frameOpen = false;
    collecting = false;
    if (!healthy())
        return false;
    if (generation == 0 || generation != g.generation || play != g.framePlay || dev != g.dev)
    {
        fail("model_generation_mismatch");
        return false;
    }
    if (!vk_model_material::ready())
    {
        fail("model_material_not_ready");
        return false;
    }
    const cordon_model_align::ViewPlan plan = cordon_model_align::planView(false, sampled);

    if (const char* err = cordon_model_align::alignRigid(rigidStream.draws, g.open.rigid))
    {
        failAt(StreamKind::Rigid, false, 0u, err, 0u, 0u);
        return false;
    }
    if (const char* err = cordon_model_align::alignSkin(skinStream.draws, g.open.skin))
    {
        failAt(StreamKind::Skin, false, 0u, err, 0u, 0u);
        return false;
    }
    if (const char* err = cordon_model_align::alignHands(handsStream.draws, g.open.hands))
    {
        failAt(StreamKind::Hands, false, 0u, err, 0u, 0u);
        return false;
    }

    std::vector<cordon_model_align::SkippedLeafKey> excludedKeys;
    excludedKeys.reserve(g.open.skippedWorld.size());
    for (const SkippedWorldLeaf& s : g.open.skippedWorld)
    {
        if (r4Control && !s.r4Matched)
        {
            detail::BindingDiag diag{};
            diag.shaderId = s.shaderId;
            diag.family = s.family;
            diag.scriptClass = s.scriptClass;
            failAt(s.key.isRigid ? StreamKind::Rigid : StreamKind::Skin,
                   false, 0u, "model_skip_r4_unmatched", s.shaderId, 0u, &diag);
            return false;
        }
        detail::recordExcludedReceipt(s.family, s.scriptClass, s.r4Priority, s.r4Strict, s.r4Wmark);
        excludedKeys.push_back(s.key);
    }
    const uint64_t excludedDigest = cordon_model_align::computeExcludedDigest(
        std::move(excludedKeys), g.open.excludedRigid, g.open.excludedSkin);
    const uint32_t excludedRigid = g.open.excludedRigid;
    const uint32_t excludedSkin = g.open.excludedSkin;

    // Deterministic per-draw ROS update after both walks have joined, scoped
    // strictly to -level_model_inputs, in canonical rigid, canonical skin,
    // raw hands order. update_smooth is frame guarded, so an object that owns
    // several leaves is updated once.
    std::vector<CROS_impl*> rigidRos(g.open.rigid.size(), nullptr);
    std::vector<CROS_impl*> skinRos(g.open.skin.size(), nullptr);
    std::vector<CROS_impl*> handsRos(g.open.hands.size(), nullptr);
    const char* rosErr = nullptr;
    for (size_t i = 0; i < g.open.rigid.size(); ++i)
    {
        rigidRos[i] = detail::validateAndUpdateRos(g.open.rigid[i].root, rosErr);
        if (!rigidRos[i])
        {
            failAt(StreamKind::Rigid, true, static_cast<uint32_t>(i), rosErr,
                   g.open.rigid[i].visual ? g.open.rigid[i].visual->getLevelShaderId() : 0u, 0u);
            return false;
        }
    }
    for (size_t i = 0; i < g.open.skin.size(); ++i)
    {
        skinRos[i] = detail::validateAndUpdateRos(g.open.skin[i].root, rosErr);
        if (!skinRos[i])
        {
            failAt(StreamKind::Skin, true, static_cast<uint32_t>(i), rosErr,
                   g.open.skin[i].visual ? g.open.skin[i].visual->getLevelShaderId() : 0u, 0u);
            return false;
        }
    }
    for (size_t i = 0; i < g.open.hands.size(); ++i)
    {
        handsRos[i] = detail::validateAndUpdateRos(g.open.hands[i].root, rosErr);
        if (!handsRos[i])
        {
            failAt(StreamKind::Hands, true, static_cast<uint32_t>(i), rosErr,
                   g.open.hands[i].visual ? g.open.hands[i].visual->getLevelShaderId() : 0u, 0u);
            return false;
        }
    }

    level_model_material::LiveParams live{};
    live.parallaxHeight = ps_r2_df_parallax_h;
    live.alphaRefThreshold = ps_r_alphatest_threshold;

    // Pure per-draw projections of the respective view (never a view-projection):
    // Device.mProject for the world, Device.mProject_hud for the hands, read at the
    // commit of the same frame, outside any CHUDTransformHelper scope.
    float worldProj[16];
    float hudProj[16];
    std::memcpy(worldProj, &Device.mProject.m[0][0], sizeof(worldProj));
    std::memcpy(hudProj, &Device.mProject_hud.m[0][0], sizeof(hudProj));

    level_model_surface::Stream modelStream;
    modelStream.rigid.resize(g.open.rigid.size());
    modelStream.skin.resize(g.open.skin.size());
    modelStream.hands.resize(g.open.hands.size());

    detail::BindingDiag diag;
    for (size_t i = 0; i < g.open.rigid.size(); ++i)
    {
        const RigidCandidate& c = g.open.rigid[i];
        diag = {};
        diag.r4Priority = c.r4Priority;
        diag.r4Strict = c.r4Strict;
        diag.r4Wmark = c.r4Wmark;
        if (const char* err = detail::buildOneBinding(
                false, c.visual, c.skeleton, c.r4Pass, rigidRos[i], false,
                c.dist_sqr, calcLOD(c.ssa), worldProj, c.replicaRows, live, r4Control, modelStream.rigid[i], diag))
        {
            failAt(StreamKind::Rigid, true, static_cast<uint32_t>(i), err, diag.shaderId, diag.modeWord, &diag);
            return false;
        }
        detail::recordReceipt(diag);
    }
    for (size_t i = 0; i < g.open.skin.size(); ++i)
    {
        const SkinCandidate& c = g.open.skin[i];
        diag = {};
        diag.r4Priority = c.r4Priority;
        diag.r4Strict = c.r4Strict;
        diag.r4Wmark = c.r4Wmark;
        if (const char* err = detail::buildOneBinding(
                false, c.visual, c.skeleton, c.r4Pass, skinRos[i], false,
                c.dist_sqr, calcLOD(c.ssa), worldProj, c.replicaRows, live, r4Control, modelStream.skin[i], diag))
        {
            failAt(StreamKind::Skin, true, static_cast<uint32_t>(i), err, diag.shaderId, diag.modeWord, &diag);
            return false;
        }
        detail::recordReceipt(diag);
    }
    for (size_t i = 0; i < g.open.hands.size(); ++i)
    {
        const HandsCandidate& c = g.open.hands[i];
        diag = {};
        diag.r4Priority = c.r4Priority;
        diag.r4Strict = c.r4Strict;
        diag.r4Wmark = c.r4Wmark;
        if (const char* err = detail::buildOneBinding(
                c.hudRoot, c.visual, c.skeleton, c.r4Pass, handsRos[i], true,
                c.hudKey, calcLOD(c.hudKey), hudProj, c.replicaRows, live, r4Control, modelStream.hands[i], diag))
        {
            failAt(StreamKind::Hands, true, static_cast<uint32_t>(i), err, diag.shaderId, diag.modeWord, &diag);
            return false;
        }
        detail::recordReceipt(diag);
    }

    // Active hemisphere faces, counted and checked per stream: a non-empty stream
    // with only zeroed hemi_cube_smooth words is never accepted as black.
    uint32_t faces = 0;
    if (const char* err = cordon_model_align::checkStreamHemi(StreamKind::Rigid, modelStream.rigid, faces))
    {
        failAt(StreamKind::Rigid, false, 0u, err, 0u, 0u);
        return false;
    }
    if (const char* err = cordon_model_align::checkStreamHemi(StreamKind::Skin, modelStream.skin, faces))
    {
        failAt(StreamKind::Skin, false, 0u, err, 0u, 0u);
        return false;
    }
    if (const char* err = cordon_model_align::checkStreamHemi(StreamKind::Hands, modelStream.hands, faces))
    {
        failAt(StreamKind::Hands, false, 0u, err, 0u, 0u);
        return false;
    }

    // Weather and Direct for EVERY non-boot committed view (precache and
    // unsampled plays included, the boot view never gets here). Direct is filled
    // explicitly active by the caller, as the DX12 live bridge does, then both
    // packets are validated; only sampled views rehash the weather images.
    level_weather::Stream weather{};
    level_lighting::Direct direct{};
    if (plan.weather || plan.direct)
    {
        if (!fillDirect(direct))
        {
            failAt(StreamKind::Weather, false, 0u, "direct_null_environment", 0u, 0u);
            return false;
        }
        std::string weatherErr;
        if (!vk_weather_bridge::prepare(generation, plan.rehash, weather, direct, weatherErr))
        {
            failAt(StreamKind::Weather, false, 0u,
                   weatherErr.empty() ? "weather_prepare_failed" : weatherErr.c_str(), 0u, 0u);
            return false;
        }
        if (!cordon_model_align::directExplicitlyActive(direct))
        {
            failAt(StreamKind::Weather, false, 0u, "direct_not_active", 0u, 0u);
            return false;
        }
        if (weather.generation != generation)
        {
            failAt(StreamKind::Weather, false, 0u, "weather_generation_mismatch", 0u, 0u);
            return false;
        }
    }

    g.committed.valid = true;
    g.committed.dev = dev;
    g.committed.generation = generation;
    g.committed.sampled = plan.log;
    g.committed.excludedRigid = excludedRigid;
    g.committed.excludedSkin = excludedSkin;
    g.committed.excludedDigest = excludedDigest;
    g.committed.model = std::move(modelStream);
    g.committed.weather = std::move(weather);
    g.committed.direct = direct;
    level_model_bridge::resetView();
    return true;
}

// The committed view for exactly this device frame and generation, or null: one
// active view, nothing stale, empty streams legal.
inline const Committed* attach(uint32_t dev, uint32_t generation)
{
    if (!healthy())
        return nullptr;
    if (!cordon_model_align::committedMatches(g.committed.valid, g.committed.dev, g.committed.generation, dev,
                                              generation))
        return nullptr;
    return &g.committed;
}

inline void logExcluded(uint32_t dev, uint32_t generation)
{
    const Committed* view = attach(dev, generation);
    if (!view)
        return;
    Msg("LEVELMODELSKIPCOUNT dev=%u rigid=%u skin=%u digest=%s",
        dev, view->excludedRigid, view->excludedSkin, detail::formatHex64(view->excludedDigest).c_str());
}

// Emits exact DX12 per-sample grammar in order after static POM:
// LEVELWEATHER (+WVP), LEVELENV, LEVELBRDF, then LEVELMODEL, LEVELMODELCUT, LEVELMODELPN.
// Sampled views only; every other committed view stays silent.
inline void logSample(uint32_t dev, uint32_t generation)
{
    const Committed* view = attach(dev, generation);
    if (!view || !view->sampled)
        return;
    vk_weather_bridge::logSample(dev, view->weather, view->direct);
    level_model_bridge::logModel(dev, false, view->model);
    level_model_bridge::logCut(dev, false, view->model);
    level_model_bridge::logPN(dev, false, view->model);
}

} // namespace cordon_model
