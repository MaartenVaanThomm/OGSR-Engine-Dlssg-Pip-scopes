#pragma once
// N7 M1 armed static per-draw stream helpers (portable core; engine glue lives
// in cordon_live.h). Selection happens only while
// vk_startup::options.staticInputs is armed; every unarmed route is untouched.
//
// Row grammars are copied faithfully from the DX12 original
// ogsr_engine/Layers/xrRenderPC_R4/level_live_bridge.h at fcef15e26
// (LEVELGBMAT / LEVELGBGLOSS / LEVELGBDETAIL / LEVELGBPOM; authors there:
// Grok 4.7 (Cursor), GLM 5.3 Flash (Z.ai), Muse Spark (Meta MSL, T3 Code)).
// Cordon inventory gate: 526 opaque + 19 extra + 3 unsupported + reserved,
// matched on real R4 variants for both qualities.
// Author of this helper: Mistral Vibe (mistral-large-4-0), engine worker
// N71StaticDraw, 14 December 2026.
// Repaired by Gemini 4 Hydrogen (Medium) (Google Antigravity), N71StaticDraw2,
// 14 December 2026: LEVELGBLEAF grammar, full bitwise sameGloss/digest,
// def_trans vs def_trans_v distinction.
// Extended by Gemini 4 Hydrogen (Medium) (Google Antigravity), N71StaticDraw3,
// 14 December 2026: ExtraFamily::Glass and extra_glass counter in LEVELSTATIC.

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#if __has_include("../../Include/level_catalog.h")
#include "../../Include/level_catalog.h"
#include "../../Include/level_gloss.h"
#include "../../Include/level_hemi.h"
#include "../../Include/level_live.h"
#include "../../Include/level_static_material.h"
#include "../../Include/level_view.h"
#else
#include "level_catalog.h"
#include "level_gloss.h"
#include "level_hemi.h"
#include "level_live.h"
#include "level_static_material.h"
#include "level_view.h"
#endif

namespace cordon_static
{

// Explicit known extras, reported separately and never mixed into the opaque
// stream (families from level_static_material::classifyExtra: the actual
// backslash selectors "effects\water", "def_shaders\def_trans",
// "def_shaders\def_trans_v", "effects\wallmarkblend", "glass").
enum class ExtraFamily : uint32_t
{
    None = 0,
    Water = 1,
    DefTrans = 2,
    DefTransV = 3,
    Wallmark = 4,
    Glass = 5
};

struct Extras
{
    uint32_t water = 0;     // effects\water
    uint32_t defTrans = 0;  // def_shaders\def_trans
    uint32_t defTransV = 0; // def_shaders\def_trans_v
    uint32_t wallmark = 0;  // effects\wallmarkblend
    uint32_t glass = 0;     // glass
    uint32_t total() const { return water + defTrans + defTransV + wallmark + glass; }
};

// Per-view quality / hemi accounting of the accepted opaque stream.
struct Stats
{
    uint32_t hq = 0, lq = 0;
    Extras extras;
    uint32_t instances = 0;                 // total accepted instances incl. merged tree instances
    uint32_t hemiVertex = 0, hemiLightmap = 0, hemiTerrain = 0, hemiTree = 0;
    level_catalog::Fnv1a64 digest;         // over exact material, all gloss and hemi words
};

inline void word(level_catalog::Fnv1a64& hash, uint32_t value) { hash.updateBytes(&value, sizeof(value)); }

inline uint32_t floatBits(float value)
{
    static_assert(sizeof(float) == sizeof(uint32_t), "float word requires 32-bit float");
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// The explicit extra family of a shader slot, distinguishing def_trans vs
// def_trans_v; ExtraFamily::None for non-extras or unknown families.
inline ExtraFamily extraFamilyOf(const level_static_material::Resolver& r, uint32_t shaderId)
{
    if (shaderId >= r.entries.size())
        return ExtraFamily::None;
    const auto& e = r.entries[shaderId];
    switch (e.extra)
    {
    case level_static_material::Extra::Water: return ExtraFamily::Water;
    case level_static_material::Extra::Wallmark: return ExtraFamily::Wallmark;
    case level_static_material::Extra::Glass: return ExtraFamily::Glass;
    case level_static_material::Extra::Transparent:
    {
        const std::string family = level_static_material::detail::lowerAscii(e.source.family);
        if (family == "def_shaders\\def_trans")
            return ExtraFamily::DefTrans;
        if (family == "def_shaders\\def_trans_v")
            return ExtraFamily::DefTransV;
        return ExtraFamily::None;
    }
    default: return ExtraFamily::None;
    }
}

inline const char* extraFamilyName(ExtraFamily family)
{
    switch (family)
    {
    case ExtraFamily::Water: return "water";
    case ExtraFamily::DefTrans: return "def_trans";
    case ExtraFamily::DefTransV: return "def_trans_v";
    case ExtraFamily::Wallmark: return "wallmark";
    case ExtraFamily::Glass: return "glass";
    default: return "unknown";
    }
}

// Bitwise equality across all fields of level_gloss::Binding, including
// foliage, flat detail, correction and parallax words.
inline bool sameGloss(const level_gloss::Binding& a, const level_gloss::Binding& b)
{
    return a.mode == b.mode &&
        a.images[0] == b.images[0] && a.images[1] == b.images[1] &&
        a.images[2] == b.images[2] && a.images[3] == b.images[3] &&
        floatBits(a.scale) == floatBits(b.scale) &&
        floatBits(a.dry) == floatBits(b.dry) &&
        floatBits(a.wet) == floatBits(b.wet) &&
        a.foliageNormal == b.foliageNormal &&
        a.detailImage == b.detailImage &&
        a.detailCorrection == b.detailCorrection &&
        floatBits(a.flatDetailScale) == floatBits(b.flatDetailScale) &&
        a.parallax == b.parallax &&
        a.heightImage == b.heightImage &&
        floatBits(a.parallaxHeight) == floatBits(b.parallaxHeight) &&
        floatBits(a.pom[0]) == floatBits(b.pom[0]) &&
        floatBits(a.pom[1]) == floatBits(b.pom[1]) &&
        floatBits(a.pom[2]) == floatBits(b.pom[2]) &&
        floatBits(a.pom[3]) == floatBits(b.pom[3]);
}

// One material, gloss and hemi word per accepted ordinal: fold the material
// word, all gloss words (base, foliage, detail, correction, parallax) and the
// hemi source/image words bitwise into the digest.
inline void digestDraw(Stats& st, float materialWord, const level_gloss::Binding& gloss, level_hemi::Source hemi, uint32_t hemiImage)
{
    word(st.digest, floatBits(materialWord));
    word(st.digest, static_cast<uint32_t>(gloss.mode));
    for (uint32_t image : gloss.images) word(st.digest, image);
    word(st.digest, floatBits(gloss.scale));
    word(st.digest, floatBits(gloss.dry));
    word(st.digest, floatBits(gloss.wet));
    word(st.digest, gloss.foliageNormal);
    word(st.digest, gloss.detailImage);
    word(st.digest, gloss.detailCorrection);
    word(st.digest, floatBits(gloss.flatDetailScale));
    word(st.digest, static_cast<uint32_t>(gloss.parallax));
    word(st.digest, gloss.heightImage);
    word(st.digest, floatBits(gloss.parallaxHeight));
    for (float p : gloss.pom) word(st.digest, floatBits(p));
    word(st.digest, static_cast<uint32_t>(hemi));
    word(st.digest, hemiImage);
}

inline void countHemi(Stats& st, level_hemi::Source source)
{
    switch (source)
    {
    case level_hemi::Source::Vertex: ++st.hemiVertex; break;
    case level_hemi::Source::Lightmap: ++st.hemiLightmap; break;
    case level_hemi::Source::Terrain: ++st.hemiTerrain; break;
    case level_hemi::Source::Tree: ++st.hemiTree; break;
    }
}

// Contiguous ordinal renumbering of the kept opaque stream, with the
// corresponding tree batch ordinals following their owning draw. Preserves the
// opaque encounter order exactly; merged tree members keep the batch ordinal.
inline void renumber(std::vector<level_view::Draw>& draws, std::vector<level_view::TreeBatch>& trees)
{
    for (uint32_t i = 0; i < draws.size(); ++i)
        draws[i].ordinal = i;
    for (auto& batch : trees)
        if (batch.ordinal < draws.size())
            batch.ordinal = draws[batch.ordinal].ordinal;
}

// Compact per-view row. Counts only, plus the digest over exact material, gloss
// and hemi words; no paths, no shader names.
inline std::string levelStaticLine(uint32_t dev, int play, const Stats& st, uint32_t skipped)
{
    char buf[512];
    std::snprintf(buf, sizeof(buf),
        "LEVELSTATIC dev=%u play=%d hq=%u lq=%u extra_water=%u extra_def_trans=%u extra_def_trans_v=%u extra_wallmark=%u extra_glass=%u "
        "instances=%u hemi_v=%u hemi_l=%u hemi_t=%u hemi_tree=%u skipped=%u digest=%016llx",
        dev, play, st.hq, st.lq, st.extras.water, st.extras.defTrans, st.extras.defTransV, st.extras.wallmark, st.extras.glass,
        st.instances, st.hemiVertex, st.hemiLightmap, st.hemiTerrain, st.hemiTree, skipped,
        static_cast<unsigned long long>(st.digest.state));
    return buf;
}

// ---- DX12 row grammars (fcef15e26:level_live_bridge.h), main view only --------

inline void appendHexWord(std::string& line, float value)
{
    static_assert(sizeof(float) == sizeof(uint32_t), "float word requires 32-bit float");
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    char hex[9];
    std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(bits));
    line.push_back(' ');
    line += hex;
}

// LEVELGBMAT <dev> <main> <firstOrdinal> <up to 16 space-separated hex8 words>.
constexpr size_t kStaticMaterialChunkWords = 16u;
inline void appendMaterialChunks(std::string& out, uint32_t dev, const std::vector<float>& words)
{
    for (size_t offset = 0; offset < words.size(); offset += kStaticMaterialChunkWords)
    {
        std::string line = "LEVELGBMAT ";
        level_live::appendU32(line, dev);
        line += " main ";
        level_live::appendU32(line, static_cast<uint32_t>(offset));
        const size_t end = offset + kStaticMaterialChunkWords < words.size() ? offset + kStaticMaterialChunkWords : words.size();
        for (size_t i = offset; i < end; ++i)
            appendHexWord(line, words[i]);
        out += line;
        out.push_back('\n');
    }
}

// LEVELGBGLOSS <dev> <main> <firstOrdinal> <records>: 8 hex8 words per draw
// record (mode, images[4], scale, dry, wet), 1..4 records per line.
constexpr size_t kStaticGlossChunkDraws = 4u;
inline void appendGlossChunks(std::string& out, uint32_t dev, const std::vector<level_gloss::Binding>& bindings)
{
    for (size_t offset = 0; offset < bindings.size(); offset += kStaticGlossChunkDraws)
    {
        std::string line = "LEVELGBGLOSS ";
        level_live::appendU32(line, dev);
        line += " main ";
        level_live::appendU32(line, static_cast<uint32_t>(offset));
        const size_t end = offset + kStaticGlossChunkDraws < bindings.size() ? offset + kStaticGlossChunkDraws : bindings.size();
        for (size_t i = offset; i < end; ++i)
        {
            const level_gloss::Binding& b = bindings[i];
            uint32_t words[8] = {static_cast<uint32_t>(b.mode), b.images[0], b.images[1], b.images[2], b.images[3], 0u, 0u, 0u};
            std::memcpy(&words[5], &b.scale, sizeof(words[5]));
            std::memcpy(&words[6], &b.dry, sizeof(words[6]));
            std::memcpy(&words[7], &b.wet, sizeof(words[7]));
            char hex[9];
            for (uint32_t w : words)
            {
                std::snprintf(hex, sizeof(hex), "%08x", static_cast<unsigned>(w));
                line.push_back(' ');
                line += hex;
            }
        }
        out += line;
        out.push_back('\n');
    }
}

// LEVELGBLEAF <dev> <main> <drawOrdinal> <foliageNormal>: the foliage
// surface-normal image id of one Foliage gloss draw, both numbers unsigned
// decimal. One row per Foliage draw only, ascending draw-ordinal order.
inline void appendLeafRows(std::string& out, uint32_t dev, const std::vector<level_gloss::Binding>& bindings)
{
    for (size_t i = 0; i < bindings.size(); ++i)
    {
        if (bindings[i].mode != level_gloss::Mode::Foliage)
            continue;
        std::string line = "LEVELGBLEAF ";
        level_live::appendU32(line, dev);
        line += " main ";
        level_live::appendU32(line, static_cast<uint32_t>(i));
        line.push_back(' ');
        level_live::appendU32(line, bindings[i].foliageNormal);
        out += line;
        out.push_back('\n');
    }
}

// LEVELGBDETAIL <dev> <main> <drawOrdinal> <detailImage> <detailCorrection> <flatDetailScaleBits>.
inline void appendDetailRows(std::string& out, uint32_t dev, const std::vector<level_gloss::Binding>& bindings)
{
    for (size_t i = 0; i < bindings.size(); ++i)
    {
        const level_gloss::Binding& b = bindings[i];
        if (b.detailImage == level_gloss::unused)
            continue;
        std::string line = "LEVELGBDETAIL ";
        level_live::appendU32(line, dev);
        line += " main ";
        level_live::appendU32(line, static_cast<uint32_t>(i));
        line.push_back(' ');
        level_live::appendU32(line, b.detailImage);
        line.push_back(' ');
        level_live::appendU32(line, b.detailCorrection);
        appendHexWord(line, b.flatDetailScale);
        out += line;
        out.push_back('\n');
    }
}

// LEVELGBPOM <dev> <main> <drawOrdinal> <mode> <heightImage> <5 hex8 float words>.
inline void appendPomRows(std::string& out, uint32_t dev, const std::vector<level_gloss::Binding>& bindings)
{
    for (size_t i = 0; i < bindings.size(); ++i)
    {
        const level_gloss::Binding& b = bindings[i];
        if (b.parallax == level_gloss::Parallax::None)
            continue;
        std::string line = "LEVELGBPOM ";
        level_live::appendU32(line, dev);
        line += " main ";
        level_live::appendU32(line, static_cast<uint32_t>(i));
        line.push_back(' ');
        level_live::appendU32(line, static_cast<uint32_t>(b.parallax));
        line.push_back(' ');
        level_live::appendU32(line, b.heightImage);
        appendHexWord(line, b.parallaxHeight);
        for (int k = 0; k < 4; ++k)
            appendHexWord(line, b.pom[k]);
        out += line;
        out.push_back('\n');
    }
}

// Append all sampled-only GB static rows in exact DX12 order:
// LEVELGBMAT -> LEVELGBGLOSS -> LEVELGBLEAF -> LEVELGBDETAIL -> LEVELGBPOM.
inline void appendSampledGbRows(std::string& out, uint32_t dev,
    const std::vector<float>& material, const std::vector<level_gloss::Binding>& gloss)
{
    appendMaterialChunks(out, dev, material);
    appendGlossChunks(out, dev, gloss);
    appendLeafRows(out, dev, gloss);
    appendDetailRows(out, dev, gloss);
    appendPomRows(out, dev, gloss);
}

} // namespace cordon_static
