#include "stdafx.h"

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
#include "../xrRenderPC_R4/r4_draw_capture.h"
#include "../xrRenderPC_R4/r4_casters.h"
#include "../../xr_3da/xr_object.h" // CObject::ID for DYNINV, same as LightTrack
#include "../xrRenderPC_R4/r4_pass_inventory.h" // R4SORTINV view + draw totals
#include "../xrRenderPC_R4/cordon_rigid.h" // N6.1 independent rigid issue observer (Claude Sonnet 5.5)
#include <cstdio>
#include <cstring>
#endif

#include "../../xr_3da/render.h"
#include "../../xr_3da/CustomHUD.h"
#include "../../xrGame/ImmersionReplay.h"

#include "FBasicVisual.h"
#include "HUDInitializer.h"

extern float psHUD_FOV;
extern float ps_r__LOD_k;

using namespace R_dsgraph;

void R_dsgraph_structure::r_dsgraph_render_graph_static(const u32 _priority, const bool skip_tree_branches)
{
    Device.Statistic->RenderDUMP.Begin();

    cmd_list.set_xform_world(Fidentity);

    // **************************************************** NORMAL
    {
        ZoneScopedN("dsgraph_render_static");

        PIX_EVENT_CTX(cmd_list, dsgraph_render_static);

        // Render several passes
        for (u32 iPass = 0; iPass < SHADER_PASSES_MAX; ++iPass)
        {
            auto& map = mapNormalPasses[_priority][iPass];

            if (map.empty())
                continue;

            ID3DState* state{};
            STextureList* textures{};

            normalSorted.reserve(map.size());
            for (auto it = map.cbegin(); it != map.cend(); ++it)
            {
                normalSorted.push_back(it);
            }

            if (ImmersionReplay::ReferenceActive())
            {
                // Reference recording needs a repeatable pass order. Equal ssa
                // falls back to build creation order, never to map (pointer)
                // order. The default path below is unchanged.
                std::ranges::sort(normalSorted, [](const auto& a, const auto& b) {
                    if (a->second.ssa > b->second.ssa)
                        return true;
                    if (b->second.ssa > a->second.ssa)
                        return false;
                    return a->second.refOrder < b->second.refOrder;
                });
            }
            else
                std::ranges::sort(normalSorted, [](const auto& a, const auto& b) { return a->second.ssa > b->second.ssa; });

            for (auto& it : normalSorted)
            {
                if (it->second.items->empty() && it->second.trees->empty())
                    continue;

                cmd_list.set_VS(it->first->vs);
                cmd_list.set_GS(it->first->gs);
                cmd_list.set_PS(it->first->ps);
                cmd_list.set_HS(it->first->hs);
                cmd_list.set_DS(it->first->ds);

                cmd_list.set_Constants(it->first->constants);
                if (it->first->state._get()->state != state)
                {
                    cmd_list.set_States(state = it->first->state._get()->state);
                }
                if (it->first->T._get() != textures)
                {
                    cmd_list.set_Textures(textures = it->first->T._get());
                    cmd_list.apply_lmaterial();
                }

                const mapNormalItems& items = it->second;

                auto& normal_items = *items.items;
                // sort by SSA
                std::ranges::sort(normal_items, [](const auto& lhs, const auto& rhs) {
                    return lhs.ssa > rhs.ssa;
                });
                for (const auto& item : normal_items)
                {
                    const float lod = calcLOD(item.ssa);
                    cmd_list.lod.set_lod(lod);

                    {
                        ZoneScopedN("render_static_visual");

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                        // Deferred contexts must not alter immediate-context capture state.
                        if (context_id == CHW::IMM_CTX_ID) {
                            r4draw::leaf(item.pVisual, it->first, iPass, item.pVisual->Type == MT_NORMAL);
                            if (r4draw::boundsEnabled()) {
                                const vis_data& vis = item.pVisual->getVisData();
                                r4draw::leafBounds(vis.box.min.x, vis.box.min.y, vis.box.min.z,
                                    vis.box.max.x, vis.box.max.y, vis.box.max.z);
                            }
                        }
                        else
                            r4casters::leaf(context_id, item.pVisual, it->first, iPass, item.pVisual->Type == MT_NORMAL);
#endif
                        item.pVisual->Render(cmd_list, clampr(1.f - (1.f - lod) * ps_r__LOD_k, 0.01f, 1.f), phase != CRender::PHASE_NORMAL);
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                        if (context_id == CHW::IMM_CTX_ID)
                            r4draw::endLeaf();
                        else
                            r4casters::endLeaf(context_id);
#endif
                    }
                }

                if (!items.trees->empty())
                {
                    cmd_list.set_c("benders_setup",
                                   Fvector4{ps_ssfx_int_grass_params_1.x, ps_ssfx_int_grass_params_1.y, ps_ssfx_int_grass_params_1.z,
                                            ps_r2_ls_flags_ext.test(R2FLAGEXT_SSFX_INTER_BRANCHES) ? ps_ssfx_grass_interactive.y : 0.f});

                    if (ps_r2_ls_flags_ext.test(R2FLAGEXT_SSFX_INTER_BRANCHES))
                    {
                        static const shared_str benders_pos{"benders_pos"}, benders_pos_old{"benders_pos_old"};

                        Fvector4* c_grass{};
                        cmd_list.get_ConstantDirect(benders_pos, sizeof grass_shader_data.pos + sizeof grass_shader_data.dir, reinterpret_cast<void**>(&c_grass), nullptr, nullptr);
                        if (c_grass)
                        {
                            std::memcpy(c_grass, &grass_shader_data.pos, sizeof grass_shader_data.pos);
                            std::memcpy(c_grass + std::size(grass_shader_data.pos), &grass_shader_data.dir, sizeof grass_shader_data.dir);
                        }

                        Fvector4* b_pos_old{};
                        cmd_list.get_ConstantDirect(benders_pos_old, sizeof grass_shader_data_old.pos + sizeof grass_shader_data_old.dir, reinterpret_cast<void**>(&b_pos_old),
                                                    nullptr, nullptr);
                        if (b_pos_old)
                        {
                            std::memcpy(b_pos_old, &grass_shader_data_old.pos, sizeof grass_shader_data_old.pos);
                            std::memcpy(b_pos_old + std::size(grass_shader_data_old.pos), &grass_shader_data_old.dir, sizeof grass_shader_data_old.dir);
                        }
                    }

                    const float lod = 1.f; // fixed lod for shaders
                    cmd_list.lod.set_lod(lod);

                    for (const auto& tree : *items.trees)
                    {
                        {
                            ZoneScopedN("render_static_visual_trees");

                            if (skip_tree_branches && tree.second.pVisual->GetShaderFlags(SE_R2_SHADOW).bTreeBranch)
                                continue;

                            tree.second.pVisual->RenderInstanced(cmd_list, tree.second.data);
                        }
                    }
                }

                items.items->clear();
                items.trees->clear();
            }
            normalSorted.clear();
            map.clear();
        }
    }
}

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
namespace {
// Gameplay object id for DYNINV: the same smart_cast<CObject*> the render
// layer's LightTrack uses. Null, failed-cast and 0xFFFF ids report unknown.
unsigned gameplayObjectId(IRenderable* p) {
    if (!p)
        return r4dyninv::kUnknown;
    const CObject* o = smart_cast<CObject*>(p);
    if (!o || o->ID() == u16(-1))
        return r4dyninv::kUnknown;
    return o->ID();
}
}
#endif

void R_dsgraph_structure::r_dsgraph_render_graph_dynamic(u32 _priority)
{
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
    // [N6.1] -r4_rigid independent observer: bracket the real pass-0 leaves of
    // the main view's immediate priority-0 graph, only on a frame whose dynamic
    // harvest is open. The closed observation is compared with the selected
    // stream by cordon_rigid::commitControl. Every other mode takes no branch.
    const bool rigidObserve = _priority == 0 && context_id == CHW::IMM_CTX_ID && phase == CRender::PHASE_NORMAL &&
                              !RImplementation.m_bRenderingPipScope && cordon_rigid::control() && cordon_rigid::healthy() &&
                              cordon_rigid::g.frameOpen;
    if (rigidObserve)
        r4rigid::begin(Device.dwFrame, false);
#else
    constexpr bool rigidObserve = false;
#endif

    // **************************************************** MATRIX
    // Perform sorting based on ScreenSpaceArea
    // Sorting by SSA and changes minimizations
    {
        ZoneScopedN("dsgraph_render_dynamic");

        PIX_EVENT_CTX(cmd_list, dsgraph_render_dynamic);

        // Render several passes
        for (u32 iPass = 0; iPass < SHADER_PASSES_MAX; ++iPass)
        {
            auto& map = mapMatrixPasses[_priority][iPass];

            ID3DState* state{};
            STextureList* textures{};

            for (const auto& it : map)
            {
                if (it.second.items->empty())
                    continue;

                // cmd_list.set_Pass(it->first);

                cmd_list.set_VS(it.first->vs);
                cmd_list.set_GS(it.first->gs);
                cmd_list.set_PS(it.first->ps);
                cmd_list.set_HS(it.first->hs);
                cmd_list.set_DS(it.first->ds);

                cmd_list.set_Constants(it.first->constants);
                if (it.first->state._get()->state != state)
                {
                    cmd_list.set_States(state = it.first->state._get()->state);
                }
                if (it.first->T._get() != textures)
                {
                    cmd_list.set_Textures(textures = it.first->T._get());
                    cmd_list.apply_lmaterial();
                }

                const mapMatrixItems& items = it.second;
                for (auto& item : *items.items)
                {
                    cmd_list.set_xform_world(item.Matrix);
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                    // [N6.1] In -r4_rigid_control (matched()), skip CROS_impl::update_smooth
                    // (main_pass = false) so RayTest cannot invalidate/recalculate skeletons,
                    // while keeping hotness and ROS material/hemi updates. (Gemini 4 Hydrogen (Medium))
                    const bool applyMainPass = (phase == CRender::PHASE_NORMAL) && !cordon_rigid::matched();
                    RImplementation.apply_object(cmd_list, item.pObject, applyMainPass);
#else
                    RImplementation.apply_object(cmd_list, item.pObject, phase == CRender::PHASE_NORMAL);
#endif
                    cmd_list.apply_lmaterial();

                    const float lod = calcLOD(item.ssa);
                    cmd_list.lod.set_lod(lod);
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                    // Narrow dynamic bracket: lets the R4DRAW/R4CAST hooks attach
                    // stable identity (object, type, model, material, pass, LOD,
                    // transform) to the actual submission. The object id uses the
                    // same smart_cast<CObject*> the render layer's LightTrack uses.
                    // Classifications are untouched (no leaf/endLeaf here).
                    // r4level::active, not levelInventory(): that parses the command
                    // line, which is unsafe on deferred worker threads.
                    const bool dynInv = r4level::active;
                    r4dyninv::Begin dynBegin;
                    if (dynInv) {
                        const shared_str dynModel = item.pVisual->getDebugName();
                        dynBegin.object = gameplayObjectId(item.pObject);
                        dynBegin.type = item.pVisual->Type;
                        dynBegin.model = dynModel.c_str();
                        dynBegin.material = item.pVisual->getLevelShaderId();
                        dynBegin.pass = iPass;
                        dynBegin.lod = lod;
                        dynBegin.matrix16 = reinterpret_cast<const float*>(&item.Matrix);
                        if (context_id == CHW::IMM_CTX_ID)
                            r4draw::dynamicLeaf(dynBegin);
                        else
                            r4casters::dynamicLeaf(context_id, dynBegin);
                    }
#endif
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                    // [N6.1] pass 0 only, like the harvest.
                    const bool rigidLeaf = rigidObserve && iPass == 0;
                    if (rigidLeaf)
                        r4rigid::leaf(item.pObject, item.pVisual);
#endif
                    item.pVisual->Render(cmd_list, lod, phase != CRender::PHASE_NORMAL);
#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
                    if (rigidLeaf)
                        r4rigid::endLeaf();
                    if (dynInv) {
                        if (context_id == CHW::IMM_CTX_ID)
                            r4draw::endDynamicLeaf();
                        else
                            r4casters::endDynamicLeaf(context_id);
                    }
#endif
                }
                items.items->clear();
            }
            map.clear();
        }
    }

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
    if (rigidObserve)
        r4rigid::end();
#endif

    Device.Statistic->RenderDUMP.End();
}

void R_dsgraph_structure::r_dsgraph_render_graph(const u32 _priority, const bool skip_tree_branches)
{    
    PIX_EVENT_CTX(cmd_list, dsgraph_render_graph);

    r_dsgraph_render_graph_static(_priority, skip_tree_branches);
    r_dsgraph_render_graph_dynamic(_priority);
}

namespace
{
template <class T>
void render_item(u32 context_id, const T& item)
{
    auto& dsgraph = RImplementation.get_context(context_id);

    dxRender_Visual* V = item.second.pVisual;
    VERIFY(V && V->shader._get());

    dsgraph.cmd_list.set_Element(item.second.se);

    dsgraph.cmd_list.set_xform_world(item.second.Matrix);
    RImplementation.apply_object(dsgraph.cmd_list, item.second.pObject, dsgraph.phase == CRender::PHASE_NORMAL);
    dsgraph.cmd_list.apply_lmaterial();

    // Change culling mode if HUD meshes were flipped
    // if (cullMode != CULL_NONE)
    //{
    //     cmd_list.set_CullMode(cullMode == CULL_CW ? CULL_CCW : CULL_CW);
    // }

    const float lod = calcLOD(item.first);
    dsgraph.cmd_list.lod.set_lod(lod); // !!!
    V->Render(dsgraph.cmd_list, lod, dsgraph.phase != CRender::PHASE_NORMAL);
}

template <class T>
ICF void sort_front_to_back_render_and_clean(u32 context_id, T& vec)
{
    vec.traverse_left_right(context_id, render_item);
    vec.clear();
}

template <class T>
ICF void sort_back_to_front_render_and_clean(u32 context_id, T& vec)
{
    vec.traverse_right_left(context_id, render_item);
    vec.clear();
}

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
// R4SORTINV tracing state. Set only around the two traversals in
// r_dsgraph_render_sorted (strict-sorted geoms) on active R4 frames; the
// traversal callback cannot carry extra parameters, so the state is
// thread_local and is never touched on the inactive path.
thread_local const char* sortInvScope = nullptr;
thread_local unsigned sortInvOrd = 0;

const char* sortInvView(unsigned v) { return v == r4pass::kMain ? "main" : v == r4pass::kPip ? "pip" : "frame"; }

// Traced render_item for sort_back_to_front_render_and_clean_tagged below:
// emits one R4SORTINV line per item in traversal (render) order, then renders
// exactly as render_item. Gate reads only (no init): zero cost otherwise.
template <class T>
void render_item_sortinv(u32 context_id, const T& item) {
    bool trace = sortInvScope && r4pass::active() && r4level::active;
    unsigned view = r4pass::kFrame, before = 0;
    if (trace) {
        view = r4pass::st().view.load(std::memory_order_relaxed);
        if (context_id < r4pass::kMaxCtx)
            before = r4pass::st().total[view][context_id].load(std::memory_order_relaxed);
        else
            trace = false;
    }
    render_item(context_id, item);
    if (!trace)
        return;
    const unsigned after = r4pass::st().total[view][context_id].load(std::memory_order_relaxed);
    dxRender_Visual* const visual = item.second.pVisual;
    char typeTok[16], objTok[16], drawsTok[16];
    if (visual)
        std::snprintf(typeTok, sizeof typeTok, "%u", visual->Type);
    else
        std::strcpy(typeTok, "unknown");
    const unsigned obj = gameplayObjectId(item.second.pObject);
    if (obj == r4dyninv::kUnknown)
        std::strcpy(objTok, "unknown");
    else
        std::snprintf(objTok, sizeof objTok, "%u", obj);
    std::snprintf(drawsTok, sizeof drawsTok, "%u", after - before);
    const char* model = "unknown";
    shared_str modelName;
    if (visual) {
        modelName = visual->getDebugName();
        if (modelName.c_str() && *modelName.c_str())
            model = modelName.c_str();
    }
    // position: visual world-matrix translation; key: traversal sort key as
    // stored; draws: backend Render calls issued while rendering this item.
    Msg("R4SORTINV item %s %s %u %u %u %s %s %.9g %.3f %.3f %.3f %s %.63s",
        sortInvScope, sortInvView(view), Device.dwFrame, context_id, sortInvOrd,
        typeTok, objTok, item.first,
        item.second.Matrix.c.x, item.second.Matrix.c.y, item.second.Matrix.c.z,
        drawsTok, model);
    ++sortInvOrd;
}

template <class T>
ICF void sort_back_to_front_render_and_clean_tagged(u32 context_id, T& vec, const char* scope) {
    if (!r4pass::active() || !r4level::active) {
        sort_back_to_front_render_and_clean(context_id, vec);
        return;
    }
    sortInvScope = scope;
    sortInvOrd = 0;
    vec.traverse_right_left(context_id, render_item_sortinv);
    vec.clear();
    sortInvScope = nullptr;
}
#endif

void render_large_map(const u32 context_id, mapSortedLarge_T& map)
{
    auto& dsgraph = RImplementation.get_context(context_id);

    ID3DState* state{};
    STextureList* textures{};

    for (const auto& it : map)
    {
        if (it.second.items->empty())
            continue;

        // cmd_list.set_Pass(it->first);

        dsgraph.cmd_list.set_VS(it.first->vs);
        dsgraph.cmd_list.set_GS(it.first->gs);
        dsgraph.cmd_list.set_PS(it.first->ps);
        dsgraph.cmd_list.set_HS(it.first->hs);
        dsgraph.cmd_list.set_DS(it.first->ds);

        dsgraph.cmd_list.set_Constants(it.first->constants);
        if (it.first->state._get()->state != state)
        {
            dsgraph.cmd_list.set_States(state = it.first->state._get()->state);
        }
        if (it.first->T._get() != textures)
        {
            dsgraph.cmd_list.set_Textures(textures = it.first->T._get());
            dsgraph.cmd_list.apply_lmaterial();
        }

        const mapMatrixItems& items = it.second;
        for (auto& item : *items.items)
        {
            dsgraph.cmd_list.set_xform_world(item.Matrix);
            RImplementation.apply_object(dsgraph.cmd_list, item.pObject, dsgraph.phase == CRender::PHASE_NORMAL);
            dsgraph.cmd_list.apply_lmaterial();

            const float lod = calcLOD(item.ssa);
            dsgraph.cmd_list.lod.set_lod(lod);
            item.pVisual->Render(dsgraph.cmd_list, lod, dsgraph.phase != CRender::PHASE_NORMAL);
        }
        items.items->clear();
    }
    map.clear();
}
} // namespace

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
namespace {
// [N6.3] -level_hands (matched R4 control): one item of the immediate main mapHUD
// in its real traverse_left_right order. Only a registered arm leaf (see
// cordon_hands::acceptItem) is packed into the hands stream and rendered; every
// other HUD item, attached weapon parts included, is excluded from this pass:
// never packed and never drawn. The render itself is render_item with the same
// element, world matrix, lmaterial and calcLOD(item.first), except that the ROS
// main-pass update is off (apply_object(..., false)) like the rest of the matched
// control, so no RayTest can invalidate a skeleton between the poses the producer
// read and the poses the draw uses. The r4hands bracket surrounds exactly the
// real visual Render.
void __fastcall levelHandsItemDraw(u32 context_id, const R_dsgraph::mapSorted_T::value_type& item)
{
    if (!cordon_hands::collecting())
        return;
    dxRender_Visual* V = item.second.pVisual;
    // [N71Armed3] -level_model_inputs only: pass 0 of the element the real HUD
    // insertion stored for this item (never the world pass); without the switch
    // the acceptor is called exactly as in N6.
    SPass* r4Pass = nullptr;
    if (cordon_model::armed() && item.second.se && !item.second.se->passes.empty())
        r4Pass = item.second.se->passes[0]._get();
    if (!cordon_hands::acceptItem(item.first, V, item.second.Matrix, item.second.pObject, r4Pass))
        return;
    if (cordon_model::armed() && item.second.se)
        cordon_model::attachR4HandsFlags(
            V,
            static_cast<int8_t>(item.second.se->flags.iPriority),
            static_cast<int8_t>(item.second.se->flags.bStrictB2F ? 1 : 0),
            static_cast<int8_t>(item.second.se->flags.bWmark ? 1 : 0));

    auto& dsgraph = RImplementation.get_context(context_id);
    dsgraph.cmd_list.set_Element(item.second.se);
    dsgraph.cmd_list.set_xform_world(item.second.Matrix);
    RImplementation.apply_object(dsgraph.cmd_list, item.second.pObject, false);
    dsgraph.cmd_list.apply_lmaterial();
    const float lod = calcLOD(item.first);
    dsgraph.cmd_list.lod.set_lod(lod);
    r4hands::leaf(V);
    V->Render(dsgraph.cmd_list, lod, false);
    r4hands::endLeaf();
}

// An arm leaf that the real insertion routed to the strict back-to-front HUD map
// instead of mapHUD would be silently absent from the stream: fail closed.
void __fastcall levelHandsStray(u32, const R_dsgraph::mapSorted_T::value_type& item)
{
    unsigned lifetime = 0;
    CSkeletonX* skeleton = nullptr;
    CKinematics* parent = nullptr;
    if (cordon_hands::handSlot(item.second.pVisual, lifetime, skeleton, parent) != 0)
        cordon_hands::fail("hands_leaf_outside_hud_map");
}
} // namespace

void cordon_hands::onMainDynamicEnd(R_dsgraph_structure& dsgraph)
{
    if (!armed() || g.failed)
        return;
    if (dsgraph.context_id != CHW::IMM_CTX_ID)
    {
        fail("hands_non_immediate_context");
        return;
    }
    // R4 control is a reference-replay diagnostic: the real hand draws and the
    // observer row exist only inside an active reference replay. Checked here at
    // the first actual render, never at init, because the replay state is not
    // final when the command line is first read.
    if (!ImmersionReplay::ReferenceActive())
    {
        fail("hands_requires_reference");
        return;
    }
    // The projection is the frame's real HUD transform, bit for bit, taken before
    // any draw and installed in the committed view.
    if (!prepare())
        return;

    CBackend& cmd_list = dsgraph.cmd_list;
    {
        CHUDTransformHelper initializer(cmd_list, true, true);
        RImplementation.rmNear(cmd_list);
        r4hands::begin(Device.dwFrame);
        dsgraph.mapHUD.traverse_left_right(dsgraph.context_id, levelHandsItemDraw);
        r4hands::end();
        RImplementation.rmNormal(cmd_list);
    }
    dsgraph.mapHUDSorted.traverse_left_right(dsgraph.context_id, levelHandsStray);
    // Consumption: the matched control returns before the ordinary HUD pass, so
    // this mode owns the HUD set of the frame. The traversed map was this frame's
    // complete set (created every frame, no differencing) and is dropped here,
    // never re-read as stale data. No depth is cleared and the original viewport
    // and pipeline are restored above.
    dsgraph.mapHUD.clear();
}
#endif

//////////////////////////////////////////////////////////////////////////
// HUD render
void R_dsgraph_structure::r_dsgraph_render_hud()
{
    if (!mapHUD.empty())
    {
        ZoneScoped;

        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud);

        CHUDTransformHelper initializer(cmd_list, true, true);

        RImplementation.rmNear(cmd_list);

        sort_front_to_back_render_and_clean(context_id, mapHUD);

        RImplementation.rmNormal(cmd_list);
    }
}

void R_dsgraph_structure::r_dsgraph_render_hud_scope_depth()
{
    if (!mapScopeHUD.empty())
    {
        ZoneScoped;

        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_scope_depth);

        CHUDTransformHelper initializer(cmd_list, true, true);

        RImplementation.rmNormal(cmd_list);

        sort_front_to_back_render_and_clean(context_id, mapScopeHUD);
    }
}

void R_dsgraph_structure::r_dsgraph_render_hud_ui()
{
    ZoneScoped;

    PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_ui);

    CHUDTransformHelper initializer(cmd_list,true, true);

    RImplementation.rmNear(cmd_list);
    g_hud->RenderActiveItemUI();
    RImplementation.rmNormal(cmd_list);
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_sorted()
{
    ZoneScoped;

    if (!mapSorted.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_sorted);

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
        sort_back_to_front_render_and_clean_tagged(context_id, mapSorted, "sorted");
#else
        sort_back_to_front_render_and_clean(context_id, mapSorted);
#endif
    }

    if (!mapHUDSorted.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_sorted);

        CHUDTransformHelper initializer(cmd_list,true, true);

        RImplementation.rmNear(cmd_list);

#if defined(RENDER) && defined(R_R4) && RENDER == R_R4
        sort_back_to_front_render_and_clean_tagged(context_id, mapHUDSorted, "hud_sorted");
#else
        sort_back_to_front_render_and_clean(context_id, mapHUDSorted);
#endif

        RImplementation.rmNormal(cmd_list);
    }
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_scope_sorted(const bool upscaled)
{
    ZoneScoped;

    PIX_EVENT_CTX(cmd_list, dsgraph_render_scope_sorted);

    CHUDTransformHelper initializer(cmd_list, true, true);

    RImplementation.rmNear(cmd_list);

    sort_back_to_front_render_and_clean(context_id, upscaled ? mapScopeHUDSorted2 : mapScopeHUDSorted);

    RImplementation.rmNormal(cmd_list);
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_emissive(bool clear)
{
    ZoneScoped;

    if (!mapEmissive.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_emissive);

        // sort_front_to_back_render_and_clean(context_id, mapEmissive);
        mapEmissive.traverse_left_right(context_id, render_item);
        if (clear)
            mapEmissive.clear();
    }

    if (!mapHUDEmissive.empty())
    {
        PIX_EVENT_CTX(cmd_list, dsgraph_render_hud_emissive);

        CHUDTransformHelper initializer(cmd_list, true, true);

        RImplementation.rmNear(cmd_list);

        //sort_front_to_back_render_and_clean(context_id, mapHUDEmissive);
        mapHUDEmissive.traverse_left_right(context_id, render_item);
        if (clear)
            mapHUDEmissive.clear();

        RImplementation.rmNormal(cmd_list);
    }
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_wmarks()
{
    if (!mapWmark.empty())
    {
        ZoneScoped;

        PIX_EVENT_CTX(cmd_list, dsgraph_render_wmarks);

        // Sorted (back to front)
        sort_front_to_back_render_and_clean(context_id, mapWmark);
    }
}

//////////////////////////////////////////////////////////////////////////
// strict-sorted render
void R_dsgraph_structure::r_dsgraph_render_distort()
{
    ZoneScoped;

    PIX_EVENT_CTX(cmd_list, dsgraph_render_distort);

    // Sorted (back to front)
    render_large_map(context_id, mapDistort);
}
