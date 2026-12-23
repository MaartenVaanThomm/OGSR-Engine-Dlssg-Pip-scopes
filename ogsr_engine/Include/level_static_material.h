#pragma once
// Portable static material resolver core (N7 M1, Vulkan side). Self-contained
// (C++ standard library + level_gloss.h + level_view.h only, C++20): no
// D3D/DXGI/Vulkan/engine types. The renderer-side header
// (Layers/xrRenderPC_R4/vk_static_material.h) feeds this core with the actual
// level chunk 2 shader table, the shipped shaders.ltx sections and the
// engine's VFS CTextureDescrMngr through the two small source interfaces
// below; everything else (the recorder detail/steep rule, the uber_deffer PS
// naming, the terrain and tree blender selectors, the reflected pixel stage
// layout of every classified PS, the gloss binding templates, the live
// parameters and the catalog append with rollback) is decided here and is
// unit tested without an engine.
//
// What it reproduces, and from where:
//  * ResourceManager::_ParseList: shader texture lists are lower-cased and
//    stripped of one .tga/.dds/.bmp/.ogm extension BEFORE any description
//    lookup, so every description key of the base texture is lower case.
//  * CBlender_Compile::_cpp_Compile (Blender_Recorder.cpp:53-113): the base
//    resolved from base_name ($baseN / $null / literal), GetDetailTexture on
//    that base, GetTextureUsage, the R2FLAG_DETAIL_BUMP fold of bump into
//    diffuse and UseSteepParallax gated by the blender's canUseSteepParallax.
//  * uber_deffer.cpp: lmap detection (third texture starts with "lmap"), the
//    detail replace (terrain detail_name wins), GetBumpName of the detail
//    texture for _db, the exact PS name grammar and the r_dx10Texture names.
//  * The blenders: CBlender_deffer_flat (LM, V), CBlender_deffer_aref (LM_AREF,
//    V_AREF; alpha_blend=true is the non-deferred lmapE/vert pass), CBlender_
//    Tree (D_TREE, alpha_blend selects the aref PS) and CBlender_BmmD (BmmDold,
//    LmBmmD; CompileOLD unless R2FLAGEXT_TERRAIN_PARALLAX).
//  * The pixel stage numbers. The real SPass::T holds only the texture
//    resources the compiled PS reflects, at their HLSL register t# (R_constant
//    samp.index = BindPoint + CTexture::rstPixel, rstPixel = 0). The call
//    order of r_dx10Texture is irrelevant. kLayouts below pins the reflected
//    registers of all 23 classified deferred PS names; level_gloss::stages,
//    flatDetail, parallaxFor and the loader's foliage/detail/height stage
//    numbers (level_gloss_loader_dx12_oracle.h) are checked against it by the
//    unit tests and by the R4 oracle on every pair run.
//
// Fail closed: nothing is ever treated as flat because it is unknown. An
// entry is exactly one of: Reserved (empty slot), Opaque (both qualities
// resolved to classified PS names with complete stage data), Extra (one of the
// four explicitly named N6-only diagnostic families) or Unsupported (with a
// reason, every draw of it must be rejected by the caller). There is no
// "other diagnostic" bucket.
//
// Pixel stage register layout (kLayouts) provenance: FXC ps_5_0 /Zpr
// reflection (resource binding table of /Fc listings) of
// gamedata/shaders/r3/<ps>.ps with exactly the 20 macros the real R4 run
// recorded for deffer_impl_flat_d.ps (SMAP_size 3072 ... SSFX_RAIN_QUALITY 2);
// that macro set reproduces the recorded DXBC byte for byte (SHA-256
// c7a64aa3...6e2f27), so the registers below are those of the real compile.
// A different shader pack or macro set needs the table regenerated; the
// matched R4 oracle (r4_static_material_oracle.h) detects the drift.
//
// Author: Mistral Vibe (mistral-large-4-0), 14 December 2026 (first version).
// Repaired and extended by Claude Sonnet 5.5 (claude-sonnet-5-5), 14 December
// 2026: sparse reflected stage layout, real recorder/uber rules, explicit
// extras and Unsupported dispositions, live parameters, binding templates,
// catalog append with rollback. N7 M1 static material resolver, Vulkan N7 M1
// engine worker. The gloss contract it targets is level_gloss.h by GLM 5.3
// Flash (Z.ai, T3 Code) with static parallax by Muse Spark (Meta, T3 Code);
// the DX12 reference loader is by Muse Spark (Meta MSL, T3 Code).
// Extended by Gemini 4 Hydrogen (Medium) (Google Antigravity), N71StaticDraw3,
// 14 December 2026: glass Extra disposition (S_SET + strict_sorting true +
// blending 1 + z_write false).

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "level_gloss.h"
#include "vk_m1_gate.h"
#include "level_view.h"

namespace level_static_material {

// HQ/LQ element ids (SE_R2_NORMAL_HQ = 0, SE_R2_NORMAL_LQ = 1 in R4); the
// numeric values must never change because they index Shader::E.
enum class Quality : uint32_t { HQ = 0, LQ = 1 };

// The real r4.cpp rimp_select_sh_static / rimp_select_sh_dynamic PHASE_NORMAL
// rule: HQ when sqrt(cdist_sq) - boundingRadius < parallaxRange, else LQ.
// HUD draws are always HQ. cdist_sq is the real per-draw squared distance
// passed through observation before any early return; it is never recomputed
// here from draw data.
inline Quality selectQuality(float cdistSq, float radius, float parallaxRange, bool hud) {
    if (hud)
        return Quality::HQ;
    return (std::sqrt(cdistSq) - radius < parallaxRange) ? Quality::HQ : Quality::LQ;
}

// Same rule with finite-input guards for the live path: a non-finite or
// negative squared distance, a non-finite radius or a non-finite range fails
// closed and leaves out untouched (a NaN comparison would silently pick LQ).
inline bool selectQualityChecked(float cdistSq, float radius, float parallaxRange, bool hud,
                                 Quality& out) {
    if (!std::isfinite(cdistSq) || cdistSq < 0.f || !std::isfinite(radius) ||
        !std::isfinite(parallaxRange))
        return false;
    out = selectQuality(cdistSq, radius, parallaxRange, hud);
    return true;
}

// ---- names ---------------------------------------------------------------------

namespace detail {

inline char foldAscii(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

inline std::string lowerAscii(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text)
        out.push_back(foldAscii(c));
    return out;
}

inline bool equalNoCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (foldAscii(a[i]) != foldAscii(b[i]))
            return false;
    return true;
}

} // namespace detail

// CRender fix_texture_name: drops the last '.' extension when it is .tga,
// .dds, .bmp or .ogm (case-insensitive), anything else stays.
inline std::string fixTextureName(std::string_view name) {
    const size_t dot = name.rfind('.');
    if (dot != std::string_view::npos) {
        const std::string_view ext = name.substr(dot);
        if (detail::equalNoCase(ext, ".tga") || detail::equalNoCase(ext, ".dds") ||
            detail::equalNoCase(ext, ".bmp") || detail::equalNoCase(ext, ".ogm"))
            name = name.substr(0, dot);
    }
    return std::string(name);
}

// One element of the shader's texture list as ResourceManager::_ParseList
// builds L_textures: _strlwr then fix_texture_name. Every description lookup
// of the base texture uses this lower-case key.
inline std::string listName(std::string_view raw) { return fixTextureName(detail::lowerAscii(raw)); }

// ASCII case fold with backslashes kept and a trailing ".dds" stripped,
// mirroring level_gloss_loader::normalizeName and vk_level_textures
// normalizeTextureName so every side agrees on the catalog spelling.
inline std::string normalizeName(std::string_view text) {
    std::string name = detail::lowerAscii(text);
    if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".dds") == 0)
        name.resize(name.size() - 4);
    return name;
}

// The catalog spelling of a texture the way CTexture::cName is built from an
// r_dx10Texture argument: fix_texture_name, then the catalog fold.
inline std::string stageName(std::string_view raw) { return normalizeName(fixTextureName(raw)); }

// A name that may be appended to the level texture catalog (and therefore
// loaded from a .dds file): printable ASCII without blanks, not empty, not the
// bare "#" a missing bump produces, not a '$' or '#' prefixed placeholder and
// not the literal "null".
inline bool validCatalogName(std::string_view name) {
    if (name.empty() || name == "null" || name[0] == '$' || name[0] == '#')
        return false;
    for (const char c : name)
        if (static_cast<unsigned char>(c) <= 0x20u || static_cast<unsigned char>(c) >= 0x7fu || c == ',')
            return false;
    return true;
}

// ---- blender classes ------------------------------------------------------------

// The blender classes that produce deferred static variants, decoded from the
// shaders.ltx 'class' key (r2_blenders.cpp blender_create).
enum class BlenderClass : uint32_t {
    Flat,  // "LM", "V"            B_DEFAULT / B_VERT       CBlender_deffer_flat
    Aref,  // "LM_AREF", "V_AREF"  B_DEFAULT_AREF / B_VERT_AREF CBlender_deffer_aref
    BmmD,  // "BmmDold", "LmBmmD"  B_BmmD / B_LmBmmD         CBlender_BmmD terrain
    Tree,  // "D_TREE"             B_TREE                    CBlender_Tree
    Other  // everything else: not a deferred static opaque candidate
};

inline BlenderClass blenderClassFromName(std::string_view cls) {
    while (!cls.empty() && cls.back() == ' ')
        cls.remove_suffix(1);
    if (cls == "LM" || cls == "V")
        return BlenderClass::Flat;
    if (cls == "LM_AREF" || cls == "V_AREF")
        return BlenderClass::Aref;
    if (cls == "BmmDold" || cls == "LmBmmD")
        return BlenderClass::BmmD;
    if (cls == "D_TREE")
        return BlenderClass::Tree;
    return BlenderClass::Other;
}

// The parsed shaders.ltx section of one shader family (IBlenderXr::LoadIni and
// the per-blender LoadIni extras). Fields a class does not read stay default.
struct BlenderScript {
    std::string className;   // 'class'
    std::string baseName;    // 'base_name' (oT_Name: $baseN, $null or a literal)
    int priority = 1;        // 'priority' first number (oPriority.value)
    bool alphaBlend = false; // 'alpha_blend' (Aref: lmapE/vert pass; Tree: aref PS)
    uint32_t tessellation = 0; // 'tesselation' (CBlender_deffer_flat token)
    std::string detailName;  // terrain 'detail_name' (oT2_Name, may be "$null")
    std::string r2r, r2g, r2b, r2a; // terrain 'r2_r'..'r2_a'
    bool hasStrictSorting = false; // 'strict_sorting' (S_SET glass gate)
    bool strictSorting = false;
    bool hasBlending = false;      // 'blending' (S_SET glass gate)
    uint32_t blending = 0;
    bool hasZWrite = false;        // 'z_write' (S_SET glass gate)
    bool zWrite = false;
};

// One level chunk 2 shader table entry: "family/tex0,tex1,..." split once at
// the first slash, textures in original spelling and order.
struct ShaderEntry {
    std::string family;
    std::vector<std::string> textures;
};

// Splits one shader table string. Rejects a missing or leading slash and any
// empty texture element; out is untouched on failure.
inline bool splitShader(std::string_view raw, ShaderEntry& out, std::string& error) {
    const size_t slash = raw.find('/');
    if (slash == std::string_view::npos || slash == 0) {
        error = "bad_shader_name";
        return false;
    }
    ShaderEntry entry;
    entry.family = std::string(raw.substr(0, slash));
    size_t pos = slash + 1;
    for (;;) {
        const size_t comma = raw.find(',', pos);
        const size_t end = comma == std::string_view::npos ? raw.size() : comma;
        if (end == pos) {
            error = "bad_texture_name";
            return false;
        }
        entry.textures.emplace_back(raw.substr(pos, end - pos));
        if (comma == std::string_view::npos)
            break;
        pos = comma + 1;
    }
    out = std::move(entry);
    return true;
}

// Plain-value access to the engine's CTextureDescrMngr (VFS loaded). Keys are
// passed exactly as the real recorder passes them: the lower-case list name of
// the base texture, the recorder base string, or a detail texture name in the
// spelling the description returned. Methods are non-const because the engine
// object's are.
class DescriptionSource {
public:
    virtual ~DescriptionSource() = default;
    virtual std::string bumpName(const std::string& key) = 0;   // GetBumpName, empty = none
    virtual float material(const std::string& key) = 0;         // GetMaterial
    virtual float scale(const std::string& key) = 0;            // GetScale
    virtual bool detailTexture(const std::string& key, std::string& out) = 0; // GetDetailTexture
    virtual void usage(const std::string& key, bool& diffuse, bool& bump) = 0; // GetTextureUsage
    virtual bool steepParallax(const std::string& key) = 0;     // UseSteepParallax
};

// Access to the shipped shaders.ltx sections by lower-case family name. false
// with a reason when the section or a key the blender class requires is missing.
class ScriptSource {
public:
    virtual ~ScriptSource() = default;
    virtual bool script(const std::string& familyLower, BlenderScript& out, std::string& reason) = 0;
};

// Raw access to the sections of the shipped shaders.ltx; the engine side wraps
// CInifile (section_exist / line_exist / r_string), the tests wrap a parsed
// text. Section and key names are looked up exactly as given (the engine's
// CInifile folds section names to lower case, so callers pass lower case).
class IniSource {
public:
    virtual ~IniSource() = default;
    virtual bool hasSection(const std::string& section) = 0;
    virtual bool hasKey(const std::string& section, const char* key) = 0;
    virtual std::string value(const std::string& section, const char* key) = 0;
};

// ScriptSource over an IniSource: reads exactly the keys the real blender
// LoadIni implementations read for the class (CBlender_deffer_flat tesselation,
// CBlender_deffer_aref alpha_blend, CBlender_Tree alpha_blend/object_lod,
// CBlender_BmmD detail_name/r2_r/r2_g/r2_b/r2_a). A key the real LoadIni
// requires but the section lacks is a failure with a reason, never a default.
// Classes outside the four deferred ones read the class key only (they are
// named extras or Unsupported).
class LtxScripts final : public ScriptSource {
public:
    explicit LtxScripts(IniSource& ini) : ini_(ini) {}

    bool script(const std::string& familyLower, BlenderScript& out, std::string& reason) override {
        if (!ini_.hasSection(familyLower)) {
            reason = "shader_section_missing";
            return false;
        }
        BlenderScript s;
        if (!need(familyLower, "class", reason))
            return false;
        s.className = ini_.value(familyLower, "class");
        const BlenderClass cls = blenderClassFromName(s.className);
        if (cls != BlenderClass::Other) {
            if (!need(familyLower, "base_name", reason) || !need(familyLower, "priority", reason))
                return false;
            s.baseName = ini_.value(familyLower, "base_name");
            if (!firstInt(ini_.value(familyLower, "priority"), s.priority)) {
                reason = "script_bad_value key=priority";
                return false;
            }
        }
        switch (cls) {
        case BlenderClass::Flat:
            if (!need(familyLower, "tesselation", reason))
                return false;
            if (!parseU32(ini_.value(familyLower, "tesselation"), s.tessellation)) {
                reason = "script_bad_value key=tesselation";
                return false;
            }
            break;
        case BlenderClass::Aref:
            if (!need(familyLower, "alpha_blend", reason))
                return false;
            s.alphaBlend = parseBool(ini_.value(familyLower, "alpha_blend"));
            break;
        case BlenderClass::Tree:
            if (!need(familyLower, "alpha_blend", reason) || !need(familyLower, "object_lod", reason))
                return false;
            s.alphaBlend = parseBool(ini_.value(familyLower, "alpha_blend"));
            break;
        case BlenderClass::BmmD:
            for (const char* key : {"detail_name", "r2_r", "r2_g", "r2_b", "r2_a"})
                if (!need(familyLower, key, reason))
                    return false;
            s.detailName = ini_.value(familyLower, "detail_name");
            s.r2r = ini_.value(familyLower, "r2_r");
            s.r2g = ini_.value(familyLower, "r2_g");
            s.r2b = ini_.value(familyLower, "r2_b");
            s.r2a = ini_.value(familyLower, "r2_a");
            break;
        default:
            // Extra and Unsupported classes: alpha_blend (the transparent
            // extras) and S_SET sorting/blending/z_write (glass) are read when
            // present, nothing else.
            if (ini_.hasKey(familyLower, "alpha_blend"))
                s.alphaBlend = parseBool(ini_.value(familyLower, "alpha_blend"));
            if (ini_.hasKey(familyLower, "strict_sorting")) {
                s.hasStrictSorting = true;
                s.strictSorting = parseBool(ini_.value(familyLower, "strict_sorting"));
            }
            if (ini_.hasKey(familyLower, "blending")) {
                uint32_t b = 0;
                if (parseU32(ini_.value(familyLower, "blending"), b)) {
                    s.hasBlending = true;
                    s.blending = b;
                }
            }
            if (ini_.hasKey(familyLower, "z_write")) {
                s.hasZWrite = true;
                s.zWrite = parseBool(ini_.value(familyLower, "z_write"));
            }
            break;
        }
        out = std::move(s);
        return true;
    }

    // CInifile::IsBOOL: on / yes / true / 1 (case-insensitive), everything else false.
    static bool parseBool(std::string_view text) {
        const std::string t = detail::lowerAscii(text.substr(0, 7));
        return t == "on" || t == "yes" || t == "true" || t == "1";
    }

private:
    bool need(const std::string& section, const char* key, std::string& reason) {
        if (ini_.hasKey(section, key))
            return true;
        reason = std::string("script_key_missing key=") + key;
        return false;
    }
    static bool parseU32(std::string_view text, uint32_t& out) {
        if (text.empty() || text.size() > 9)
            return false;
        uint32_t v = 0;
        for (const char c : text) {
            if (c < '0' || c > '9')
                return false;
            v = v * 10u + static_cast<uint32_t>(c - '0');
        }
        out = v;
        return true;
    }
    // "1, 0, 3" -> 1 (CInifile::r_ivector3 x; the min/max words are unused).
    static bool firstInt(std::string_view text, int& out) {
        size_t i = 0;
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
            ++i;
        bool negative = false;
        if (i < text.size() && (text[i] == '-' || text[i] == '+')) {
            negative = text[i] == '-';
            ++i;
        }
        if (i >= text.size() || text[i] < '0' || text[i] > '9')
            return false;
        int v = 0;
        for (; i < text.size() && text[i] >= '0' && text[i] <= '9'; ++i) {
            if (v > 100000)
                return false;
            v = v * 10 + (text[i] - '0');
        }
        out = negative ? -v : v;
        return true;
    }

    IniSource& ini_;
};

// Global rule flags mirroring the R2 console state at generation init.
struct RuleFlags {
    bool detailBumpEnabled = true; // ps_r2_ls_flags R2FLAG_DETAIL_BUMP
    bool terrainParallax = false;  // ps_r2_ls_flags_ext R2FLAGEXT_TERRAIN_PARALLAX
    bool tessellation = false;     // RImplementation.o.dx11_enable_tessellation
};

// Values the R4 bind reads from the console every call (level_gloss_loader::bind).
struct LiveParams {
    float floraDry = 0.f;            // ps_ssfx_florafixes_1.z (Foliage dry gloss)
    float floraWet = 0.f;            // ps_ssfx_florafixes_1.w (Foliage wet gloss)
    float parallaxHeight = 0.f;      // ps_r2_df_parallax_h (Classic parallax)
    float pom[4]{0.f, 0.f, 0.f, 0.f}; // ps_ssfx_pom xyzw (Steep parallax)
    bool steepParallaxActive = false; // ps_r2_ls_flags R2FLAG_STEEP_PARALLAX
    bool pomRefine = false;          // ps_ssfx_pom_refine != 0
};

// ---- reflected pixel stage layout ---------------------------------------------

// The texture resource a pixel register holds (the HLSL names of the PS).
enum class Role : uint8_t {
    Base, Bump, BumpX, Detail, DetailBump, DetailBumpX, Hemi, Mask,
    DetailR, DetailG, DetailB, DetailA, NormalR, NormalG, NormalB, NormalA,
    PuddlesNormal, PuddlesPerlin, PuddlesMask, RainSplash
};

struct LayoutStage {
    uint8_t stage = 0xff; // pixel register t#; 0xff ends the list
    Role role = Role::Base;
};
struct Layout {
    const char* ps;
    LayoutStage stages[14];
};

// Registers t# of the textures each classified deferred PS reflects (see the
// provenance in the header comment). Names the compiler dropped (for example
// s_bumpX in the LQ PS or s_lmap in the terrain PS) are absent, which is why
// a real SPass::T has gaps and why r_dx10Texture call order cannot be used.
inline constexpr Layout kLayouts[] = {
    {"deffer_base_flat", {{0, Role::Base}}},
    {"deffer_base_flat_d", {{0, Role::Base}, {1, Role::Detail}}},
    {"deffer_base_lmh_flat", {{0, Role::Base}, {1, Role::Hemi}}},
    {"deffer_base_lmh_flat_d", {{0, Role::Base}, {1, Role::Detail}, {2, Role::Hemi}}},
    {"deffer_base_aref_flat", {{0, Role::Base}}},
    {"deffer_base_aref_bump-hq", {{0, Role::Base}, {1, Role::Bump}}},
    {"deffer_base_bump", {{0, Role::Base}, {1, Role::Bump}}},
    {"deffer_base_bump-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}}},
    {"deffer_base_aref_bump", {{0, Role::Base}, {1, Role::Bump}}},
    {"deffer_base_lmh_bump", {{0, Role::Base}, {1, Role::Bump}, {2, Role::Hemi}}},
    {"deffer_base_lmh_bump-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}, {3, Role::Hemi}}},
    {"deffer_base_steep-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}}},
    {"deffer_base_lmh_steep-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}, {3, Role::Hemi}}},
    {"deffer_base_bump_d-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}, {3, Role::Detail}}},
    {"deffer_base_lmh_bump_d-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}, {3, Role::Detail}, {4, Role::Hemi}}},
    {"deffer_base_steep_d-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}, {3, Role::Detail}}},
    {"deffer_base_bump_db-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}, {3, Role::Detail}, {4, Role::DetailBump}, {5, Role::DetailBumpX}}},
    {"deffer_base_aref_bump_db-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}, {3, Role::Detail}, {4, Role::DetailBump}, {5, Role::DetailBumpX}}},
    {"deffer_base_lmh_bump_db-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}, {3, Role::Detail}, {4, Role::DetailBump}, {5, Role::DetailBumpX}, {6, Role::Hemi}}},
    {"deffer_base_steep_db-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}, {3, Role::Detail}, {4, Role::DetailBump}, {5, Role::DetailBumpX}}},
    {"deffer_base_lmh_steep_db-hq", {{0, Role::Base}, {1, Role::Bump}, {2, Role::BumpX}, {3, Role::Detail}, {4, Role::DetailBump}, {5, Role::DetailBumpX}, {6, Role::Hemi}}},
    {"deffer_impl_flat_d", {{0, Role::Base}, {1, Role::Mask}, {2, Role::DetailR}, {3, Role::DetailG}, {4, Role::DetailB}, {5, Role::DetailA}, {6, Role::NormalR}, {7, Role::NormalG}, {8, Role::NormalB}, {9, Role::NormalA}, {10, Role::PuddlesNormal}, {11, Role::PuddlesPerlin}, {12, Role::PuddlesMask}, {13, Role::RainSplash}}},
    {"deffer_impl_flat", {{0, Role::Base}}},
};

inline const Layout* findLayout(std::string_view ps) {
    for (const Layout& layout : kLayouts)
        if (ps == layout.ps)
            return &layout;
    return nullptr;
}

inline size_t layoutCount(const Layout& layout) {
    size_t n = 0;
    while (n < 14 && layout.stages[n].stage != 0xff)
        ++n;
    return n;
}

// The pixel stage indices of SPass::T are CTexture::rstPixel (0) + register;
// vertex/geometry/hull/domain/compute stages are offset by rstVertex (257) and
// above. Anything below this limit is a pixel stage.
inline constexpr uint32_t kPixelStageLimit = 128u;

// ---- one resolved variant ----------------------------------------------------

// One reflected pixel stage of a variant: the register, the resource role and
// the normalized catalog name of the texture the real pass binds there.
struct Stage {
    uint32_t stage = 0;
    Role role = Role::Base;
    std::string name;
};

// Why a stage index is consumed by the gloss/binding contract.
enum class Use : uint8_t { Gloss, FoliageNormal, DetailImage, DetailCorrection, Height };
struct Consumed {
    Use use = Use::Gloss;
    uint32_t stage = 0;
    Role role = Role::Base;
};

// The resolved one-quality deferred variant of one shader table entry.
// classified=false marks an unrecognized PS name (the caller must reject);
// stages holds ONLY the reflected pixel stages, ascending, one per register.
struct Variant {
    Quality quality = Quality::LQ;
    std::string psName;
    std::vector<Stage> stages;
    float material = 0.f;  // level_view::selectStaticMaterial word
    float baseScale = 1.f; // real stage-0 m_detail_scale
    level_gloss::Mode mode{};
    level_gloss::Parallax parallax = level_gloss::Parallax::None;
    bool flatDetail = false;
    bool classified = false;
    level_gloss::Binding tmpl{}; // ids and static fields; live fields filled per bind
    bool templateReady = false;
};

inline const Stage* stageAt(const Variant& v, uint32_t stage) {
    for (const Stage& s : v.stages)
        if (s.stage == stage)
            return &s;
    return nullptr;
}

// The stage indices the binding for this variant consumes, with the resource
// role each must hold. Gloss slots follow level_gloss::stages in slot order;
// the foliage normal, detail pair and parallax height follow the loader's
// bind rules. Returns the count (at most 8); out holds nothing past it.
inline size_t consumedStages(const Variant& v, Consumed (&out)[8]) {
    size_t n = 0;
    uint32_t req[4]{level_gloss::unused, level_gloss::unused, level_gloss::unused, level_gloss::unused};
    if (!v.classified || !level_gloss::stages(v.mode, req))
        return 0;
    for (const uint32_t stage : req) {
        if (stage == level_gloss::unused)
            continue;
        Role role = Role::Bump;
        if (v.mode == level_gloss::Mode::Detail && stage == 3)
            role = Role::Detail;
        else if (v.mode == level_gloss::Mode::DetailBump && stage == 4)
            role = Role::DetailBump;
        else if (v.mode == level_gloss::Mode::Terrain)
            role = static_cast<Role>(static_cast<uint8_t>(Role::NormalR) + (stage - 6u));
        out[n++] = Consumed{Use::Gloss, stage, role};
    }
    if (v.mode == level_gloss::Mode::Foliage)
        out[n++] = Consumed{Use::FoliageNormal, 1, Role::Bump};
    if (v.mode == level_gloss::Mode::DetailBump) {
        out[n++] = Consumed{Use::DetailImage, 3, Role::Detail};
        out[n++] = Consumed{Use::DetailCorrection, 5, Role::DetailBumpX};
    } else if (v.flatDetail) {
        out[n++] = Consumed{Use::DetailImage, 1, Role::Detail};
    }
    if (v.parallax != level_gloss::Parallax::None)
        out[n++] = Consumed{Use::Height, 2, Role::BumpX};
    return n;
}

namespace detail {

// The recorder's ParseName + base selection: "$null" and unknown names give -1,
// "$base0".."$base7" index the list. false when the index is out of range (the
// engine raises FATAL there).
inline bool recorderBase(std::string_view baseName, const std::vector<std::string>& list,
                         std::string& baseOut) {
    int id = -1;
    if (baseName.size() == 6 && baseName.substr(0, 5) == "$base" && baseName[5] >= '0' && baseName[5] <= '7')
        id = baseName[5] - '0';
    baseOut = std::string(baseName);
    if (id >= 0) {
        if (static_cast<size_t>(id) >= list.size())
            return false;
        baseOut = list[static_cast<size_t>(id)];
    }
    return true;
}

} // namespace detail

// Reconstructs one HQ/LQ deferred variant with the real recorder and uber_deffer
// logic (see the header comment). Returns false with an error tag when the
// inputs are malformed or the variant cannot be built (out untouched). Returns
// true with classified=false when the PS name is not one of the 23 supported
// gloss names; the caller must reject that entry, never treat it as flat.
inline bool resolveVariant(const ShaderEntry& entry, const BlenderScript& script,
                           DescriptionSource& desc, Quality quality, const RuleFlags& flags,
                           Variant& out, std::string& error) {
    error.clear();
    if (entry.textures.empty()) {
        error = "static_material_no_textures";
        return false;
    }
    const BlenderClass cls = blenderClassFromName(script.className);
    if (cls == BlenderClass::Other) {
        error = "static_material_class_unsupported";
        return false;
    }

    // L_textures: lower-cased, extension-stripped list.
    std::vector<std::string> list;
    list.reserve(entry.textures.size());
    for (const std::string& raw : entry.textures) {
        std::string name = listName(raw);
        if (name.empty()) {
            error = "static_material_bad_texture_name";
            return false;
        }
        list.push_back(std::move(name));
    }

    // Per class: the aref PS suffix and the element priority the blender sets.
    bool aref = false;
    int priority = script.priority;
    switch (cls) {
    case BlenderClass::Flat:
    case BlenderClass::BmmD:
        break;
    case BlenderClass::Aref:
        if (script.alphaBlend) { // lmapE / vert alpha-blend pass, not deferred
            error = "static_material_blended_family";
            return false;
        }
        aref = true;
        priority = 1; // C.SetParams(1, false)
        break;
    case BlenderClass::Tree:
        aref = script.alphaBlend;
        break;
    default:
        error = "static_material_class_unsupported";
        return false;
    }
    if (priority < 0 || priority / 2 != 0) {
        error = "static_material_priority";
        return false;
    }

    const bool hq = quality == Quality::HQ;
    const bool canUseSteep = cls == BlenderClass::Flat || cls == BlenderClass::Aref;

    // CResourceManager::_cpp_Create seeds bDetail from the first list entry;
    // _cpp_Compile then re-resolves the base and the detail texture.
    std::string scratch;
    bool bDetail = desc.detailTexture(list[0], scratch);
    std::string base;
    bool haveBase = false;
    std::string detailTexture;
    bool haveDetailTexture = false;
    if (bDetail) {
        if (!detail::recorderBase(script.baseName, list, base)) {
            error = "static_material_base_index";
            return false;
        }
        haveBase = true;
        if (desc.detailTexture(base, detailTexture))
            haveDetailTexture = true;
        else
            bDetail = false;
    } else if (canUseSteep) {
        if (!detail::recorderBase(script.baseName, list, base)) {
            error = "static_material_base_index";
            return false;
        }
        haveBase = true;
    }
    bool detailDiffuse = false;
    bool detailBump = false;
    if (bDetail) {
        desc.usage(base, detailDiffuse, detailBump);
        if (!flags.detailBumpEnabled) { // R2FLAG_DETAIL_BUMP off folds bump into diffuse
            detailDiffuse = detailDiffuse || detailBump;
            detailBump = false;
        }
    }
    const bool steep = haveBase && canUseSteep && desc.steepParallax(base);

    // uber_deffer: the s_base texture is list[0]; its description fields are
    // what CTexture::Preload reads and apply_lmaterial / the stage-0 scale use.
    const std::string bumpName = desc.bumpName(list[0]);
    const bool bump = !bumpName.empty();
    const float textureMaterial = desc.material(list[0]);
    const float baseScale = desc.scale(list[0]);

    const bool lmap = list.size() >= 3 && list[2].compare(0, 4, "lmap") == 0;

    std::string dt;
    if (cls == BlenderClass::BmmD && !script.detailName.empty())
        dt = script.detailName;
    else if (haveDetailTexture)
        dt = detailTexture;

    std::string texDetailBump;
    bool hasDetailBump = false;
    if (detailBump) {
        texDetailBump = desc.bumpName(dt);
        hasDetailBump = !texDetailBump.empty();
    }

    // The tessellated pass names carry D3D-only parameters; fail closed.
    if (cls == BlenderClass::Flat && hq && bump && flags.tessellation && script.tessellation != 0) {
        error = "static_material_tessellation_unsupported";
        return false;
    }

    const char* pspec = "base";
    if (cls == BlenderClass::BmmD)
        pspec = (hq && flags.terrainParallax) ? "terrain_high" : "impl";
    std::string ps = std::string("deffer_") + pspec + (lmap ? "_lmh" : "");
    if (aref)
        ps += "_aref";
    if (!bump) {
        ps += "_flat";
        if (hq && (detailDiffuse || detailBump))
            ps += "_d";
    } else {
        ps += (hq && steep) ? "_steep" : "_bump";
        if (hq && (detailDiffuse || detailBump))
            ps += hasDetailBump ? "_db" : "_d";
        if (hq)
            ps += "-hq";
    }

    Variant v{};
    v.quality = quality;
    v.psName = ps;
    v.baseScale = baseScale;
    v.classified = vk_m1::classifyGloss(ps, v.mode);
    if (!v.classified) {
        out = std::move(v);
        return true;
    }
    v.parallax = level_gloss::parallaxFor(ps);
    v.flatDetail = level_gloss::flatDetail(ps);
    if (!level_view::selectStaticMaterial(ps, textureMaterial, v.material, error))
        return false;

    const Layout* layout = findLayout(ps);
    if (!layout) {
        error = "static_material_layout_missing";
        return false;
    }
    for (size_t i = 0; i < layoutCount(*layout); ++i) {
        const LayoutStage& ls = layout->stages[i];
        std::string raw;
        switch (ls.role) {
        case Role::Base: raw = list[0]; break;
        case Role::Bump: raw = bumpName; break;
        case Role::BumpX: raw = bump ? bumpName + "#" : std::string(); break;
        case Role::Detail: raw = dt; break;
        case Role::DetailBump: raw = texDetailBump; break;
        case Role::DetailBumpX: raw = hasDetailBump ? texDetailBump + "#" : std::string(); break;
        case Role::Hemi: raw = list.size() >= 3 ? list[2] : std::string(); break;
        case Role::Mask: raw = list[0] + "_mask"; break;
        case Role::DetailR: raw = script.r2r; break;
        case Role::DetailG: raw = script.r2g; break;
        case Role::DetailB: raw = script.r2b; break;
        case Role::DetailA: raw = script.r2a; break;
        case Role::NormalR: raw = script.r2r.empty() ? std::string() : script.r2r + "_bump"; break;
        case Role::NormalG: raw = script.r2g.empty() ? std::string() : script.r2g + "_bump"; break;
        case Role::NormalB: raw = script.r2b.empty() ? std::string() : script.r2b + "_bump"; break;
        case Role::NormalA: raw = script.r2a.empty() ? std::string() : script.r2a + "_bump"; break;
        case Role::PuddlesNormal: raw = "fx\\water_normal"; break;
        case Role::PuddlesPerlin: raw = "fx\\puddles_perlin"; break;
        case Role::PuddlesMask: raw = list[0] + "_puddles_mask"; break;
        case Role::RainSplash: raw = "fx\\water_sbumpvolume"; break;
        }
        const std::string name = stageName(raw);
        if (!validCatalogName(name)) {
            error = "static_material_stage_name stage=" + std::to_string(ls.stage);
            return false;
        }
        v.stages.push_back(Stage{ls.stage, ls.role, name});
    }

    // Every consumed stage must be reflected with the expected resource.
    Consumed consumed[8];
    const size_t count = consumedStages(v, consumed);
    for (size_t i = 0; i < count; ++i) {
        const Stage* s = stageAt(v, consumed[i].stage);
        if (!s || s->role != consumed[i].role) {
            error = "static_material_layout_mismatch stage=" + std::to_string(consumed[i].stage);
            return false;
        }
    }
    const bool scaled = v.mode == level_gloss::Mode::Detail || v.mode == level_gloss::Mode::DetailBump ||
                        v.mode == level_gloss::Mode::Terrain || v.flatDetail;
    if (scaled && (!std::isfinite(baseScale) || baseScale <= 0.f)) {
        error = "static_material_bad_scale";
        return false;
    }
    out = std::move(v);
    return true;
}

// ---- binding assembly ------------------------------------------------------------

// Fills v.tmpl with the catalog ids of every consumed stage and the static
// fields (scale, flat detail scale, parallax class). Live fields (foliage
// weights, parallax height, pom words) stay at their neutral values here and
// are filled by makeBinding. false leaves v.tmpl unusable (templateReady=false).
inline bool buildTemplate(Variant& v, const std::unordered_map<std::string, uint32_t>& nameToId) {
    v.templateReady = false;
    if (!v.classified)
        return false;
    Consumed consumed[8];
    const size_t count = consumedStages(v, consumed); // 0 for plain Flat/TerrainFlat
    level_gloss::Binding b{};
    b.mode = v.mode;
    b.parallax = v.parallax;
    uint32_t req[4]{level_gloss::unused, level_gloss::unused, level_gloss::unused, level_gloss::unused};
    if (!level_gloss::stages(v.mode, req))
        return false;
    const auto idOf = [&](uint32_t stage, uint32_t& id) {
        const Stage* s = stageAt(v, stage);
        if (!s)
            return false;
        const auto found = nameToId.find(s->name);
        if (found == nameToId.end())
            return false;
        id = found->second;
        return true;
    };
    for (uint32_t slot = 0; slot < 4; ++slot) {
        if (req[slot] == level_gloss::unused)
            continue;
        if (!idOf(req[slot], b.images[slot]))
            return false;
    }
    if (v.mode == level_gloss::Mode::Detail || v.mode == level_gloss::Mode::DetailBump ||
        v.mode == level_gloss::Mode::Terrain)
        b.scale = v.baseScale;
    for (size_t i = 0; i < count; ++i) {
        uint32_t id = level_gloss::unused;
        switch (consumed[i].use) {
        case Use::Gloss:
            break;
        case Use::FoliageNormal:
            if (!idOf(consumed[i].stage, id))
                return false;
            b.foliageNormal = id;
            break;
        case Use::DetailImage:
            if (!idOf(consumed[i].stage, id))
                return false;
            b.detailImage = id;
            if (v.flatDetail)
                b.flatDetailScale = v.baseScale;
            break;
        case Use::DetailCorrection:
            if (!idOf(consumed[i].stage, id))
                return false;
            b.detailCorrection = id;
            break;
        case Use::Height:
            if (!idOf(consumed[i].stage, id))
                return false;
            b.heightImage = id;
            break;
        }
    }
    v.tmpl = b;
    v.templateReady = true;
    return true;
}

// Result codes of the runtime queries; Ok is the only success.
enum class Status : uint8_t {
    Ok, NotReady, BadShader, Reserved, Extra, Unsupported, BadInput, SteepUnavailable, BindingInvalid
};

inline const char* statusName(Status s) {
    switch (s) {
    case Status::Ok: return "ok";
    case Status::NotReady: return "not_ready";
    case Status::BadShader: return "bad_shader";
    case Status::Reserved: return "reserved";
    case Status::Extra: return "extra";
    case Status::Unsupported: return "unsupported";
    case Status::BadInput: return "bad_input";
    case Status::SteepUnavailable: return "steep_unavailable";
    case Status::BindingInvalid: return "binding_invalid";
    }
    return "unknown";
}

// The per-draw gloss binding of a prepared variant with the live console
// values applied; out is written only on Ok. Mirrors level_gloss_loader::bind:
// Foliage takes the real florafixes z/w, Classic the real parallax height,
// Steep the real pom words and only with R2FLAG_STEEP_PARALLAX active and no
// refine pass; every result passes validateParallax against imageCount.
inline Status makeBinding(const Variant& v, const LiveParams& live, size_t imageCount,
                          level_gloss::Binding& out) {
    if (!v.classified || !v.templateReady)
        return Status::Unsupported;
    level_gloss::Binding b = v.tmpl;
    if (b.mode == level_gloss::Mode::Foliage) {
        b.dry = live.floraDry;
        b.wet = live.floraWet;
    }
    if (b.parallax == level_gloss::Parallax::Classic) {
        b.parallaxHeight = live.parallaxHeight;
    } else if (b.parallax == level_gloss::Parallax::Steep) {
        if (!live.steepParallaxActive || live.pomRefine)
            return Status::SteepUnavailable;
        for (size_t i = 0; i < 4; ++i)
            b.pom[i] = live.pom[i];
    }
    if (!level_gloss::validateParallax(b, imageCount))
        return Status::BindingInvalid;
    out = b;
    return Status::Ok;
}

// ---- dispositions and the explicit extras ----------------------------------------

// What a level shader table slot is. Opaque entries have both qualities
// resolved; Extra entries are the explicitly named N6-only diagnostic
// families; Unsupported entries carry a reason and must be rejected by every
// caller that meets a draw using them (they never become flat).
enum class Disposition : uint8_t { Reserved, Opaque, Extra, Unsupported };

// The only N6-only diagnostic families (N7.md material selection): water, the
// two transparent families, wallmark blend and glass. Exact lower-case family
// names; no substring or prefix matching.
enum class Extra : uint32_t { None, Water, Transparent, Wallmark, Glass };

inline Extra classifyExtra(std::string_view familyLower) {
    if (familyLower == "effects\\water")
        return Extra::Water;
    if (familyLower == "def_shaders\\def_trans" || familyLower == "def_shaders\\def_trans_v")
        return Extra::Transparent;
    if (familyLower == "effects\\wallmarkblend")
        return Extra::Wallmark;
    if (familyLower == "glass")
        return Extra::Glass;
    return Extra::None;
}

// An extra family is accepted only when its shipped section really is what the
// name claims: water and wallmark are screen-set blenders, the transparent
// families are the alpha-blended aref blenders, and glass is S_SET with
// strict_sorting true, blending 1 and z_write false.
inline bool extraConsistent(Extra extra, const BlenderScript& script) {
    switch (extra) {
    case Extra::Water:
    case Extra::Wallmark: return script.className == "S_SET";
    case Extra::Transparent: return blenderClassFromName(script.className) == BlenderClass::Aref && script.alphaBlend;
    case Extra::Glass:
        return script.className == "S_SET" && script.hasStrictSorting && script.strictSorting &&
               script.hasBlending && script.blending == 1u && script.hasZWrite && !script.zWrite;
    default: return false;
    }
}

struct Resolved {
    Disposition disp = Disposition::Reserved;
    Extra extra = Extra::None;
    std::string reason; // Unsupported only
    ShaderEntry source;
    Variant hq;
    Variant lq;
};

// ---- the resolved generation -------------------------------------------------------

struct Resolver {
    std::vector<Resolved> entries;                       // indexed by shader id
    std::unordered_map<std::string, uint32_t> nameToId;  // normalized name -> image id
    size_t imageCount = 0;
    size_t baseImageCount = 0; // catalog size before this resolver appended
    uint32_t opaqueCount = 0, extraCount = 0, unsupportedCount = 0;
    bool ready = false;

    void clear() { *this = Resolver{}; }

    Disposition disposition(uint32_t shaderId) const {
        return shaderId < entries.size() ? entries[shaderId].disp : Disposition::Reserved;
    }

    // Maps a disposition to the failure status for a draw that cannot enter
    // the opaque deferred path; Ok for Opaque.
    Status admit(uint32_t shaderId) const {
        if (!ready)
            return Status::NotReady;
        if (shaderId >= entries.size())
            return Status::BadShader;
        switch (entries[shaderId].disp) {
        case Disposition::Opaque: return Status::Ok;
        case Disposition::Reserved: return Status::Reserved;
        case Disposition::Extra: return Status::Extra;
        default: return Status::Unsupported;
        }
    }

    // Per-draw quality selection by shader id with the real dist_sqr.
    Status select(uint32_t shaderId, float cdistSq, float radius, float parallaxRange, bool hud,
                  Quality& out) const {
        const Status s = admit(shaderId);
        if (s != Status::Ok)
            return s;
        Quality q{};
        if (!selectQualityChecked(cdistSq, radius, parallaxRange, hud, q))
            return Status::BadInput;
        out = q;
        return Status::Ok;
    }

    const Variant* variant(uint32_t shaderId, Quality quality) const {
        if (admit(shaderId) != Status::Ok)
            return nullptr;
        return quality == Quality::HQ ? &entries[shaderId].hq : &entries[shaderId].lq;
    }

    Status binding(uint32_t shaderId, Quality quality, const LiveParams& live,
                   level_gloss::Binding& out) const {
        const Status s = admit(shaderId);
        if (s != Status::Ok)
            return s;
        return makeBinding(quality == Quality::HQ ? entries[shaderId].hq : entries[shaderId].lq, live,
                           imageCount, out);
    }

    Status material(uint32_t shaderId, Quality quality, float& out) const {
        const Status s = admit(shaderId);
        if (s != Status::Ok)
            return s;
        out = quality == Quality::HQ ? entries[shaderId].hq.material : entries[shaderId].lq.material;
        return Status::Ok;
    }

    // Binds every opaque entry in both qualities with the given live values;
    // the first failure is reported with shader, quality and status.
    bool validate(const LiveParams& live, std::string& error) const {
        if (!ready) {
            error = "not_ready";
            return false;
        }
        for (uint32_t id = 0; id < entries.size(); ++id) {
            if (entries[id].disp != Disposition::Opaque)
                continue;
            for (const Quality q : {Quality::HQ, Quality::LQ}) {
                level_gloss::Binding b{};
                const Status s = binding(id, q, live, b);
                if (s != Status::Ok) {
                    error = std::string("invalid_binding shader=") + std::to_string(id) +
                            (q == Quality::HQ ? " hq " : " lq ") + statusName(s);
                    return false;
                }
            }
        }
        return true;
    }
};

// Catalog names the binding of a variant needs, grouped like the DX12 loader's
// scans so that appending in (scan, shader id, HQ then LQ, slot) order gives
// the same ids as level_gloss_loader::load on the matched R4 inventory:
// scan 0 gloss stages, scan 1 detail pair/flat detail, scan 2 parallax height,
// scan 3 foliage normal (not appended by the DX12 loader; it resolves it from
// names that arrived via other passes, the Vulkan side appends it instead).
inline void requiredNames(const Variant& v, int scan, std::vector<std::string>& out) {
    Consumed consumed[8];
    const size_t count = consumedStages(v, consumed);
    for (size_t i = 0; i < count; ++i) {
        const Use use = consumed[i].use;
        const bool take = (scan == 0 && use == Use::Gloss) ||
                          (scan == 1 && (use == Use::DetailImage || use == Use::DetailCorrection)) ||
                          (scan == 2 && use == Use::Height) || (scan == 3 && use == Use::FoliageNormal);
        if (!take)
            continue;
        if (const Stage* s = stageAt(v, consumed[i].stage))
            out.push_back(s->name);
    }
}

// Resolves a whole level shader table into a Resolver and appends exactly the
// texture names the bindings consume to the level texture catalog name list.
//   rawShaders  level chunk 2 strings by shader id ("family/tex,tex"; empty = reserved)
//   catalogNames in/out: level_texture::Catalog::names; existing ids never change,
//                new names are appended in deterministic first-use order, and the
//                list is restored to its entry size on any failure
//   commitGate   optional last veto over the final name list (failure rolls back)
// Hard failures (malformed table, duplicate catalog names, template/catalog
// inconsistency) return false with error and leave out cleared. Everything an
// individual entry cannot satisfy becomes Disposition::Unsupported with a
// reason; the build still succeeds so unsampled slots do not block a level.
inline bool build(Resolver& out, const std::vector<std::string>& rawShaders, ScriptSource& scripts,
                  DescriptionSource& desc, const RuleFlags& flags,
                  std::vector<std::string>& catalogNames, std::string& error,
                  const std::function<bool(const std::vector<std::string>&)>& commitGate = {}) {
    out.clear();
    error.clear();
    const size_t baseCount = catalogNames.size();
    const auto fail = [&](const std::string& tag) {
        catalogNames.resize(baseCount);
        out.clear();
        error = tag;
        return false;
    };
    if (rawShaders.empty())
        return fail("bad_shader_table");

    std::unordered_map<std::string, uint32_t> nameToId;
    nameToId.reserve(catalogNames.size() * 2 + 16);
    for (uint32_t id = 0; id < catalogNames.size(); ++id)
        if (!nameToId.emplace(catalogNames[id], id).second)
            return fail("catalog_duplicate_name " + catalogNames[id]);

    Resolver r;
    r.entries.assign(rawShaders.size(), Resolved{});
    for (uint32_t shaderId = 0; shaderId < rawShaders.size(); ++shaderId) {
        const std::string& raw = rawShaders[shaderId];
        Resolved& e = r.entries[shaderId];
        if (raw.empty())
            continue; // Reserved
        if (shaderId == 0)
            return fail("bad_shader_name shader=0");
        std::string splitError;
        if (!splitShader(raw, e.source, splitError))
            return fail(splitError + " shader=" + std::to_string(shaderId));
        const std::string familyLower = detail::lowerAscii(e.source.family);

        const auto unsupported = [&](const std::string& reason) {
            e.disp = Disposition::Unsupported;
            e.reason = reason;
            e.hq = Variant{};
            e.lq = Variant{};
        };

        BlenderScript script;
        std::string reason;
        if (!scripts.script(familyLower, script, reason)) {
            unsupported(reason);
            continue;
        }
        const Extra extra = classifyExtra(familyLower);
        if (extra != Extra::None) {
            if (extraConsistent(extra, script)) {
                e.disp = Disposition::Extra;
                e.extra = extra;
            } else {
                unsupported("extra_class_mismatch class=" + script.className);
            }
            continue;
        }
        if (blenderClassFromName(script.className) == BlenderClass::Other) {
            unsupported("class_unsupported class=" + script.className);
            continue;
        }
        Variant hq, lq;
        std::string err;
        if (!resolveVariant(e.source, script, desc, Quality::HQ, flags, hq, err)) {
            unsupported("hq " + err);
            continue;
        }
        if (!resolveVariant(e.source, script, desc, Quality::LQ, flags, lq, err)) {
            unsupported("lq " + err);
            continue;
        }
        if (!hq.classified || !lq.classified) {
            unsupported("unknown_ps_variant hq=" + hq.psName + " lq=" + lq.psName);
            continue;
        }
        e.disp = Disposition::Opaque;
        e.hq = std::move(hq);
        e.lq = std::move(lq);
    }

    // Append the consumed names in the DX12 loader's scan order.
    std::vector<std::string> required;
    for (int scan = 0; scan < 4; ++scan)
        for (const Resolved& e : r.entries)
            if (e.disp == Disposition::Opaque) {
                requiredNames(e.hq, scan, required);
                requiredNames(e.lq, scan, required);
            }
    for (const std::string& name : required) {
        if (!validCatalogName(name))
            return fail("required_name_invalid " + name);
        if (nameToId.find(name) != nameToId.end())
            continue;
        if (catalogNames.size() >= 0xfffffff0u)
            return fail("catalog_overflow");
        const uint32_t id = static_cast<uint32_t>(catalogNames.size());
        catalogNames.push_back(name);
        nameToId.emplace(name, id);
    }

    // Templates and the structural validation of both qualities.
    LiveParams structural;
    structural.pom[0] = 8.f;
    structural.pom[1] = 1.f;
    structural.steepParallaxActive = true;
    for (uint32_t shaderId = 0; shaderId < r.entries.size(); ++shaderId) {
        Resolved& e = r.entries[shaderId];
        if (e.disp == Disposition::Reserved) {
            continue;
        }
        if (e.disp == Disposition::Opaque) {
            ++r.opaqueCount;
            for (Variant* v : {&e.hq, &e.lq}) {
                level_gloss::Binding probe{};
                if (!buildTemplate(*v, nameToId) ||
                    makeBinding(*v, structural, catalogNames.size(), probe) != Status::Ok)
                    return fail("template_failed shader=" + std::to_string(shaderId));
            }
        } else if (e.disp == Disposition::Extra) {
            ++r.extraCount;
        } else {
            ++r.unsupportedCount;
        }
    }
    // Last veto before the generation becomes ready: the caller may check the
    // final name list (for example against files it is about to decode).
    if (commitGate && !commitGate(catalogNames))
        return fail("commit_gate_rejected");
    r.nameToId = std::move(nameToId);
    r.imageCount = catalogNames.size();
    r.baseImageCount = baseCount;
    r.ready = true;
    out = std::move(r);
    return true;
}

} // namespace level_static_material
