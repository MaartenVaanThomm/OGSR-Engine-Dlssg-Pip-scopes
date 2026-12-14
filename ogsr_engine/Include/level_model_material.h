#pragma once
// Portable animated (model) material lookup rules (N7 M1, Vulkan side). Self-contained
// (C++ standard library + level_model_surface.h + level_static_material.h only, C++20):
// no D3D/DXGI/Vulkan/engine types. The renderer-side adapter
// (Layers/xrRenderPC_R4/vk_model_material.h) feeds this core with the actual visual's
// dbg_* fields (dbg_shader_id into the level chunk 2 shader table, or the replaced
// dbg_shader_name + dbg_texture_name), the shipped shaders.ltx model blender sections
// and the engine's VFS CTextureDescrMngr through the reused source interfaces; the
// core decides everything else: the real recorder detail rule, the uber_deffer.cpp
// model PS grammar, the CBlender_deffer_model selectors (alpha_channel/alpha_ref/
// tessellation token), the HQ/LQ rule of rimp_select_sh_dynamic, the HUD pairing and
// the reflected stage layout of all 9 classified model PS names, and fail-closed
// rejection of every unsupported input with a bounded token.
//
// What it reproduces, and from where:
//  * dxRender_Visual::Load: dbg_shader_id (level chunk 2 shader index, CRender::getShader
//    = Shaders.at(id)) or the replaced dbg_shader_name/dbg_texture_name pair.
//  * level_reader::Level::shaders: "family/tex0,tex1,..." split at the first slash.
//  * CBlender_deffer_model::LoadIni: class=MODEL (B_MODEL), base_name, alpha_channel (bAref),
//    alpha_ref (r_ivector3), tessellation token (r_u32: NO_TESS=0, TESS_PN=1, TESS_HM=2, TESS_PN+HM=3),
//    strict_sorting (r_bool).
//  * CBlender_Compile::_cpp_Compile (Blender_Recorder.cpp): base from oT_Name ($baseN or
//    literal), GetDetailTexture, GetTextureUsage, the R2FLAG_DETAIL_BUMP fold of bump
//    into diffuse, UseSteepParallax, the lmap third-texture detection.
//  * uber_deffer.cpp with the model selectors of CBlender_deffer_model::Compile:
//    uber_deffer(C, hq, "model", "base", bAref, nullptr, true) and, for HudElement,
//    uber_deffer(C, true, "model_hud", "base_hud", bAref, nullptr, true) plus the
//    s_hud_rain texture at pixel stage t2. The exact PS name grammar, including the
//    TESS_PN params "(TESS_PN,)" and "(TESS_PN,USE_TDETAIL,USE_TDETAIL_BUMP,)" appended
//    after "_bump" only when bump && hq && tessellation enabled && TessMethod != 0.
//  * r4.cpp rimp_select_sh_dynamic PHASE_NORMAL: HQ when hud or
//    sqrt(cdist_sq) - sphere.R < r_dtex_paralax_range, else LQ; HUD always HQ.
//  * level_model_surface::classify: the exact 9 supported PS names with hands/hs/ds
//    flags; anything else is unsupported and fails closed here, never assumed.
//  * The scalar words of level_model_harvest.h: material (m_material + 0.5f) / 4.f of
//    the base texture description, detail scale m_detail_scale on DetailClassic/
//    DetailPN, live ps_r2_df_parallax_h on Classic/DetailClassic, live
//    ps_r_alphatest_threshold on Aref. HUD t2 (rain) is present in the real pass but
//    never a surface slot: Hud/HudPN stage counts are 2.
//
// Fail closed: every failure returns false with one bounded token; no default
// unknown-to-flat, no fabricated PS.
//
// Author: Mistral Vibe (mistral-large-4-0), 14 December 2026.
// Model harvest structure by Muse Spark (Meta, T3 Code); alphaRef/PN words by
// GLM 5.3 Flash (Z.ai, T3 Code); DX12 oracle pin fcef15e26 (git show fcef15e268de8ea5c455fe10e710f12ca6a77737,
// "N7 M1 - Verify dry Cordon G-buffer, lighting resolve, sky and weather", GPT-6.3 Astra (Codex)).
// Name/description helpers reused from level_static_material.h by Mistral Vibe
// (mistral-large-4-0) and Claude Sonnet 5.5 (claude-sonnet-5-5), 14 December 2026.
// Repaired by Gemini 4 Hydrogen (Medium), 14 December 2026: OGF_TEXTURE precedence
// and incomplete-pair fail-closed, DetailPN t0..4 layout from FXC reflection,
// B_MODEL recorder preconditions (no steep parallax, forward alpha_ref/strict_sorting
// rejection), live-only cache refresh/validation and RuleFlags cache key;
// shipped MODEL INI grammar (class=MODEL, r_ivector3 alpha_ref, r_u32 tessellation 0..3,
// required strict_sorting, strict bool/integer/range parsing).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "level_model_surface.h"
#include "level_static_material.h"

namespace level_model_material {

using level_static_material::DescriptionSource;
using level_static_material::IniSource;
using level_static_material::Quality;
using level_static_material::ShaderEntry;
using level_static_material::fixTextureName;
using level_static_material::listName;
using level_static_material::normalizeName;
using level_static_material::selectQuality;
using level_static_material::selectQualityChecked;
using level_static_material::splitShader;
using level_static_material::stageName;
using level_static_material::validCatalogName;

// Global rule flags mirroring the R2 console state at generation init.
struct RuleFlags {
    bool detailBump = true;   // ps_r2_ls_flags R2FLAG_DETAIL_BUMP
    bool tessellation = false; // R2FLAGEXT_ENABLE_TESSELLATION (native) / o.dx11_enable_tessellation (R4)
};

// Live console values read by the caller at the accepted draw: ps_r2_df_parallax_h
// (Classic/DetailClassic parallax word) and ps_r_alphatest_threshold (Aref word).
struct LiveParams {
    float parallaxHeight = 0.f;
    float alphaRefThreshold = 0.f;
};

// The shader reference of one actual dxRender_Visual, exactly as its dbg_* fields
// carry it after Load (and after the clone gate retains all three on clones).
struct VisualShaderRef {
    uint32_t shaderId = 0;            // dbg_shader_id; 0 = use the name pair
    std::string shaderName;            // dbg_shader_name (possibly replaced)
    std::string textureList;           // dbg_texture_name ("tex0,tex1,...")
};

// Resolves a VisualShaderRef to one shader table entry. FBasicVisual::Load
// reads OGF_TEXTURE after OGF_HEADER::shader_id and overrides the visual's
// shader, so a valid OGF_TEXTURE name pair wins over shaderId even when both
// are present. An incomplete OGF_TEXTURE pair fails closed; otherwise
// shaderId != 0 indexes the level chunk 2 table (CRender::getShader =
// Shaders.at(id), bounds checked).
inline bool shaderEntryFromVisual(const VisualShaderRef& ref,
    const std::vector<std::string>& levelShaders, ShaderEntry& out, std::string& error) {
    const bool hasShaderName = !ref.shaderName.empty();
    const bool hasTextureList = !ref.textureList.empty();
    if (hasShaderName && hasTextureList) {
        std::string raw = ref.shaderName;
        raw += '/';
        raw += ref.textureList;
        return splitShader(raw, out, error);
    }
    if (hasShaderName != hasTextureList) {
        error = hasShaderName ? "model_texture_list_empty" : "model_shader_name_missing";
        return false;
    }
    if (ref.shaderId != 0u) {
        if (levelShaders.empty()) {
            error = "model_level_shaders_missing";
            return false;
        }
        if (ref.shaderId >= levelShaders.size()) {
            error = "model_shader_id_range";
            return false;
        }
        return splitShader(levelShaders[ref.shaderId], out, error);
    }
    error = "model_shader_name_missing";
    return false;
}

// The parsed shaders.ltx section of one model blender (CBlender_deffer_model::LoadIni
// over IBlenderXr::LoadIni). Only class B_MODEL is a deferred model candidate.
struct ModelScript {
    std::string className;   // 'class'
    std::string baseName;    // 'base_name' (oT_Name: $baseN, $null or a literal)
    bool alphaChannel = false; // 'alpha_channel' (oBlend -> bAref)
    int alphaRef = 32;       // 'alpha_ref' (oAREF; < 16 with alpha_channel -> forward)
    int tessMethod = 0;      // 'tessellation' token: NO_TESS=0, TESS_PN=1, TESS_HM=2, TESS_PN+HM=3
    bool strictSorting = false; // 'strict_sorting' (oStrictSorting -> forward)
};

// ---- shipped shaders.ltx MODEL section parsing -------------------------------------

namespace detail {

inline std::string_view trimAscii(std::string_view text) {
    while (!text.empty() &&
           (text.front() == ' ' || text.front() == '\t' || text.front() == '\r' || text.front() == '\n'))
        text.remove_prefix(1);
    while (!text.empty() &&
           (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n'))
        text.remove_suffix(1);
    return text;
}

// Strict CInifile::IsBOOL: true/on/yes/1 or false/off/no/0 (case-insensitive).
inline bool parseBoolStrict(std::string_view text, bool& out) {
    const std::string t = level_static_material::detail::lowerAscii(trimAscii(text));
    if (t == "on" || t == "yes" || t == "true" || t == "1") {
        out = true;
        return true;
    }
    if (t == "off" || t == "no" || t == "false" || t == "0") {
        out = false;
        return true;
    }
    return false;
}

inline bool parseI32Strict(std::string_view text, int& out) {
    text = trimAscii(text);
    if (text.empty())
        return false;
    bool neg = false;
    size_t pos = 0;
    if (text[0] == '-') {
        neg = true;
        pos = 1;
    } else if (text[0] == '+') {
        pos = 1;
    }
    if (pos >= text.size())
        return false;
    const int64_t limit = neg
        ? -static_cast<int64_t>(std::numeric_limits<int>::min())
        : static_cast<int64_t>(std::numeric_limits<int>::max());
    int64_t val = 0;
    for (; pos < text.size(); ++pos) {
        const char c = text[pos];
        if (c < '0' || c > '9')
            return false;
        const int64_t digit = c - '0';
        if (val > (limit - digit) / 10)
            return false;
        val = val * 10 + digit;
    }
    out = neg ? static_cast<int>(-val) : static_cast<int>(val);
    return true;
}

inline bool parseIvector3(std::string_view text, int& x, int& y, int& z) {
    const size_t c1 = text.find(',');
    if (c1 == std::string_view::npos)
        return false;
    const size_t c2 = text.find(',', c1 + 1);
    if (c2 == std::string_view::npos)
        return false;
    if (text.find(',', c2 + 1) != std::string_view::npos)
        return false;
    return parseI32Strict(text.substr(0, c1), x) &&
           parseI32Strict(text.substr(c1 + 1, c2 - (c1 + 1)), y) &&
           parseI32Strict(text.substr(c2 + 1), z);
}

inline bool parseU32Bounded(std::string_view text, uint32_t maxVal, int& out) {
    text = trimAscii(text);
    if (text.empty())
        return false;
    uint64_t val = 0;
    for (const char c : text) {
        if (c < '0' || c > '9')
            return false;
        val = val * 10 + static_cast<uint64_t>(c - '0');
        if (val > maxVal)
            return false;
    }
    out = static_cast<int>(val);
    return true;
}

} // namespace detail

// Reads exactly the keys the real CBlender_deffer_model::LoadIni reads. A missing
// section or key is a failure with a reason, never a default.
inline bool readModelScript(IniSource& ini, const std::string& familyLower, ModelScript& out,
                            std::string& reason) {
    auto need = [&](const char* key, std::string& r) {
        if (ini.hasKey(familyLower, key))
            return true;
        r = std::string("script_key_missing key=") + key;
        return false;
    };
    if (!ini.hasSection(familyLower)) {
        reason = "shader_section_missing";
        return false;
    }
    ModelScript s;
    if (!need("class", reason) || !need("base_name", reason) || !need("alpha_channel", reason) ||
        !need("alpha_ref", reason) || !need("tessellation", reason) || !need("strict_sorting", reason))
        return false;
    const std::string rawClass = ini.value(familyLower, "class");
    const std::string_view trimmedClass = detail::trimAscii(rawClass);
    if (trimmedClass.empty()) {
        reason = "script_bad_value key=class";
        return false;
    }
    for (const char c : trimmedClass) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            reason = "script_bad_value key=class";
            return false;
        }
    }
    s.className = std::string(trimmedClass);

    const std::string rawBase = ini.value(familyLower, "base_name");
    const std::string_view trimmedBase = detail::trimAscii(rawBase);
    if (trimmedBase.empty()) {
        reason = "script_bad_value key=base_name";
        return false;
    }
    s.baseName = std::string(trimmedBase);

    if (!detail::parseBoolStrict(ini.value(familyLower, "alpha_channel"), s.alphaChannel)) {
        reason = "script_bad_value key=alpha_channel";
        return false;
    }
    if (!detail::parseBoolStrict(ini.value(familyLower, "strict_sorting"), s.strictSorting)) {
        reason = "script_bad_value key=strict_sorting";
        return false;
    }

    int arefVal = 0;
    int arefMin = 0;
    int arefMax = 0;
    if (!detail::parseIvector3(ini.value(familyLower, "alpha_ref"), arefVal, arefMin, arefMax) ||
        arefMin < 0 || arefMax > 255 || arefMin > arefMax || arefVal < arefMin || arefVal > arefMax) {
        reason = "script_bad_value key=alpha_ref";
        return false;
    }
    s.alphaRef = arefVal;

    if (!detail::parseU32Bounded(ini.value(familyLower, "tessellation"), 3u, s.tessMethod)) {
        reason = "script_bad_value key=tessellation";
        return false;
    }
    out = std::move(s);
    return true;
}

// IBlender::ParseName of oT_Name: "$baseN" -> N, anything else -> -1 (literal name).
inline int parseBaseIndex(std::string_view oT) {
    if (oT.size() > 5 && oT.substr(0, 5) == "$base") {
        int v = 0;
        bool any = false;
        for (size_t i = 5; i < oT.size(); ++i) {
            if (oT[i] < '0' || oT[i] > '9')
                return -1;
            v = v * 10 + (oT[i] - '0');
            any = true;
        }
        return any ? v : -1;
    }
    return -1;
}

// ---- reflected pixel stage layout of the 9 classified model PS names ---------------

enum class Role : uint8_t { Base, Bump, BumpX, Detail, DetailBump, DetailBumpX };

struct ModelLayout {
    const char* ps;
    uint32_t count;
    Role roles[6];
};

// Stage slot order (actual pixel register t#) of each classified model PS. HUD
// t2 is the rain texture fx\hud_rain: present in the real pass, never a surface
// slot, so Hud/HudPN list exactly 2 slots. DetailPN drops BumpX (t0..4 =
// s_base, s_bump, s_detail, s_detailBump, s_detailBumpX per FXC reflection).
inline constexpr ModelLayout kModelLayouts[] = {
    {"deffer_base_flat", 1, {Role::Base}},
    {"deffer_base_aref_flat", 1, {Role::Base}},
    {"deffer_base_bump", 2, {Role::Base, Role::Bump}},
    {"deffer_base_bump-hq", 3, {Role::Base, Role::Bump, Role::BumpX}},
    {"deffer_base_bump_db-hq", 6, {Role::Base, Role::Bump, Role::BumpX, Role::Detail, Role::DetailBump, Role::DetailBumpX}},
    {"deffer_base_bump(TESS_PN,)", 2, {Role::Base, Role::Bump}},
    {"deffer_base_bump(TESS_PN,USE_TDETAIL,USE_TDETAIL_BUMP,)", 5, {Role::Base, Role::Bump, Role::Detail, Role::DetailBump, Role::DetailBumpX}},
    {"deffer_base_hud_bump-hq", 2, {Role::Base, Role::Bump}},
    {"deffer_base_hud_bump(TESS_PN,)", 2, {Role::Base, Role::Bump}},
};

inline const ModelLayout* findModelLayout(std::string_view ps) {
    for (const ModelLayout& l : kModelLayouts)
        if (ps == l.ps)
            return &l;
    return nullptr;
}

// ---- the exact uber_deffer.cpp PS grammar on the model path ------------------------

struct PsInputs {
    bool hud = false;         // C.HudElement (shader_option_hud_loading)
    bool aref = false;       // bAref = oBlend (alpha_channel)
    bool bump = false;        // base texture has a bump
    bool hq = false;          // SE_R2_NORMAL_HQ element
    bool steep = false;       // bUseSteepParallax
    bool detailDiffuse = false; // bDetail_Diffuse
    bool detailBump = false;    // bDetail_Bump (after the R2FLAG_DETAIL_BUMP fold)
    bool hasDetailBump = false; // bHasDetailBump
    int tessMethod = 0;       // oTessellation.IDselected
    bool lmap = false;        // third texture starts with "lmap"
    bool tessellationEnabled = false; // global flag
};

// Builds the exact PS name uber_deffer produces for the model blender. The
// tessellation branch replaces the plain pass: ps = deffer_<pspec>[_aref]_bump<params>.
inline std::string buildPsName(const PsInputs& in) {
    const char* pspec = in.hud ? "base_hud" : "base";
    std::string ps = std::string("deffer_") + pspec + (in.lmap ? "_lmh" : "");
    if (in.aref)
        ps += "_aref";
    const bool tess = in.tessellationEnabled && in.bump && in.hq && in.tessMethod != 0;
    if (tess) {
        std::string params = "(";
        if (in.tessMethod == 1 || in.tessMethod == 3)
            params += "TESS_PN,";
        if (in.tessMethod == 2 || in.tessMethod == 3)
            params += "TESS_HM,";
        if (in.lmap)
            params += "USE_LM_HEMI,";
        if (in.detailDiffuse)
            params += "USE_TDETAIL,";
        if (in.detailBump)
            params += "USE_TDETAIL_BUMP,";
        params += ")";
        ps += "_bump";
        ps += params;
        return ps;
    }
    if (!in.bump) {
        ps += "_flat";
        if (in.hq && (in.detailDiffuse || in.detailBump))
            ps += "_d";
    } else {
        ps += (in.hq && in.steep) ? "_steep" : "_bump";
        if (in.hq && (in.detailDiffuse || in.detailBump))
            ps += in.hasDetailBump ? "_db" : "_d";
        if (in.hq)
            ps += "-hq";
    }
    return ps;
}

// ---- one resolved model material ----------------------------------------------------

struct Resolved {
    level_model_surface::Mode mode{};
    Quality quality = Quality::LQ;
    bool hands = false;              // HUD pairing (hands=true <=> Hud/HudPN)
    bool tessActive = false;        // HS+DS compiled (the PN modes only)
    std::string psName;              // exact classified PS name
    std::vector<std::string> stageNames; // stageCount(mode) normalized names in slot order
    float material = 0.f;           // (m_material + 0.5f) / 4.f of the base description
    float scale = 0.f;               // m_detail_scale, DetailClassic/DetailPN only
    float parallax = 0.f;           // live ps_r2_df_parallax_h, Classic/DetailClassic only
    float alphaRef = 0.f;            // live ps_r_alphatest_threshold, Aref only
};

// Applies and validates live-only console words (ps_r2_df_parallax_h,
// ps_r_alphatest_threshold) for a resolved mode. Runs on both cache hits and
// misses so changed live values are refreshed and invalid ones fail closed.
inline bool applyAndValidateLive(level_model_surface::Mode mode, const LiveParams& live,
                                 Resolved& r, std::string& error) {
    if (mode == level_model_surface::Mode::Classic ||
        mode == level_model_surface::Mode::DetailClassic) {
        if (!std::isfinite(live.parallaxHeight) || live.parallaxHeight < 0.f ||
            live.parallaxHeight > 0.5f) {
            error = "model_parallax_bad";
            return false;
        }
        r.parallax = live.parallaxHeight;
    } else {
        r.parallax = 0.f;
    }
    if (mode == level_model_surface::Mode::Aref) {
        if (!std::isfinite(live.alphaRefThreshold) || live.alphaRefThreshold < 0.f ||
            live.alphaRefThreshold > 1.f) {
            error = "model_alpharef_bad";
            return false;
        }
        r.alphaRef = live.alphaRefThreshold;
    } else {
        r.alphaRef = 0.f;
    }
    return true;
}

// Generation-bound resolver with a per-(entry,quality,hud,flags) cache: a
// repeated visual resolves without re-reading the ini or the descriptions,
// while live-only console values are always refreshed and validated.
class Resolver {
public:
    void clear() { cache_.clear(); }

    // Resolves one shader entry at one quality/HUD pairing. On success out is complete
    // and stageNames.size() == level_model_surface::stageCount(out.mode); on failure
    // false with one bounded token and out untouched. Never assumes a PS: the built
    // name must classify exactly, the layout must match stageCount, every stage name
    // must be a valid catalog name and every scalar word must pass the same finite
    // ranges level_model_surface::validateBinding enforces.
    bool resolve(const ShaderEntry& entry, Quality quality, bool hud, const RuleFlags& flags,
        const LiveParams& live, DescriptionSource& descr, IniSource& ini, Resolved& out,
        std::string& error) {
        const std::string familyLower = level_static_material::detail::lowerAscii(entry.family);
        std::string key = familyLower;
        key += '\x1f';
        for (const std::string& t : entry.textures) {
            key += t;
            key += '\x1e';
        }
        key += (quality == Quality::HQ) ? 'H' : 'L';
        key += hud ? 'U' : 'W';
        key += flags.detailBump ? 'D' : 'd';
        key += flags.tessellation ? 'T' : 't';
        const auto hit = cache_.find(key);
        if (hit != cache_.end()) {
            Resolved r = hit->second;
            if (!applyAndValidateLive(r.mode, live, r, error))
                return false;
            out = std::move(r);
            return true;
        }

        ModelScript script;
        if (!readModelScript(ini, familyLower, script, error))
            return false;
        if (script.className != "MODEL") {
            error = "model_blender_unsupported";
            return false;
        }
        if ((script.alphaChannel && script.alphaRef < 16) || script.strictSorting) {
            error = "model_blender_forward";
            return false;
        }
        if (entry.textures.empty()) {
            error = "model_texture_list_empty";
            return false;
        }

        // uber_deffer always uses L_textures[0] for s_base/bump, while
        // Blender_Recorder checks GetDetailTexture(L_textures[0]) first and
        // then resolves oT_Name ($baseN or literal) for detail/usage.
        const std::string& base0Raw = entry.textures[0];
        const std::string base0Key = listName(base0Raw);
        std::string baseRaw;
        const int baseIdx = parseBaseIndex(script.baseName);
        if (baseIdx >= 0) {
            if (static_cast<size_t>(baseIdx) >= entry.textures.size()) {
                error = "model_base_index_range";
                return false;
            }
            baseRaw = entry.textures[static_cast<size_t>(baseIdx)];
        } else {
            baseRaw = script.baseName;
        }
        const std::string baseKey = listName(baseRaw);

        const std::string bumpRaw = descr.bumpName(base0Key);
        const bool bump = !bumpRaw.empty() && bumpRaw != "#";

        bool detailDiffuse = false;
        bool detailBump = false;
        std::string detailRaw;
        std::string detail0Raw;
        if (!descr.detailTexture(base0Key, detail0Raw) || detail0Raw.empty() ||
            !descr.detailTexture(baseKey, detailRaw) || detailRaw.empty()) {
            detailDiffuse = false;
            detailBump = false;
        } else {
            descr.usage(baseKey, detailDiffuse, detailBump);
            if (!flags.detailBump) {
                detailDiffuse = detailDiffuse || detailBump;
                detailBump = false;
            }
        }
        std::string detailBumpRaw;
        const bool hasDetailBump = detailBump && !(detailBumpRaw = descr.bumpName(detailRaw)).empty() &&
            detailBumpRaw != "#";

        // CBlender_deffer_model does not override canUseSteepParallax(), so
        // Blender_Recorder.cpp:113 leaves bUseSteepParallax = false.
        constexpr bool steep = false;
        // uber_deffer detects lmap on the parsed (lower-cased, stripped) list entry.
        const std::string tex2 = entry.textures.size() >= 3 ? listName(entry.textures[2]) : std::string();
        const bool lmap = tex2.compare(0, 4, "lmap") == 0;
        const bool hq = quality == Quality::HQ;

        PsInputs in{};
        in.hud = hud;
        in.aref = script.alphaChannel;
        in.bump = bump;
        in.hq = hq;
        in.steep = steep;
        in.detailDiffuse = detailDiffuse;
        in.detailBump = detailBump;
        in.hasDetailBump = hasDetailBump;
        in.tessMethod = script.tessMethod;
        in.lmap = lmap;
        in.tessellationEnabled = flags.tessellation;
        const std::string psName = buildPsName(in);

        const bool tessActive = flags.tessellation && bump && hq && script.tessMethod != 0;
        level_model_surface::Mode mode{};
        if (!level_model_surface::classify(psName, hud, tessActive, tessActive, mode)) {
            error = "model_ps_unsupported";
            return false;
        }
        const uint32_t stages = level_model_surface::stageCount(mode);
        const ModelLayout* layout = findModelLayout(psName);
        if (layout == nullptr || layout->count != stages) {
            error = "model_layout_missing";
            return false;
        }

        Resolved r{};
        r.mode = mode;
        r.quality = quality;
        r.hands = hud;
        r.tessActive = tessActive;
        r.psName = psName;
        r.stageNames.reserve(stages);
        for (uint32_t s = 0; s < stages; ++s) {
            std::string raw;
            switch (layout->roles[s]) {
            case Role::Base: raw = base0Raw; break;
            case Role::Bump: raw = bumpRaw; break;
            case Role::BumpX: raw = bump ? bumpRaw + "#" : std::string(); break;
            case Role::Detail: raw = detailRaw; break;
            case Role::DetailBump: raw = detailBumpRaw; break;
            case Role::DetailBumpX: raw = hasDetailBump ? detailBumpRaw + "#" : std::string(); break;
            }
            const std::string name = stageName(raw);
            if (!validCatalogName(name)) {
                error = "model_stage_name stage=" + std::to_string(s);
                return false;
            }
            r.stageNames.push_back(name);
        }

        const float m = descr.material(base0Key);
        if (!std::isfinite(m)) {
            error = "model_material_not_finite";
            return false;
        }
        r.material = (m + 0.5f) / 4.f;
        if (mode == level_model_surface::Mode::DetailClassic || mode == level_model_surface::Mode::DetailPN) {
            r.scale = descr.scale(base0Key);
            if (!std::isfinite(r.scale) || r.scale <= 0.f) {
                error = "model_scale_bad";
                return false;
            }
        }
        if (!applyAndValidateLive(r.mode, live, r, error))
            return false;
        cache_.emplace(std::move(key), r);
        out = std::move(r);
        return true;
    }

    size_t cacheSize() const { return cache_.size(); }

private:
    std::map<std::string, Resolved> cache_;
};

} // namespace level_model_material
