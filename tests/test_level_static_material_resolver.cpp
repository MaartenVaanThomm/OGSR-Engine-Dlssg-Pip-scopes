#include "mini_test.h"

#include "../ogsr_engine/Include/level_static_material.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// CPU-only tests for the portable N7 M1 static material resolver core
// (level_static_material.h) by Claude Sonnet 5.5 (claude-sonnet-5-5), 14
// December 2026, extending the first version by Mistral Vibe
// (mistral-large-4-0). They cover the real Cordon shader families (stock
// shaders.ltx sections and level chunk 2 spellings), the recorder/uber naming
// of all 23 classified PS names with the sparse reflected stage layout, every
// gloss mode through the binding templates and live parameters (compared to a
// local re-implementation of the DX12 loader's bind rule over a sparse fake
// SPass), the explicit extras, Unsupported dispositions, the catalog append
// with rollback and bad-input controls. No D3D, device or game state.
// Extended by Gemini 4 Hydrogen (Medium) (Google Antigravity), N71StaticDraw3,
// 14 December 2026: glass Extra verification (valid/invalid/unknown).

namespace
{
using namespace level_static_material;
using level_gloss::Mode;
using level_gloss::Parallax;

const char* roleName(Role r)
{
    switch (r)
    {
    case Role::Base: return "Base";
    case Role::Bump: return "Bump";
    case Role::BumpX: return "BumpX";
    case Role::Detail: return "Detail";
    case Role::DetailBump: return "DetailBump";
    case Role::DetailBumpX: return "DetailBumpX";
    case Role::Hemi: return "Hemi";
    case Role::Mask: return "Mask";
    case Role::DetailR: return "DetailR";
    case Role::DetailG: return "DetailG";
    case Role::DetailB: return "DetailB";
    case Role::DetailA: return "DetailA";
    case Role::NormalR: return "NormalR";
    case Role::NormalG: return "NormalG";
    case Role::NormalB: return "NormalB";
    case Role::NormalA: return "NormalA";
    case Role::PuddlesNormal: return "PuddlesNormal";
    case Role::PuddlesPerlin: return "PuddlesPerlin";
    case Role::PuddlesMask: return "PuddlesMask";
    case Role::RainSplash: return "RainSplash";
    }
    return "?";
}

// "0:Base=name;1:Bump=name" of a variant's sparse stage list.
std::string fmt(const Variant& v)
{
    std::string s;
    for (const Stage& st : v.stages)
    {
        if (!s.empty())
            s += ";";
        s += std::to_string(st.stage) + ":" + roleName(st.role) + "=" + st.name;
    }
    return s;
}

// ---- fake description and script sources --------------------------------------

struct TexRec
{
    std::string bump;
    float material = 1.f;
    float scale = 1.f;
    std::string detail; // empty = no association
    bool diffuse = false, bumpUse = false;
    bool steep = false;
};

struct FakeDescription final : DescriptionSource
{
    std::map<std::string, TexRec> recs;
    std::vector<std::string> queried; // every key asked, in order

    const TexRec* find(const std::string& key)
    {
        queried.push_back(key);
        const auto it = recs.find(key);
        return it == recs.end() ? nullptr : &it->second;
    }
    std::string bumpName(const std::string& key) override { const TexRec* r = find(key); return r ? r->bump : std::string(); }
    float material(const std::string& key) override { const TexRec* r = find(key); return r ? r->material : 1.f; }
    float scale(const std::string& key) override { const TexRec* r = find(key); return r ? r->scale : 1.f; }
    bool detailTexture(const std::string& key, std::string& out) override
    {
        const TexRec* r = find(key);
        if (!r || r->detail.empty())
            return false;
        out = r->detail;
        return true;
    }
    void usage(const std::string& key, bool& d, bool& b) override
    {
        const TexRec* r = find(key);
        if (r)
        {
            d = r->diffuse;
            b = r->bumpUse;
        }
    }
    bool steepParallax(const std::string& key) override { const TexRec* r = find(key); return r && r->steep; }
};

struct FakeScripts final : ScriptSource
{
    std::map<std::string, BlenderScript> map;
    bool script(const std::string& family, BlenderScript& out, std::string& reason) override
    {
        const auto it = map.find(family);
        if (it == map.end())
        {
            reason = "shader_section_missing";
            return false;
        }
        out = it->second;
        return true;
    }
};

// Minimal shaders.ltx text parser (sections lower-cased like CInifile, keys as written).
struct FakeIni final : IniSource
{
    std::map<std::string, std::map<std::string, std::string>> sections;
    explicit FakeIni(const std::string& text)
    {
        std::string section;
        size_t pos = 0;
        while (pos <= text.size())
        {
            size_t end = text.find('\n', pos);
            if (end == std::string::npos)
                end = text.size();
            std::string line = text.substr(pos, end - pos);
            pos = end + 1;
            while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
                line.pop_back();
            size_t b = 0;
            while (b < line.size() && line[b] == ' ')
                ++b;
            line = line.substr(b);
            if (line.empty() || line[0] == ';')
                continue;
            if (line[0] == '[')
            {
                section = detail::lowerAscii(line.substr(1, line.find(']') - 1));
                sections[section];
                continue;
            }
            const size_t eq = line.find('=');
            if (eq == std::string::npos || section.empty())
                continue;
            std::string key = line.substr(0, eq), value = line.substr(eq + 1);
            while (!key.empty() && key.back() == ' ')
                key.pop_back();
            size_t v = 0;
            while (v < value.size() && value[v] == ' ')
                ++v;
            sections[section][key] = value.substr(v);
        }
    }
    bool hasSection(const std::string& s) override { return sections.count(s) != 0; }
    bool hasKey(const std::string& s, const char* k) override
    {
        const auto it = sections.find(s);
        return it != sections.end() && it->second.count(k) != 0;
    }
    std::string value(const std::string& s, const char* k) override { return sections.at(s).at(k); }
};

// The stock shaders.ltx sections of the 17 families of the Cordon level
// (level_dump of chunk 2 against the shipped file; computer/version/comments
// dropped, values unchanged).
const char* kCordonLtx = R"LTX(
[default]
class = LM
priority = 1, 0, 3
base_name = $base0
tesselation = 0
[def_shaders\def_vertex]
class = V
priority = 1, 0, 3
base_name = $base0
tesselation = 0
[def_shaders\def_aref_noblend]
class = V_AREF
priority = 1, 0, 3
base_name = $base0
alpha_ref = 33, 0, 255
alpha_blend = false
[def_shaders\def_trans_v]
class = V_AREF
priority = 2, 0, 3
base_name = $base0
alpha_ref = 0, 0, 255
alpha_blend = true
[def_shaders\def_trans]
class = LM_AREF
priority = 2, 0, 3
base_name = $base0
alpha_ref = 0, 0, 255
alpha_blend = true
[def_shaders\def_objects_lod]
class = D_TREE
priority = 1, 0, 3
base_name = $base0
alpha_blend = false
object_lod = true
[flora\leaf_wave]
class = D_TREE
priority = 1, 0, 3
base_name = $base0
alpha_blend = true
object_lod = false
[flora\trunk_wave]
class = D_TREE
priority = 1, 0, 3
base_name = $base0
alpha_blend = false
object_lod = false
[levels\l01_escape_asfalt]
class = BmmDold
priority = 1, 0, 3
base_name = $base0
detail_name = detail\detail_grnd_asphalt
r2_r = detail\detail_grnd_grass
r2_g = detail\detail_grnd_asphalt
r2_b = detail\detail_grnd_earth
r2_a = detail\detail_grnd_yantar
[levels\l01_escape_detritus]
class = BmmDold
priority = 1, 0, 3
base_name = $base0
detail_name = detail\detail_grnd_earth
r2_r = detail\detail_grnd_grass
r2_g = detail\detail_grnd_asphalt
r2_b = detail\detail_grnd_earth
r2_a = detail\detail_grnd_yantar
[levels\l01_escape_grass]
class = BmmDold
priority = 1, 0, 3
base_name = $base0
detail_name = detail\detail_grnd_grass
r2_r = detail\detail_grnd_grass
r2_g = detail\detail_grnd_asphalt
r2_b = detail\detail_grnd_earth
r2_a = detail\detail_grnd_yantar
[levels\l01_escape_sand]
class = BmmDold
priority = 1, 0, 3
base_name = $base0
detail_name = detail\detail_grnd_earth
r2_r = detail\detail_grnd_grass
r2_g = detail\detail_grnd_asphalt
r2_b = detail\detail_grnd_earth
r2_a = detail\detail_grnd_yantar
[effects\water]
class = S_SET
priority = 2, 0, 3
base_name = water\water_water
blending = 0
[effects\wallmarkblend]
class = S_SET
priority = 2, 0, 3
base_name = $base0
blending = 1
[effects\glow]
class = S_SET
priority = 1, 0, 3
base_name = $base0
blending = 5
[glass]
class = S_SET
priority = 2, 0, 3
base_name = $base0
blending = 1
[details\lod]
class = S_SET
priority = 1, 0, 3
base_name = $base0
blending = 1
)LTX";

// One real chunk 2 spelling per family (stock assets), original case/format.
struct FamilyRow { const char* family; const char* sample; uint32_t count; };
const FamilyRow kCordonFamilies[] = {
    {"default", "default/mtl\\mtl_luk_ch_01,lmap#8_1,lmap#8_2", 386},
    {"def_shaders\\def_vertex", "def_shaders\\def_vertex/prop\\prop_provod_01", 78},
    {"def_shaders\\def_aref_noblend", "def_shaders\\def_aref_noblend/mtl\\mtl_fence5", 13},
    {"def_shaders\\def_trans_v", "def_shaders\\def_trans_v/prop\\prop_bed1", 2},
    {"def_shaders\\def_trans", "def_shaders\\def_trans/glas\\glas_dirt,lmap#8_1,lmap#8_2", 3},
    {"def_shaders\\def_objects_lod", "def_shaders\\def_objects_lod/ston\\ston_rocks1", 28},
    {"flora\\leaf_wave", "flora\\leaf_wave/trees\\trees_vetkagreen3", 12},
    {"flora\\trunk_wave", "flora\\trunk_wave/trees\\trees_bark_a_01", 5},
    {"levels\\l01_escape_asfalt", "levels\\l01_escape_asfalt/terrain\\terrain_escape,terrain\\terrain_escape_lm", 1},
    {"levels\\l01_escape_detritus", "levels\\l01_escape_detritus/terrain\\terrain_escape,terrain\\terrain_escape_lm", 1},
    {"levels\\l01_escape_grass", "levels\\l01_escape_grass/terrain\\terrain_escape,terrain\\terrain_escape_lm", 1},
    {"levels\\l01_escape_sand", "levels\\l01_escape_sand/terrain\\terrain_escape,terrain\\terrain_escape_lm", 1},
    {"effects\\water", "effects\\water/water\\water_water", 1},
    {"effects\\wallmarkblend", "effects\\wallmarkblend/wm\\wm_graz2", 13},
    {"effects\\glow", "effects\\glow/glow\\glow_04", 1},
    {"glass", "glass/prop\\prop_lampa_none", 1},
    {"details\\lod", "details\\lod/level_lods", 1},
};

BlenderScript script(const char* cls, const char* base = "$base0")
{
    BlenderScript s;
    s.className = cls;
    s.baseName = base;
    return s;
}

BlenderScript terrainScript(const char* detail = "detail\\detail_grnd_grass")
{
    BlenderScript s = script("BmmDold");
    s.detailName = detail;
    s.r2r = "detail\\detail_grnd_grass";
    s.r2g = "detail\\detail_grnd_asphalt";
    s.r2b = "detail\\detail_grnd_earth";
    s.r2a = "detail\\detail_grnd_yantar";
    return s;
}

ShaderEntry entry(const char* family, std::vector<std::string> textures)
{
    ShaderEntry e;
    e.family = family;
    e.textures = std::move(textures);
    return e;
}

const char* const B = "wood\\planks";
const char* const BU = "wood\\planks_bump";
const char* const BX = "wood\\planks_bump#";
const char* const D = "detail\\dirt";
const char* const DB = "detail\\dirt_bump";
const char* const DBX = "detail\\dirt_bump#";
const char* const H = "lmap#1_2";

// A description of the base texture B.
FakeDescription descOf(bool bump, const char* detail = "", bool diffuse = false, bool bumpUse = false,
                       bool steep = false, bool detailHasBump = false)
{
    FakeDescription d;
    TexRec t;
    if (bump)
        t.bump = BU;
    t.material = 2.5f;
    t.scale = 4.f;
    t.detail = detail;
    t.diffuse = diffuse;
    t.bumpUse = bumpUse;
    t.steep = steep;
    d.recs[B] = t;
    if (detailHasBump)
    {
        TexRec dt;
        dt.bump = DB;
        d.recs[D] = dt;
    }
    return d;
}

bool resolve(const ShaderEntry& e, const BlenderScript& s, FakeDescription& d, Quality q, Variant& out,
             const RuleFlags& f = RuleFlags{})
{
    std::string error;
    const bool ok = resolveVariant(e, s, d, q, f, out, error);
    if (!ok)
        std::fprintf(stderr, "    resolve error: %s\n", error.c_str());
    return ok;
}

// The 23 PS names level_gloss::classify accepts (header comment list).
const char* const kClassified[] = {
    "deffer_base_flat", "deffer_base_flat_d", "deffer_base_lmh_flat", "deffer_base_lmh_flat_d",
    "deffer_base_aref_flat", "deffer_base_aref_bump-hq", "deffer_base_bump", "deffer_base_bump-hq",
    "deffer_base_aref_bump", "deffer_base_lmh_bump", "deffer_base_lmh_bump-hq", "deffer_base_steep-hq",
    "deffer_base_lmh_steep-hq", "deffer_base_bump_d-hq", "deffer_base_lmh_bump_d-hq",
    "deffer_base_steep_d-hq", "deffer_base_bump_db-hq", "deffer_base_aref_bump_db-hq",
    "deffer_base_lmh_bump_db-hq", "deffer_base_steep_db-hq", "deffer_base_lmh_steep_db-hq",
    "deffer_impl_flat_d", "deffer_impl_flat"};

// A local re-implementation of level_gloss_loader::bind (the DX12 oracle,
// level_gloss_loader_dx12_oracle.h) over a sparse fake SPass: stage -> name.
// Used to cross-check the resolver's templates with independent code.
struct FakePass
{
    std::string ps;
    std::map<uint32_t, std::string> T; // reflected pixel stages only
    float detailScale = 1.f;
};

bool oracleBind(const FakePass& pass, const LiveParams& live, const std::unordered_map<std::string, uint32_t>& ids,
                size_t imageCount, level_gloss::Binding& out)
{
    Mode mode{};
    if (!level_gloss::classify(pass.ps, mode))
        return false;
    uint32_t req[4]{level_gloss::unused, level_gloss::unused, level_gloss::unused, level_gloss::unused};
    if (!level_gloss::stages(mode, req))
        return false;
    const auto idAt = [&](uint32_t stage, uint32_t& id) {
        const auto s = pass.T.find(stage);
        if (s == pass.T.end())
            return false;
        const auto f = ids.find(s->second);
        if (f == ids.end())
            return false;
        id = f->second;
        return true;
    };
    level_gloss::Binding b{};
    b.mode = mode;
    for (uint32_t slot = 0; slot < 4; ++slot)
        if (req[slot] != level_gloss::unused && !idAt(req[slot], b.images[slot]))
            return false;
    if (mode == Mode::Detail || mode == Mode::DetailBump || mode == Mode::Terrain)
        b.scale = pass.detailScale;
    if (mode == Mode::Foliage)
    {
        b.dry = live.floraDry;
        b.wet = live.floraWet;
        if (!idAt(1, b.foliageNormal))
            return false;
    }
    if (mode == Mode::DetailBump)
    {
        if (!idAt(3, b.detailImage) || !idAt(5, b.detailCorrection))
            return false;
    }
    else if (level_gloss::flatDetail(pass.ps))
    {
        if (!idAt(1, b.detailImage))
            return false;
        b.flatDetailScale = pass.detailScale;
    }
    b.parallax = level_gloss::parallaxFor(pass.ps);
    if (b.parallax != Parallax::None)
    {
        if (!idAt(2, b.heightImage))
            return false;
        if (b.parallax == Parallax::Classic)
        {
            b.parallaxHeight = live.parallaxHeight;
        }
        else
        {
            if (!live.steepParallaxActive || live.pomRefine)
                return false;
            for (int i = 0; i < 4; ++i)
                b.pom[i] = live.pom[i];
        }
    }
    if (!level_gloss::validateParallax(b, imageCount))
        return false;
    out = b;
    return true;
}

bool sameBinding(const level_gloss::Binding& a, const level_gloss::Binding& b)
{
    return a.mode == b.mode && a.images[0] == b.images[0] && a.images[1] == b.images[1] &&
           a.images[2] == b.images[2] && a.images[3] == b.images[3] && a.scale == b.scale && a.dry == b.dry &&
           a.wet == b.wet && a.foliageNormal == b.foliageNormal && a.detailImage == b.detailImage &&
           a.detailCorrection == b.detailCorrection && a.flatDetailScale == b.flatDetailScale &&
           a.parallax == b.parallax && a.heightImage == b.heightImage && a.parallaxHeight == b.parallaxHeight &&
           a.pom[0] == b.pom[0] && a.pom[1] == b.pom[1] && a.pom[2] == b.pom[2] && a.pom[3] == b.pom[3];
}

LiveParams goodLive()
{
    LiveParams l;
    l.floraDry = 0.25f;
    l.floraWet = 0.75f;
    l.parallaxHeight = 0.04f;
    l.pom[0] = 12.f;
    l.pom[1] = 8.f;
    l.pom[2] = 0.5f;
    l.pom[3] = 0.25f;
    l.steepParallaxActive = true;
    l.pomRefine = false;
    return l;
}

// The golden table: one scenario per classified PS name.
struct Case
{
    const char* ps;
    const char* cls;
    bool lmap;
    bool bump, steep;
    const char* detail; // "" none, D otherwise
    bool diffuse, bumpUse, detailHasBump;
    bool treeBlend; // D_TREE alpha_blend
    Quality quality;
    Mode mode;
    const char* stages;
};

#define S0 "0:Base=wood\\planks"
#define S1B ";1:Bump=wood\\planks_bump"
#define S2X ";2:BumpX=wood\\planks_bump#"
const Case kCases[] = {
    {"deffer_base_flat", "V", false, false, false, "", false, false, false, false, Quality::HQ, Mode::Flat, S0},
    {"deffer_base_flat_d", "V", false, false, false, "detail\\dirt", true, false, false, false, Quality::HQ, Mode::Flat,
     S0 ";1:Detail=detail\\dirt"},
    {"deffer_base_lmh_flat", "LM", true, false, false, "", false, false, false, false, Quality::HQ, Mode::Flat,
     S0 ";1:Hemi=lmap#1_2"},
    {"deffer_base_lmh_flat_d", "LM", true, false, false, "detail\\dirt", true, false, false, false, Quality::HQ,
     Mode::Flat, S0 ";1:Detail=detail\\dirt;2:Hemi=lmap#1_2"},
    {"deffer_base_aref_flat", "V_AREF", false, false, false, "", false, false, false, false, Quality::HQ, Mode::Flat, S0},
    {"deffer_base_aref_bump-hq", "D_TREE", false, true, false, "", false, false, false, true, Quality::HQ, Mode::Foliage,
     S0 S1B},
    {"deffer_base_bump", "V", false, true, false, "", false, false, false, false, Quality::LQ, Mode::Bump, S0 S1B},
    {"deffer_base_bump-hq", "V", false, true, false, "", false, false, false, false, Quality::HQ, Mode::Bump,
     S0 S1B S2X},
    {"deffer_base_aref_bump", "V_AREF", false, true, false, "", false, false, false, false, Quality::LQ, Mode::Bump,
     S0 S1B},
    {"deffer_base_lmh_bump", "LM", true, true, false, "", false, false, false, false, Quality::LQ, Mode::Bump,
     S0 S1B ";2:Hemi=lmap#1_2"},
    {"deffer_base_lmh_bump-hq", "LM", true, true, false, "", false, false, false, false, Quality::HQ, Mode::Bump,
     S0 S1B S2X ";3:Hemi=lmap#1_2"},
    {"deffer_base_steep-hq", "V", false, true, true, "", false, false, false, false, Quality::HQ, Mode::Bump,
     S0 S1B S2X},
    {"deffer_base_lmh_steep-hq", "LM", true, true, true, "", false, false, false, false, Quality::HQ, Mode::Bump,
     S0 S1B S2X ";3:Hemi=lmap#1_2"},
    {"deffer_base_bump_d-hq", "V", false, true, false, "detail\\dirt", true, false, false, false, Quality::HQ,
     Mode::Detail, S0 S1B S2X ";3:Detail=detail\\dirt"},
    {"deffer_base_lmh_bump_d-hq", "LM", true, true, false, "detail\\dirt", true, false, false, false, Quality::HQ,
     Mode::Detail, S0 S1B S2X ";3:Detail=detail\\dirt;4:Hemi=lmap#1_2"},
    {"deffer_base_steep_d-hq", "V", false, true, true, "detail\\dirt", true, false, false, false, Quality::HQ,
     Mode::Detail, S0 S1B S2X ";3:Detail=detail\\dirt"},
    {"deffer_base_bump_db-hq", "V", false, true, false, "detail\\dirt", false, true, true, false, Quality::HQ,
     Mode::DetailBump,
     S0 S1B S2X ";3:Detail=detail\\dirt;4:DetailBump=detail\\dirt_bump;5:DetailBumpX=detail\\dirt_bump#"},
    {"deffer_base_aref_bump_db-hq", "V_AREF", false, true, false, "detail\\dirt", false, true, true, false,
     Quality::HQ, Mode::DetailBump,
     S0 S1B S2X ";3:Detail=detail\\dirt;4:DetailBump=detail\\dirt_bump;5:DetailBumpX=detail\\dirt_bump#"},
    {"deffer_base_lmh_bump_db-hq", "LM", true, true, false, "detail\\dirt", false, true, true, false, Quality::HQ,
     Mode::DetailBump,
     S0 S1B S2X ";3:Detail=detail\\dirt;4:DetailBump=detail\\dirt_bump;5:DetailBumpX=detail\\dirt_bump#;6:Hemi=lmap#1_2"},
    {"deffer_base_steep_db-hq", "V", false, true, true, "detail\\dirt", false, true, true, false, Quality::HQ,
     Mode::DetailBump,
     S0 S1B S2X ";3:Detail=detail\\dirt;4:DetailBump=detail\\dirt_bump;5:DetailBumpX=detail\\dirt_bump#"},
    {"deffer_base_lmh_steep_db-hq", "LM", true, true, true, "detail\\dirt", false, true, true, false, Quality::HQ,
     Mode::DetailBump,
     S0 S1B S2X ";3:Detail=detail\\dirt;4:DetailBump=detail\\dirt_bump;5:DetailBumpX=detail\\dirt_bump#;6:Hemi=lmap#1_2"},
};

// Builds the shader entry and script of one case.
void caseInputs(const Case& c, ShaderEntry& e, BlenderScript& s, FakeDescription& d)
{
    std::vector<std::string> tex{B};
    if (c.lmap)
        tex = {B, "lmap#1_1", H};
    e = entry("test_family", tex);
    s = script(c.cls);
    if (std::string(c.cls) == "D_TREE")
        s.alphaBlend = c.treeBlend;
    d = descOf(c.bump, c.detail, c.diffuse, c.bumpUse, c.steep, c.detailHasBump);
}

} // namespace

// ---- names and helpers ---------------------------------------------------------------

TEST(LevelStaticMaterialResolver, QualitySelectionMatchesR4Rule)
{
    // sqrt(cdist_sq) - R < range -> HQ, else LQ; HUD always HQ.
    CHECK(selectQuality(100.f, 5.f, 60.f, false) == Quality::HQ);   // 10-5=5 < 60
    CHECK(selectQuality(10000.f, 5.f, 60.f, false) == Quality::LQ); // 100-5=95 >= 60
    CHECK(selectQuality(10000.f, 5.f, 60.f, true) == Quality::HQ);  // HUD
    CHECK(selectQuality(4225.f, 5.f, 60.f, false) == Quality::LQ);  // 65-5=60 not < 60
    CHECK(selectQuality(4224.f, 5.f, 60.f, false) == Quality::HQ);  // just inside
}

TEST(LevelStaticMaterialResolver, CheckedQualityRejectsNonFiniteInput)
{
    Quality q = Quality::LQ;
    CHECK(selectQualityChecked(100.f, 5.f, 60.f, false, q) && q == Quality::HQ);
    q = Quality::LQ;
    const float nan = std::nanf("");
    const float inf = INFINITY;
    CHECK(!selectQualityChecked(nan, 5.f, 60.f, false, q));
    CHECK(!selectQualityChecked(-1.f, 5.f, 60.f, false, q));
    CHECK(!selectQualityChecked(100.f, nan, 60.f, false, q));
    CHECK(!selectQualityChecked(100.f, 5.f, nan, false, q));
    CHECK(!selectQualityChecked(inf, 5.f, 60.f, true, q)); // HUD does not excuse a bad distance
    CHECK(q == Quality::LQ);                               // untouched on every failure
}

TEST(LevelStaticMaterialResolver, NameHelpersMatchTheEngineRules)
{
    CHECK_EQ(fixTextureName("tex\\a.TGA"), std::string("tex\\a"));
    CHECK_EQ(fixTextureName("tex\\a.dds"), std::string("tex\\a"));
    CHECK_EQ(fixTextureName("tex\\a.jpg"), std::string("tex\\a.jpg")); // only the four extensions
    CHECK_EQ(fixTextureName("tex\\a"), std::string("tex\\a"));
    CHECK_EQ(listName("Wood\\PLANKS.DDS"), std::string("wood\\planks")); // _strlwr then fix_texture_name
    CHECK_EQ(normalizeName("Detail\\X.dds"), std::string("detail\\x"));
    CHECK_EQ(stageName("Detail\\X_Bump#.tga"), std::string("detail\\x_bump#"));
    CHECK(validCatalogName("detail\\x_bump#"));
    CHECK(validCatalogName("lmap#8_2"));
    CHECK(!validCatalogName(""));
    CHECK(!validCatalogName("#"));
    CHECK(!validCatalogName("#x"));
    CHECK(!validCatalogName("$null"));
    CHECK(!validCatalogName("null"));
    CHECK(!validCatalogName("a b"));
    CHECK(!validCatalogName("a,b"));
    CHECK(!validCatalogName("a\x01"));
}

TEST(LevelStaticMaterialResolver, ShaderTableSplitting)
{
    ShaderEntry e;
    std::string err;
    CHECK(splitShader("default/mtl\\a,lmap#8_1,lmap#8_2", e, err));
    CHECK_EQ(e.family, std::string("default"));
    CHECK_EQ(e.textures.size(), size_t(3));
    CHECK_EQ(e.textures[2], std::string("lmap#8_2"));
    ShaderEntry keep = entry("keep", {"x"});
    for (const char* bad : {"", "nofamily", "/tex", "fam/", "fam/,x", "fam/x,", "fam/x,,y"})
    {
        CHECK(!splitShader(bad, keep, err));
        CHECK_EQ(keep.family, std::string("keep")); // untouched on failure
        CHECK(!err.empty());
    }
}

TEST(LevelStaticMaterialResolver, BlenderClassMapping)
{
    CHECK(blenderClassFromName("LM") == BlenderClass::Flat);
    CHECK(blenderClassFromName("V") == BlenderClass::Flat);
    CHECK(blenderClassFromName("LM_AREF") == BlenderClass::Aref);
    CHECK(blenderClassFromName("V_AREF") == BlenderClass::Aref);
    CHECK(blenderClassFromName("BmmDold") == BlenderClass::BmmD);
    CHECK(blenderClassFromName("LmBmmD") == BlenderClass::BmmD);
    CHECK(blenderClassFromName("D_TREE") == BlenderClass::Tree);
    CHECK(blenderClassFromName("V_AREF  ") == BlenderClass::Aref); // CLSID padding
    for (const char* other : {"S_SET", "MODEL", "MODELEbB", "LmEbB", "PARTICLE", "E_SEL", "lm", "", "VV"})
        CHECK(blenderClassFromName(other) == BlenderClass::Other);
}

TEST(LevelStaticMaterialResolver, ExtrasAreExactlyTheFourNamedFamilies)
{
    CHECK(classifyExtra("effects\\water") == Extra::Water);
    CHECK(classifyExtra("def_shaders\\def_trans") == Extra::Transparent);
    CHECK(classifyExtra("def_shaders\\def_trans_v") == Extra::Transparent);
    CHECK(classifyExtra("effects\\wallmarkblend") == Extra::Wallmark);
    CHECK(classifyExtra("glass") == Extra::Glass);
    // The opaque families the first version wrongly excluded are NOT extras.
    for (const char* opaque : {"default", "def_shaders\\def_vertex", "def_shaders\\def_aref_noblend",
                               "def_shaders\\def_objects_lod", "flora\\leaf_wave", "flora\\trunk_wave",
                               "levels\\l01_escape_grass", "levels\\l01_escape_sand", "levels\\l01_escape_asfalt",
                               "levels\\l01_escape_detritus"})
        CHECK(classifyExtra(opaque) == Extra::None);
    // Unsampled non-deferred families, near misses and substrings are not extras either.
    for (const char* other : {"effects\\glow", "details\\lod", "glass_2", "models\\xglass", "effects\\water_r2", "def_shaders\\def_trans_x",
                              "x_def_trans", "def_trans", "Effects\\Water", "", "effects\\wallmark", "flora\\"})
        CHECK(classifyExtra(other) == Extra::None);
}

// ---- layout table -----------------------------------------------------------------------

TEST(LevelStaticMaterialResolver, LayoutCoversExactlyTheClassifiedNames)
{
    static_assert(sizeof(kClassified) / sizeof(kClassified[0]) == 23, "23 classified gloss PS names");
    static_assert(sizeof(kLayouts) / sizeof(kLayouts[0]) == 23, "one layout per classified name");
    for (const char* ps : kClassified)
    {
        Mode m{};
        CHECK(level_gloss::classify(ps, m));
        const Layout* layout = findLayout(ps);
        CHECK(layout != nullptr);
        if (!layout)
            continue;
        const size_t n = layoutCount(*layout);
        CHECK(n >= 1);
        CHECK(layout->stages[0].stage == 0 && layout->stages[0].role == Role::Base);
        for (size_t i = 1; i < n; ++i) // ascending, unique registers
            CHECK(layout->stages[i].stage > layout->stages[i - 1].stage);
    }
    for (const Layout& l : kLayouts)
    {
        Mode m{};
        CHECK(level_gloss::classify(l.ps, m)); // no layout without a classified name
    }
    CHECK(findLayout("deffer_base_aref_flat_d") == nullptr); // unclassified stays unknown
    CHECK(findLayout("deffer_terrain_high_flat_d") == nullptr);
    CHECK(findLayout("") == nullptr);
}

TEST(LevelStaticMaterialResolver, LayoutAgreesWithGlossStagesForEveryMode)
{
    // For every classified name the consumed indices of the contract exist in
    // the reflected layout with the expected resource: this ties the pinned
    // registers to level_gloss::stages, flatDetail, parallaxFor and the DX12
    // loader's foliage/detail/height stages.
    for (const char* ps : kClassified)
    {
        Variant v;
        v.psName = ps;
        v.classified = level_gloss::classify(ps, v.mode);
        v.parallax = level_gloss::parallaxFor(ps);
        v.flatDetail = level_gloss::flatDetail(ps);
        const Layout* layout = findLayout(ps);
        CHECK(layout != nullptr);
        if (!layout)
            continue;
        for (size_t i = 0; i < layoutCount(*layout); ++i)
            v.stages.push_back(Stage{layout->stages[i].stage, layout->stages[i].role, "n"});
        Consumed c[8];
        const size_t n = consumedStages(v, c);
        for (size_t i = 0; i < n; ++i)
        {
            const Stage* s = stageAt(v, c[i].stage);
            CHECK(s != nullptr);
            if (s)
                CHECK(s->role == c[i].role);
        }
        // Contract constants (level_gloss.h / loader comments).
        switch (v.mode)
        {
        case Mode::Flat: CHECK_EQ(n, v.flatDetail ? size_t(1) : size_t(0)); break;
        case Mode::Foliage: CHECK(n == 1 && c[0].use == Use::FoliageNormal && c[0].stage == 1); break;
        case Mode::Bump: CHECK(n >= 1 && c[0].stage == 1 && c[0].role == Role::Bump); break;
        case Mode::Detail: CHECK(c[0].stage == 1 && c[1].stage == 3 && c[1].role == Role::Detail); break;
        case Mode::DetailBump:
            CHECK(c[0].stage == 1 && c[1].stage == 4 && c[1].role == Role::DetailBump);
            CHECK(c[2].use == Use::DetailImage && c[2].stage == 3);
            CHECK(c[3].use == Use::DetailCorrection && c[3].stage == 5 && c[3].role == Role::DetailBumpX);
            break;
        case Mode::Terrain:
            CHECK(n == 4 && c[0].stage == 6 && c[1].stage == 7 && c[2].stage == 8 && c[3].stage == 9);
            CHECK(c[0].role == Role::NormalR && c[3].role == Role::NormalA);
            break;
        case Mode::TerrainFlat: CHECK_EQ(n, size_t(0)); break;
        }
        if (v.parallax != Parallax::None)
        {
            bool height = false;
            for (size_t i = 0; i < n; ++i)
                if (c[i].use == Use::Height)
                    height = c[i].stage == 2 && c[i].role == Role::BumpX;
            CHECK(height);
        }
    }
}

// ---- golden variants ------------------------------------------------------------------

TEST(LevelStaticMaterialResolver, EveryClassifiedNameResolvesWithItsSparseStages)
{
    std::set<std::string> seen;
    for (const Case& c : kCases)
    {
        ShaderEntry e;
        BlenderScript s;
        FakeDescription d;
        caseInputs(c, e, s, d);
        Variant v;
        CHECK(resolve(e, s, d, c.quality, v));
        CHECK_EQ(v.psName, std::string(c.ps));
        CHECK(v.classified);
        CHECK(v.mode == c.mode);
        CHECK_EQ(fmt(v), std::string(c.stages));
        CHECK(v.parallax == level_gloss::parallaxFor(c.ps));
        CHECK(v.flatDetail == level_gloss::flatDetail(c.ps));
        seen.insert(v.psName);
    }
    // 21 base names here, the two terrain names below.
    CHECK_EQ(seen.size(), size_t(21));
}

TEST(LevelStaticMaterialResolver, TerrainHqAndLqStagesAndFlags)
{
    FakeDescription d;
    TexRec t;
    t.scale = 6.f;
    t.material = 0.f;
    t.detail = "detail\\detail_grnd_grass";
    t.diffuse = true; // flDiffuseDetail
    d.recs["terrain\\terrain_escape"] = t;
    const ShaderEntry e = entry("levels\\l01_escape_grass", {"Terrain\\Terrain_Escape", "terrain\\terrain_escape_lm"});
    const BlenderScript s = terrainScript();
    Variant hq, lq;
    CHECK(resolve(e, s, d, Quality::HQ, hq));
    CHECK(resolve(e, s, d, Quality::LQ, lq));
    CHECK_EQ(hq.psName, std::string("deffer_impl_flat_d"));
    CHECK(hq.mode == Mode::Terrain);
    CHECK_EQ(lq.psName, std::string("deffer_impl_flat"));
    CHECK(lq.mode == Mode::TerrainFlat);
    CHECK_EQ(fmt(lq), std::string("0:Base=terrain\\terrain_escape"));
    // 14 reflected stages: base, mask, 4 detail, 4 normals, 4 puddle/rain textures; no s_lmap.
    CHECK_EQ(fmt(hq),
             std::string("0:Base=terrain\\terrain_escape;1:Mask=terrain\\terrain_escape_mask;"
                         "2:DetailR=detail\\detail_grnd_grass;3:DetailG=detail\\detail_grnd_asphalt;"
                         "4:DetailB=detail\\detail_grnd_earth;5:DetailA=detail\\detail_grnd_yantar;"
                         "6:NormalR=detail\\detail_grnd_grass_bump;7:NormalG=detail\\detail_grnd_asphalt_bump;"
                         "8:NormalB=detail\\detail_grnd_earth_bump;9:NormalA=detail\\detail_grnd_yantar_bump;"
                         "10:PuddlesNormal=fx\\water_normal;11:PuddlesPerlin=fx\\puddles_perlin;"
                         "12:PuddlesMask=terrain\\terrain_escape_puddles_mask;13:RainSplash=fx\\water_sbumpvolume"));
    CHECK_NEAR(hq.baseScale, 6.f, 1e-6);
    // The pinned terrain word ignores the texture material.
    CHECK_NEAR(hq.material, 0.95f, 1e-6);
    CHECK_NEAR(lq.material, 0.95f, 1e-6);

    // No detail association on the base: HQ is the flat terrain PS too.
    FakeDescription plain;
    Variant hq2;
    CHECK(resolve(e, s, plain, Quality::HQ, hq2));
    CHECK_EQ(hq2.psName, std::string("deffer_impl_flat"));
    CHECK(hq2.mode == Mode::TerrainFlat);
}

TEST(LevelStaticMaterialResolver, TerrainParallaxFlagAndLmapAreUnclassifiedNotFlat)
{
    FakeDescription d;
    TexRec t;
    t.detail = "detail\\detail_grnd_grass";
    t.diffuse = true;
    d.recs["terrain\\terrain_escape"] = t;
    const BlenderScript s = terrainScript();
    RuleFlags f;
    f.terrainParallax = true;
    Variant hq, lq;
    CHECK(resolve(entry("t", {"terrain\\terrain_escape", "terrain\\terrain_escape_lm"}), s, d, Quality::HQ, hq, f));
    CHECK_EQ(hq.psName, std::string("deffer_terrain_high_flat_d")); // real name, not in the gloss set
    CHECK(!hq.classified);
    CHECK(hq.stages.empty());
    CHECK(resolve(entry("t", {"terrain\\terrain_escape", "terrain\\terrain_escape_lm"}), s, d, Quality::LQ, lq, f));
    CHECK_EQ(lq.psName, std::string("deffer_impl_flat")); // LQ keeps the impl PS
    CHECK(lq.classified);
    // A third "lmap*" texture would make it deffer_impl_lmh_*: unknown.
    Variant lm;
    FakeDescription d2 = d;
    CHECK(resolve(entry("t", {"terrain\\terrain_escape", "x", "lmap#1_1"}), s, d2, Quality::HQ, lm));
    CHECK_EQ(lm.psName, std::string("deffer_impl_lmh_flat_d"));
    CHECK(!lm.classified);
}

TEST(LevelStaticMaterialResolver, DetailBumpFlagOffFoldsIntoDiffuse)
{
    // R2FLAG_DETAIL_BUMP off: bDetail_Bump folds into bDetail_Diffuse, so HQ
    // takes the _d variant, never _db, and the s_detailBump pair is not built.
    FakeDescription d = descOf(true, D, false, true, false, true);
    RuleFlags f;
    f.detailBumpEnabled = false;
    Variant hq;
    CHECK(resolve(entry("fam", {B}), script("V"), d, Quality::HQ, hq, f));
    CHECK_EQ(hq.psName, std::string("deffer_base_bump_d-hq"));
    CHECK(hq.mode == Mode::Detail);
    Variant on;
    CHECK(resolve(entry("fam", {B}), script("V"), d, Quality::HQ, on));
    CHECK_EQ(on.psName, std::string("deffer_base_bump_db-hq"));
    // Detail bump usage without a detail bump texture falls back to _d.
    FakeDescription noDb = descOf(true, D, false, true, false, false);
    Variant fb;
    CHECK(resolve(entry("fam", {B}), script("V"), noDb, Quality::HQ, fb));
    CHECK_EQ(fb.psName, std::string("deffer_base_bump_d-hq"));
}

TEST(LevelStaticMaterialResolver, LqNeverUsesDetailOrSteep)
{
    FakeDescription d = descOf(true, D, true, true, true, true);
    Variant lq;
    CHECK(resolve(entry("fam", {B}), script("V"), d, Quality::LQ, lq));
    CHECK_EQ(lq.psName, std::string("deffer_base_bump"));
    FakeDescription flat = descOf(false, D, true);
    Variant lqf;
    CHECK(resolve(entry("fam", {B}), script("V"), flat, Quality::LQ, lqf));
    CHECK_EQ(lqf.psName, std::string("deffer_base_flat"));
}

TEST(LevelStaticMaterialResolver, SteepOnlyForBlendersThatAllowIt)
{
    // CBlender_Tree and CBlender_BmmD never enable steep parallax; flat/aref do.
    FakeDescription d = descOf(true, "", false, false, true);
    Variant tree, flat, aref;
    BlenderScript treeScript = script("D_TREE");
    treeScript.alphaBlend = false;
    CHECK(resolve(entry("fam", {B}), treeScript, d, Quality::HQ, tree));
    CHECK_EQ(tree.psName, std::string("deffer_base_bump-hq"));
    CHECK(resolve(entry("fam", {B}), script("V"), d, Quality::HQ, flat));
    CHECK_EQ(flat.psName, std::string("deffer_base_steep-hq"));
    CHECK(resolve(entry("fam", {B}), script("V_AREF"), d, Quality::HQ, aref));
    CHECK_EQ(aref.psName, std::string("deffer_base_aref_steep-hq")); // real name, unclassified
    CHECK(!aref.classified);
}

TEST(LevelStaticMaterialResolver, BaseResolutionFollowsTheRecorderNotOnlyTheFirstTexture)
{
    // base_name $base1 steers the detail/usage/steep lookups to the second
    // texture of the list while s_base (material, scale, bump) stays list[0].
    FakeDescription d;
    TexRec t0;
    t0.bump = BU;
    t0.material = 2.f;
    t0.scale = 3.f;
    t0.detail = "detail\\zero";
    t0.diffuse = true;
    d.recs[B] = t0;
    TexRec t1;
    t1.detail = D;
    t1.bumpUse = true;
    t1.steep = true;
    d.recs["second\\tex"] = t1;
    d.recs[D] = TexRec{DB, 1.f, 1.f, "", false, false, false};
    Variant v;
    CHECK(resolve(entry("fam", {B, "second\\tex"}), script("LM", "$base1"), d, Quality::HQ, v));
    // detail D (from list[1]), bump usage -> _db, steep from list[1].
    CHECK_EQ(v.psName, std::string("deffer_base_steep_db-hq"));
    CHECK_EQ(v.stages[3].name, std::string(D));
    CHECK_NEAR(v.baseScale, 3.f, 1e-6); // base texture scale, not the second texture's
    CHECK_NEAR(v.material, (2.f + 0.5f) / 4.f, 1e-6);
    // $null base: detail and steep lookups on the literal "$null" find nothing.
    FakeDescription d2 = d;
    Variant nul;
    CHECK(resolve(entry("fam", {B, "second\\tex"}), script("LM", "$null"), d2, Quality::HQ, nul));
    CHECK_EQ(nul.psName, std::string("deffer_base_bump-hq")); // detail seed true but "$null" has no detail
    // $base7 beyond the list is the engine's FATAL: rejected here.
    Variant bad;
    std::string err;
    CHECK(!resolveVariant(entry("fam", {B}), script("LM", "$base3"), d2, Quality::HQ, RuleFlags{}, bad, err));
    CHECK_EQ(err, std::string("static_material_base_index"));
}

TEST(LevelStaticMaterialResolver, DescriptionKeysAreLowerCaseExtensionFree)
{
    // _ParseList lower-cases and fix_texture_name's the list, so the lookup
    // key is "wood\planks" even for "Wood\Planks.DDS" in the level table.
    FakeDescription d = descOf(true);
    Variant v;
    CHECK(resolve(entry("fam", {"Wood\\Planks.DDS"}), script("V"), d, Quality::HQ, v));
    CHECK_EQ(v.psName, std::string("deffer_base_bump-hq"));
    CHECK_EQ(v.stages[0].name, std::string("wood\\planks"));
    bool upper = false;
    for (const std::string& k : d.queried)
        upper = upper || k != detail::lowerAscii(k);
    CHECK(!upper);
}

TEST(LevelStaticMaterialResolver, StageNamesNeverReachTheCatalogAsPlaceholders)
{
    // LQ flat has no bump: the engine would make "#" and "" textures; the
    // reflected layout of the flat PS holds none of them.
    FakeDescription d = descOf(false);
    Variant v;
    CHECK(resolve(entry("fam", {B}), script("V"), d, Quality::LQ, v));
    CHECK_EQ(v.stages.size(), size_t(1));
    for (const Stage& s : v.stages)
        CHECK(validCatalogName(s.name));
    // A reflected stage that would need a missing name rejects the variant.
    BlenderScript bad = terrainScript();
    bad.r2g.clear();
    FakeDescription td;
    TexRec t;
    t.detail = "detail\\x";
    t.diffuse = true;
    td.recs["terrain\\terrain_escape"] = t;
    Variant hq;
    std::string err;
    CHECK(!resolveVariant(entry("t", {"terrain\\terrain_escape", "terrain\\terrain_escape_lm"}), bad, td,
                          Quality::HQ, RuleFlags{}, hq, err));
    CHECK(err.rfind("static_material_stage_name", 0) == 0);
}

// ---- material word ------------------------------------------------------------------

TEST(LevelStaticMaterialResolver, ShaderMaterialWords)
{
    FakeDescription d = descOf(true);
    Variant v;
    CHECK(resolve(entry("fam", {B}), script("V"), d, Quality::HQ, v));
    CHECK_NEAR(v.material, (2.5f + 0.5f) / 4.f, 1e-6); // apply_lmaterial (mtl+.5)/4
    // Foliage pins 0.15 whatever the texture material says.
    BlenderScript tree = script("D_TREE");
    tree.alphaBlend = true;
    Variant fol;
    CHECK(resolve(entry("fam", {B}), tree, d, Quality::HQ, fol));
    CHECK_EQ(fol.psName, std::string("deffer_base_aref_bump-hq"));
    CHECK_NEAR(fol.material, 0.15f, 1e-6);
    // A material outside [0, 4/3] is an error, never clamped.
    d.recs[B].material = 10.f;
    Variant big;
    std::string err;
    CHECK(!resolveVariant(entry("fam", {B}), script("V"), d, Quality::HQ, RuleFlags{}, big, err));
    CHECK_EQ(err, std::string("static_material_value_range"));
    d.recs[B].material = std::nanf("");
    CHECK(!resolveVariant(entry("fam", {B}), script("V"), d, Quality::HQ, RuleFlags{}, big, err));
    d.recs[B].material = -2.f;
    CHECK(!resolveVariant(entry("fam", {B}), script("V"), d, Quality::HQ, RuleFlags{}, big, err));
}

// ---- bad input controls on resolveVariant ----------------------------------------------

TEST(LevelStaticMaterialResolver, ResolveVariantRejectsBadInputWithoutTouchingOut)
{
    FakeDescription d = descOf(true);
    Variant keep;
    keep.psName = "untouched";
    std::string err;
    // No textures.
    CHECK(!resolveVariant(entry("fam", {}), script("V"), d, Quality::HQ, RuleFlags{}, keep, err));
    CHECK_EQ(err, std::string("static_material_no_textures"));
    // Empty texture name.
    CHECK(!resolveVariant(entry("fam", {""}), script("V"), d, Quality::HQ, RuleFlags{}, keep, err));
    CHECK_EQ(err, std::string("static_material_bad_texture_name"));
    CHECK(!resolveVariant(entry("fam", {".dds"}), script("V"), d, Quality::HQ, RuleFlags{}, keep, err));
    // Unsupported classes.
    for (const char* cls : {"S_SET", "MODEL", "PARTICLE", "", "LmEbB"})
    {
        CHECK(!resolveVariant(entry("fam", {B}), script(cls), d, Quality::HQ, RuleFlags{}, keep, err));
        CHECK_EQ(err, std::string("static_material_class_unsupported"));
    }
    // Alpha-blended aref blenders are the lmapE/vert passes.
    BlenderScript blended = script("V_AREF");
    blended.alphaBlend = true;
    CHECK(!resolveVariant(entry("fam", {B}), blended, d, Quality::HQ, RuleFlags{}, keep, err));
    CHECK_EQ(err, std::string("static_material_blended_family"));
    // A sorted priority is not the deferred pass.
    BlenderScript sorted = script("V");
    sorted.priority = 2;
    CHECK(!resolveVariant(entry("fam", {B}), sorted, d, Quality::HQ, RuleFlags{}, keep, err));
    CHECK_EQ(err, std::string("static_material_priority"));
    sorted.priority = -1;
    CHECK(!resolveVariant(entry("fam", {B}), sorted, d, Quality::HQ, RuleFlags{}, keep, err));
    // Tessellation on a bump HQ variant is D3D-only naming.
    BlenderScript tess = script("LM");
    tess.tessellation = 3;
    RuleFlags tf;
    tf.tessellation = true;
    CHECK(!resolveVariant(entry("fam", {B}), tess, d, Quality::HQ, tf, keep, err));
    CHECK_EQ(err, std::string("static_material_tessellation_unsupported"));
    Variant ok;
    CHECK(resolveVariant(entry("fam", {B}), tess, d, Quality::LQ, tf, ok, err)); // LQ is never tessellated
    CHECK(resolveVariant(entry("fam", {B}), tess, d, Quality::HQ, RuleFlags{}, ok, err)); // flag off
    CHECK_EQ(keep.psName, std::string("untouched"));
}

TEST(LevelStaticMaterialResolver, UnknownPsNamesStayUnclassified)
{
    // aref + detail flat is a real compiled PS name that the gloss contract
    // does not know: it must come back unclassified, never as flat.
    FakeDescription d = descOf(false, D, true);
    Variant v;
    CHECK(resolve(entry("fam", {B}), script("V_AREF"), d, Quality::HQ, v));
    CHECK_EQ(v.psName, std::string("deffer_base_aref_flat_d"));
    CHECK(!v.classified);
    CHECK(v.stages.empty());
    CHECK(!v.templateReady);
    std::unordered_map<std::string, uint32_t> ids;
    CHECK(!buildTemplate(v, ids));
    level_gloss::Binding b{};
    CHECK(makeBinding(v, goodLive(), 10, b) == Status::Unsupported);
    // The same for aref + detail bump... and tree foliage with a detail.
    FakeDescription d2 = descOf(true, D, true);
    BlenderScript tree = script("D_TREE");
    tree.alphaBlend = true;
    Variant fol;
    CHECK(resolve(entry("fam", {B}), tree, d2, Quality::HQ, fol));
    CHECK_EQ(fol.psName, std::string("deffer_base_aref_bump_d-hq"));
    CHECK(!fol.classified);
}

// ---- binding templates, live parameters, oracle cross-check -----------------------------------

TEST(LevelStaticMaterialResolver, TemplatesMatchTheOracleBindRuleForEveryMode)
{
    // For every golden case: assign catalog ids by name, build the template,
    // make the live binding and compare it field by field with the local
    // re-implementation of the DX12 bind over a sparse fake SPass built from
    // the reflected layout independently.
    for (const Case& c : kCases)
    {
        ShaderEntry e;
        BlenderScript s;
        FakeDescription d;
        caseInputs(c, e, s, d);
        Variant v;
        CHECK(resolve(e, s, d, c.quality, v));
        std::unordered_map<std::string, uint32_t> ids;
        uint32_t next = 100; // deliberately not dense from zero
        for (const Stage& st : v.stages)
            if (ids.emplace(st.name, next).second)
                ++next;
        const size_t imageCount = next + 5;
        CHECK(buildTemplate(v, ids));
        const LiveParams live = goodLive();
        level_gloss::Binding mine{};
        const Status st = makeBinding(v, live, imageCount, mine);
        CHECK(st == Status::Ok);
        FakePass pass;
        pass.ps = c.ps;
        pass.detailScale = d.recs[B].scale;
        const Layout* layout = findLayout(c.ps);
        CHECK(layout != nullptr);
        if (!layout)
            continue;
        for (size_t i = 0; i < layoutCount(*layout); ++i)
        {
            const LayoutStage& ls = layout->stages[i];
            std::string name;
            switch (ls.role)
            {
            case Role::Base: name = B; break;
            case Role::Bump: name = BU; break;
            case Role::BumpX: name = BX; break;
            case Role::Detail: name = D; break;
            case Role::DetailBump: name = DB; break;
            case Role::DetailBumpX: name = DBX; break;
            case Role::Hemi: name = H; break;
            default: break;
            }
            pass.T[ls.stage] = name;
        }
        level_gloss::Binding oracle{};
        CHECK(oracleBind(pass, live, ids, imageCount, oracle));
        CHECK(sameBinding(mine, oracle));
        CHECK(mine.mode == c.mode);
    }
}

TEST(LevelStaticMaterialResolver, TerrainTemplateUsesNormalsAndRealScale)
{
    FakeDescription d;
    TexRec t;
    t.scale = 6.f;
    t.detail = "detail\\detail_grnd_grass";
    t.diffuse = true;
    d.recs["terrain\\terrain_escape"] = t;
    Variant hq;
    CHECK(resolve(entry("levels\\l01_escape_grass", {"terrain\\terrain_escape", "terrain\\terrain_escape_lm"}),
                  terrainScript(), d, Quality::HQ, hq));
    std::unordered_map<std::string, uint32_t> ids;
    for (const Stage& st : hq.stages)
        ids.emplace(st.name, static_cast<uint32_t>(ids.size()));
    CHECK(buildTemplate(hq, ids));
    level_gloss::Binding b{};
    CHECK(makeBinding(hq, LiveParams{}, ids.size(), b) == Status::Ok);
    CHECK(b.mode == Mode::Terrain);
    CHECK_EQ(b.images[0], ids["detail\\detail_grnd_grass_bump"]);
    CHECK_EQ(b.images[1], ids["detail\\detail_grnd_asphalt_bump"]);
    CHECK_EQ(b.images[2], ids["detail\\detail_grnd_earth_bump"]);
    CHECK_EQ(b.images[3], ids["detail\\detail_grnd_yantar_bump"]);
    CHECK_NEAR(b.scale, 6.f, 1e-6);
    CHECK(b.parallax == Parallax::None && b.heightImage == level_gloss::unused);
    // A non-positive or non-finite base scale rejects the variant up front.
    for (const float bad : {0.f, -1.f, std::nanf("")})
    {
        d.recs["terrain\\terrain_escape"].scale = bad;
        Variant v;
        std::string err;
        CHECK(!resolveVariant(entry("levels\\l01_escape_grass", {"terrain\\terrain_escape", "x"}), terrainScript(), d,
                              Quality::HQ, RuleFlags{}, v, err));
        CHECK_EQ(err, std::string("static_material_bad_scale"));
    }
}

TEST(LevelStaticMaterialResolver, FlatDetailAndDetailBumpExtrasInTheTemplate)
{
    // Flat detail: detailImage = stage 1, flatDetailScale = the real base scale.
    FakeDescription d = descOf(false, D, true);
    Variant v;
    CHECK(resolve(entry("fam", {B}), script("V"), d, Quality::HQ, v));
    CHECK_EQ(v.psName, std::string("deffer_base_flat_d"));
    std::unordered_map<std::string, uint32_t> ids{{B, 0}, {D, 7}};
    CHECK(buildTemplate(v, ids));
    level_gloss::Binding b{};
    CHECK(makeBinding(v, LiveParams{}, 8, b) == Status::Ok);
    CHECK(b.mode == Mode::Flat);
    CHECK_EQ(b.detailImage, uint32_t(7));
    CHECK_EQ(b.detailCorrection, level_gloss::unused);
    CHECK_NEAR(b.flatDetailScale, 4.f, 1e-6);
    CHECK_NEAR(b.scale, 1.f, 1e-9); // Flat keeps scale exactly 1
    // Plain flat: none of it.
    FakeDescription plain = descOf(false);
    Variant pf;
    CHECK(resolve(entry("fam", {B}), script("V"), plain, Quality::HQ, pf));
    std::unordered_map<std::string, uint32_t> ids2{{B, 0}};
    CHECK(buildTemplate(pf, ids2));
    CHECK(makeBinding(pf, LiveParams{}, 1, b) == Status::Ok);
    CHECK_EQ(b.detailImage, level_gloss::unused);
    CHECK(b.flatDetailScale == 0.f);
    // A template whose consumed name has no catalog id fails closed.
    std::unordered_map<std::string, uint32_t> missing{{B, 0}};
    CHECK(!buildTemplate(v, missing));
    CHECK(!v.templateReady);
    CHECK(makeBinding(v, LiveParams{}, 8, b) == Status::Unsupported);
}

TEST(LevelStaticMaterialResolver, LiveParametersFlowIntoTheBinding)
{
    BlenderScript tree = script("D_TREE");
    tree.alphaBlend = true;
    FakeDescription d = descOf(true);
    Variant fol;
    CHECK(resolve(entry("fam", {B}), tree, d, Quality::HQ, fol));
    std::unordered_map<std::string, uint32_t> ids{{B, 0}, {BU, 1}};
    CHECK(buildTemplate(fol, ids));
    level_gloss::Binding b{};
    LiveParams live = goodLive();
    CHECK(makeBinding(fol, live, 2, b) == Status::Ok);
    CHECK_NEAR(b.dry, 0.25f, 1e-9);
    CHECK_NEAR(b.wet, 0.75f, 1e-9);
    CHECK_EQ(b.foliageNormal, uint32_t(1));
    live.floraDry = 0.5f; // live change takes effect without a rebuild
    CHECK(makeBinding(fol, live, 2, b) == Status::Ok);
    CHECK_NEAR(b.dry, 0.5f, 1e-9);
    // Bad live values fail closed and leave out alone.
    level_gloss::Binding keep = b;
    live.floraWet = 1.5f;
    CHECK(makeBinding(fol, live, 2, b) == Status::BindingInvalid);
    live.floraWet = std::nanf("");
    CHECK(makeBinding(fol, live, 2, b) == Status::BindingInvalid);
    CHECK(sameBinding(keep, b));

    // Classic parallax height.
    FakeDescription pd = descOf(true);
    Variant bump;
    CHECK(resolve(entry("fam", {B}), script("V"), pd, Quality::HQ, bump));
    std::unordered_map<std::string, uint32_t> ids2{{B, 0}, {BU, 1}, {BX, 2}};
    CHECK(buildTemplate(bump, ids2));
    CHECK(bump.parallax == Parallax::Classic);
    live = goodLive();
    CHECK(makeBinding(bump, live, 3, b) == Status::Ok);
    CHECK_NEAR(b.parallaxHeight, 0.04f, 1e-9);
    CHECK_EQ(b.heightImage, uint32_t(2));
    CHECK(b.pom[0] == 0.f);
    live.parallaxHeight = 0.75f; // outside [0, 0.5]
    CHECK(makeBinding(bump, live, 3, b) == Status::BindingInvalid);
    // LQ bump carries no parallax at all.
    Variant lq;
    CHECK(resolve(entry("fam", {B}), script("V"), pd, Quality::LQ, lq));
    std::unordered_map<std::string, uint32_t> ids3{{B, 0}, {BU, 1}};
    CHECK(buildTemplate(lq, ids3));
    CHECK(lq.parallax == Parallax::None);
    CHECK(makeBinding(lq, goodLive(), 2, b) == Status::Ok);
    CHECK(b.heightImage == level_gloss::unused && b.parallaxHeight == 0.f);

    // Steep: real pom words only with the flag on and no refine pass.
    FakeDescription sd = descOf(true, "", false, false, true);
    Variant steep;
    CHECK(resolve(entry("fam", {B}), script("V"), sd, Quality::HQ, steep));
    CHECK_EQ(steep.psName, std::string("deffer_base_steep-hq"));
    CHECK(buildTemplate(steep, ids2));
    live = goodLive();
    CHECK(makeBinding(steep, live, 3, b) == Status::Ok);
    CHECK(b.parallax == Parallax::Steep && b.parallaxHeight == 0.f);
    CHECK_NEAR(b.pom[0], 12.f, 1e-9);
    CHECK_NEAR(b.pom[3], 0.25f, 1e-9);
    live.steepParallaxActive = false;
    CHECK(makeBinding(steep, live, 3, b) == Status::SteepUnavailable);
    live = goodLive();
    live.pomRefine = true;
    CHECK(makeBinding(steep, live, 3, b) == Status::SteepUnavailable);
    live = goodLive();
    live.pom[0] = 0.f; // below the contract minimum of 1
    CHECK(makeBinding(steep, live, 3, b) == Status::BindingInvalid);
}

TEST(LevelStaticMaterialResolver, ImageCountGuardsBindingIds)
{
    FakeDescription d = descOf(true);
    Variant v;
    CHECK(resolve(entry("fam", {B}), script("V"), d, Quality::LQ, v));
    std::unordered_map<std::string, uint32_t> ids{{B, 0}, {BU, 9}};
    CHECK(buildTemplate(v, ids));
    level_gloss::Binding b{};
    CHECK(makeBinding(v, LiveParams{}, 10, b) == Status::Ok);
    CHECK(makeBinding(v, LiveParams{}, 9, b) == Status::BindingInvalid); // id 9 not below the count
    CHECK(makeBinding(v, LiveParams{}, 0, b) == Status::BindingInvalid);
}

// ---- the real Cordon families ----------------------------------------------------------------

namespace
{
// A description policy for the Cordon tests: every base texture has a bump and
// a detail association with usage, the way the stock level's cutouts and
// props do not necessarily; the point is that all families resolve in all
// variants, not that this is the real thm data.
struct CordonDescription final : DescriptionSource
{
    enum class Policy { Flat, Bump, BumpDetailDiffuse, BumpDetailBump, FlatDetail, SteepBump };
    Policy policy = Policy::Bump;
    std::string bumpName(const std::string& key) override
    {
        if (key.size() > 5 && key.compare(key.size() - 5, 5, "_bump") == 0)
            return std::string();
        if (key.rfind("detail\\", 0) == 0)
            return key + "_bump";
        if (key.rfind("terrain\\", 0) == 0)
            return std::string(); // terrain bases carry no bump
        return policy == Policy::Flat || policy == Policy::FlatDetail ? std::string() : key + "_bump";
    }
    float material(const std::string&) override { return 0.f; }
    float scale(const std::string&) override { return 2.f; }
    bool detailTexture(const std::string& key, std::string& out) override
    {
        const bool detailed = policy == Policy::BumpDetailDiffuse || policy == Policy::BumpDetailBump ||
                              policy == Policy::FlatDetail || key.rfind("terrain\\", 0) == 0;
        if (!detailed || key.rfind("detail\\", 0) == 0)
            return false;
        out = "detail\\detail_grnd_grass";
        return true;
    }
    void usage(const std::string&, bool& d, bool& b) override
    {
        d = policy == Policy::BumpDetailDiffuse || policy == Policy::FlatDetail || policy == Policy::Bump;
        b = policy == Policy::BumpDetailBump;
    }
    bool steepParallax(const std::string&) override { return policy == Policy::SteepBump; }
};

// 549 raw strings: id 0 reserved, then every family with its real count.
std::vector<std::string> cordonTable()
{
    std::vector<std::string> raw(1);
    for (const FamilyRow& f : kCordonFamilies)
    {
        const std::string sample = f.sample;
        const size_t slash = sample.find('/');
        for (uint32_t i = 0; i < f.count; ++i)
        {
            std::string tex = sample.substr(slash + 1);
            // first texture unique per entry (keeps lmap/terrain tails)
            const size_t comma = tex.find(',');
            const std::string head = comma == std::string::npos ? tex : tex.substr(0, comma);
            const std::string tail = comma == std::string::npos ? std::string() : tex.substr(comma);
            raw.push_back(sample.substr(0, slash + 1) + head + (f.count > 1 ? "_" + std::to_string(i) : "") + tail);
        }
    }
    return raw;
}
} // namespace

TEST(LevelStaticMaterialResolver, CordonFamiliesAreAllResolvedOrExplicitlyClassified)
{
    FakeIni ini(kCordonLtx);
    LtxScripts scripts(ini);
    CordonDescription desc;
    const std::vector<std::string> table = cordonTable();
    CHECK_EQ(table.size(), size_t(549)); // 548 entries + the reserved slot 0

    // Per description policy: the entries the shaders really cannot express in
    // the 23 gloss names (aref + detail, aref + steep) come back Unsupported
    // with unknown_ps_variant; everything else of the ten opaque families is
    // Opaque. 526 = all of them; the V_AREF family has 13 entries and the
    // leaf_wave tree 12.
    struct Expect { CordonDescription::Policy policy; uint32_t unsupportedArefEntries; };
    const Expect expects[] = {
        {CordonDescription::Policy::Flat, 0},
        {CordonDescription::Policy::Bump, 0},
        {CordonDescription::Policy::BumpDetailDiffuse, 25}, // aref_bump_d-hq: V_AREF 13 + leaf_wave 12
        {CordonDescription::Policy::BumpDetailBump, 0},     // aref_bump_db-hq exists
        {CordonDescription::Policy::FlatDetail, 25},        // aref_flat_d
        {CordonDescription::Policy::SteepBump, 13},         // V_AREF steep (the tree never steeps)
    };
    for (const Expect& ex : expects)
    {
        desc.policy = ex.policy;
        std::vector<std::string> names;
        Resolver r;
        std::string error;
        CHECK(build(r, table, scripts, desc, RuleFlags{}, names, error));
        if (!r.ready)
        {
            std::fprintf(stderr, "    build error: %s\n", error.c_str());
            continue;
        }
        // 526 opaque + 19 extras + 3 unsupported + the reserved slot.
        uint32_t opaque = 0, extras = 0, unsupported = 0, reserved = 0, unknownPs = 0;
        std::map<std::string, Disposition> byFamily;
        std::map<std::string, std::string> reasons;
        for (uint32_t id = 0; id < r.entries.size(); ++id)
        {
            const Resolved& e = r.entries[id];
            switch (e.disp)
            {
            case Disposition::Opaque: ++opaque; break;
            case Disposition::Extra: ++extras; break;
            case Disposition::Unsupported: ++unsupported; break;
            case Disposition::Reserved: ++reserved; break;
            }
            if (e.reason.rfind("unknown_ps_variant", 0) == 0)
                ++unknownPs;
            if (id != 0)
            {
                const std::string fam = detail::lowerAscii(e.source.family);
                if (!byFamily.count(fam) || e.disp != Disposition::Opaque)
                    byFamily[fam] = e.disp;
                if (!e.reason.empty())
                    reasons[fam] = e.reason;
            }
        }
        CHECK_EQ(unknownPs, ex.unsupportedArefEntries);
        CHECK_EQ(opaque, 526u - ex.unsupportedArefEntries);
        CHECK_EQ(extras, 19u);
        CHECK_EQ(unsupported, 3u + ex.unsupportedArefEntries);
        CHECK_EQ(reserved, 1u);
        CHECK_EQ(r.opaqueCount, opaque);
        CHECK_EQ(r.extraCount, extras);
        CHECK_EQ(r.unsupportedCount, unsupported);
        // The ten opaque families, including the ones the first version excluded
        // (aref families depend on the policy and are checked by the counts above).
        for (const char* f : {"default", "def_shaders\\def_vertex", "def_shaders\\def_objects_lod",
                              "flora\\trunk_wave", "levels\\l01_escape_asfalt", "levels\\l01_escape_detritus",
                              "levels\\l01_escape_grass", "levels\\l01_escape_sand"})
            CHECK(byFamily[f] == Disposition::Opaque);
        if (ex.unsupportedArefEntries == 0)
            for (const char* f : {"def_shaders\\def_aref_noblend", "flora\\leaf_wave"})
                CHECK(byFamily[f] == Disposition::Opaque);
        // The four explicit N6-only diagnostic families.
        for (const char* f : {"effects\\water", "effects\\wallmarkblend", "def_shaders\\def_trans",
                              "def_shaders\\def_trans_v"})
            CHECK(byFamily[f] == Disposition::Extra);
        // Unsampled non-deferred families are Unsupported with a reason, never flat, never extras.
        // Note: kCordonLtx's synthetic [glass] lacks strict_sorting=true and z_write=false, so it
        // must remain Unsupported (extra_class_mismatch).
        for (const char* f : {"effects\\glow", "details\\lod"})
        {
            CHECK(byFamily[f] == Disposition::Unsupported);
            CHECK(reasons[f].rfind("class_unsupported", 0) == 0);
        }
        CHECK(byFamily["glass"] == Disposition::Unsupported);
        CHECK(reasons["glass"].rfind("extra_class_mismatch", 0) == 0);
        // Every opaque entry binds in both qualities with sane live values.
        std::string verr;
        const bool valid = r.validate(goodLive(), verr);
        if (!valid)
            std::fprintf(stderr, "    validate error: %s\n", verr.c_str());
        CHECK(valid);
        // No reserved/placeholder name ever entered the catalog.
        for (const std::string& n : names)
            CHECK(validCatalogName(n));
    }
}

TEST(LevelStaticMaterialResolver, CordonOpaqueFamiliesGetTheExpectedPsNames)
{
    FakeIni ini(kCordonLtx);
    LtxScripts scripts(ini);
    // A bump texture with diffuse detail for props, flat terrain with detail.
    CordonDescription desc;
    desc.policy = CordonDescription::Policy::Bump;
    std::vector<std::string> raw{""};
    for (const FamilyRow& f : kCordonFamilies)
        raw.push_back(f.sample);
    std::vector<std::string> names;
    Resolver r;
    std::string error;
    CHECK(build(r, raw, scripts, desc, RuleFlags{}, names, error));
    const auto psOf = [&](const char* family, Quality q) {
        for (const Resolved& e : r.entries)
            if (e.disp == Disposition::Opaque && detail::lowerAscii(e.source.family) == family)
                return q == Quality::HQ ? e.hq.psName : e.lq.psName;
        return std::string("<none>");
    };
    // props with bump: hq deffer_base_bump_d-hq (Bump policy has diffuse detail usage but no
    // detail association on these bases): bump-hq.
    CHECK_EQ(psOf("default", Quality::HQ), std::string("deffer_base_lmh_bump-hq"));
    CHECK_EQ(psOf("default", Quality::LQ), std::string("deffer_base_lmh_bump"));
    CHECK_EQ(psOf("def_shaders\\def_vertex", Quality::HQ), std::string("deffer_base_bump-hq"));
    CHECK_EQ(psOf("def_shaders\\def_aref_noblend", Quality::HQ), std::string("deffer_base_aref_bump-hq")); // aref + bump + hq is the Foliage PS by name
    CHECK_EQ(psOf("def_shaders\\def_aref_noblend", Quality::LQ), std::string("deffer_base_aref_bump"));
    CHECK_EQ(psOf("flora\\leaf_wave", Quality::HQ), std::string("deffer_base_aref_bump-hq"));
    CHECK_EQ(psOf("flora\\leaf_wave", Quality::LQ), std::string("deffer_base_aref_bump"));
    CHECK_EQ(psOf("flora\\trunk_wave", Quality::HQ), std::string("deffer_base_bump-hq"));
    CHECK_EQ(psOf("def_shaders\\def_objects_lod", Quality::LQ), std::string("deffer_base_bump"));
    CHECK_EQ(psOf("levels\\l01_escape_grass", Quality::HQ), std::string("deffer_impl_flat_d"));
    CHECK_EQ(psOf("levels\\l01_escape_grass", Quality::LQ), std::string("deffer_impl_flat"));
    CHECK_EQ(psOf("levels\\l01_escape_detritus", Quality::HQ), std::string("deffer_impl_flat_d"));
}

TEST(LevelStaticMaterialResolver, RuntimeQueriesByShaderIdAndDisposition)
{
    FakeIni ini(kCordonLtx);
    LtxScripts scripts(ini);
    CordonDescription desc;
    std::vector<std::string> raw{""};
    for (const FamilyRow& f : kCordonFamilies)
        raw.push_back(f.sample);
    std::vector<std::string> names;
    Resolver r;
    std::string error;
    CHECK(build(r, raw, scripts, desc, RuleFlags{}, names, error));
    // Ids by sample order: 1 default, 2 def_vertex, ... 4 def_trans_v, 5 def_trans, 13 water, 15 glow.
    Quality q = Quality::LQ;
    level_gloss::Binding b{};
    float m = -1.f;
    const LiveParams live = goodLive();
    CHECK(r.select(1, 100.f, 5.f, 60.f, false, q) == Status::Ok && q == Quality::HQ);
    CHECK(r.select(1, 10000.f, 5.f, 60.f, false, q) == Status::Ok && q == Quality::LQ);
    CHECK(r.select(1, std::nanf(""), 5.f, 60.f, false, q) == Status::BadInput);
    CHECK(r.binding(1, Quality::HQ, live, b) == Status::Ok);
    CHECK(r.material(1, Quality::HQ, m) == Status::Ok && std::isfinite(m));
    CHECK(r.binding(0, Quality::HQ, live, b) == Status::Reserved);
    CHECK(r.binding(4, Quality::HQ, live, b) == Status::Extra);   // def_trans_v
    CHECK(r.select(5, 1.f, 1.f, 1.f, false, q) == Status::Extra); // def_trans
    CHECK(r.material(13, Quality::HQ, m) == Status::Extra);       // water
    CHECK(r.binding(15, Quality::HQ, live, b) == Status::Unsupported); // glow
    CHECK(r.select(16, 1.f, 1.f, 1.f, false, q) == Status::Unsupported); // glass
    CHECK(r.binding(999, Quality::HQ, live, b) == Status::BadShader);
    CHECK(r.variant(999, Quality::HQ) == nullptr && r.variant(15, Quality::LQ) == nullptr);
    CHECK(r.variant(1, Quality::LQ) != nullptr);
    // A cleared resolver answers NotReady and never indexes.
    r.clear();
    CHECK(r.select(1, 1.f, 1.f, 1.f, false, q) == Status::NotReady);
    CHECK(r.binding(1, Quality::HQ, live, b) == Status::NotReady);
    std::string verr;
    CHECK(!r.validate(live, verr));
}

TEST(LevelStaticMaterialResolver, ValidateReportsSteepConfigurationProblems)
{
    FakeIni ini(kCordonLtx);
    LtxScripts scripts(ini);
    CordonDescription desc;
    desc.policy = CordonDescription::Policy::SteepBump;
    std::vector<std::string> raw{"", "default/mtl\\a,lmap#1_1,lmap#1_2"};
    std::vector<std::string> names;
    Resolver r;
    std::string error;
    CHECK(build(r, raw, scripts, desc, RuleFlags{}, names, error));
    CHECK_EQ(r.entries[1].hq.psName, std::string("deffer_base_lmh_steep-hq"));
    LiveParams live = goodLive();
    std::string verr;
    CHECK(r.validate(live, verr));
    live.steepParallaxActive = false; // R2FLAG_STEEP_PARALLAX off: the DX12 bind fails closed too
    CHECK(!r.validate(live, verr));
    CHECK(verr.find("steep_unavailable") != std::string::npos);
}

// ---- ltx script reading ------------------------------------------------------------------------

TEST(LevelStaticMaterialResolver, LtxScriptsReadTheKeysTheBlendersRead)
{
    FakeIni ini(kCordonLtx);
    LtxScripts scripts(ini);
    BlenderScript s;
    std::string reason;
    CHECK(scripts.script("flora\\leaf_wave", s, reason));
    CHECK(s.className == "D_TREE" && s.alphaBlend && s.baseName == "$base0" && s.priority == 1);
    CHECK(scripts.script("def_shaders\\def_trans_v", s, reason));
    CHECK(s.className == "V_AREF" && s.alphaBlend && s.priority == 2);
    CHECK(scripts.script("def_shaders\\def_aref_noblend", s, reason));
    CHECK(!s.alphaBlend);
    CHECK(scripts.script("default", s, reason));
    CHECK(s.className == "LM" && s.tessellation == 0);
    CHECK(scripts.script("levels\\l01_escape_sand", s, reason));
    CHECK(s.detailName == "detail\\detail_grnd_earth" && s.r2r == "detail\\detail_grnd_grass" &&
          s.r2a == "detail\\detail_grnd_yantar");
    CHECK(scripts.script("effects\\water", s, reason)); // class key only
    CHECK(s.className == "S_SET");
    // Missing section / keys fail with a reason and leave out alone.
    s = BlenderScript{};
    s.className = "keep";
    CHECK(!scripts.script("no\\such\\family", s, reason));
    CHECK_EQ(reason, std::string("shader_section_missing"));
    FakeIni broken("[a]\nclass = LM\npriority = 1, 0, 3\nbase_name = $base0\n[b]\nclass = BmmDold\npriority = 1\nbase_name = $base0\ndetail_name = x\n"
                   "[c]\nclass = D_TREE\npriority = x\nbase_name = $base0\nalpha_blend = true\nobject_lod = false\n[d]\npriority = 1\n"
                   "[e]\nclass = LM\npriority = 1\nbase_name = $base0\ntesselation = q\n");
    LtxScripts bs(broken);
    CHECK(!bs.script("a", s, reason));
    CHECK_EQ(reason, std::string("script_key_missing key=tesselation"));
    CHECK(!bs.script("b", s, reason));
    CHECK_EQ(reason, std::string("script_key_missing key=r2_r"));
    CHECK(!bs.script("c", s, reason));
    CHECK_EQ(reason, std::string("script_bad_value key=priority"));
    CHECK(!bs.script("d", s, reason));
    CHECK_EQ(reason, std::string("script_key_missing key=class"));
    CHECK(!bs.script("e", s, reason));
    CHECK_EQ(reason, std::string("script_bad_value key=tesselation"));
    CHECK_EQ(s.className, std::string("keep"));
    CHECK(LtxScripts::parseBool("true") && LtxScripts::parseBool("ON") && LtxScripts::parseBool("1") &&
          LtxScripts::parseBool("yes"));
    CHECK(!LtxScripts::parseBool("false") && !LtxScripts::parseBool("0") && !LtxScripts::parseBool(""));
}

// ---- catalog append ----------------------------------------------------------------------------

namespace
{
struct SmallScripts final : ScriptSource
{
    bool script(const std::string&, BlenderScript& out, std::string&) override
    {
        out = ::script("V");
        return true;
    }
};
} // namespace

TEST(LevelStaticMaterialResolver, CatalogAppendKeepsStockIdsAndAddsOnlyRequiredNames)
{
    // Two shaders: a bumped HQ+LQ one and a plain flat one. Only the bump
    // normal and the height map (bump#) are required; the base, detail-less
    // placeholders and unconsumed stages are not appended.
    FakeDescription d;
    TexRec bumped;
    bumped.bump = "wood\\a_bump";
    d.recs["wood\\a"] = bumped;
    d.recs["wood\\b"] = TexRec{};
    std::vector<std::string> names{"wood\\a", "wood\\b", "zz\\other"}; // stock catalog
    const std::vector<std::string> stock = names;
    SmallScripts scripts;
    Resolver r;
    std::string error;
    CHECK(build(r, {"", "f/wood\\a", "f/wood\\b"}, scripts, d, RuleFlags{}, names, error));
    CHECK_EQ(r.baseImageCount, size_t(3));
    for (size_t i = 0; i < stock.size(); ++i)
        CHECK_EQ(names[i], stock[i]); // ids never move
    // scan 0 (gloss): shader 1 HQ bump (stage 1), LQ bump (stage 1, already known); scan 2: height bump#.
    CHECK_EQ(names.size(), size_t(5));
    CHECK_EQ(names[3], std::string("wood\\a_bump"));
    CHECK_EQ(names[4], std::string("wood\\a_bump#"));
    CHECK_EQ(r.imageCount, size_t(5));
    CHECK_EQ(r.nameToId.at("wood\\a_bump"), 3u);
    CHECK(r.nameToId.count("#") == 0 && r.nameToId.count("") == 0);
    // Binding ids point at the appended names; the plain flat entry needs none.
    level_gloss::Binding b{};
    CHECK(r.binding(1, Quality::HQ, LiveParams{}, b) == Status::Ok);
    CHECK_EQ(b.images[0], 3u);
    CHECK_EQ(b.heightImage, 4u);
    CHECK(r.binding(2, Quality::HQ, LiveParams{}, b) == Status::Ok);
    CHECK(b.mode == Mode::Flat && b.detailImage == level_gloss::unused);
    // Deterministic: a second build over the same input appends the same list.
    std::vector<std::string> names2 = stock;
    Resolver r2;
    CHECK(build(r2, {"", "f/wood\\a", "f/wood\\b"}, scripts, d, RuleFlags{}, names2, error));
    CHECK(names2 == names);
}

TEST(LevelStaticMaterialResolver, CatalogAppendOrderFollowsTheDx12LoaderScans)
{
    // Shader 1: DetailBump HQ (gloss 1,4 then detail 3,5 then height 2);
    // shader 2: foliage HQ / plain bump LQ. Scan order: all gloss, all detail,
    // all height, foliage normals.
    FakeDescription d = descOf(true, D, false, true, false, true);
    TexRec leaf;
    leaf.bump = "tree\\leaf_bump";
    d.recs["tree\\leaf"] = leaf;
    struct TreeScripts final : ScriptSource
    {
        bool script(const std::string& family, BlenderScript& out, std::string&) override
        {
            out = ::script(family == "tree" ? "D_TREE" : "V");
            out.alphaBlend = true;
            return true;
        }
    } scripts;
    std::vector<std::string> names{B}; // stock: only the base
    Resolver r;
    std::string error;
    CHECK(build(r, {"", "v/wood\\planks", "tree/tree\\leaf"}, scripts, d, RuleFlags{}, names, error));
    // V with alphaBlend=true is irrelevant (flat class); shader 1 HQ db, LQ bump.
    const std::vector<std::string> expect{B,
                                          BU,                // scan 0: shader 1 HQ gloss stage 1
                                          DB,                // scan 0: shader 1 HQ gloss stage 4
                                          "tree\\leaf_bump", // scan 0: shader 2 LQ is plain bump, stage 1
                                          D,                 // scan 1: shader 1 detail stage 3
                                          DBX,               // scan 1: detail correction stage 5
                                          BX};               // scan 2: shader 1 parallax height stage 2
    // Scan 3 (foliage normal of shader 2 HQ) finds "tree\\leaf_bump" already present: no duplicate.
    CHECK(names == expect);
}

TEST(LevelStaticMaterialResolver, CatalogRollbackOnEveryFailure)
{
    FakeDescription d = descOf(true);
    SmallScripts scripts;
    const std::vector<std::string> stock{B, "keep\\me"};
    std::string error;

    // 1. Malformed table entry after valid ones: nothing appended.
    {
        std::vector<std::string> names = stock;
        Resolver r;
        CHECK(!build(r, {"", "f/wood\\planks", "broken-no-slash"}, scripts, d, RuleFlags{}, names, error));
        CHECK(names == stock);
        CHECK(!r.ready && r.entries.empty());
        CHECK(error.rfind("bad_shader_name", 0) == 0);
    }
    // 2. Shader 0 must stay reserved.
    {
        std::vector<std::string> names = stock;
        Resolver r;
        CHECK(!build(r, {"f/wood\\planks"}, scripts, d, RuleFlags{}, names, error));
        CHECK(names == stock);
    }
    // 3. Empty table.
    {
        std::vector<std::string> names = stock;
        Resolver r;
        CHECK(!build(r, {}, scripts, d, RuleFlags{}, names, error));
        CHECK(names == stock);
        CHECK_EQ(error, std::string("bad_shader_table"));
    }
    // 4. Duplicate stock catalog names are ambiguous ids.
    {
        std::vector<std::string> names{B, B};
        Resolver r;
        CHECK(!build(r, {"", "f/wood\\planks"}, scripts, d, RuleFlags{}, names, error));
        CHECK_EQ(names.size(), size_t(2));
    }
    // 5. The commit gate vetoes after names were appended: rolled back.
    {
        std::vector<std::string> names = stock;
        Resolver r;
        size_t seen = 0;
        const auto gate = [&](const std::vector<std::string>& n) {
            seen = n.size();
            return false;
        };
        CHECK(!build(r, {"", "f/wood\\planks"}, scripts, d, RuleFlags{}, names, error, gate));
        CHECK_EQ(seen, size_t(4)); // base + bump + bump#... appended before the veto
        CHECK(names == stock);
        CHECK(!r.ready && r.entries.empty() && r.nameToId.empty());
        CHECK_EQ(error, std::string("commit_gate_rejected"));
        // The same input commits when the gate accepts.
        const auto accept = [](const std::vector<std::string>&) { return true; };
        CHECK(build(r, {"", "f/wood\\planks"}, scripts, d, RuleFlags{}, names, error, accept));
        CHECK_EQ(names.size(), size_t(4));
    }
}

TEST(LevelStaticMaterialResolver, UnsupportedEntriesNeverAppendNames)
{
    // An unknown PS variant, a missing section and a class the deferred path
    // does not handle must not add a single catalog name.
    FakeDescription d = descOf(false, D, true);
    FakeScripts scripts;
    scripts.map["arefd"] = script("V_AREF"); // aref + flat detail: unknown PS
    scripts.map["sset"] = script("S_SET");
    std::vector<std::string> names{B};
    Resolver r;
    std::string error;
    CHECK(build(r, {"", "arefd/wood\\planks", "nosection/wood\\planks", "sset/wood\\planks"}, scripts, d, RuleFlags{},
                names, error));
    CHECK_EQ(names.size(), size_t(1));
    CHECK(r.entries[1].disp == Disposition::Unsupported);
    CHECK(r.entries[1].reason.rfind("unknown_ps_variant", 0) == 0);
    CHECK(r.entries[2].disp == Disposition::Unsupported);
    CHECK_EQ(r.entries[2].reason, std::string("shader_section_missing"));
    CHECK(r.entries[3].disp == Disposition::Unsupported);
    CHECK(r.entries[3].reason.rfind("class_unsupported", 0) == 0);
    CHECK_EQ(r.unsupportedCount, 3u);
    CHECK_EQ(r.opaqueCount, 0u);
    level_gloss::Binding b{};
    for (uint32_t id = 1; id <= 3; ++id)
        CHECK(r.binding(id, Quality::HQ, LiveParams{}, b) == Status::Unsupported);
}

TEST(LevelStaticMaterialResolver, ExtraNamesMustMatchTheirSection)
{
    // A section that is not what the extra name claims is Unsupported, not Extra.
    FakeScripts scripts;
    scripts.map["effects\\water"] = script("LM"); // wrong class for water
    BlenderScript trans = script("V_AREF");
    trans.alphaBlend = false; // def_trans must be the blended one
    scripts.map["def_shaders\\def_trans"] = trans;
    BlenderScript ok = script("V_AREF");
    ok.alphaBlend = true;
    scripts.map["def_shaders\\def_trans_v"] = ok;
    FakeDescription d;
    std::vector<std::string> names;
    Resolver r;
    std::string error;
    CHECK(build(r, {"", "effects\\water/water\\w", "def_shaders\\def_trans/t\\x,lmap#1_1,lmap#1_2",
                    "def_shaders\\def_trans_v/t\\y"},
                scripts, d, RuleFlags{}, names, error));
    CHECK(r.entries[1].disp == Disposition::Unsupported);
    CHECK(r.entries[2].disp == Disposition::Unsupported);
    CHECK(r.entries[2].reason.rfind("extra_class_mismatch", 0) == 0);
    CHECK(r.entries[3].disp == Disposition::Extra && r.entries[3].extra == Extra::Transparent);
    CHECK(names.empty());
}

TEST(LevelStaticMaterialResolver, MixedCaseAndExtensionsAreNormalizedBeforeLookup)
{
    // The level table spells names in mixed case/with extensions; descriptions
    // are keyed lower case and the catalog spelling is normalized.
    FakeDescription d = descOf(true);
    SmallScripts scripts;
    std::vector<std::string> names{B};
    Resolver r;
    std::string error;
    CHECK(build(r, {"", "F/Wood\\Planks.dds"}, scripts, d, RuleFlags{}, names, error));
    CHECK(r.entries[1].disp == Disposition::Opaque);
    CHECK_EQ(r.entries[1].hq.psName, std::string("deffer_base_bump-hq"));
    for (const std::string& n : names)
        CHECK(n == detail::lowerAscii(n));
    CHECK_EQ(names.size(), size_t(3)); // B + bump + bump#
}

TEST(LevelStaticMaterialResolver, GlassExtraRequiresExactRealFlags)
{
    const char* validGlassLtx = R"LTX(
[glass]
class = S_SET
priority = 2, 0, 3
strict_sorting = true
base_name = $base0
blending = 1
z_write = false
)LTX";
    {
        FakeIni ini(validGlassLtx);
        LtxScripts scripts(ini);
        FakeDescription d;
        std::vector<std::string> names{"stock_tex"};
        Resolver r;
        std::string error;
        CHECK(build(r, {"", "glass/prop\\prop_lampa_none"}, scripts, d, RuleFlags{}, names, error));
        CHECK(r.entries[1].disp == Disposition::Extra);
        CHECK(r.entries[1].extra == Extra::Glass);
        CHECK_EQ(r.extraCount, 1u);
        CHECK_EQ(names.size(), size_t(1)); // stock catalog unchanged
        Quality q = Quality::LQ;
        CHECK(r.select(1, 1.f, 1.f, 1.f, false, q) == Status::Extra);
    }

    const char* invalidCases[] = {
        "[glass]\nclass = S_SET\nblending = 1\nz_write = false\n",
        "[glass]\nclass = S_SET\nstrict_sorting = false\nblending = 1\nz_write = false\n",
        "[glass]\nclass = S_SET\nstrict_sorting = true\nblending = 0\nz_write = false\n",
        "[glass]\nclass = S_SET\nstrict_sorting = true\nblending = 5\nz_write = false\n",
        "[glass]\nclass = S_SET\nstrict_sorting = true\nz_write = false\n",
        "[glass]\nclass = S_SET\nstrict_sorting = true\nblending = 1\n",
        "[glass]\nclass = S_SET\nstrict_sorting = true\nblending = 1\nz_write = true\n",
        "[glass]\nclass = MODEL\nstrict_sorting = true\nblending = 1\nz_write = false\n",
    };
    for (const char* ltx : invalidCases)
    {
        FakeIni ini(ltx);
        LtxScripts scripts(ini);
        FakeDescription d;
        std::vector<std::string> names;
        Resolver r;
        std::string error;
        CHECK(build(r, {"", "glass/prop\\prop_lampa_none"}, scripts, d, RuleFlags{}, names, error));
        CHECK(r.entries[1].disp == Disposition::Unsupported);
        CHECK(r.entries[1].reason.rfind("extra_class_mismatch", 0) == 0);
        Quality q = Quality::LQ;
        CHECK(r.select(1, 1.f, 1.f, 1.f, false, q) == Status::Unsupported);
    }
}

TEST(LevelStaticMaterialResolver, GlassNearMissesStayUnsupported)
{
    const char* ltx = R"LTX(
[glass_custom]
class = S_SET
strict_sorting = true
blending = 1
z_write = false
[models\xglass]
class = MODEL
strict_sorting = true
blending = 1
z_write = false
)LTX";
    FakeIni ini(ltx);
    LtxScripts scripts(ini);
    FakeDescription d;
    std::vector<std::string> names;
    Resolver r;
    std::string error;
    CHECK(build(r, {"", "glass_custom/prop\\prop_lampa_none", "models\\xglass/prop\\prop_lampa_none"},
                scripts, d, RuleFlags{}, names, error));
    CHECK(r.entries[1].disp == Disposition::Unsupported);
    CHECK(r.entries[2].disp == Disposition::Unsupported);
    CHECK(names.empty());
}
