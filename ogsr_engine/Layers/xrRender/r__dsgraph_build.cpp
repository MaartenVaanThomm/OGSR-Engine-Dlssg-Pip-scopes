#include "stdafx.h"

#include "../../xr_3da/fmesh.h"
#include "../../xr_3da/irenderable.h"
#include "../../xr_3da/CustomHUD.h"
#include "../../xr_3da/xr_object.h"

#include "fhierrarhyvisual.h"
#include "../../xrGame/ImmersionReplay.h"
#include "SkeletonCustom.h"
#include "flod.h"
#include "particlegroup.h"
#include "FTreeVisual.h"
#include "PipEyecup.h"
#include "../xr_3da/x_ray.h"

using namespace R_dsgraph;

//u32 mapNormalItems::instance_cnt = 0;
//u32 mapMatrixItems::instance_cnt = 0;

// Static geometry optimization
#define O_S_L1_S_LOW 10.f // geometry 3d volume size
#define O_S_L1_D_LOW 150.f // distance, after which it is not rendered
#define O_S_L2_S_LOW 100.f
#define O_S_L2_D_LOW 200.f
#define O_S_L3_S_LOW 500.f
#define O_S_L3_D_LOW 250.f
#define O_S_L4_S_LOW 2500.f
#define O_S_L4_D_LOW 350.f
#define O_S_L5_S_LOW 7000.f
#define O_S_L5_D_LOW 400.f

#define O_S_L1_S_MED 25.f
#define O_S_L1_D_MED 50.f
#define O_S_L2_S_MED 200.f
#define O_S_L2_D_MED 150.f
#define O_S_L3_S_MED 1000.f
#define O_S_L3_D_MED 200.f
#define O_S_L4_S_MED 2500.f
#define O_S_L4_D_MED 300.f
#define O_S_L5_S_MED 7000.f
#define O_S_L5_D_MED 400.f

#define O_S_L1_S_HII 50.f
#define O_S_L1_D_HII 50.f
#define O_S_L2_S_HII 400.f
#define O_S_L2_D_HII 150.f
#define O_S_L3_S_HII 1500.f
#define O_S_L3_D_HII 200.f
#define O_S_L4_S_HII 5000.f
#define O_S_L4_D_HII 300.f
#define O_S_L5_S_HII 20000.f
#define O_S_L5_D_HII 350.f

#define O_S_L1_S_ULT 50.f
#define O_S_L1_D_ULT 35.f
#define O_S_L2_S_ULT 500.f
#define O_S_L2_D_ULT 125.f
#define O_S_L3_S_ULT 1750.f
#define O_S_L3_D_ULT 175.f
#define O_S_L4_S_ULT 5250.f
#define O_S_L4_D_ULT 250.f
#define O_S_L5_S_ULT 25000.f
#define O_S_L5_D_ULT 300.f


constexpr Fvector4 o_optimize_static_l1_dist{O_S_L1_D_LOW, O_S_L1_D_MED, O_S_L1_D_HII, O_S_L1_D_ULT};
constexpr Fvector4 o_optimize_static_l1_size{O_S_L1_S_LOW, O_S_L1_S_MED, O_S_L1_S_HII, O_S_L1_S_ULT};
constexpr Fvector4 o_optimize_static_l2_dist{O_S_L2_D_LOW, O_S_L2_D_MED, O_S_L2_D_HII, O_S_L2_D_ULT};
constexpr Fvector4 o_optimize_static_l2_size{O_S_L2_S_LOW, O_S_L2_S_MED, O_S_L2_S_HII, O_S_L2_S_ULT};
constexpr Fvector4 o_optimize_static_l3_dist{O_S_L3_D_LOW, O_S_L3_D_MED, O_S_L3_D_HII, O_S_L3_D_ULT};
constexpr Fvector4 o_optimize_static_l3_size{O_S_L3_S_LOW, O_S_L3_S_MED, O_S_L3_S_HII, O_S_L3_S_ULT};
constexpr Fvector4 o_optimize_static_l4_dist{O_S_L4_D_LOW, O_S_L4_D_MED, O_S_L4_D_HII, O_S_L4_D_ULT};
constexpr Fvector4 o_optimize_static_l4_size{O_S_L4_S_LOW, O_S_L4_S_MED, O_S_L4_S_HII, O_S_L4_S_ULT};
constexpr Fvector4 o_optimize_static_l5_dist{O_S_L5_D_LOW, O_S_L5_D_MED, O_S_L5_D_HII, O_S_L5_D_ULT};
constexpr Fvector4 o_optimize_static_l5_size{O_S_L5_S_LOW, O_S_L5_S_MED, O_S_L5_S_HII, O_S_L5_S_ULT};

#define BASE_FOV 67.f

extern float ps_r__LOD_k;

float r_ssaDISCARD;
float r_ssaLOD_A, r_ssaLOD_B;
float r_ssaGLOD_start, r_ssaGLOD_end;
float r_ssaHZBvsTEX;

// Aproximate, adjusted by fov, distance from camera to position (For right work when looking though binoculars and scopes)
namespace
{
IC float GetDistFromCamera(const Fvector& from_position)
{
    const float distance = Device.vCameraPosition.distance_to(from_position);
    const float fov_K = BASE_FOV / Device.fFOV;
    const float adjusted_distane = distance / fov_K;

    return adjusted_distane;
}

IC bool IsValuableToRender(dxRender_Visual* pVisual, const bool sm, const bool ignore_optimize = false)
{
    if (ignore_optimize)
        return true;

    if (opt_static_geom >= 1)
    {
        const float sphere_volume = pVisual->getVisData().sphere.volume();

        const float adjusted_distance = GetDistFromCamera(pVisual->getVisData().sphere.P);

        if (sm && opt_shadow_geom) // Highest cut off for shadow map
        {
            if (sphere_volume < 50000.f && adjusted_distance > ps_ssfx_shadow_cascades.z)
                // don't need geometry behind the farest sun shadow cascade
                return false;

            if ((sphere_volume < o_optimize_static_l1_size.z) && (adjusted_distance > o_optimize_static_l1_dist.z))
                return false;
            else if ((sphere_volume < o_optimize_static_l2_size.z) && (adjusted_distance > o_optimize_static_l2_dist.z))
                return false;
            else if ((sphere_volume < o_optimize_static_l3_size.z) && (adjusted_distance > o_optimize_static_l3_dist.z))
                return false;
            else if ((sphere_volume < o_optimize_static_l4_size.z) && (adjusted_distance > o_optimize_static_l4_dist.z))
                return false;
            else if ((sphere_volume < o_optimize_static_l5_size.z) && (adjusted_distance > o_optimize_static_l5_dist.z))
                return false;

            return true;
        }

        {
            if (pVisual->Type == MT_LOD || pVisual->Type == MT_TREE_PM || pVisual->Type == MT_TREE_ST)
                return true;

            if (opt_static_geom == 2)
            {
                if ((sphere_volume < o_optimize_static_l1_size.y) && (adjusted_distance > o_optimize_static_l1_dist.y))
                    return false;
                else if ((sphere_volume < o_optimize_static_l2_size.y) && (adjusted_distance > o_optimize_static_l2_dist.y))
                    return false;
                else if ((sphere_volume < o_optimize_static_l3_size.y) && (adjusted_distance > o_optimize_static_l3_dist.y))
                    return false;
                else if ((sphere_volume < o_optimize_static_l4_size.y) && (adjusted_distance > o_optimize_static_l4_dist.y))
                    return false;
                else if ((sphere_volume < o_optimize_static_l5_size.y) && (adjusted_distance > o_optimize_static_l5_dist.y))
                    return false;
            }
            else if (opt_static_geom == 3)
            {
                if ((sphere_volume < o_optimize_static_l1_size.z) && (adjusted_distance > o_optimize_static_l1_dist.z))
                    return false;
                else if ((sphere_volume < o_optimize_static_l2_size.z) && (adjusted_distance > o_optimize_static_l2_dist.z))
                    return false;
                else if ((sphere_volume < o_optimize_static_l3_size.z) && (adjusted_distance > o_optimize_static_l3_dist.z))
                    return false;
                else if ((sphere_volume < o_optimize_static_l4_size.z) && (adjusted_distance > o_optimize_static_l4_dist.z))
                    return false;
                else if ((sphere_volume < o_optimize_static_l5_size.z) && (adjusted_distance > o_optimize_static_l5_dist.z))
                    return false;
            }
            else if (opt_static_geom == 4)
            {
                if ((sphere_volume < o_optimize_static_l1_size.w) && (adjusted_distance > o_optimize_static_l1_dist.w))
                    return false;
                else if ((sphere_volume < o_optimize_static_l2_size.w) && (adjusted_distance > o_optimize_static_l2_dist.w))
                    return false;
                else if ((sphere_volume < o_optimize_static_l3_size.w) && (adjusted_distance > o_optimize_static_l3_dist.w))
                    return false;
                else if ((sphere_volume < o_optimize_static_l4_size.w) && (adjusted_distance > o_optimize_static_l4_dist.w))
                    return false;
                else if ((sphere_volume < o_optimize_static_l5_size.w) && (adjusted_distance > o_optimize_static_l5_dist.w))
                    return false;
            }
            else
            {
                if ((sphere_volume < o_optimize_static_l1_size.x) && (adjusted_distance > o_optimize_static_l1_dist.x))
                    return false;
                else if ((sphere_volume < o_optimize_static_l2_size.x) && (adjusted_distance > o_optimize_static_l2_dist.x))
                    return false;
                else if ((sphere_volume < o_optimize_static_l3_size.x) && (adjusted_distance > o_optimize_static_l3_dist.x))
                    return false;
                else if ((sphere_volume < o_optimize_static_l4_size.x) && (adjusted_distance > o_optimize_static_l4_dist.x))
                    return false;
                else if ((sphere_volume < o_optimize_static_l5_size.x) && (adjusted_distance > o_optimize_static_l5_dist.x))
                    return false;
            }
        }
    }

    return true;
}

ICF float CalcSSA(float& dist_sqr, const Fvector& C, const float R)
{
    dist_sqr = Device.vCameraPosition.distance_to_sqr(C) + EPS;
    return R / dist_sqr;
}
ICF float CalcHudSSA(float& dist_sqr, const Fvector& C, dxRender_Visual* V)
{
    const float R = V->getVisData().sphere.R /* + 0*/;
    dist_sqr = Fvector{}.distance_to_sqr(C) + EPS;
    return R / dist_sqr;
}
// Stable across launches: data from the level and model files, object ids.
u64 VisualId(dxRender_Visual* visual)
{
    const vis_data& v = visual->getVisData();
    u64 id = visdigest::mix(visual->getType(), visdigest::text(visual->getDebugName().c_str()));
    id = visdigest::mix(id, visdigest::bits(v.sphere.R));
    id = visdigest::mix(id, visdigest::bits(v.sphere.P.x));
    id = visdigest::mix(id, visdigest::bits(v.sphere.P.y));
    return visdigest::mix(id, visdigest::bits(v.sphere.P.z));
}

// The part of an item line after " @ ": provenance, not compared by identity.
void AppendWalk(char* item, size_t size, const R_dsgraph_structure& graph)
{
    const visdigest::Walk& w = graph.vis_walk;
    const size_t used = std::strlen(item);
    const u64 face = graph.phase == CRender::PHASE_NORMAL ? 0 : graph.vis_shadow.face.id;
    if (!w.valid)
        std::snprintf(item + used, size - used, " @ ctx=%u sector=-1 face=%016llx", graph.context_id, face);
    else
        std::snprintf(item + used, size - used,
            " @ ctx=%u sector=%d reached=%d nfr=%u traversed=%d dist=%.2f W=%.3f,%.3f,%.3f walk=%d cur=%d face=%016llx",
            graph.context_id, w.sector, w.reached, w.frustums, w.traversed, w.dist, w.x, w.y, w.z, w.walk, w.current,
            face);
}

// -r5_vis_ids: what one recorded visual is.
void NoteItem(const R_dsgraph_structure& structure, visdigest::Graph& graph, const char* kind, u64 id,
    dxRender_Visual* visual, const CObject* object)
{
    const vis_data& v = visual->getVisData();
    char item[768];
    std::snprintf(item, sizeof(item), "kind=%s id=%016llx obj=%d type=%u R=%.3f P=%.3f,%.3f,%.3f name=%s shader=%s owner=%s",
        kind, id, object ? int(object->ID()) : -1, visual->getType(), v.sphere.R, v.sphere.P.x, v.sphere.P.y,
        v.sphere.P.z, visual->getDebugName().c_str(),
        visual->shader._get() ? visual->shader->dbg_shader_name.c_str() : "-",
        object ? object->cNameSect_str() : "-");
    AppendWalk(item, sizeof(item), structure);
    graph.items.emplace_back(item);
}

visdigest::Graph& DigestGraph(R_dsgraph_structure& graph)
{
    return graph.phase == CRender::PHASE_NORMAL ? graph.vis : graph.vis_shadow;
}

// Only the camera view and shadow graphs are recorded.
bool Recorded(const R_dsgraph_structure& graph) { return graph.phase != CRender::PHASE_NORMAL || graph.main_pass; }

// Called where a visual enters a draw list, after every rejection. False: the
// -r5_vis_digest_neg negative takes this one, and it must not be listed.
bool RecordStatic(R_dsgraph_structure& graph, dxRender_Visual* visual)
{
    if (!visdigest::mode() || !Recorded(graph))
        return true;
    if (visdigest::mode() == 2 && graph.phase == CRender::PHASE_NORMAL && !graph.vis.dropped)
    {
        graph.vis.dropped = true;
        return false;
    }
    const u64 id = VisualId(visual);
    DigestGraph(graph).statics.add(id);
    if (visdigest::wantsItems(ImmersionReplay::PlayFrameIndex()))
        NoteItem(graph, DigestGraph(graph), "static", id, visual, nullptr);
    return true;
}

// -r5_somit: true when this shadow caster is the chosen one and current, so its
// submission is skipped. Every match in a playback frame is noted either way.
bool OmitCaster(R_dsgraph_structure& graph, u64 id, const CObject* object)
{
    const visdigest::Options& options = visdigest::options();
    if (!options.omit || graph.phase == CRender::PHASE_NORMAL || id != options.omitId ||
        ImmersionReplay::PlayFrameIndex() < 0)
        return false;
    char face[24]{};
    if (graph.vis_shadow.face.id)
        std::snprintf(face, sizeof(face), "%016llx", graph.vis_shadow.face.id);
    const char* const light = face[0] ? face : graph.vis_shadow.label;
    if (_stricmp(light, options.omitLight) != 0)
        return false;
    char note[160];
    std::snprintf(note, sizeof(note), "id=%016llx obj=%d skipped=%d why=%s", id, object ? int(object->ID()) : -1,
        graph.walk_current ? 1 : 0, graph.walk_current ? "omitted" : "not_current");
    graph.vis_shadow.omits.emplace_back(note);
    return graph.walk_current;
}

// False: -r5_somit takes this visual; it must not be listed or submitted.
bool RecordDynamic(R_dsgraph_structure& graph, IRenderable* root, dxRender_Visual* visual)
{
    if (!visdigest::mode() || !Recorded(graph))
        return true;
    const u32 type = visual->getType();
    if (type == MT_PARTICLE_EFFECT || type == MT_PARTICLE_GROUP)
    {
        ++DigestGraph(graph).particles;
        return true;
    }
    const CObject* const object = dynamic_cast<CObject*>(root);
    const u64 id = visdigest::mix(object ? object->ID() : 0xffffffffu, VisualId(visual));
    if (OmitCaster(graph, id, object))
        return false;
    DigestGraph(graph).dynamics.add(id);
    if (visdigest::wantsItems(ImmersionReplay::PlayFrameIndex()))
        NoteItem(graph, DigestGraph(graph), "dynamic", id, visual, object);
    return true;
}
} // namespace

void R_dsgraph_structure::vis_at(IRender_Sector::sector_id_t sector_id, IRenderable* renderable)
{
    vis_walk = {};
    if (!visdigest::mode() || !renderable || !visdigest::wantsItems(ImmersionReplay::PlayFrameIndex()))
        return;
    vis_walk.valid = true;
    vis_walk.traversed = PortalTraverser.frame() == Device.dwFrame;
    if (sector_id != IRender_Sector::INVALID_SECTOR_ID)
    {
        const auto* const sector = sector_portals_structure.Sectors.at(sector_id);
        vis_walk.sector = int(sector_id);
        vis_walk.reached = PortalTraverser.marker() == sector->r_marker;
        vis_walk.frustums = u32(sector->r_frustums.size());
    }
    if (phase != CRender::PHASE_NORMAL)
    {
        vis_walk.walk = walk_traversed;
        vis_walk.current = walk_traversed && vis_walk.reached;
    }
    Fvector pos;
    renderable->renderable.xform.transform_tiny(pos, renderable->renderable.visual->getVisData().sphere.P);
    vis_walk.dist = Device.vCameraPosition.distance_to(pos);
    vis_walk.x = pos.x;
    vis_walk.y = pos.y;
    vis_walk.z = pos.z;
}

// An object the walk met and did not hand to renderable_Render. Never hashed.
void R_dsgraph_structure::vis_reject(const char* why, IRender_Sector::sector_id_t sector_id, IRenderable* renderable)
{
    if (!visdigest::mode() || !Recorded(*this) || !renderable || !renderable->renderable.visual ||
        !visdigest::wantsItems(ImmersionReplay::PlayFrameIndex()))
        return;
    vis_at(sector_id, renderable);
    const CObject* const object = dynamic_cast<CObject*>(renderable);
    char item[768];
    std::snprintf(item, sizeof(item), "kind=reject why=%s obj=%d name=%s owner=%s", why,
        object ? int(object->ID()) : -1, renderable->renderable.visual->getDebugName().c_str(),
        object ? object->cNameSect_str() : "-");
    AppendWalk(item, sizeof(item), *this);
    DigestGraph(*this).items.emplace_back(item);
    vis_walk = {};
}

void R_dsgraph_structure::r_dsgraph_insert_dynamic(IRenderable* root, dxRender_Visual* pVisual, Fmatrix& xform, Fvector& center)
{
    if (pVisual->getVisData().marker[context_id] == marker)
        return;
    pVisual->getVisData().marker[context_id] = marker;

    //ZoneScoped;

    float dist_sqr;
    float SSA;
    if (root && root->renderable_HUD())
        SSA = CalcHudSSA(dist_sqr, center, pVisual);
    else
        SSA = CalcSSA(dist_sqr, center, pVisual->getVisData().sphere.R /*+ 0*/);

    if (SSA <= r_ssaDISCARD)
        return;

    // Distortive geometry should be marked and R2 special-cases it
    // a) Allow to optimize RT order
    // b) Should be rendered to special distort buffer in another pass
    VERIFY(pVisual->shader._get());
    ShaderElement* sh_d = &*pVisual->shader->E[4];
    bool recorded = false; // -r5_vis_digest: once per visual and graph
    if (RImplementation.o.distortion && sh_d && sh_d->flags.bDistort && pmask[sh_d->flags.iPriority / 2])
    {
        if (!RecordDynamic(*this, root, pVisual))
            return;
        recorded = true;
        mapMatrixItems& matrixItems = mapDistort[sh_d->passes[0]._get()];
        matrixItems.items->emplace_back(_MatrixItem{.ssa = SSA, .pObject = root, .pVisual = pVisual, .Matrix = xform});
    }

    // Select shader
    ShaderElement* sh = RImplementation.rimp_select_sh_dynamic(pVisual, dist_sqr, root ? root->renderable_HUD() : false, phase);
    if (nullptr == sh)
        return;
    if (!pmask[sh->flags.iPriority / 2])
        return;

    // HUD rendering
    if (root && root->renderable_HUD())
    {
        if (!recorded && !RecordDynamic(*this, root, pVisual)) // every HUD path below lists it
            return;
        extern bool Is3dssZoomed;
        if (sh->flags.iScopeLense)
        {
            if (Is3dssZoomed)
            {
                PipEyecup_OnLensInserted(pVisual, xform); // [PiP eyecup] srodek/os soczewki dla prawdziwej muszli ocznej
                mapHUD.insert_anyway(EPS, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[0]}));
                mapScopeHUD.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[1]}));
                // Simp: этот костыль пусть работает только в OGSR GA, там прицелы с ним приемлемо выглядят.
                if (IS_OGSR_GA && ps_r_pp_aa_mode == DLSS || ps_r_pp_aa_mode == FSR3 || ps_r_pp_aa_mode == TAA || ps_r2_ls_flags.test(R2FLAG_DBG_TAA_JITTER_ENABLE))
                {
                    mapScopeHUDSorted.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[0]}));
                    mapScopeHUDSorted.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[1]}));
                    mapScopeHUDSorted2.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[0]}));
                    mapScopeHUDSorted2.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[1]}));
                }
                mapScopeHUDSorted.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[2]}));
                mapScopeHUDSorted2.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, &*pVisual->shader->E[4]}));
            }
            else
            {
                mapHUD.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= &*pVisual->shader->E[3]}));
            }
            return;
        }

        if (sh->flags.bStrictB2F && !Is3dssZoomed)
        {
            mapHUDSorted.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= sh}));
            return;
        }

        mapHUD.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= sh}));

        if (sh->flags.bEmissive && sh_d && !Is3dssZoomed)
        {
            mapHUDEmissive.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= sh_d}));
        }
        return;
    }

    // Shadows registering

    if (root && root->renderable_Invisible())
        return;
    if (!recorded && !RecordDynamic(*this, root, pVisual)) // every path below lists it
        return;

    // strict-sorting selection
    if (sh->flags.bStrictB2F)
    {
        mapSorted.insert_anyway(dist_sqr, _MatrixItemS({SSA, root, pVisual, xform, sh}));
        return;
    }

    // Emissive geometry should be marked and R2 special-cases it
    // a) Allow to skeep already lit pixels
    // b) Allow to make them 100% lit and really bright
    // c) Should not cast shadows
    // d) Should be rendered to accumulation buffer in the second pass
    if (sh->flags.bEmissive && sh_d)
    {
        mapEmissive.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= sh_d}));
    }
    if (sh->flags.bWmark && pmask_wmark)
    {
        mapWmark.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform, .se= sh}));
        return;
    }

    ASSERT_FMT(sh->passes.size() <= SHADER_PASSES_MAX, "max pass should be <= 2! shader [%s]", pVisual->shader->dbg_shader_name.c_str());

    mapMatrixCount++;

    for (u32 iPass = 0; iPass < sh->passes.size(); ++iPass)
    {
        mapMatrix_T& map = mapMatrixPasses[sh->flags.iPriority / 2][iPass];
        SPass* pass = sh->passes[iPass]._get();
        mapMatrixItems& matrixItems = map[pass];

        // [N6 M1] A pass group is created together with its first item and only
        // emptied when the whole map is cleared after rendering (or in reset()),
        // so an empty list here means this is that first insertion: stamp the
        // stable ordinal (this entry is the last one just added). Local to the
        // map, no shared counter; only the rigid reference rendering reads it.
        if (matrixItems.items->empty())
            matrixItems.refOrder = u32(map.size() - 1);

        matrixItems.items->emplace_back(_MatrixItem{.ssa= SSA, .pObject= root, .pVisual= pVisual, .Matrix= xform});
    }
}

void R_dsgraph_structure::r_dsgraph_insert_static(dxRender_Visual* pVisual)
{
    if (pVisual->getVisData().marker[context_id] == marker)
        return;
    pVisual->getVisData().marker[context_id] = marker;

    //ZoneScoped;

    float dist_sqr;
    const float SSA = CalcSSA(dist_sqr, pVisual->getVisData().sphere.P, pVisual->getVisData().sphere.R /*+ 0*/);
    if (SSA <= r_ssaDISCARD)
        return;

    // Distortive geometry should be marked and R2 special-cases it
    // a) Allow to optimize RT order
    // b) Should be rendered to special distort buffer in another pass
    VERIFY(pVisual->shader._get());
    const Shader* vis_sh = pVisual->shader._get();
    ShaderElement* sh_d = vis_sh ? vis_sh->E[4]._get() : nullptr; // 4=L_special
    bool recorded = false; // -r5_vis_digest: once per visual and graph
    if (RImplementation.o.distortion && sh_d && sh_d->flags.bDistort && pmask[sh_d->flags.iPriority / 2])
    {
        if (!RecordStatic(*this, pVisual))
            return;
        recorded = true;
        mapMatrixItems& matrixItems = mapDistort[sh_d->passes[0]._get()];
        matrixItems.items->emplace_back(_MatrixItem{.ssa = SSA, .pObject = nullptr, .pVisual = pVisual, .Matrix = Fidentity});
    }

    // Select shader
    ShaderElement* sh = RImplementation.rimp_select_sh_static(pVisual, dist_sqr, phase);
    if (nullptr == sh)
        return;
    if (!pmask[sh->flags.iPriority / 2])
        return;
    if (!recorded && !RecordStatic(*this, pVisual)) // every path below lists it
        return;

    // strict-sorting selection
    if (sh->flags.bStrictB2F)
    {
        mapSorted.insert_anyway(dist_sqr, _MatrixItemS({SSA, nullptr, pVisual, Fidentity, sh}));
        return;
    }

    // Emissive geometry should be marked and R2 special-cases it
    // a) Allow to skeep already lit pixels
    // b) Allow to make them 100% lit and really bright
    // c) Should not cast shadows
    // d) Should be rendered to accumulation buffer in the second pass
    if (sh->flags.bEmissive)
    {
        mapEmissive.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= nullptr, .pVisual= pVisual, .Matrix= Fidentity, .se= sh_d})); // sh_d -> L_special
    }
    if (sh->flags.bWmark && pmask_wmark)
    {
        mapWmark.insert_anyway(dist_sqr, _MatrixItemS({.ssa= SSA, .pObject= nullptr, .pVisual= pVisual, .Matrix= Fidentity, .se= sh}));
        return;
    }

    if (val_feedback && counter_S == val_feedback_breakp)
        val_feedback->feedback_callback(pVisual);

    counter_S++;

    {
        //ZoneScopedN("mapNormalPasses");

        ASSERT_FMT(sh->passes.size() <= SHADER_PASSES_MAX, "max pass should be <= 2! shader [%s]", pVisual->shader->dbg_shader_name.c_str());
        ASSERT_FMT(sh->flags.iPriority / 2 <= 1, "sh->flags.iPriority / 2 <= 1! shader [%s]", pVisual->shader->dbg_shader_name.c_str());

        mapNormalCount++;

        for (u32 iPass = 0; iPass < sh->passes.size(); ++iPass)
        {
            mapNormal_T& map = mapNormalPasses[sh->flags.iPriority / 2][iPass];
            SPass* pass = sh->passes[iPass]._get();
            mapNormalItems* normalItemsPtr;
            if (ImmersionReplay::ReferenceActive())
            {
                // Record traversal creation order for the reference equal-ssa
                // tie-break. The default path below is unchanged.
                const auto found = map.find(pass);
                if (found == map.end())
                {
                    normalItemsPtr = &map[pass];
                    normalItemsPtr->refOrder = refOrderNext++;
                }
                else
                    normalItemsPtr = &found->second;
            }
            else
                normalItemsPtr = &map[pass];
            mapNormalItems& normalItems = *normalItemsPtr;

            normalItems.ssa = std::max(SSA, normalItems.ssa);

            if (pVisual->base_crc)
            {
                const float lod = calcLOD(SSA);
                pVisual->select_lod_id(clampr(1.f - (1.f - lod) * ps_r__LOD_k, 0.01f, 1.f), context_id, phase != CRender::PHASE_NORMAL);

                if (auto it = normalItems.trees->find(pVisual->crc[context_id]); it != normalItems.trees->end())
                {
                    it->second.data.push_back(&pVisual->tree_data);
                }
                else
                {
                    (*normalItems.trees)[pVisual->crc[context_id]] = _TreeItem{.pVisual = pVisual, .data = {&pVisual->tree_data}};
                }
            }
            else
            {
                normalItems.items->emplace_back(_NormalItem{.ssa= SSA, .pVisual= pVisual});
            }
        }
    }
}

void R_dsgraph_structure::add_leafs_dynamic(IRenderable* root, dxRender_Visual* pVisual, Fmatrix& xform)
{
    if (!pVisual)
        return;

    ZoneScoped;

    switch (pVisual->Type)
    {
    case MT_PARTICLE_GROUP: {
        if (phase == CRender::PHASE_NORMAL)
        {
            // Add all children, doesn't perform any tests
            const PS::CParticleGroup* pG = smart_cast<PS::CParticleGroup*>(pVisual);
            for (auto& I : pG->items)
            {
                if (I._effect)
                    add_leafs_dynamic(root, I._effect, xform);
                for (const auto& pit : I._children_related)
                    add_leafs_dynamic(root, pit, xform);
                for (const auto& pit : I._children_free)
                    add_leafs_dynamic(root, pit, xform);
            }
        }
    }
        return;
    case MT_HIERRARHY: {
        for (dxRender_Visual* Vis : smart_cast<FHierrarhyVisual*>(pVisual)->children)
            if (Vis->getRZFlag())
                add_leafs_dynamic(root, Vis, xform);
    }
        return;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID: {
        const auto pV = smart_cast<CKinematics*>(pVisual);
        BOOL _use_lod = FALSE;
        if (pV->m_lod)
        {
            Fvector Tpos;
            float dist_sqr;
            xform.transform_tiny(Tpos, pV->getVisData().sphere.P);
            const float ssa = CalcSSA(dist_sqr, Tpos, pV->getVisData().sphere.R / 2.f); // assume dynamics never consume full sphere
            if (ssa < r_ssaLOD_A)
                _use_lod = TRUE;
        }
        if (_use_lod)
        {
            add_leafs_dynamic(root, pV->m_lod, xform);
        }
        else
        {
            if (phase == CRender::PHASE_NORMAL)
            {
                pV->CalculateBones(TRUE);
                pV->CalculateWallmarks(root ? root->renderable_HUD() : false); //. bug?
            }

            for (dxRender_Visual* Vis : pV->children)
                if (Vis->getRZFlag())
                    add_leafs_dynamic(root, Vis, xform);
        }
    }
        return;
    default: {
        // General type of visual
        // Calculate distance to it's center
        Fvector Tpos;
        xform.transform_tiny(Tpos, pVisual->getVisData().sphere.P);
        r_dsgraph_insert_dynamic(root, pVisual, xform, Tpos);
    }
        return;
    }
}

void R_dsgraph_structure::add_leafs_static(dxRender_Visual* pVisual)
{
    ZoneScoped;

    if (pVisual->getVisData().marker[context_id] == marker)
        return;

    {
        // ZoneScopedN("add_leafs_static/HOM+IsValuableToRender");

        if (phase == CRender::PHASE_NORMAL && !RImplementation.HOM.visible(pVisual->getVisData()))
        {
            // Msg("add_leafs_static skip static model");
            return;
        }

        if (!pVisual->ignore_optimization && !IsValuableToRender(pVisual, phase != CRender::PHASE_NORMAL))
            return;
    }

    switch (pVisual->Type)
    {
    case MT_PARTICLE_GROUP: {
        // Xottab_DUTY: for dynamic objects we need matrix,
        // which is nullptr, when we use add_leafs_static
        Log("Dynamic particles added via static procedure.");
        NODEFAULT;
    }
        return;
    case MT_HIERRARHY: {
        for (dxRender_Visual* Vis : smart_cast<FHierrarhyVisual*>(pVisual)->children)
            if (Vis->getRZFlag())
                add_leafs_static(Vis);
    }
        return;
    case MT_SKELETON_ANIM:
    case MT_SKELETON_RIGID: {
        R_ASSERT(false, "SKELETON in static !");
    }
        return;
    case MT_LOD: {
        if (ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_STATIC_LOD))
        {
            return;
        }

        const auto pV = smart_cast<FLOD*>(pVisual);
        float D;
        float ssa = CalcSSA(D, pV->getVisData().sphere.P, pV->getVisData().sphere.R /*+ 0*/) * pV->lod_factor;

        if (ssa < r_ssaLOD_A && phase == CRender::PHASE_NORMAL)
        {
            if (!RecordStatic(*this, pVisual))
                return;
            lstLODs.emplace_back(ssa, pVisual);
        }

        //if (ssa < r_ssaDISCARD)
        //    return;

        if (ssa > r_ssaLOD_B || phase != CRender::PHASE_NORMAL)
        {
            // Add all children, doesn't perform any tests
            for (dxRender_Visual* Vis : pV->children)
                add_leafs_static(Vis);
        }
    }
        return;
    default: {
        if (max_render_distance > 0.f) // check used only for light render
        {

            if (render_position.distance_to(pVisual->getVisData().sphere.P) - pVisual->getVisData().sphere.R / 2 > max_render_distance)
                return;
        }

        bool is_normal = pVisual->Type == MT_NORMAL;
        bool is_tree = pVisual->Type == MT_TREE_ST;
        bool is_tree_progressive = pVisual->Type == MT_TREE_PM;
        bool is_progressive = pVisual->Type == MT_PROGRESSIVE;

        if (is_normal && ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_STATIC_NORMAL))
        {
            return;
        }
        if (is_tree && ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_STATIC_TREE))
        {
            return;
        }
        if (is_tree_progressive && ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_STATIC_TREE_PROGRESSIVE))
        {
            return;
        }
        if (is_progressive && ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_STATIC_PROGRESSIVE))
        {
            return;
        }

        // General type of visual
        r_dsgraph_insert_static(pVisual);
    }
    }
}

void R_dsgraph_structure::add_static(dxRender_Visual* pVisual, const CFrustum& view, u32 planes)
{
    ZoneScoped;

    vis_data& vis = pVisual->getVisData();
    if (vis.marker[context_id] == marker)
        return;

    {
        // ZoneScopedN("add_leafs_static/HOM+IsValuableToRender");

        if (phase == CRender::PHASE_NORMAL && !RImplementation.HOM.visible(pVisual->getVisData()))
        {
            // Msg("add_leafs_static skip static model");
            return;
        }

        if (!pVisual->ignore_optimization && !IsValuableToRender(pVisual, phase != CRender::PHASE_NORMAL))
            return;
    }

    // Check frustum visibility and calculate distance to visual's center
    const EFC_Visible VIS = view.testSAABB(vis.sphere.P, vis.sphere.R, vis.box.data(), planes);
    if (fcvNone == VIS)
        return;

    // If we get here visual is visible or partially visible

    switch (pVisual->Type)
    {
    case MT_HIERRARHY: {
        for (dxRender_Visual* Vis : smart_cast<FHierrarhyVisual*>(pVisual)->children)
        {
            if (Vis->getRZFlag())
            {
                if (fcvPartial == VIS)
                {
                    add_static(Vis, view, planes);
                }
                else
                {
                    add_leafs_static(Vis);
                }
            }
        }
    }
    break;
    default: {
        add_leafs_static(pVisual);
    }
    break;
    }
}

// sub-space rendering - main procedure
void R_dsgraph_structure::build_subspace(const IRender_Sector::sector_id_t& start_sector_id, CFrustum& frustum, const Fmatrix& xform, const Fvector& camera_position,
                                         const BOOL add_dynamic)
{
    ZoneScoped;

    mapMatrixCount = 0;
    mapNormalCount = 0;

    render_position = camera_position;

    const bool shadowDigest = visdigest::mode() && phase != CRender::PHASE_NORMAL;
    if (shadowDigest)
    {
        vis_shadow.statics = {};
        vis_shadow.dynamics = {};
        vis_shadow.particles = 0;
        vis_shadow.items.clear();
        vis_shadow.omits.clear();
    }
    walk_traversed = start_sector_id != IRender_Sector::INVALID_SECTOR_ID;
    walk_current = false;

    VERIFY(_sector);
    marker++; // !!! critical here

    if (start_sector_id != IRender_Sector::INVALID_SECTOR_ID)
    {
        IRender_Sector* root_sector = sector_portals_structure.Sectors.at(start_sector_id);

        // Traverse sector/portal structure
        PortalTraverser.traverse(root_sector, frustum, camera_position, xform, 0);
    }

    if (true)
    {
        for (const auto& sector : sector_portals_structure.Sectors)
        {
            dxRender_Visual* root = sector->root();
            // for (u32 v_it = 0; v_it < sector->r_frustums.size(); v_it++)
            {
                add_static(root, frustum, frustum.getMask());
            }
        }
    }
    else
    {
        // Determine visibility for static geometry hierrarhy
        for (const auto& r_sector : PortalTraverser.r_sectors)
        {
            dxRender_Visual* root = r_sector->root();
            for (const auto& view : r_sector->r_frustums)
            {
                add_static(root, view, view.getMask());
            }
        }
    }

    if (add_dynamic)
    {
        // Traverse object database
        if (max_render_distance > 0)
        {
            g_SpatialSpace->q_sphere(lstRenderables, 0, STYPE_RENDERABLE, render_position, max_render_distance);
        }
        else
        {
            g_SpatialSpace->q_frustum(lstRenderables, 0, STYPE_RENDERABLE, frustum);
        }

        // Determine visibility for dynamic part of scene
        for (const auto spatial : lstRenderables)
        {
            /*if (o.is_main_pass)
            {
                const auto& entity_pos = spatial->spatial_sector_point();
                const auto sector_id = detect_sector(entity_pos);
                spatial->spatial_updatesector(sector_id);
            }*/

            const auto& sector_id = spatial->spatial.sector_id;
            if (sector_id == IRender_Sector::INVALID_SECTOR_ID)
            {
                if (visdigest::mode() && (spatial->spatial.type & STYPE_RENDERABLE))
                    vis_reject("no_sector", sector_id, spatial->dcast_Renderable());
                continue; // disassociated from S/P structure
            }

            const auto* sector = sector_portals_structure.Sectors.at(sector_id);

            if ((spatial->spatial.type & STYPE_RENDERABLE) && !ps_r2_ls_flags_ext.test(R2FLAGEXT_DISABLE_DYNAMIC))
            {
                // renderable
                IRenderable* renderable = spatial->dcast_Renderable();
                R_ASSERT(renderable);

                // casting is faster then using getVis method
                vis_data& v_orig = renderable->renderable.visual->getVisData();

                if (!renderable->renderable.visual->ignore_optimization && PortalTraverser.frame() == Device.dwFrame) // if portal was updated on this frame
                {
                    Fvector pos;
                    renderable->renderable.xform.transform_tiny(pos, v_orig.sphere.P);

                    const float distance = Device.vCameraPosition.distance_to(pos);

                    if (distance > 15.f)
                    {
                        if (PortalTraverser.marker() != sector->r_marker)
                        {
                            vis_reject("unreached_far", sector_id, renderable);
                            continue; // inactive (untouched) sector
                        }
                    }
                }

                if (max_render_distance > 0.f)
                {
                    Fvector pos;
                    renderable->renderable.xform.transform_tiny(pos, v_orig.sphere.P);

                    if (!renderable->renderable.visual->ignore_optimization && render_position.distance_to(pos) - v_orig.sphere.R / 2 > max_render_distance)
                    {
                        vis_reject("max_distance", sector_id, renderable);
                        continue;
                    }
                }

                // A sector this walk did not reach still holds the frustums of an
                // earlier walk on this context. -r5_sfresh (experiment only)
                // does not admit through them.
                walk_current = walk_traversed && PortalTraverser.marker() == sector->r_marker;
                if (visdigest::sfresh() && !walk_current)
                {
                    vis_reject("stale", sector_id, renderable);
                    continue;
                }

                bool walked = false; // -r5_vis_ids only
                for (auto& view : sector->r_frustums)
                {
                    if (!view.testSphere_dirty(spatial->spatial.sphere.P, spatial->spatial.sphere.R))
                        continue;

                    if (visdigest::mode())
                        vis_at(sector_id, renderable);
                    const size_t listed = vis_shadow.items.size();
                    const u32 particles = vis_shadow.particles;
                    renderable->renderable_Render(context_id, renderable);
                    vis_walk = {};
                    walked = true;
                    // Passed the frustum, nothing listed (ids frames only).
                    if (visdigest::mode() && listed == vis_shadow.items.size() && particles == vis_shadow.particles)
                        vis_reject("no_visual", sector_id, renderable);

                    break; // exit loop on frustums
                }
                if (!walked && visdigest::mode())
                    vis_reject(sector->r_frustums.empty() ? "no_frustum" : "outside_frustum", sector_id, renderable);
            }
        }

        walk_current = false;
        if (g_pGameLevel && g_hud)
        {
            if (phase != CRender::PHASE_NORMAL)
            {
                g_hud->Render_SMAP(context_id);
            }
        }
    }

    if (shadowDigest)
    {
        // Local lights are named by position; sun cascades by their setter.
        char local[48];
        if (phase == CRender::PHASE_SMAP_LIGHTS)
            std::snprintf(local, sizeof(local), "local@%.2f,%.2f,%.2f", camera_position.x, camera_position.y,
                camera_position.z);
        // Lights are named here; a sun label is used once, so a reused context
        // never passes it on.
        vis_shadow.query = {context_id, add_dynamic ? u32(lstRenderables.size()) : 0u,
            walk_traversed ? u32(PortalTraverser.r_sectors.size()) : 0u,
            walk_traversed ? int(start_sector_id) : -1, walk_traversed};
        visdigest::addShadow(phase == CRender::PHASE_SMAP_LIGHTS ? local : vis_shadow.label[0] ? vis_shadow.label : "other", vis_shadow);
        vis_shadow.label[0] = 0;
    }
}

void R_dsgraph_structure::reset()
{
    context_id = CHW::INVALID_CONTEXT_ID;

    val_feedback = nullptr;

    lstLODs.clear();
    lstLODgroups.clear();
    lstRenderables.clear();

    for (int i = 0; i < SHADER_PASSES_MAX; ++i)
    {
        mapNormalPasses[0][i].clear();
        mapNormalPasses[1][i].clear();
        mapMatrixPasses[0][i].clear();
        mapMatrixPasses[1][i].clear();
    }
    refOrderNext = 0;

    mapSorted.clear();
    mapDistort.clear();

    mapHUD.destroy();
    mapHUDSorted.destroy();

    mapWmark.destroy();
    mapEmissive.destroy();
    mapHUDEmissive.destroy();

    mapScopeHUD.destroy();
    mapScopeHUDSorted.destroy();
    mapScopeHUDSorted2.destroy();

    cmd_list.Invalidate();

    main_pass = false;
    max_render_distance = -1.f;
    vis = {};
    vis_shadow = {};
    vis_walk = {};
}

void R_dsgraph_structure::load(const xr_vector<CSector::level_sector_data_t>& sectors_data, const xr_vector<CPortal::level_portal_data_t>& portals_data)
{
    sector_portals_structure.load(sectors_data, portals_data);
}

void R_dsgraph_structure::unload() { sector_portals_structure.unload(); }
