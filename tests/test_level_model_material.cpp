#include "mini_test.h"

#include "../ogsr_engine/Include/level_model_material.h"

#include <cmath>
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
// Synthetic shaders.ltx sections and a synthetic texture description manager stand
// in for the shipped files; every one of the 9 level_model_surface::classify variants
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
        s["alpha_channel"] = alpha ? "true" : "false";
        s["alpha_ref"] = "32, 0, 255";
        s["tessellation"] = tess;
        s["strict_sorting"] = "false";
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
        other.data["deffer_other"]["class"] = "MODELEbB";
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

} // namespace
