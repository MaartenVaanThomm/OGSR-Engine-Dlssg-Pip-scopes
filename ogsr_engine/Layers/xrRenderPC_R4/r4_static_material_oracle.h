#pragma once
// Matched R4 oracle for the Vulkan static material resolver (N7 M1). This
// header is compiled ONLY in R4 diagnostic builds with real renderer types
// (after stdafx.h / r4.h); the Vulkan resolver itself never includes it. It
// reuses the DX12 N7 M1 load side vendored verbatim at fcef15e26
// (level_gloss_loader_dx12_oracle.h, original author credits preserved) plus
// the real SPass structure to check what the Vulkan resolver reconstructed:
//
//  * oracleCheckVariant(): the reconstructed PS name and the COMPLETE sparse
//    pixel stage set against the real pass of the same shader id and quality.
//    The real SPass::T holds only the texture resources the compiled PS
//    reflects, keyed by HLSL register (CTexture::rstPixel + t#), and the
//    reconstructed variant lists exactly those; the check requires the same
//    set of pixel stages, one entry per stage, each with the same normalized
//    name, and every stage the binding consumes (level_static_material::
//    consumedStages) among them. Vertex/geometry/hull/domain stages (indices
//    from CTexture::rstVertex up) are ignored. Null passes, null T lists,
//    null textures and null names fail with a tag, never dereference.
//  * oracleCompareBinding(): a Vulkan binding against the real
//    level_gloss_loader::bind() result field by field, images compared through
//    the two catalogs' names (ids may legitimately differ between the R4 and
//    the Vulkan catalog; the names may not).
//  * oracleCheckAll(): every Opaque shader id in both qualities: variant check,
//    real bind, binding comparison with the same live console values, and the
//    reverse direction (a pass the real loader would classify while the Vulkan
//    resolver says Extra/Unsupported is reported, never silently accepted).
//
// oracleLoad() collects the real R4 pass-0 inventory into the texture catalog
// (level_gloss_loader::load); oracleBind() resolves one live SPass.
//
// Author: Mistral Vibe (mistral-large-4-0), 14 December 2026 (first version).
// Repaired and extended by Claude Sonnet 5.5 (claude-sonnet-5-5), 14 December
// 2026: sparse stage-set comparison, consumed-index checks, null guards,
// binding comparison and whole-inventory check.
// DX12 N7 M1 reference implementation by Muse Spark (Meta MSL, T3 Code),
// vendored unchanged from fcef15e26.

#if defined(OGSR_R4_STATIC_MATERIAL_ORACLE)

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "../../Include/level_static_material.h"
#include "level_gloss_loader_dx12_oracle.h"
#include "../xrRender/ResourceManager.h"

namespace r4_static_material_oracle {

// Real R4 shader inventory -> gloss load (level_gloss_loader::load). Returns
// false on the loader poison; state is cleared by the loader itself.
inline bool oracleLoad(const xr_vector<ref_shader>& shaders) {
    return level_gloss_loader::load(shaders);
}

inline void oracleUnload() { level_gloss_loader::unload(); }

// Real live pass -> Binding (level_gloss_loader::bind). Silent, fail-closed.
inline bool oracleBind(SPass* pass, level_gloss::Binding& out) {
    return level_gloss_loader::bind(pass, out);
}

// The console values level_gloss_loader::bind reads on every call, in the
// form the Vulkan resolver takes them, so both sides bind with the same live
// state.
inline level_static_material::LiveParams oracleLiveParams() {
    level_static_material::LiveParams live;
    live.floraDry = ps_ssfx_florafixes_1.z;
    live.floraWet = ps_ssfx_florafixes_1.w;
    live.parallaxHeight = ps_r2_df_parallax_h;
    live.pom[0] = ps_ssfx_pom.x;
    live.pom[1] = ps_ssfx_pom.y;
    live.pom[2] = ps_ssfx_pom.z;
    live.pom[3] = ps_ssfx_pom.w;
    live.steepParallaxActive = ps_r2_ls_flags.test(R2FLAG_STEEP_PARALLAX);
    live.pomRefine = ps_ssfx_pom_refine != 0;
    return live;
}

// Finds the real pass-0 SPass of one shader id and quality element
// (E[0]=HQ, E[1]=LQ, priority/2==0 filter exactly as the loader). Null on
// anything unexpected.
inline SPass* oraclePass(const xr_vector<ref_shader>& shaders, uint32_t shaderId,
                         level_static_material::Quality quality) {
    if (shaderId >= shaders.size() || !shaders[shaderId]._get())
        return nullptr;
    const Shader* shader = shaders[shaderId]._get();
    const uint32_t e = quality == level_static_material::Quality::HQ ? 0u : 1u;
    if (!shader->E[e]._get())
        return nullptr;
    const ShaderElement* element = shader->E[e]._get();
    if (element->flags.iPriority / 2u != 0u || element->passes.empty() || !element->passes[0]._get())
        return nullptr;
    return element->passes[0]._get();
}

// The real pass's reflected PIXEL stage set: register -> normalized texture
// name. Fails (false, error set) on a null T list, a null texture or name, an
// empty normalized name, or two entries on one stage.
inline bool oracleRealStages(const SPass* pass, std::map<uint32_t, std::string>& out, std::string& error) {
    out.clear();
    if (pass == nullptr || !pass->T._get()) {
        error = "oracle_pass_textures_missing";
        return false;
    }
    for (const auto& entry : *pass->T) {
        if (entry.first >= static_cast<u32>(CTexture::rstVertex))
            continue; // vertex, geometry, hull, domain, compute stage
        const CTexture* tex = entry.second._get();
        if (tex == nullptr || tex->cName.c_str() == nullptr) {
            error = "oracle_stage_null stage=" + std::to_string(entry.first);
            out.clear();
            return false;
        }
        const std::string name = level_gloss_loader::normalizeName(tex->cName.c_str());
        if (name.empty()) {
            error = "oracle_stage_name_empty stage=" + std::to_string(entry.first);
            out.clear();
            return false;
        }
        if (!out.emplace(entry.first, name).second) {
            error = "oracle_stage_duplicate stage=" + std::to_string(entry.first);
            out.clear();
            return false;
        }
    }
    return true;
}

// Checks one Vulkan-reconstructed variant against the real R4 pass: PS name
// equality, then the sparse pixel stage set (same registers, same normalized
// names, nothing extra on either side) and finally that every stage the
// binding consumes is one of them. Returns false on any mismatch or missing
// real pass; never falls back.
inline bool oracleCheckVariant(const xr_vector<ref_shader>& shaders, uint32_t shaderId,
                               const level_static_material::Variant& variant, std::string& error) {
    SPass* pass = oraclePass(shaders, shaderId, variant.quality);
    if (!pass || !pass->ps._get() || !pass->ps->cName.c_str()) {
        error = "oracle_pass_missing";
        return false;
    }
    if (variant.psName != pass->ps->cName.c_str()) {
        error = "oracle_ps_mismatch ps=" + variant.psName + " real=" + pass->ps->cName.c_str();
        return false;
    }
    std::map<uint32_t, std::string> real;
    if (!oracleRealStages(pass, real, error))
        return false;
    if (real.size() != variant.stages.size()) {
        error = "oracle_stage_count vk=" + std::to_string(variant.stages.size()) +
                " real=" + std::to_string(real.size());
        return false;
    }
    for (const level_static_material::Stage& stage : variant.stages) {
        const auto found = real.find(stage.stage);
        if (found == real.end()) {
            error = "oracle_stage_missing stage=" + std::to_string(stage.stage);
            return false;
        }
        if (found->second != stage.name) {
            error = "oracle_stage_mismatch stage=" + std::to_string(stage.stage) + " vk=" + stage.name +
                    " real=" + found->second;
            return false;
        }
    }
    level_static_material::Consumed consumed[8];
    const size_t count = level_static_material::consumedStages(variant, consumed);
    for (size_t i = 0; i < count; ++i)
        if (real.find(consumed[i].stage) == real.end()) {
            error = "oracle_consumed_missing stage=" + std::to_string(consumed[i].stage);
            return false;
        }
    // The s_base texture the engine reads m_material (apply_lmaterial) and
    // m_detail_scale from is the pixel stage 0 texture of the real pass.
    const CTexture* base = nullptr;
    if (level_gloss_loader::detail::findStage(pass, 0, base) != level_gloss_loader::detail::StageError::None ||
        base == nullptr) {
        error = "oracle_base_missing";
        return false;
    }
    float material = 0.f;
    std::string materialError;
    if (!level_view::selectStaticMaterial(pass->ps->cName.c_str(), base->m_material, material, materialError)) {
        error = "oracle_material_" + materialError;
        return false;
    }
    if (material != variant.material) {
        error = "oracle_material_mismatch vk=" + std::to_string(variant.material) + " real=" + std::to_string(material);
        return false;
    }
    if (base->m_detail_scale != variant.baseScale) {
        error = "oracle_base_scale_mismatch vk=" + std::to_string(variant.baseScale) +
                " real=" + std::to_string(base->m_detail_scale);
        return false;
    }
    return true;
}

inline std::string oracleName(const std::vector<std::string>& names, uint32_t id) {
    if (id == level_gloss::unused)
        return std::string("<unused>");
    if (id >= names.size())
        return std::string("<out of range>");
    return names[id];
}

// Compares a Vulkan binding with the real loader's binding field by field.
// Image ids are compared through the owning catalogs' name lists; scalars
// compare exactly (both sides read the same console values and the same
// description scale).
inline bool oracleCompareBinding(const level_gloss::Binding& vk, const std::vector<std::string>& vkNames,
                                 const level_gloss::Binding& real, const std::vector<std::string>& realNames,
                                 std::string& error) {
    const auto fail = [&](const char* what) {
        error = std::string("oracle_binding_") + what;
        return false;
    };
    if (vk.mode != real.mode)
        return fail("mode");
    for (uint32_t slot = 0; slot < 4; ++slot)
        if (oracleName(vkNames, vk.images[slot]) != oracleName(realNames, real.images[slot]))
            return fail("image");
    if (oracleName(vkNames, vk.foliageNormal) != oracleName(realNames, real.foliageNormal))
        return fail("foliage_normal");
    if (oracleName(vkNames, vk.detailImage) != oracleName(realNames, real.detailImage))
        return fail("detail_image");
    if (oracleName(vkNames, vk.detailCorrection) != oracleName(realNames, real.detailCorrection))
        return fail("detail_correction");
    if (oracleName(vkNames, vk.heightImage) != oracleName(realNames, real.heightImage))
        return fail("height_image");
    if (vk.scale != real.scale)
        return fail("scale");
    if (vk.dry != real.dry || vk.wet != real.wet)
        return fail("dry_wet");
    if (vk.flatDetailScale != real.flatDetailScale)
        return fail("flat_detail_scale");
    if (vk.parallax != real.parallax)
        return fail("parallax");
    if (vk.parallaxHeight != real.parallaxHeight)
        return fail("parallax_height");
    for (uint32_t i = 0; i < 4; ++i)
        if (vk.pom[i] != real.pom[i])
            return fail("pom");
    return true;
}

struct Report {
    uint32_t checked = 0;          // opaque shader x quality combinations compared
    uint32_t matched = 0;
    uint32_t mismatched = 0;
    uint32_t realClassifiedVkNot = 0; // real pass classifies, the resolver says Extra/Unsupported
    std::vector<std::string> first; // first few error lines, "shader=<id> hq|lq <tag>"
};

inline void oracleNote(Report& report, uint32_t shaderId, level_static_material::Quality q, const std::string& tag) {
    if (report.first.size() < 16)
        report.first.push_back("shader=" + std::to_string(shaderId) +
                               (q == level_static_material::Quality::HQ ? " hq " : " lq ") + tag);
}

// Whole-inventory comparison. vkNames is the Vulkan level texture catalog
// (level_texture::Catalog::names after init), realNames the R4 catalog the
// oracleLoad() appended to. The caller owns both and the live parameters.
inline Report oracleCheckAll(const xr_vector<ref_shader>& shaders, const level_static_material::Resolver& resolver,
                             const level_static_material::LiveParams& live, const std::vector<std::string>& vkNames,
                             const std::vector<std::string>& realNames) {
    Report report;
    for (uint32_t shaderId = 0; shaderId < resolver.entries.size(); ++shaderId) {
        const level_static_material::Resolved& entry = resolver.entries[shaderId];
        for (const level_static_material::Quality q :
             {level_static_material::Quality::HQ, level_static_material::Quality::LQ}) {
            SPass* pass = oraclePass(shaders, shaderId, q);
            if (entry.disp != level_static_material::Disposition::Opaque) {
                level_gloss::Binding probe{};
                if (pass != nullptr && pass->ps._get() && pass->ps->cName.c_str() != nullptr &&
                    oracleBind(pass, probe)) {
                    ++report.realClassifiedVkNot;
                    oracleNote(report, shaderId, q, "real_classified_vulkan_not_opaque");
                }
                continue;
            }
            ++report.checked;
            const level_static_material::Variant& variant =
                q == level_static_material::Quality::HQ ? entry.hq : entry.lq;
            std::string error;
            if (!oracleCheckVariant(shaders, shaderId, variant, error)) {
                ++report.mismatched;
                oracleNote(report, shaderId, q, error);
                continue;
            }
            level_gloss::Binding vk{};
            const level_static_material::Status status = resolver.binding(shaderId, q, live, vk);
            level_gloss::Binding real{};
            const bool realOk = oracleBind(pass, real);
            if (status != level_static_material::Status::Ok || !realOk) {
                // Both must agree on failing too (for example Steep without the flag).
                if (status == level_static_material::Status::Ok || realOk) {
                    ++report.mismatched;
                    oracleNote(report, shaderId, q,
                               std::string("bind_disagree vk=") + level_static_material::statusName(status) +
                                   " real=" + (realOk ? "ok" : "fail"));
                } else {
                    ++report.matched;
                }
                continue;
            }
            if (!oracleCompareBinding(vk, vkNames, real, realNames, error)) {
                ++report.mismatched;
                oracleNote(report, shaderId, q, error);
                continue;
            }
            ++report.matched;
        }
    }
    return report;
}

} // namespace r4_static_material_oracle

#endif // OGSR_R4_STATIC_MATERIAL_ORACLE
