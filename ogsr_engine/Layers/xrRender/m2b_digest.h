#pragma once
#include "../../Include/r5_diag_gate.h"
// N8 M2 2B: opt-in (-m2b_digest) canonical blender/pass metadata log, identical
// for R4, hybrid and no-legacy runs. Claude Sonnet 5.6 (Claude Code).
// Included only by dxRenderDeviceRender.cpp.

#include "ResourceManager.h"
#include "../../Include/level_model_surface.h"
#include "../../Include/shader_stage.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace m2b
{
inline bool flag(const char* token) { return r5_diag_gate::has(token); }

struct Digest
{
    std::uint64_t hash{shader_stage::kHashSeed};
    u32 passes{}, tessPairs{}, flatPairs{}, corrupt{}, missing{}, skipped{};
    u32 pnPasses{}, pnClassified{}, pnBroken{};
    bool log{true}; // false: hash only (the 2C material catalog)

    void line(const char* format, ...)
    {
        char text[1024];
        va_list args;
        va_start(args, format);
        std::vsnprintf(text, sizeof(text), format, args);
        va_end(args);
        hash = shader_stage::hashLine(hash, text);
        if (log)
            Msg("MDIGEST %s", text);
    }
};

template <class T>
const char* stageName(const T& stage)
{
    return stage._get() && stage->cName.c_str() ? stage->cName.c_str() : "-";
}

inline void digestPass(Digest& d, const char* shader, u32 element, u32 index, SPass* pass)
{
    ++d.passes;
    SHS* hs = pass->hs._get();
    SDS* ds = pass->ds._get();

    const bool hasHs = shader_stage::present(hs);
    const bool hasDs = shader_stage::present(ds);

    const auto pair = shader_stage::classifyPair(hasHs, hasDs);
    if (pair == shader_stage::Pair::Tess)
        ++d.tessPairs;
    else if (pair == shader_stage::Pair::Flat)
        ++d.flatPairs;
    else
        ++d.corrupt;

    // PN pairs, checked against the classifier the model bridge uses. A name
    // the classifier does not know is only required to carry both stages.
    const char* ps = stageName(pass->ps);
    if (std::strstr(ps, "TESS_PN"))
    {
        ++d.pnPasses;
        if (pair != shader_stage::Pair::Tess)
            ++d.pnBroken;
        const bool hands = std::strstr(ps, "_hud_") != nullptr;
        level_model_surface::Mode mode{};
        if (level_model_surface::classify(ps, hands, true, true, mode))
        {
            if (level_model_surface::classify(ps, hands, hasHs, hasDs, mode))
                ++d.pnClassified;
            else
                ++d.pnBroken;
        }
    }

    d.line("pass %s e=%u p=%u vs=%s ps=%s gs=%s hs=%s ds=%s cs=%s", shader, element, index, stageName(pass->vs), stageName(pass->ps), stageName(pass->gs),
        stageName(pass->hs), stageName(pass->ds), stageName(pass->cs));
    d.line("stages vs=%d ps=%d gs=%d hs=%d ds=%d cs=%d tess=%s", int(shader_stage::present(pass->vs._get())), int(shader_stage::present(pass->ps._get())),
        int(shader_stage::present(pass->gs._get())), int(hasHs), int(hasDs), int(shader_stage::present(pass->cs._get())), shader_stage::name(pair));

    if (pass->constants._get())
    {
        for (const auto& c : pass->constants->table)
        {
            d.line("const %s dest=%x type=%u ps=%u/%u vs=%u/%u gs=%u/%u hs=%u/%u ds=%u/%u cs=%u/%u samp=%u/%u", c->name.c_str(), c->destination, u32(c->type),
                u32(c->ps.index), u32(c->ps.cls), u32(c->vs.index), u32(c->vs.cls), u32(c->gs.index), u32(c->gs.cls), u32(c->hs.index), u32(c->hs.cls), u32(c->ds.index),
                u32(c->ds.cls), u32(c->cs.index), u32(c->cs.cls), u32(c->samp.index), u32(c->samp.cls));
        }
    }
    if (pass->T._get())
    {
        for (const auto& [stage, texture] : *pass->T)
            d.line("texture stage=%u name=%s", stage, texture._get() ? texture->cName.c_str() : "-");
    }
    if (pass->state._get())
        pass->state->state_code.for_each([&d](u32 type, u32 a, u32 b, u32 c) { d.line("state type=%u %u %u %u", type, a, b, c); });
}

// skin and hud are the model-loading options the engine sets around shader
// creation: CSkeletonX selects the skinning variant, player_hud the hand set.
inline void digestShader(Digest& d, CResourceManager& resources, const char* name, const char* textures, s32 skin, bool hud)
{
    if (!resources.HasShader(name))
    {
        ++d.missing;
        d.line("shader %s textures=%s skin=%d hud=%d status=missing", name, textures, skin, int(hud));
        return;
    }
    const u32 skips = resources.probeSkips;
    const s32 oldSkin = RImplementation.shader_option_skinning();
    const bool oldHud = RImplementation.shader_option_hud_loading();
    RImplementation.shader_option_skinning(skin);
    RImplementation.shader_option_hud_loading(hud);
    ref_shader shader;
    resources.probingShaders = true;
    shader.create(name, textures);
    resources.probingShaders = false;
    RImplementation.shader_option_skinning(oldSkin);
    RImplementation.shader_option_hud_loading(oldHud);
    if (resources.probeSkips != skips)
    {
        // A stubbed pass would not be comparable metadata: report the entry only.
        ++d.skipped;
        d.line("shader %s textures=%s skin=%d hud=%d status=skipped file=%s", name, textures, skin, int(hud), resources.probeSkippedFile.c_str());
        return;
    }
    d.line("shader %s textures=%s skin=%d hud=%d status=ok", name, textures, skin, int(hud));
    for (u32 e = 0; e < std::size(shader->E); ++e)
    {
        ShaderElement* element = shader->E[e]._get();
        if (!element)
            continue;
        for (u32 p = 0; p < element->passes.size(); ++p)
            digestPass(d, name, e, p, element->passes[p]._get());
    }
}

// Model blenders are compiled once per variant model loading can request:
// skinning 0..4, world and hand sets. The unskinned variant (-1) is added only
// for flat textures; the bumped model vertex shaders cannot compile it.
inline void digestEntry(Digest& d, CResourceManager& resources, const char* name, const char* textures, bool bumped)
{
    if (std::strncmp(name, "models\\", 7) != 0)
    {
        digestShader(d, resources, name, textures, -1, false);
        return;
    }
    if (!bumped)
        digestShader(d, resources, name, textures, -1, false);
    for (const bool hud : {false, true})
        for (s32 skin = 0; skin <= 4; ++skin)
            digestShader(d, resources, name, textures, skin, hud);
}

// Deliberate negative: a pass with a really compiled tessellation hull shader
// and the empty domain wrapper. Independent of the profile's tessellation.
inline void digestOneStagePair(Digest& d, CResourceManager& resources)
{
    const u32 skips = resources.probeSkips;
    SPass pass;
    resources.probingShaders = true;
    RImplementation.addShaderOption("TESS_PN", "1");
    pass.hs = resources._CreateHS("DX11\\tess(TESS_PN,)");
    RImplementation.clearAllShaderOptions();
    pass.ds = resources._CreateDS("null");
    resources.probingShaders = false;
    if (resources.probeSkips != skips || !shader_stage::present(pass.hs._get()))
    {
        Msg("! M2B negative stage_pair unavailable: the hull shader did not compile");
        return;
    }
    digestPass(d, "negative_one_stage", 0, 0, &pass);

    // The model bridge's classifier must refuse the same stages.
    level_model_surface::Mode mode{};
    Msg("M2B negative stage_pair hs=%d ds=%d classifier_rejects=%d", int(shader_stage::present(pass.hs._get())), int(shader_stage::present(pass.ds._get())),
        int(!level_model_surface::classify("deffer_base_bump(TESS_PN,)", false, shader_stage::present(pass.hs._get()), shader_stage::present(pass.ds._get()), mode)));
}

// Returns nullptr, or the stop site for a detected metadata fault.
inline const char* run(CResourceManager& resources, bool negativeStage)
{
    Digest d;
    d.line("begin v=1");

    xr_vector<std::pair<xr_string, std::pair<u64, u16>>> library;
    resources.LibraryEntries(library);
    std::sort(library.begin(), library.end());
    const bool tessellation = RImplementation.o.dx11_enable_tessellation;
    d.line("tessellation=%d", int(tessellation));
    d.line("library count=%u", u32(library.size()));
    for (const auto& [name, desc] : library)
        d.line("blender %s class=%016llx version=%u", name.c_str(), static_cast<unsigned long long>(desc.first), u32(desc.second));

    // Present in both the vanilla shaders.xr and the SoC-based shaders.ltx.
    const char* required = nullptr;
    for (const char* name : {"default", "def_shaders\\def_vertex", "def_shaders\\def_aref", "models\\model"})
    {
        if (std::none_of(library.begin(), library.end(), [name](const auto& entry) { return entry.first == name; }))
        {
            required = "blender_missing";
            d.line("error required_blender_missing %s", name);
        }
    }

    constexpr const char* kPlain = "$null,$null,$null,$null";
    static constexpr const char* kShaders[] = {"default", "def_shaders\\def_vertex", "def_shaders\\def_aref", "def_shaders\\def_trans", "def_shaders\\def_trans_v",
        "flora\\leaf_wave", "flora\\trunk_wave", "details\\blend", "details\\set", "models\\model", "models\\model_aref", "models\\model_pn", "models\\selflight",
        "models\\lightplanes", "models\\xlens", "effects\\sun", "effects\\rain", "effects\\rain_splash", "effects\\lightning", "effects\\wallmarkblend",
        "effects\\water", "particles\\blend", "hud\\default", "editor\\wire", "editor\\selection", "levels\\escape_asfalt", "skybox", "clouds", "portal"};

    // A missing required blender would FATAL inside the compile path.
    if (!required)
    {
        for (const char* name : kShaders)
            digestEntry(d, resources, name, kPlain, false);

        // Bumped base textures reach the detail, steep and tessellation paths.
        xr_vector<shared_str> bumped;
        resources.m_textures_description.ListBumped(bumped);
        shared_str plainBump, detailBump;
        for (const auto& texture : bumped)
        {
            LPCSTR detail{};
            shared_str& slot = resources.m_textures_description.GetDetailTexture(texture, detail) ? detailBump : plainBump;
            if (!slot.size())
                slot = texture;
            if (plainBump.size() && detailBump.size())
                break;
        }
        for (const shared_str& texture : {plainBump, detailBump})
        {
            if (!texture.size())
                continue;
            string_path textures;
            xr_sprintf(textures, "%s,$null,$null,$null", texture.c_str());
            // *_pn and *_hm carry the library's tessellation token.
            for (const char* name : {"default", "def_shaders\\def_vertex", "default_pn", "def_shaders\\def_vertex_pn", "default_hm", "models\\model", "models\\model_pn"})
                digestEntry(d, resources, name, textures, true);
        }
    }

    if (negativeStage)
        digestOneStagePair(d, resources);

    Msg("MDIGEST summary passes=%u tess_pairs=%u flat_pairs=%u corrupt_pairs=%u missing_shaders=%u skipped_shaders=%u", d.passes, d.tessPairs, d.flatPairs, d.corrupt, d.missing,
        d.skipped);
    Msg("MDIGEST pn tessellation=%d passes=%u classified=%u broken=%u", int(tessellation), d.pnPasses, d.pnClassified, d.pnBroken);
    Msg("MDIGEST end passes=%u hash=%016llx", d.passes, static_cast<unsigned long long>(d.hash));

    if (required)
        return required;
    if (d.corrupt)
        return "stage_pair";
    // With tessellation on, the run must have seen a real, classified PN pair.
    if (tessellation && (d.pnClassified == 0 || d.pnBroken != 0))
        return "pn_pair";
    return nullptr;
}
} // namespace m2b
