#include "mini_test.h"
#include "test_env.h"

#include "../ogsr_engine/Include/level_model_material.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

// CPU-only tests for the portable N7 M1 animated model material lookup rules
// (level_model_material.h) by Mistral Vibe (mistral-large-4-0), 14 December 2026.
// Extended by Gemini 4 Hydrogen (Medium), 14 December 2026: DetailPN t0..4 order,
// OGF_TEXTURE precedence and incomplete-pair errors, B_MODEL recorder preconditions,
// live-only cache refresh/validation, RuleFlags cache key, and shipped MODEL INI
// grammar (class=MODEL, r_ivector3 alpha_ref, r_u32 tessellation 0..3, required
// strict_sorting, strict bool/integer/range validation).
// N71Armed4 (Gemini 4 Hydrogen (Medium), 15 December 2026): class-first dispatch
// and strict MODELEbB coverage (opaque/forward, invalid/missing keys, MODEL vs
// MODELEbB detail/tess/base_name/role/stage policy, ResolveDiag).
// N71Armed5/N71Armed6: script verification, allowlist, CRLF/LF FNV64,
// models_selflight* deffer_base_flat override with bump, models_collimsight/
// collimators/lightplanes forward-excluded, changed/missing/oversized negatives,
// cache clearing, portable LEVEL_MODEL_SHADER_DIR and --root shipped .s check.
// is resolved end to end, plus HQ/LQ selection, HUD rain exclusion, HS/DS (PN)
// stage selection, the scalar words, the generation cache and every fail-closed
// path. No D3D/device/game state.

namespace
{

using namespace level_model_material;
using level_model_surface::Mode;
using level_static_material::ShaderEntry;

constexpr float kNaN = std::numeric_limits<float>::quiet_NaN();

// Synthetic shipped shaders.ltx: section -> key -> value.
class MapIni final : public IniSource {
public:
    std::map<std::string, std::map<std::string, std::string>> data;
    bool hasSection(const std::string& s) override { return data.count(s) != 0; }
    bool hasKey(const std::string& s, const char* k) override {
        auto it = data.find(s);
        return it != data.end() && it->second.count(k) != 0;
    }
    std::string value(const std::string& s, const char* k) override {
        auto it = data.find(s);
        if (it == data.end())
            return {};
        auto jt = it->second.find(k);
        return jt == it->second.end() ? std::string() : jt->second;
    }
    void modelSection(const std::string& family, const char* tess = "0", bool alpha = false) {
        auto& s = data[family];
        s["class"] = "MODEL";
        s["base_name"] = "$base0";
        s["priority"] = "1, 0, 3";
        s["alpha_channel"] = alpha ? "true" : "false";
        s["alpha_ref"] = "32, 0, 255";
        s["tessellation"] = tess;
        s["strict_sorting"] = "false";
    }
    void ebbSection(const std::string& family, bool alphaBlend = false, bool strict = false,
                    const char* baseName = "$base0", const char* detailName = "sky\\sky_cube_weapons") {
        auto& s = data[family];
        s["class"] = "MODELEbB";
        s["base_name"] = baseName;
        s["detail_name"] = detailName;
        s["priority"] = (alphaBlend && strict) ? "2, 0, 3" : "1, 0, 3";
        s["alpha_blend"] = alphaBlend ? "true" : "false";
        s["strict_sorting"] = strict ? "true" : "false";
    }
};

// Synthetic CTextureDescrMngr over plain maps. Keys arrive as the lower-case list
// names / raw detail spellings exactly like the real manager's shared_str keys.
class MapDescr final : public DescriptionSource {
public:
    std::map<std::string, std::string> bump;
    std::map<std::string, float> materialWord;
    std::map<std::string, float> scaleWord;
    std::map<std::string, std::string> detail;
    std::map<std::string, std::pair<bool, bool>> usageMap;
    std::map<std::string, bool> steep;

    std::string bumpName(const std::string& key) override {
        auto it = bump.find(key);
        return it == bump.end() ? std::string() : it->second;
    }
    float material(const std::string& key) override {
        auto it = materialWord.find(key);
        return it == materialWord.end() ? 1.f : it->second;
    }
    float scale(const std::string& key) override {
        auto it = scaleWord.find(key);
        return it == scaleWord.end() ? 4.f : it->second;
    }
    bool detailTexture(const std::string& key, std::string& out) override {
        auto it = detail.find(key);
        if (it == detail.end() || it->second.empty())
            return false;
        out = it->second;
        return true;
    }
    void usage(const std::string& key, bool& d, bool& b) override {
        auto it = usageMap.find(key);
        d = it != usageMap.end() && it->second.first;
        b = it != usageMap.end() && it->second.second;
    }
    bool steepParallax(const std::string& key) override {
        auto it = steep.find(key);
        return it != steep.end() && it->second;
    }
};

ShaderEntry entry(const char* family, const char* textures) {
    ShaderEntry e;
    std::string err;
    splitShader(std::string(family) + "/" + textures, e, err);
    return e;
}

RuleFlags flagsAll() { return RuleFlags{true, true}; }
LiveParams liveOk() { return LiveParams{0.1f, 0.5f}; }

// A typical textured model: bump + detail + detail bump.
void typicalDescr(MapDescr& d) {
    d.bump["actors\\stalker\\body"] = "actors\\stalker\\body_bump";
    d.materialWord["actors\\stalker\\body"] = 2.0f;
    d.scaleWord["actors\\stalker\\body"] = 4.0f;
    d.detail["actors\\stalker\\body"] = "detail\\detail_stone";
    d.usageMap["actors\\stalker\\body"] = {true, true};
    d.bump["detail\\detail_stone"] = "detail\\detail_stone_bump";
}

TEST(ModelMaterial, AllNineModesResolve) {
    MapIni ini;
    MapDescr d;
    typicalDescr(d);
    ini.modelSection("deffer_model");
    Resolver r;
    Resolved out;
    std::string err;

    // Flat (no bump, no detail): HQ and LQ both deffer_base_flat.
    {
        MapDescr flat;
        flat.materialWord["props\\box"] = 1.0f;
        ShaderEntry e = entry("deffer_model", "props\\box");
        CHECK(r.resolve(e, Quality::HQ, false, flagsAll(), liveOk(), flat, ini, out, err));
        CHECK(out.mode == Mode::Flat);
        CHECK(out.psName == "deffer_base_flat");
        CHECK(out.stageNames.size() == 1 && out.stageNames[0] == "props\\box");
        CHECK(!out.tessActive);
    }
    // Aref flat.
    {
        MapIni arefIni;
        arefIni.modelSection("deffer_aref", "0", true);
        MapDescr flat;
        flat.materialWord["props\\leaf"] = 1.0f;
        ShaderEntry e = entry("deffer_aref", "props\\leaf");
        CHECK(r.resolve(e, Quality::HQ, false, flagsAll(), liveOk(), flat, arefIni, out, err));
        CHECK(out.mode == Mode::Aref);
        CHECK(out.psName == "deffer_base_aref_flat");
        CHECK_NEAR(out.alphaRef, 0.5f, 1e-6);
        CHECK(out.stageNames.size() == 1);
    }
    // LQ bump -> Bump, 2 stages.
    CHECK(r.resolve(entry("deffer_model", "actors\\stalker\\body"), Quality::LQ, false, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(out.mode == Mode::Bump);
    CHECK(out.psName == "deffer_base_bump");
    CHECK(out.stageNames.size() == 2);
    CHECK(out.stageNames[0] == "actors\\stalker\\body");
    CHECK(out.stageNames[1] == "actors\\stalker\\body_bump");
    // HQ bump+detailBump -> DetailClassic, 6 stages, scale+parallax words.
    CHECK(r.resolve(entry("deffer_model", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(out.mode == Mode::DetailClassic);
    CHECK(out.psName == "deffer_base_bump_db-hq");
    CHECK(out.stageNames.size() == 6);
    CHECK(out.stageNames[2] == "actors\\stalker\\body_bump#");
    CHECK(out.stageNames[3] == "detail\\detail_stone");
    CHECK(out.stageNames[4] == "detail\\detail_stone_bump");
    CHECK(out.stageNames[5] == "detail\\detail_stone_bump#");
    CHECK_NEAR(out.material, (2.0f + 0.5f) / 4.f, 1e-6);
    CHECK_NEAR(out.scale, 4.0f, 1e-6);
    CHECK_NEAR(out.parallax, 0.1f, 1e-6);
    // HQ bump with no detail at all -> Classic (3 stages). Fresh resolver: the
    // cache key is per generation and this fixture's descriptions differ.
    {
        Resolver rc;
        MapDescr c;
        c.bump["actors\\stalker\\body"] = "actors\\stalker\\body_bump";
        c.materialWord["actors\\stalker\\body"] = 2.0f;
        CHECK(rc.resolve(entry("deffer_model", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), c, ini, out, err));
        CHECK(out.mode == Mode::Classic);
        CHECK(out.psName == "deffer_base_bump-hq");
        CHECK(out.stageNames.size() == 3);
        CHECK_NEAR(out.parallax, 0.1f, 1e-6);
        CHECK(out.scale == 0.f);
    }
    // HQ bump with detail but no detail bump -> deffer_base_bump_d-hq, which is NOT
    // one of the 9 classified names: fail closed, never assumed.
    {
        Resolver rc;
        MapDescr c = d;
        c.bump.erase("detail\\detail_stone");
        CHECK(!rc.resolve(entry("deffer_model", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), c, ini, out, err));
        CHECK(err == "model_ps_unsupported");
    }
    // TESS_PN, no detail -> BumpPN (HS/DS active, 2 stages).
    {
        Resolver rt;
        MapIni tessIni;
        tessIni.modelSection("deffer_tess", "1");
        MapDescr td;
        td.bump["props\\wall"] = "props\\wall_bump";
        td.materialWord["props\\wall"] = 1.0f;
        CHECK(rt.resolve(entry("deffer_tess", "props\\wall"), Quality::HQ, false, flagsAll(), liveOk(), td, tessIni, out, err));
        CHECK(out.mode == Mode::BumpPN);
        CHECK(out.psName == "deffer_base_bump(TESS_PN,)");
        CHECK(out.tessActive);
        CHECK(level_model_surface::isPN(out.mode));
        CHECK(out.stageNames.size() == 2);
        // Same entry with tessellation disabled must NOT become PN.
        Resolver rt3;
        RuleFlags noTess{true, false};
        CHECK(rt3.resolve(entry("deffer_tess", "props\\wall"), Quality::HQ, false, noTess, liveOk(), td, tessIni, out, err));
        CHECK(out.mode == Mode::Classic);
        CHECK(!out.tessActive);
    }
    // TESS_PN + detail diffuse + detail bump -> DetailPN (5 stages: Base, Bump, Detail, DetailBump, DetailBumpX).
    {
        Resolver rt2;
        MapIni tessIni;
        tessIni.modelSection("deffer_tess", "1");
        CHECK(rt2.resolve(entry("deffer_tess", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), d, tessIni, out, err));
        CHECK(out.mode == Mode::DetailPN);
        CHECK(out.psName == "deffer_base_bump(TESS_PN,USE_TDETAIL,USE_TDETAIL_BUMP,)");
        CHECK(out.stageNames.size() == 5);
        CHECK(out.stageNames[0] == "actors\\stalker\\body");
        CHECK(out.stageNames[1] == "actors\\stalker\\body_bump");
        CHECK(out.stageNames[2] == "detail\\detail_stone");
        CHECK(out.stageNames[3] == "detail\\detail_stone_bump");
        CHECK(out.stageNames[4] == "detail\\detail_stone_bump#");
        CHECK_NEAR(out.scale, 4.0f, 1e-6);
    }
    // HUD: hq bump -> Hud, 2 stages, rain t2 excluded; hands pairing required.
    {
        Resolver rh;
        MapIni hudIni;
        hudIni.modelSection("deffer_hud");
        MapDescr hd;
        hd.bump["hud\\hands"] = "hud\\hands_bump";
        hd.materialWord["hud\\hands"] = 1.0f;
        CHECK(rh.resolve(entry("deffer_hud", "hud\\hands"), Quality::HQ, true, flagsAll(), liveOk(), hd, hudIni, out, err));
        CHECK(out.mode == Mode::Hud);
        CHECK(out.psName == "deffer_base_hud_bump-hq");
        CHECK(out.hands);
        CHECK(out.stageNames.size() == 2); // t2 rain excluded
    }
    // HUD + TESS_PN -> HudPN.
    {
        Resolver rh2;
        MapIni hudIni;
        hudIni.modelSection("deffer_hud", "1");
        MapDescr hd;
        hd.bump["hud\\hands"] = "hud\\hands_bump";
        hd.materialWord["hud\\hands"] = 1.0f;
        CHECK(rh2.resolve(entry("deffer_hud", "hud\\hands"), Quality::HQ, true, flagsAll(), liveOk(), hd, hudIni, out, err));
        CHECK(out.mode == Mode::HudPN);
        CHECK(out.psName == "deffer_base_hud_bump(TESS_PN,)");
        CHECK(out.tessActive);
        CHECK(out.stageNames.size() == 2);
    }
}

TEST(ModelMaterial, HqLqSelection) {
    // rimp_select_sh_dynamic PHASE_NORMAL: hud always HQ; else sqrt(cdist)-R < range.
    Quality q;
    CHECK(selectQualityChecked(0.f, 1.f, 50.f, true, q));
    CHECK(q == Quality::HQ);
    CHECK(selectQualityChecked(100.f, 1.f, 50.f, false, q));
    CHECK(q == Quality::HQ); // 10 - 1 < 50
    CHECK(selectQualityChecked(10000.f, 1.f, 50.f, false, q));
    CHECK(q == Quality::LQ); // 100 - 1 > 50
    // Boundary: sqrt(2601) - 1 = 50 is NOT < 50 -> LQ.
    CHECK(selectQualityChecked(2601.f, 1.f, 50.f, false, q));
    CHECK(q == Quality::LQ);
    // Non-finite / negative input fails closed.
    CHECK(!selectQualityChecked(kNaN, 1.f, 50.f, false, q));
    CHECK(!selectQualityChecked(-1.f, 1.f, 50.f, false, q));
}

TEST(ModelMaterial, FailClosedPaths) {
    MapIni ini;
    ini.modelSection("deffer_model");
    MapDescr d;
    typicalDescr(d);
    Resolver r;
    Resolved out;
    std::string err;

    // Unknown blender class.
    {
        MapIni other;
        other.modelSection("deffer_other");
        other.data["deffer_other"]["class"] = "TREE";
        CHECK(!r.resolve(entry("deffer_other", "props\\box"), Quality::HQ, false, flagsAll(), liveOk(), d, other, out, err));
        CHECK(err == "model_blender_unsupported");
    }
    // Missing section / missing key.
    CHECK(!r.resolve(entry("deffer_missing", "props\\box"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(err == "shader_section_missing");
    {
        MapIni bad;
        bad.data["deffer_bad"]["class"] = "MODEL";
        CHECK(!r.resolve(entry("deffer_bad", "props\\box"), Quality::HQ, false, flagsAll(), liveOk(), d, bad, out, err));
        CHECK(err.find("script_key_missing") == 0);
    }
    // Bad tessellation token.
    {
        MapIni bad;
        bad.modelSection("deffer_tok");
        bad.data["deffer_tok"]["tessellation"] = "4";
        CHECK(!r.resolve(entry("deffer_tok", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), d, bad, out, err));
        CHECK(err == "script_bad_value key=tessellation");
    }
    // TESS_HM produces a name classify does not know -> fail closed, never assumed.
    {
        MapIni hm;
        hm.modelSection("deffer_hm", "2");
        CHECK(!r.resolve(entry("deffer_hm", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), d, hm, out, err));
        CHECK(err == "model_ps_unsupported");
    }
    // CBlender_deffer_model::canUseSteepParallax() is FALSE, so steepParallax
    // on the base texture never selects _steep on B_MODEL.
    {
        Resolver rs;
        MapDescr s = d;
        s.steep["actors\\stalker\\body"] = true;
        CHECK(rs.resolve(entry("deffer_model", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), s, ini, out, err));
        CHECK(out.mode == Mode::DetailClassic);
        CHECK(out.psName == "deffer_base_bump_db-hq");
    }
    // Forward-rendered MODEL (alpha_channel && alpha_ref < 16, or strict_sorting) fails closed.
    {
        MapIni fwdIni;
        fwdIni.modelSection("deffer_fwd_aref", "0", true);
        fwdIni.data["deffer_fwd_aref"]["alpha_ref"] = "8, 0, 255";
        CHECK(!r.resolve(entry("deffer_fwd_aref", "props\\box"), Quality::HQ, false, flagsAll(), liveOk(), d, fwdIni, out, err));
        CHECK(err == "model_blender_forward");

        fwdIni.modelSection("deffer_fwd_strict");
        fwdIni.data["deffer_fwd_strict"]["strict_sorting"] = "on";
        CHECK(!r.resolve(entry("deffer_fwd_strict", "props\\box"), Quality::HQ, false, flagsAll(), liveOk(), d, fwdIni, out, err));
        CHECK(err == "model_blender_forward");
    }
    // lmap third texture -> _lmh name unsupported.
    {
        CHECK(!r.resolve(entry("deffer_model", "actors\\stalker\\body,whatever,lmap#2"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err));
        CHECK(err == "model_ps_unsupported");
    }
    // Aref with bump -> aref_bump name not in the supported set.
    {
        MapIni arefIni;
        arefIni.modelSection("deffer_aref", "0", true);
        CHECK(!r.resolve(entry("deffer_aref", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), d, arefIni, out, err));
        CHECK(err == "model_ps_unsupported");
    }
    // $base1 out of range.
    {
        MapIni b1;
        b1.modelSection("deffer_b1");
        b1.data["deffer_b1"]["base_name"] = "$base1";
        CHECK(!r.resolve(entry("deffer_b1", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), d, b1, out, err));
        CHECK(err == "model_base_index_range");
    }
    // Non-finite material / scale / live words fail closed.
    {
        MapDescr bad = d;
        bad.materialWord["actors\\stalker\\body"] = kNaN;
        CHECK(!r.resolve(entry("deffer_model", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), bad, ini, out, err));
        CHECK(err == "model_material_not_finite");
    }
    {
        MapDescr bad = d;
        bad.scaleWord["actors\\stalker\\body"] = 0.f;
        CHECK(!r.resolve(entry("deffer_model", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), bad, ini, out, err));
        CHECK(err == "model_scale_bad");
    }
    {
        LiveParams bad{0.9f, 0.5f}; // parallax above 0.5
        CHECK(!r.resolve(entry("deffer_model", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), bad, d, ini, out, err));
        CHECK(err == "model_parallax_bad");
    }
    {
        MapIni arefIni;
        arefIni.modelSection("deffer_aref", "0", true);
        MapDescr flat;
        flat.materialWord["props\\leaf"] = 1.0f;
        LiveParams bad{0.1f, 2.0f}; // alphaRef above 1
        CHECK(!r.resolve(entry("deffer_aref", "props\\leaf"), Quality::HQ, false, flagsAll(), bad, flat, arefIni, out, err));
        CHECK(err == "model_alpharef_bad");
    }
    // HUD pairing is enforced downstream by validateBinding: a Hud-mode binding
    // with hands=false is rejected (no draw pointer is fabricated here).
    {
        MapIni hudIni;
        hudIni.modelSection("deffer_hud");
        MapDescr hd;
        hd.bump["hud\\hands"] = "hud\\hands_bump";
        CHECK(r.resolve(entry("deffer_hud", "hud\\hands"), Quality::HQ, true, flagsAll(), liveOk(), hd, hudIni, out, err));
        CHECK(out.mode == Mode::Hud);
        level_model_surface::Binding b{};
        b.mode = out.mode;
        b.material = out.material;
        CHECK(!level_model_surface::validateBinding(b, false, 1, false)); // wrong hands pairing
    }
}

TEST(ModelMaterial, ShaderIdAndCache) {
    MapIni ini;
    ini.modelSection("deffer_model");
    MapDescr d;
    typicalDescr(d);
    Resolver r;
    Resolved out;
    std::string err;
    const std::vector<std::string> table = {"unused/x", "deffer_model/actors\\stalker\\body"};

    // dbg_shader_id indexes the level chunk 2 table directly (0 = none).
    VisualShaderRef byId{1, "", ""};
    ShaderEntry e;
    CHECK(shaderEntryFromVisual(byId, table, e, err));
    CHECK(e.family == "deffer_model");
    VisualShaderRef oob{5, "", ""};
    CHECK(!shaderEntryFromVisual(oob, table, e, err));
    CHECK(err == "model_shader_id_range");
    // Name pair path (replaced shader).
    VisualShaderRef byName{0, "deffer_model", "actors\\stalker\\body"};
    CHECK(shaderEntryFromVisual(byName, {}, e, err));
    CHECK(e.textures.size() == 1);
    // OGF_TEXTURE name pair wins over shaderId even when both are present.
    ShaderEntry e2;
    VisualShaderRef both{1, "deffer_override", "props\\crate"};
    CHECK(shaderEntryFromVisual(both, table, e2, err));
    CHECK(e2.family == "deffer_override");
    CHECK(e2.textures.size() == 1 && e2.textures[0] == "props\\crate");
    // Incomplete OGF_TEXTURE pair fails closed even with a valid shaderId.
    VisualShaderRef onlyShader{1, "deffer_override", ""};
    CHECK(!shaderEntryFromVisual(onlyShader, table, e2, err));
    CHECK(err == "model_texture_list_empty");
    VisualShaderRef onlyTex{1, "", "props\\crate"};
    CHECK(!shaderEntryFromVisual(onlyTex, table, e2, err));
    CHECK(err == "model_shader_name_missing");
    // Missing level shader table when falling back to shaderId.
    CHECK(!shaderEntryFromVisual(byId, {}, e2, err));
    CHECK(err == "model_level_shaders_missing");
    // Empty/null ref fails closed.
    VisualShaderRef emptyRef{0, "", ""};
    CHECK(!shaderEntryFromVisual(emptyRef, table, e2, err));
    CHECK(err == "model_shader_name_missing");

    CHECK(r.resolve(e, Quality::LQ, false, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(r.cacheSize() == 1);
    Resolved again;
    CHECK(r.resolve(e, Quality::LQ, false, flagsAll(), liveOk(), d, ini, again, err));
    CHECK(r.cacheSize() == 1); // cache hit, no growth
    CHECK(again.psName == out.psName);
    CHECK(r.resolve(e, Quality::HQ, false, flagsAll(), liveOk(), d, ini, again, err));
    CHECK(r.cacheSize() == 2); // quality is part of the key

    // Cache hit refreshes and validates live-only fields (Classic parallax).
    {
        Resolver rc;
        MapDescr c;
        c.bump["actors\\stalker\\body"] = "actors\\stalker\\body_bump";
        c.materialWord["actors\\stalker\\body"] = 2.0f;
        const ShaderEntry ce = entry("deffer_model", "actors\\stalker\\body");
        Resolved cout;
        CHECK(rc.resolve(ce, Quality::HQ, false, flagsAll(), LiveParams{0.1f, 0.5f}, c, ini, cout, err));
        CHECK(rc.cacheSize() == 1);
        CHECK_NEAR(cout.parallax, 0.1f, 1e-6);
        CHECK(rc.resolve(ce, Quality::HQ, false, flagsAll(), LiveParams{0.25f, 0.5f}, c, ini, cout, err));
        CHECK(rc.cacheSize() == 1);
        CHECK_NEAR(cout.parallax, 0.25f, 1e-6);
        const Resolved saved = cout;
        CHECK(!rc.resolve(ce, Quality::HQ, false, flagsAll(), LiveParams{0.9f, 0.5f}, c, ini, cout, err));
        CHECK(err == "model_parallax_bad");
        CHECK_NEAR(cout.parallax, saved.parallax, 1e-6);
        CHECK(!rc.resolve(ce, Quality::HQ, false, flagsAll(), LiveParams{kNaN, 0.5f}, c, ini, cout, err));
        CHECK(err == "model_parallax_bad");
        CHECK_NEAR(cout.parallax, saved.parallax, 1e-6);
    }
    // Cache hit refreshes and validates live-only fields (Aref alphaRef).
    {
        Resolver ra;
        MapIni arefIni;
        arefIni.modelSection("deffer_aref", "0", true);
        MapDescr flat;
        flat.materialWord["props\\leaf"] = 1.0f;
        const ShaderEntry ae = entry("deffer_aref", "props\\leaf");
        Resolved aout;
        CHECK(ra.resolve(ae, Quality::HQ, false, flagsAll(), LiveParams{0.1f, 0.5f}, flat, arefIni, aout, err));
        CHECK(ra.cacheSize() == 1);
        CHECK_NEAR(aout.alphaRef, 0.5f, 1e-6);
        CHECK(ra.resolve(ae, Quality::HQ, false, flagsAll(), LiveParams{0.1f, 0.2f}, flat, arefIni, aout, err));
        CHECK(ra.cacheSize() == 1);
        CHECK_NEAR(aout.alphaRef, 0.2f, 1e-6);
        const Resolved saved = aout;
        CHECK(!ra.resolve(ae, Quality::HQ, false, flagsAll(), LiveParams{0.1f, 1.5f}, flat, arefIni, aout, err));
        CHECK(err == "model_alpharef_bad");
        CHECK_NEAR(aout.alphaRef, saved.alphaRef, 1e-6);
        CHECK(!ra.resolve(ae, Quality::HQ, false, flagsAll(), LiveParams{0.1f, kNaN}, flat, arefIni, aout, err));
        CHECK(err == "model_alpharef_bad");
        CHECK_NEAR(aout.alphaRef, saved.alphaRef, 1e-6);
    }
    // Mode-affecting RuleFlags are part of the cache key.
    {
        Resolver rf;
        MapIni tessIni;
        tessIni.modelSection("deffer_tess", "1");
        MapDescr td;
        td.bump["props\\wall"] = "props\\wall_bump";
        td.materialWord["props\\wall"] = 1.0f;
        const ShaderEntry te = entry("deffer_tess", "props\\wall");
        Resolved tout;
        CHECK(rf.resolve(te, Quality::HQ, false, RuleFlags{true, true}, liveOk(), td, tessIni, tout, err));
        CHECK(tout.mode == Mode::BumpPN);
        CHECK(rf.resolve(te, Quality::HQ, false, RuleFlags{true, false}, liveOk(), td, tessIni, tout, err));
        CHECK(tout.mode == Mode::Classic);
        CHECK(rf.cacheSize() == 2);
    }

    r.clear();
    CHECK(r.cacheSize() == 0);
}

TEST(ModelMaterial, DetailBumpFlagFold) {
    // R2FLAG_DETAIL_BUMP off folds detail bump into diffuse, so the name becomes
    // deffer_base_bump_d-hq, which is not classified: fail closed instead of
    // silently degrading to Classic.
    MapIni ini;
    ini.modelSection("deffer_model");
    MapDescr d;
    typicalDescr(d);
    Resolver r;
    Resolved out;
    std::string err;
    RuleFlags noBumpFlag{false, true};
    CHECK(!r.resolve(entry("deffer_model", "actors\\stalker\\body"), Quality::HQ, false, noBumpFlag, liveOk(), d, ini, out, err));
    CHECK(err == "model_ps_unsupported");
    // With the flag off and no detail usage at all, HQ bump is still Classic.
    MapDescr plain;
    plain.bump["props\\crate"] = "props\\crate_bump";
    plain.materialWord["props\\crate"] = 1.0f;
    CHECK(r.resolve(entry("deffer_model", "props\\crate"), Quality::HQ, false, noBumpFlag, liveOk(), plain, ini, out, err));
    CHECK(out.mode == Mode::Classic);
    CHECK(out.psName == "deffer_base_bump-hq");
}

TEST(ModelMaterial, ShippedIniGrammarValidation) {
    MapDescr d;
    typicalDescr(d);
    Resolver r;
    Resolved out;
    std::string err;

    // strict_sorting is required.
    {
        MapIni ini;
        ini.modelSection("deffer_no_strict");
        ini.data["deffer_no_strict"].erase("strict_sorting");
        ModelScript s;
        CHECK(!readModelScript(ini, "deffer_no_strict", s, err));
        CHECK(err == "script_key_missing key=strict_sorting");
        CHECK(!r.resolve(entry("deffer_no_strict", "props\\box"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err));
        CHECK(err == "script_key_missing key=strict_sorting");
    }

    // Comma spacing in r_ivector3 alpha_ref (CInifile may strip spaces).
    for (const char* spaced : {"32,0,255", "32, 0, 255", " 32 , 0 , 255 "}) {
        MapIni ini;
        ini.modelSection("deffer_space");
        ini.data["deffer_space"]["alpha_ref"] = spaced;
        ModelScript s;
        CHECK(readModelScript(ini, "deffer_space", s, err));
        CHECK(s.alphaRef == 32);
    }

    // Forward threshold: alpha_channel=true with alpha_ref=15 -> forward; 16 -> deferred Aref.
    {
        MapIni ini;
        ini.modelSection("deffer_fwd15", "0", true);
        ini.data["deffer_fwd15"]["alpha_ref"] = "15, 0, 255";
        CHECK(!r.resolve(entry("deffer_fwd15", "props\\box"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err));
        CHECK(err == "model_blender_forward");

        MapIni ini16;
        ini16.modelSection("deffer_def16", "0", true);
        ini16.data["deffer_def16"]["alpha_ref"] = "16, 0, 255";
        CHECK(r.resolve(entry("deffer_def16", "props\\box"), Quality::HQ, false, flagsAll(), liveOk(), d, ini16, out, err));
        CHECK(out.mode == Mode::Aref);
    }

    // Numeric tessellation 0..3 accepted; out-of-range, negative, overflow, symbolic rejected.
    for (int t = 0; t <= 3; ++t) {
        MapIni ini;
        ini.modelSection("deffer_t");
        ini.data["deffer_t"]["tessellation"] = std::to_string(t);
        ModelScript s;
        CHECK(readModelScript(ini, "deffer_t", s, err));
        CHECK(s.tessMethod == t);
    }
    for (const char* badTess : {"", "-1", "4", "99999999999999", "NO_TESS", "1x", "+1"}) {
        MapIni ini;
        ini.modelSection("deffer_t");
        ini.data["deffer_t"]["tessellation"] = badTess;
        ModelScript s;
        CHECK(!readModelScript(ini, "deffer_t", s, err));
        CHECK(err == "script_bad_value key=tessellation");
    }

    // Class validity: empty or whitespace-containing rejected; non-MODEL fails resolve.
    for (const char* badCls : {"", "   ", "MODEL 2"}) {
        MapIni ini;
        ini.modelSection("deffer_c");
        ini.data["deffer_c"]["class"] = badCls;
        ModelScript s;
        CHECK(!readModelScript(ini, "deffer_c", s, err));
        CHECK(err == "script_bad_value key=class");
    }
    {
        MapIni ini;
        ini.modelSection("deffer_c");
        ini.data["deffer_c"]["class"] = "B_MODEL";
        CHECK(!r.resolve(entry("deffer_c", "props\\box"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err));
        CHECK(err == "model_blender_unsupported");
    }

    // Bool validity: strict CInifile::IsBOOL tokens only.
    for (const char* okBool : {"true", "FALSE", "On", "off", "YES", "no", "1", "0"}) {
        MapIni ini;
        ini.modelSection("deffer_b");
        ini.data["deffer_b"]["alpha_channel"] = okBool;
        ini.data["deffer_b"]["strict_sorting"] = okBool;
        ModelScript s;
        CHECK(readModelScript(ini, "deffer_b", s, err));
    }
    for (const char* badBool : {"", "maybe", "2", "true1"}) {
        MapIni ini;
        ini.modelSection("deffer_b");
        ini.data["deffer_b"]["alpha_channel"] = badBool;
        ModelScript s;
        CHECK(!readModelScript(ini, "deffer_b", s, err));
        CHECK(err == "script_bad_value key=alpha_channel");

        ini.data["deffer_b"]["alpha_channel"] = "false";
        ini.data["deffer_b"]["strict_sorting"] = badBool;
        CHECK(!readModelScript(ini, "deffer_b", s, err));
        CHECK(err == "script_bad_value key=strict_sorting");
    }

    // Bad alpha_ref triplets, ranges, and integer overflow.
    for (const char* badAref : {
        "", "32", "32, 0", "32, 0, 255, 1", "32, , 255", "32, 0, 255x",
        "-1, 0, 255", "32, -1, 255", "32, 0, 256", "32, 100, 50",
        "10, 20, 255", "200, 0, 150", "999999999999, 0, 255", "-999999999999, 0, 255"
    }) {
        MapIni ini;
        ini.modelSection("deffer_a");
        ini.data["deffer_a"]["alpha_ref"] = badAref;
        ModelScript s;
        CHECK(!readModelScript(ini, "deffer_a", s, err));
        CHECK(err == "script_bad_value key=alpha_ref");
    }
}

TEST(ModelMaterial, ModelEbBOpaqueForwardAndPolicy) {
    MapIni ini;
    ini.ebbSection("models\\weapons");
    ini.ebbSection("models\\antigas_glass", false, false, "act\\act_glass_universal", "sky\\sky_5_cube");
    ini.ebbSection("models\\window", true, true);
    ini.ebbSection("models\\ebb_strict", false, true);
    ini.modelSection("models\\model", "1", false);

    MapDescr d;
    typicalDescr(d);
    d.bump["wpn\\ak74"] = "wpn\\ak74_bump";
    d.materialWord["wpn\\ak74"] = 2.0f;
    d.bump["hud\\hands"] = "hud\\hands_bump";
    d.materialWord["hud\\hands"] = 1.0f;
    d.materialWord["props\\box"] = 1.0f;

    Resolver r;
    Resolved out;
    ResolveDiag diag;
    std::string err;

    // Class-first dispatch: MODELEbB without MODEL keys succeeds; MODEL without alpha_channel still fails.
    CHECK(r.resolve(entry("models\\weapons", "props\\box"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err, &diag));
    CHECK(out.mode == Mode::Flat);
    CHECK(out.psName == "deffer_base_flat");
    CHECK(out.scriptClass == "MODELEbB");
    CHECK(out.stageNames.size() == 1 && out.stageNames[0] == "props\\box");
    CHECK(diag.family == "models\\weapons");
    CHECK(diag.scriptClass == "MODELEbB");

    {
        MapIni badModel;
        badModel.modelSection("models\\bad_model");
        badModel.data["models\\bad_model"].erase("alpha_channel");
        CHECK(!r.resolve(entry("models\\bad_model", "props\\box"), Quality::HQ, false, flagsAll(), liveOk(), d, badModel, out, err, &diag));
        CHECK(err == "script_key_missing key=alpha_channel");
        CHECK(diag.family == "models\\bad_model");
        CHECK(diag.scriptClass == "MODEL");
    }

    // Bump + LQ -> Bump (2 stages: Base, Bump).
    CHECK(r.resolve(entry("models\\weapons", "wpn\\ak74"), Quality::LQ, false, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(out.mode == Mode::Bump);
    CHECK(out.psName == "deffer_base_bump");
    CHECK(out.stageNames.size() == 2);
    CHECK(out.stageNames[0] == "wpn\\ak74");
    CHECK(out.stageNames[1] == "wpn\\ak74_bump");

    // Bump + HQ -> Classic (3 stages: Base, Bump, BumpX), even when detail + tessellation are enabled!
    // Compare directly against MODEL on the same typicalDescr: MODEL becomes DetailPN, MODELEbB stays Classic.
    CHECK(r.resolve(entry("models\\weapons", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(out.mode == Mode::Classic);
    CHECK(out.psName == "deffer_base_bump-hq");
    CHECK(!out.tessActive);
    CHECK(out.stageNames.size() == 3);
    CHECK(out.stageNames[0] == "actors\\stalker\\body");
    CHECK(out.stageNames[1] == "actors\\stalker\\body_bump");
    CHECK(out.stageNames[2] == "actors\\stalker\\body_bump#");
    CHECK_NEAR(out.parallax, 0.1f, 1e-6);
    CHECK(out.scale == 0.f);

    CHECK(r.resolve(entry("models\\model", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(out.mode == Mode::DetailPN);
    CHECK(out.scriptClass == "MODEL");
    CHECK(out.tessActive);
    CHECK(out.stageNames.size() == 5);

    // Literal base_name (like models\antigas_glass) does not override L_textures[0] or enable detail.
    CHECK(r.resolve(entry("models\\antigas_glass", "actors\\stalker\\body"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(out.mode == Mode::Classic);
    CHECK(out.stageNames.size() == 3);
    CHECK(out.stageNames[0] == "actors\\stalker\\body");

    // HUD + HQ + bump -> Hud (2 stages, rain t2 excluded, never HudPN).
    CHECK(r.resolve(entry("models\\weapons", "hud\\hands"), Quality::HQ, true, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(out.mode == Mode::Hud);
    CHECK(out.psName == "deffer_base_hud_bump-hq");
    CHECK(out.hands);
    CHECK(!out.tessActive);
    CHECK(out.stageNames.size() == 2);

    // HUD without bump or at LQ fails closed.
    CHECK(!r.resolve(entry("models\\weapons", "props\\box"), Quality::HQ, true, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(err == "model_ps_unsupported");
    CHECK(!r.resolve(entry("models\\weapons", "hud\\hands"), Quality::LQ, true, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(err == "model_ps_unsupported");

    // lmap third texture fails closed.
    CHECK(!r.resolve(entry("models\\weapons", "wpn\\ak74,null,lmap#1_1"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err));
    CHECK(err == "model_ps_unsupported");

    // Forward MODELEbB (alpha_blend=true or strict_sorting=true) fails closed with model_blender_forward and populates diag.
    CHECK(!r.resolve(entry("models\\window", "wpn\\ak74"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err, &diag));
    CHECK(err == "model_blender_forward");
    CHECK(diag.family == "models\\window");
    CHECK(diag.scriptClass == "MODELEbB");

    CHECK(!r.resolve(entry("models\\ebb_strict", "wpn\\ak74"), Quality::HQ, false, flagsAll(), liveOk(), d, ini, out, err, &diag));
    CHECK(err == "model_blender_forward");
    CHECK(diag.scriptClass == "MODELEbB");

    // Missing/invalid MODELEbB keys fail closed.
    for (const char* reqKey : {"base_name", "priority", "detail_name", "alpha_blend", "strict_sorting"}) {
        MapIni missing;
        missing.ebbSection("models\\bad_ebb");
        missing.data["models\\bad_ebb"].erase(reqKey);
        ModelEbBScript s;
        CHECK(!readModelEbBScript(missing, "models\\bad_ebb", s, err));
        CHECK(err == std::string("script_key_missing key=") + reqKey);
    }
    {
        MapIni bad;
        bad.ebbSection("models\\bad_ebb");
        bad.data["models\\bad_ebb"]["detail_name"] = "   ";
        ModelEbBScript s;
        CHECK(!readModelEbBScript(bad, "models\\bad_ebb", s, err));
        CHECK(err == "script_bad_value key=detail_name");

        bad.data["models\\bad_ebb"]["detail_name"] = "sky\\sky_5_cube";
        bad.data["models\\bad_ebb"]["alpha_blend"] = "maybe";
        CHECK(!readModelEbBScript(bad, "models\\bad_ebb", s, err));
        CHECK(err == "script_bad_value key=alpha_blend");
    }
}

TEST(ModelMaterial, PriorityAndClassificationTable) {
    std::string err;

    // Priority triplet validation on MODEL and MODELEbB.
    for (const char* badPrio : {
        "", "1", "1, 0", "1, 0, 3, 0", "1, , 3", "1, 0, 3x",
        "-1, 0, 3", "1, -1, 3", "1, 0, 4", "1, 2, 1", "0, 1, 3", "3, 0, 2"
    }) {
        MapIni ini;
        ini.modelSection("models\\bad_p");
        ini.data["models\\bad_p"]["priority"] = badPrio;
        ModelScript ms;
        CHECK(!readModelScript(ini, "models\\bad_p", ms, err));
        CHECK(err == "script_bad_value key=priority");

        ini.ebbSection("models\\bad_pe");
        ini.data["models\\bad_pe"]["priority"] = badPrio;
        ModelEbBScript es;
        CHECK(!readModelEbBScript(ini, "models\\bad_pe", es, err));
        CHECK(err == "script_bad_value key=priority");
    }

    // Positive + contradictory classification cases.
    {
        MapIni ini;
        ini.modelSection("models\\def_m");
        ini.modelSection("models\\fwd_m");
        ini.data["models\\fwd_m"]["priority"] = "2, 0, 3";
        ini.data["models\\fwd_m"]["strict_sorting"] = "true";
        ini.data["models\\fwd_m"]["alpha_channel"] = "true";
        ini.data["models\\fwd_m"]["alpha_ref"] = "4, 0, 255";

        ini.ebbSection("models\\def_e");
        ini.ebbSection("models\\fwd_e", true, true);

        ini.data["particles\\add"]["class"] = "PARTICLE";

        ClassificationTable table;
        std::vector<std::string> secs = {
            "models\\def_m", "models\\fwd_m", "models\\def_e", "models\\fwd_e", "particles\\add"
        };
        CHECK(table.build(ini, secs, err));
        CHECK(table.size() == 4u);

        const std::vector<std::string> levelShaders = {
            "",
            "models\\def_m/props\\box",
            "models\\fwd_m/props\\box",
            "models\\def_e/props\\box",
            "models\\fwd_e/props\\box",
            "particles\\add/fx\\p"
        };

        SectionClassification sc{};
        std::string fam;
        CHECK(table.classifyVisual(VisualShaderRef{1u, "", ""}, levelShaders, sc, err, &fam));
        CHECK(sc.path == RenderPath::Deferred && sc.scriptClass == "MODEL" && fam == "models\\def_m");
        CHECK(table.classifyVisual(VisualShaderRef{2u, "", ""}, levelShaders, sc, err, &fam));
        CHECK(sc.path == RenderPath::ForwardStrictPrio1 && sc.priorityGroup == 1 && sc.strictSorting);
        CHECK(table.classifyVisual(VisualShaderRef{3u, "", ""}, levelShaders, sc, err, &fam));
        CHECK(sc.path == RenderPath::Deferred && sc.scriptClass == "MODELEbB");
        CHECK(table.classifyVisual(VisualShaderRef{4u, "", ""}, levelShaders, sc, err, &fam));
        CHECK(sc.path == RenderPath::ForwardStrictPrio1 && sc.scriptClass == "MODELEbB");

        // OGF_TEXTURE name pair overrides shaderId (even if shaderId points to deferred!).
        CHECK(table.classifyVisual(VisualShaderRef{1u, "models\\fwd_m", "props\\box"}, levelShaders, sc, err, &fam));
        CHECK(sc.path == RenderPath::ForwardStrictPrio1 && fam == "models\\fwd_m");

        // Incomplete OGF_TEXTURE pair fails closed even with valid shaderId.
        CHECK(!table.classifyVisual(VisualShaderRef{1u, "models\\def_m", ""}, levelShaders, sc, err));
        CHECK(err == "model_texture_list_empty");

        // Non-MODEL/MODELEbB or unknown family fails closed.
        CHECK(!table.classifyVisual(VisualShaderRef{5u, "", ""}, levelShaders, sc, err));
        CHECK(err == "model_shader_classification_missing");
        CHECK(!table.classifyVisual(VisualShaderRef{0u, "models\\unknown", "props\\box"}, levelShaders, sc, err));
        CHECK(err == "model_shader_classification_missing");
    }

    // Contradictory metadata fails closed.
    {
        MapIni bad;
        bad.modelSection("models\\c1");
        bad.data["models\\c1"]["strict_sorting"] = "true"; // priority is still 1, 0, 3
        SectionClassification sc{};
        CHECK(!classifySection(bad, "models\\c1", sc, err));
        CHECK(err == "model_blender_metadata_contradictory");

        bad.modelSection("models\\c2", "0", true);
        bad.data["models\\c2"]["alpha_ref"] = "4, 0, 255"; // forward by alpha_ref, but priority=1 & !strict
        CHECK(!classifySection(bad, "models\\c2", sc, err));
        CHECK(err == "model_blender_metadata_contradictory");

        bad.modelSection("models\\c3");
        bad.data["models\\c3"]["priority"] = "2, 0, 3"; // priority group 1 without strict_sorting
        CHECK(!classifySection(bad, "models\\c3", sc, err));
        CHECK(err == "model_blender_metadata_contradictory");

        bad.ebbSection("models\\c4", true, false);
        bad.data["models\\c4"]["priority"] = "2, 0, 3"; // alpha_blend without strict_sorting
        CHECK(!classifySection(bad, "models\\c4", sc, err));
        CHECK(err == "model_blender_metadata_contradictory");

        bad.ebbSection("models\\c5", false, true);
        bad.data["models\\c5"]["priority"] = "2, 0, 3"; // strict_sorting without alpha_blend
        CHECK(!classifySection(bad, "models\\c5", sc, err));
        CHECK(err == "model_blender_metadata_contradictory");

        // Duplicate normalized section name rejected.
        ClassificationTable dup;
        CHECK(!dup.build(bad, {"models\\c1", "MODELS\\C1"}, err));
    }

    // Verify actual shipped shaders.ltx (40 sections: 29 MODEL, 11 MODELEbB, 20 forward across both)
    // when opt-in LEVEL_MODEL_SHADER_DIR is set.
    std::string shaderDirStr;
#ifdef _MSC_VER
    char* env = nullptr;
    size_t envLen = 0;
    if (_dupenv_s(&env, &envLen, "LEVEL_MODEL_SHADER_DIR") == 0 && env) {
        shaderDirStr = env;
        std::free(env);
    }
#else
    if (const char* env = std::getenv("LEVEL_MODEL_SHADER_DIR"))
        shaderDirStr = env;
#endif
    if (!shaderDirStr.empty()) {
        const std::filesystem::path shippedPath = std::filesystem::path(shaderDirStr) / "shaders.ltx";
        if (std::filesystem::exists(shippedPath)) {
            std::ifstream in(shippedPath);
            CHECK(in.good());
            MapIni shipped;
            std::vector<std::string> sections;
            std::string curSec;
            std::string line;
            while (std::getline(in, line)) {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                const size_t scPos = line.find(';');
                if (scPos != std::string::npos)
                    line.erase(scPos);
                const std::string_view tv = detail::trimAscii(line);
                if (tv.empty())
                    continue;
                if (tv.front() == '[' && tv.back() == ']' && tv.size() >= 2) {
                    curSec = level_static_material::detail::lowerAscii(tv.substr(1, tv.size() - 2));
                    shipped.data[curSec];
                    sections.push_back(curSec);
                } else if (!curSec.empty()) {
                    const size_t eq = tv.find('=');
                    if (eq != std::string_view::npos) {
                        const std::string key = level_static_material::detail::lowerAscii(detail::trimAscii(tv.substr(0, eq)));
                        const std::string val(detail::trimAscii(tv.substr(eq + 1)));
                        shipped.data[curSec][key] = val;
                    }
                }
            }
            ClassificationTable table;
            CHECK(table.build(shipped, sections, err));
            CHECK(table.size() == 40u);
            size_t modelCount = 0;
            size_t ebbCount = 0;
            size_t forwardCount = 0;
            for (const auto& kv : table.entries()) {
                if (kv.second.scriptClass == "MODEL")
                    ++modelCount;
                else if (kv.second.scriptClass == "MODELEbB")
                    ++ebbCount;
                if (kv.second.path == RenderPath::ForwardStrictPrio1)
                    ++forwardCount;
            }
            CHECK(modelCount == 29u);
            CHECK(ebbCount == 11u);
            CHECK(forwardCount == 20u);

            const std::vector<std::string> dummyShaders = {"", "models\\lightplanes/fx\\light", "models\\window/fx\\win", "models\\model/props\\box", "models\\weapons/wpn\\ak74"};
            SectionClassification sc{};
            CHECK(table.classifyVisual(VisualShaderRef{1u, "", ""}, dummyShaders, sc, err));
            CHECK(sc.path == RenderPath::ForwardStrictPrio1 && sc.scriptClass == "MODEL");
            CHECK(table.classifyVisual(VisualShaderRef{2u, "", ""}, dummyShaders, sc, err));
            CHECK(sc.path == RenderPath::ForwardStrictPrio1 && sc.scriptClass == "MODELEbB");
            CHECK(table.classifyVisual(VisualShaderRef{3u, "", ""}, dummyShaders, sc, err));
            CHECK(sc.path == RenderPath::Deferred && sc.scriptClass == "MODEL");
            CHECK(table.classifyVisual(VisualShaderRef{4u, "", ""}, dummyShaders, sc, err));
            CHECK(sc.path == RenderPath::Deferred && sc.scriptClass == "MODELEbB");
        }
    }
}

class MapScriptSource final : public ScriptSource {
public:
    std::map<std::string, std::string> files;
    std::map<std::string, ScriptReadStatus> forcedStatus;

    ScriptReadStatus readScript(const std::string& familyUnderscore, size_t maxBytes,
                                std::string& outBytes) override {
        outBytes.clear();
        const auto stIt = forcedStatus.find(familyUnderscore);
        if (stIt != forcedStatus.end())
            return stIt->second;
        const auto it = files.find(familyUnderscore);
        if (it == files.end())
            return ScriptReadStatus::Missing;
        if (it->second.size() > maxBytes)
            return ScriptReadStatus::TooLarge;
        outBytes = it->second;
        return ScriptReadStatus::Ok;
    }
};

std::string toCrlf(std::string_view lf) {
    std::string out;
    out.reserve(lf.size() + 32);
    for (char c : lf) {
        if (c == '\n')
            out.push_back('\r');
        out.push_back(c);
    }
    return out;
}

const char* kSelflightLf =
    "function normal\t\t(shader, t_base, t_second, t_detail)\n"
    "\tshader:begin\t(\"deffer_model_flat\",\"deffer_base_flat\")\n"
    "\t\t\t: fog\t\t(false)\n"
    "\t\t\t: emissive \t(true)\n"
    "\tshader:dx10texture\t(\"s_base\",\tt_base)\n"
    "\tshader:dx10sampler\t(\"smp_base\")\n"
    "\tshader:dx10stencil\t( true, cmp_func.always, 255 , 127, stencil_op.keep, stencil_op.replace, stencil_op.keep)\n"
    "\tshader:dx10stencil_ref\t(1)\n"
    "end\n"
    "\n"
    "function l_special\t(shader, t_base, t_second, t_detail)\n"
    "\tshader:begin\t(\"deffer_model_flat\", \"accum_lamp\")\n"
    "\t\t\t: zb \t\t(true,false)\n"
    "\t\t\t: fog\t\t(false)\n"
    "\t\t\t: emissive \t(true)\n"
    "\tshader:dx10texture\t(\"s_base\",\tt_base)\n"
    "\tshader:dx10sampler\t(\"smp_base\")\n"
    "end\n";

const char* kCollimsightLf =
    "function normal(shader, t_base, t_second, t_detail)\n"
    "\tshader:begin(\"model_def_lplanes\", \"models_collimsight\")\n"
    "      : fog    \t\t(false)\n"
    "      : zb     \t\t(true,false)\n"
    "      : blend   \t(true,blend.srcalpha,blend.one)\n"
    "      : aref    \t(true,0)\n"
    "      : sorting\t\t(2, true)\n"
    "\tshader:dx10texture(\"s_base\", t_base)\n"
    "\tshader:dx10sampler(\"smp_base\")\n"
    "end\n";

const char* kCollimatorLf =
    "function normal\t\t(shader, t_base, t_second, t_detail)\n"
    "  shader:begin  \t(\"model_def_lplanes\",\"base_lplanes\")\n"
    "      : fog    \t\t(false)\n"
    "      : zb     \t\t(true,false)\n"
    "      : blend   \t(true,blend.srcalpha,blend.one)\n"
    "      : aref    \t(true,0)\n"
    "      : sorting\t\t(2, true)\n"
    "\tshader:dx10texture\t(\"s_base\",\tt_base)\n"
    "\tshader:dx10sampler\t(\"smp_base\")\n"
    "end\n";

TEST(LevelModelMaterial, ScriptPriorityOverridesBumpAndExcludesSorted2) {
    MapIni ini;
    // INI says models\selflight is MODEL (which with bump .thm would produce Bump/mode=4).
    ini.modelSection("models_selflight");
    ini.modelSection("models\\selflight");
    MapDescr descr;
    descr.bump["prop\\lamp"] = "prop\\lamp_bump";
    descr.bump["detail\\det"] = "detail\\det_bump";
    descr.materialWord["prop\\lamp"] = 2.0f;
    descr.scaleWord["prop\\lamp"] = 2.0f;
    descr.detail["prop\\lamp"] = "detail\\det";
    descr.usageMap["prop\\lamp"] = {true, true};

    MapScriptSource scripts;
    scripts.files["models_selflight"] = toCrlf(kSelflightLf); // CRLF normalized to LF
    scripts.files["models_collimsight"] = kCollimsightLf;     // script-only
    scripts.files["models_collimator"] = toCrlf(kCollimatorLf);

    VerifiedScriptMap verified;
    std::string err;
    CHECK(verifyAllowlistedScripts(scripts, verified, err));
    CHECK(verified.size() == 3u);

    ClassificationTable table;
    CHECK(table.build(ini, {"models_selflight"}, verified, err));
    CHECK(table.scriptSize() == 3u);

    const std::vector<std::string> levelShaders = {
        "",
        "models\\selflight/prop\\lamp",
        "models\\collimsight/wpn\\collim",
        "models_collimator/wpn\\collim2",
        "models_unknown/prop\\x"
    };
    SectionClassification sc{};
    CHECK(table.classifyVisual(VisualShaderRef{1u, "", ""}, levelShaders, sc, err));
    CHECK(sc.path == RenderPath::Deferred && sc.scriptClass == kLuaScriptClass);
    CHECK(table.classifyVisual(VisualShaderRef{2u, "", ""}, levelShaders, sc, err));
    CHECK(sc.path == RenderPath::ForwardStrictPrio1 && sc.scriptClass == kLuaScriptClass);
    CHECK(table.classifyVisual(VisualShaderRef{3u, "", ""}, levelShaders, sc, err));
    CHECK(sc.path == RenderPath::ForwardStrictPrio1 && sc.scriptClass == kLuaScriptClass);
    CHECK(!table.classifyVisual(VisualShaderRef{4u, "", ""}, levelShaders, sc, err));
    CHECK(err == "model_shader_classification_missing");

    // Resolver: first resolve without verified scripts -> INI + bump/detail .thm gives Mode::DetailClassic.
    Resolver r;
    RuleFlags flags{true, true};
    LiveParams live{0.02f, 0.5f};
    Resolved out;
    ResolveDiag diag;
    const ShaderEntry selfEntry = {"models\\selflight", {"prop\\lamp"}};
    CHECK(r.resolve(selfEntry, Quality::HQ, false, flags, live, descr, ini, out, err, &diag));
    CHECK(out.mode == Mode::DetailClassic);
    CHECK(diag.scriptClass == "MODEL");

    // Installing verified scripts clears cache and prioritizes .s over INI:
    // both HQ and LQ world hard-select deffer_base_flat t0 only, real material, no bump/detail/PN.
    r.setVerifiedScripts(verified);
    for (Quality q : {Quality::HQ, Quality::LQ}) {
        CHECK(r.resolve(selfEntry, q, false, flags, live, descr, ini, out, err, &diag));
        CHECK(out.mode == Mode::Flat);
        CHECK(out.psName == "deffer_base_flat");
        CHECK(out.scriptClass == kLuaScriptClass);
        CHECK(!out.tessActive);
        CHECK(out.stageNames.size() == 1u);
        CHECK(out.stageNames[0] == "prop\\lamp");
        CHECK(std::fabs(out.material - (2.0f + 0.5f) / 4.f) < 1e-6f);
        CHECK(diag.scriptClass == kLuaScriptClass);
    }

    // HUD is rejected for world-only scripts.
    CHECK(!r.resolve(selfEntry, Quality::HQ, true, flags, live, descr, ini, out, err, &diag));
    CHECK(err == "model_script_hud_unsupported");

    // Script-only forward sorted2 rejects in Resolver.
    const ShaderEntry collimEntry = {"models_collimsight", {"wpn\\collim"}};
    CHECK(!r.resolve(collimEntry, Quality::HQ, false, flags, live, descr, ini, out, err, &diag));
    CHECK(err == "model_blender_forward");
}

TEST(LevelModelMaterial, ScriptNegativesFailClosed) {
    MapIni ini;
    ini.modelSection("models_selflight");
    std::string err;
    VerifiedScriptMap verified;

    // 1. Changed script content -> fail closed (no fallback to INI).
    {
        MapScriptSource bad;
        bad.files["models_selflight"] = std::string(kSelflightLf) + "-- modified\n";
        CHECK(!verifyAllowlistedScripts(bad, verified, err));
        CHECK(err == "model_script_fingerprint_mismatch");

        ClassificationTable table;
        CHECK(!table.build(ini, {"models_selflight"}, bad, err));
        CHECK(err == "model_script_fingerprint_mismatch");
    }

    // 2. Oversized script -> fail closed.
    {
        MapScriptSource big;
        big.forcedStatus["models_collimsight"] = ScriptReadStatus::TooLarge;
        CHECK(!verifyAllowlistedScripts(big, verified, err));
        CHECK(err == "model_script_too_large");
    }

    // 3. Read error -> fail closed.
    {
        MapScriptSource rerr;
        rerr.forcedStatus["models_collimsight"] = ScriptReadStatus::ReadError;
        CHECK(!verifyAllowlistedScripts(rerr, verified, err));
        CHECK(err == "model_script_read_failed");
    }

    // 4. Missing script -> no assumption by family (script-only fails closed; INI-backed uses INI).
    {
        MapScriptSource empty;
        CHECK(verifyAllowlistedScripts(empty, verified, err));
        CHECK(verified.empty());

        ClassificationTable table;
        CHECK(table.build(ini, {"models_selflight"}, verified, err));
        SectionClassification sc{};
        const std::vector<std::string> shaders = {"", "models_collimsight/wpn\\c"};
        CHECK(!table.classifyVisual(VisualShaderRef{1u, "", ""}, shaders, sc, err));
        CHECK(err == "model_shader_classification_missing");
    }
}

TEST(LevelModelMaterial, PinnedShippedScriptsViaRoot) {
    const std::filesystem::path r3Dir =
        std::filesystem::path(g_repoRoot) / "Game" / "Resources_SoC_1.0006" / "gamedata" / "shaders" / "r3";
    if (!std::filesystem::exists(r3Dir / "models_selflight.s"))
        return; // private staged engine excludes Game resource shaders

    class DiskScriptSource final : public ScriptSource {
    public:
        explicit DiskScriptSource(std::filesystem::path dir) : dir_(std::move(dir)) {}
        ScriptReadStatus readScript(const std::string& familyUnderscore, size_t maxBytes,
                                    std::string& outBytes) override {
            outBytes.clear();
            const std::filesystem::path p = dir_ / (familyUnderscore + ".s");
            if (!std::filesystem::exists(p))
                return ScriptReadStatus::Missing;
            std::ifstream in(p, std::ios::binary | std::ios::ate);
            if (!in.good())
                return ScriptReadStatus::ReadError;
            const std::streamsize sz = in.tellg();
            if (sz <= 0)
                return ScriptReadStatus::ReadError;
            if (static_cast<size_t>(sz) > maxBytes)
                return ScriptReadStatus::TooLarge;
            in.seekg(0);
            outBytes.resize(static_cast<size_t>(sz));
            if (!in.read(outBytes.data(), sz))
                return ScriptReadStatus::ReadError;
            return ScriptReadStatus::Ok;
        }
    private:
        std::filesystem::path dir_;
    };

    DiskScriptSource disk(r3Dir);
    VerifiedScriptMap verified;
    std::string err;
    CHECK(verifyAllowlistedScripts(disk, verified, err));
    CHECK(verified.size() == 6u);
    CHECK(verified["models_selflight"] == VerifiedScriptKind::DeferredBaseFlatWorld);
    CHECK(verified["models_selflightl"] == VerifiedScriptKind::DeferredBaseFlatWorld);
    CHECK(verified["models_selflight_det"] == VerifiedScriptKind::DeferredBaseFlatWorld);
    CHECK(verified["models_collimsight"] == VerifiedScriptKind::ForwardSorted2World);
    CHECK(verified["models_collimator"] == VerifiedScriptKind::ForwardSorted2World);
    CHECK(verified["models_lightplanes"] == VerifiedScriptKind::ForwardSorted2World);
}

} // namespace
