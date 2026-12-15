#pragma once
// N71Armed2 portable keyed alignment and validation helpers for the live
// -level_model_inputs collector (cordon_model.h).
//
// Copyright / Credits:
// Author: Gemini 4 Hydrogen (Medium), 15 December 2026.
// N71Armed3 (Claude Sonnet 5.5, claude-sonnet-5-5, 15 December 2026) added the
// portable pieces after the original alignment helpers: the insertion-time HUD
// record lookup (renderable_HUD() is transient, so the flag is captured where
// rimp_select_sh_dynamic reads it), per-stream active-hemisphere checks, the
// per-view plan (boot view: nothing; every other main view: weather + Direct;
// sampled views: rehash + log) and the bounded pathless failure row.
// N71Armed5 (Gemini 4 Hydrogen (Medium), 15 December 2026): portable
// order-independent excluded forward-leaf digest helper.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "level_lighting.h"
#include "level_model_surface.h"
#include "level_rigid.h"
#include "level_skin.h"

namespace cordon_model_align
{

struct RigidKey
{
    uint32_t object = 0;
    uint32_t lifetime = 0;
    uint64_t model = 0;
    uint32_t child = 0;
    uint32_t bone = 0;
    uint64_t mesh = 0;

    friend bool operator==(const RigidKey&, const RigidKey&) = default;

    static bool less(const RigidKey& a, const RigidKey& b)
    {
        if (a.object != b.object) return a.object < b.object;
        if (a.lifetime != b.lifetime) return a.lifetime < b.lifetime;
        if (a.model != b.model) return a.model < b.model;
        if (a.child != b.child) return a.child < b.child;
        if (a.bone != b.bone) return a.bone < b.bone;
        return a.mesh < b.mesh;
    }

    static bool sameIdentity(const RigidKey& a, const RigidKey& b)
    {
        return a.object == b.object && a.lifetime == b.lifetime &&
               a.model == b.model && a.child == b.child;
    }
};

struct SkinKey
{
    uint32_t object = 0;
    uint32_t lifetime = 0;
    uint64_t model = 0;
    uint32_t child = 0;
    uint64_t mesh = 0;

    friend bool operator==(const SkinKey&, const SkinKey&) = default;

    static bool less(const SkinKey& a, const SkinKey& b)
    {
        if (a.object != b.object) return a.object < b.object;
        if (a.lifetime != b.lifetime) return a.lifetime < b.lifetime;
        if (a.model != b.model) return a.model < b.model;
        if (a.child != b.child) return a.child < b.child;
        return a.mesh < b.mesh;
    }

    static bool sameIdentity(const SkinKey& a, const SkinKey& b)
    {
        return a.object == b.object && a.lifetime == b.lifetime &&
               a.model == b.model && a.child == b.child;
    }
};

inline RigidKey rigidKeyOf(const level_rigid::Draw& d)
{
    return RigidKey{d.object, d.lifetime, d.model, d.child, d.bone, d.mesh};
}

inline SkinKey skinKeyOf(const level_skin::Draw& d)
{
    return SkinKey{d.object, d.lifetime, d.model, d.child, d.mesh};
}

// Sorts rigid candidates into canonical draw order, rejects duplicates and
// unconsumed/missing draws, and verifies exact 1-to-1 key correspondence.
template <typename Candidate>
inline const char* alignRigid(const std::vector<level_rigid::Draw>& draws, std::vector<Candidate>& candidates)
{
    if (candidates.size() != draws.size())
        return "model_rigid_count_mismatch";
    std::stable_sort(candidates.begin(), candidates.end(),
        [](const Candidate& a, const Candidate& b) { return RigidKey::less(a.key, b.key); });
    for (size_t i = 1; i < candidates.size(); ++i)
    {
        if (RigidKey::sameIdentity(candidates[i - 1].key, candidates[i].key))
            return "model_duplicate_rigid_key";
    }
    for (size_t i = 0; i < draws.size(); ++i)
    {
        if (!(candidates[i].key == rigidKeyOf(draws[i])))
            return "model_rigid_key_mismatch";
    }
    return nullptr;
}

// Sorts skin candidates into canonical draw order, rejects duplicates and
// unconsumed/missing draws, and verifies exact 1-to-1 key correspondence.
template <typename Candidate>
inline const char* alignSkin(const std::vector<level_skin::Draw>& draws, std::vector<Candidate>& candidates)
{
    if (candidates.size() != draws.size())
        return "model_skin_count_mismatch";
    std::stable_sort(candidates.begin(), candidates.end(),
        [](const Candidate& a, const Candidate& b) { return SkinKey::less(a.key, b.key); });
    for (size_t i = 1; i < candidates.size(); ++i)
    {
        if (SkinKey::sameIdentity(candidates[i - 1].key, candidates[i].key))
            return "model_duplicate_skin_key";
    }
    for (size_t i = 0; i < draws.size(); ++i)
    {
        if (!(candidates[i].key == skinKeyOf(draws[i])))
            return "model_skin_key_mismatch";
    }
    return nullptr;
}

// Preserves raw HUD order, rejects duplicates and verifies exact 1-to-1 key
// correspondence against the selected hands stream.
template <typename Candidate>
inline const char* alignHands(const std::vector<level_skin::Draw>& draws, const std::vector<Candidate>& candidates)
{
    if (candidates.size() != draws.size())
        return "model_hands_count_mismatch";
    for (size_t i = 0; i < draws.size(); ++i)
    {
        if (!(candidates[i].key == skinKeyOf(draws[i])))
            return "model_hands_key_mismatch";
        for (size_t j = 0; j < i; ++j)
        {
            if (SkinKey::sameIdentity(candidates[j].key, candidates[i].key))
                return "model_duplicate_hands_key";
        }
    }
    return nullptr;
}

// Counts active (finite, > 0) hemisphere faces across one stream. Empty
// streams are legal and return true with activeFacesOut = 0; non-empty streams
// must have at least one active face so zeroed hemi_cube_smooth is never
// silently accepted as black.
inline bool checkActiveHemiFaces(const std::vector<level_model_surface::Binding>& bindings, uint32_t& activeFacesOut)
{
    activeFacesOut = 0u;
    if (bindings.empty())
        return true;
    for (const level_model_surface::Binding& b : bindings)
    {
        for (int i = 0; i < 3; ++i)
        {
            if (!std::isfinite(b.positive[i]) || b.positive[i] < 0.0f)
                return false;
            if (!std::isfinite(b.negative[i]) || b.negative[i] < 0.0f)
                return false;
            if (b.positive[i] > 0.0f)
                ++activeFacesOut;
            if (b.negative[i] > 0.0f)
                ++activeFacesOut;
        }
    }
    return activeFacesOut > 0u;
}

inline void fillDirectValues(float lightsetupX, float lightsetupY, float florafixesX, float florafixesY,
                             float sunR, float sunG, float sunB, level_lighting::Direct& out)
{
    out = level_lighting::Direct{};
    out.active = true;
    out.response[0] = lightsetupX;
    out.response[1] = lightsetupY;
    out.response[2] = florafixesX;
    out.response[3] = florafixesY;
    out.sun[0] = sunR;
    out.sun[1] = sunG;
    out.sun[2] = sunB;
    out.sun[3] = 0.0f;
}

// ---------------------------------------------------------------------------
// N71Armed3: HUD insertion records.
//
// IRenderable::renderable_HUD() is transient: CHUDManager::Render_MAIN raises it
// only around OnHUDDraw and clears it again before any hand list is traversed,
// so it is already false at hand acceptance and at commit. The flag that
// rimp_select_sh_dynamic really used (HUD draws are always HQ) is the one read at
// r_dsgraph_insert_dynamic. It is recorded there, keyed by the visual of the
// current view only (an opaque pointer value, never dereferenced here), and
// looked up when the same visual is accepted as a hand leaf.
struct HudInsert
{
    const void* visual = nullptr;
    float key = 0.0f; // dist_sqr, the mapHUD key
    bool hud = false; // root->renderable_HUD() exactly as passed to rimp_select_sh_dynamic
};

constexpr size_t kMaxHudInserts = 512;

inline bool sameBits(float a, float b)
{
    return std::memcmp(&a, &b, sizeof(float)) == 0;
}

// Exactly one record, same key bits, flag raised. Anything else is a wiring bug
// and fails the view closed instead of guessing a quality.
inline const char* resolveHudInsert(const std::vector<HudInsert>& inserts, bool overflow,
                                    const void* visual, float key, bool& hudOut)
{
    hudOut = false;
    if (overflow)
        return "model_hands_insert_overflow";
    const HudInsert* found = nullptr;
    for (const HudInsert& record : inserts)
    {
        if (record.visual != visual)
            continue;
        if (found)
            return "model_hands_insert_duplicate";
        found = &record;
    }
    if (!found)
        return "model_hands_insert_missing";
    if (!sameBits(found->key, key))
        return "model_hands_insert_key";
    if (!found->hud)
        return "model_hands_insert_not_hud";
    hudOut = found->hud;
    return nullptr;
}

// ---------------------------------------------------------------------------
// N71Armed3: per-stream hemisphere check with a stream-specific token. Empty
// streams are legal. A non-empty stream needs at least one active face
// (CROS_impl::hemi_cube_smooth is zero at construction and only an update fills
// it), and every word must be finite and >= 0.
enum class StreamKind : uint8_t { View = 0, Rigid, Skin, Hands, Weather };

inline const char* streamName(StreamKind kind)
{
    switch (kind)
    {
    case StreamKind::Rigid: return "rigid";
    case StreamKind::Skin: return "skin";
    case StreamKind::Hands: return "hands";
    case StreamKind::Weather: return "weather";
    default: return "view";
    }
}

inline const char* checkStreamHemi(StreamKind kind, const std::vector<level_model_surface::Binding>& bindings,
                                   uint32_t& activeFacesOut)
{
    if (checkActiveHemiFaces(bindings, activeFacesOut))
        return nullptr;
    // Distinguish invalid words from an all-black stream for the diagnostic.
    bool invalid = false;
    for (const level_model_surface::Binding& b : bindings)
        for (int i = 0; i < 3; ++i)
            if (!std::isfinite(b.positive[i]) || b.positive[i] < 0.0f ||
                !std::isfinite(b.negative[i]) || b.negative[i] < 0.0f)
                invalid = true;
    switch (kind)
    {
    case StreamKind::Rigid: return invalid ? "model_hemi_invalid_rigid" : "model_hemi_black_rigid";
    case StreamKind::Skin: return invalid ? "model_hemi_invalid_skin" : "model_hemi_black_skin";
    default: return invalid ? "model_hemi_invalid_hands" : "model_hemi_black_hands";
    }
}

// ---------------------------------------------------------------------------
// N71Armed3: what one committed main view prepares. Boot view: nothing (no
// material, no weather, no Direct). Every other main view (precache and
// unsampled plays included): model streams, validated weather and an
// explicitly active validated Direct. Sampled views additionally rehash and log.
struct ViewPlan
{
    bool material = false;
    bool weather = false;
    bool direct = false;
    bool rehash = false;
    bool log = false;
};

inline ViewPlan planView(bool bootView, bool sampled)
{
    ViewPlan plan;
    if (bootView)
        return plan;
    plan.material = true;
    plan.weather = true;
    plan.direct = true;
    plan.rehash = sampled;
    plan.log = sampled;
    return plan;
}

// The Direct handed to the packet must be explicit: active, finite, sun.w exactly
// zero (the unscaled environment sun colour, never the adapted light colour).
inline bool directExplicitlyActive(const level_lighting::Direct& direct)
{
    return direct.active && direct.sun[3] == 0.0f && level_lighting::validateDirect(direct);
}

// One committed view is only ever consumed for the exact device frame and
// generation it was built for.
inline bool committedMatches(bool valid, uint32_t committedDev, uint32_t committedGeneration,
                             uint32_t dev, uint32_t generation)
{
    return valid && generation != 0u && committedDev == dev && committedGeneration == generation;
}

// ---------------------------------------------------------------------------
// N71Armed3: bounded, pathless failure row. Only [a-z0-9_] survives in the token
// (everything else becomes '_', upper case is folded), at most kMaxTokenChars
// characters, so a resolver error can never carry a file name, a path or a
// texture name into the log.
constexpr size_t kMaxTokenChars = 48;

inline std::string sanitizeToken(const char* token)
{
    std::string out;
    if (!token || !*token)
        return "unknown";
    for (const char* c = token; *c && out.size() < kMaxTokenChars; ++c)
    {
        const char ch = *c;
        if (ch >= 'A' && ch <= 'Z')
            out.push_back(static_cast<char>(ch - 'A' + 'a'));
        else if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_')
            out.push_back(ch);
        else
            out.push_back('_');
    }
    return out;
}

// LEVELMODELFAIL <stream> <dev> <ordinal|-> <token> <shaderId|-> <modeWord|->
// Ordinal is the failing binding's own stream ordinal when known, the shader id
// is the level shader table index of the visual (0 = replaced name, printed as
// '-') and the mode word is level_model_surface::Mode when the resolver got that
// far (0 = unknown, printed as '-'). Single spaces, unsigned decimal only; no
// object, model or texture name and no path is ever part of the row.
inline std::string formatFailure(StreamKind kind, uint32_t dev, bool hasOrdinal, uint32_t ordinal,
                                 const char* token, uint32_t shaderId, uint32_t modeWord)
{
    std::string line = "LEVELMODELFAIL ";
    line += streamName(kind);
    line += ' ';
    line += std::to_string(dev);
    line += ' ';
    line += hasOrdinal ? std::to_string(ordinal) : std::string("-");
    line += ' ';
    line += sanitizeToken(token);
    line += ' ';
    line += shaderId != 0u ? std::to_string(shaderId) : std::string("-");
    line += ' ';
    line += (modeWord >= 1u && modeWord <= 9u) ? std::to_string(modeWord) : std::string("-");
    return line;
}

// ---------------------------------------------------------------------------
// N71Armed5: order-independent digest of excluded forward world leaves.
struct SkippedLeafKey
{
    bool isRigid = false;
    uint64_t familyHash = 0;
    uint64_t classHash = 0;
    uint32_t object = 0;
    uint32_t lifetime = 0;
    uint64_t model = 0;
    uint32_t child = 0;

    static bool less(const SkippedLeafKey& a, const SkippedLeafKey& b)
    {
        if (a.isRigid != b.isRigid) return !a.isRigid && b.isRigid;
        if (a.familyHash != b.familyHash) return a.familyHash < b.familyHash;
        if (a.classHash != b.classHash) return a.classHash < b.classHash;
        if (a.object != b.object) return a.object < b.object;
        if (a.lifetime != b.lifetime) return a.lifetime < b.lifetime;
        if (a.model != b.model) return a.model < b.model;
        return a.child < b.child;
    }
};

inline uint64_t computeExcludedDigest(std::vector<SkippedLeafKey> keys, uint32_t excludedRigid, uint32_t excludedSkin)
{
    std::stable_sort(keys.begin(), keys.end(), SkippedLeafKey::less);
    uint64_t h = 14695981039346656037ULL;
    const auto mixByte = [&](uint8_t b) {
        h ^= b;
        h *= 1099511628211ULL;
    };
    const auto mixU32 = [&](uint32_t v) {
        for (int i = 0; i < 4; ++i)
            mixByte(static_cast<uint8_t>((v >> (i * 8)) & 0xFFu));
    };
    const auto mixU64 = [&](uint64_t v) {
        for (int i = 0; i < 8; ++i)
            mixByte(static_cast<uint8_t>((v >> (i * 8)) & 0xFFu));
    };
    mixU32(excludedRigid);
    mixU32(excludedSkin);
    for (const SkippedLeafKey& k : keys)
    {
        mixByte(k.isRigid ? 1u : 0u);
        mixU64(k.familyHash);
        mixU64(k.classHash);
        mixU32(k.object);
        mixU32(k.lifetime);
        mixU64(k.model);
        mixU32(k.child);
    }
    return h;
}

} // namespace cordon_model_align
