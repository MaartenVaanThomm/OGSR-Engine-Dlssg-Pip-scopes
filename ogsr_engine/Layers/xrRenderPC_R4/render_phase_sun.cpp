#include "stdafx.h"
#include "../../Include/level_gloss.h"
#include "../xrRender/r5_options.h"

#include "render_phase_sun.h"
#include "r4_draw_capture.h"
#include "r4_attachment.h"
#include "r4_twin.h"
#include "r4_density.h"
#include "r4_casters.h"
#include "r4_attachment_dump.h"
#include "r4_R_sun_support.h"
#include "../../Include/pip_dlssg_math.h" // PipSunUseTightFrustum (r_3dss_pip_opt_sun_frustum)

using namespace DirectX;

void render_sun::init()
{
    const float fBias = -0.0000025f;

    m_sun_cascades[0].reset_chain = true;
    m_sun_cascades[0].size = ps_ssfx_shadow_cascades.x;
    m_sun_cascades[0].bias = m_sun_cascades[0].size * fBias;

    m_sun_cascades[1].size = ps_ssfx_shadow_cascades.y;
    m_sun_cascades[1].bias = m_sun_cascades[1].size * fBias;

    m_sun_cascades[2].size = ps_ssfx_shadow_cascades.z;
    m_sun_cascades[2].bias = m_sun_cascades[2].size * fBias;
    
    sun = smart_cast<light*>(RImplementation.Lights.sun_adapted._get()); // fuckingsun

    const Fcolor sun_color = sun->color;
    float sunSpec = u_diffuse2s(sun_color.r, sun_color.g, sun_color.b);
    // Native-only: an all-zero gloss range must not drop the sun pass (R4 does).
    if (HW.nativeOnly)
        sunSpec = level_gloss::nativeSunSpec(sunSpec, EPS);
    o.active = ps_r2_ls_flags.test(R2FLAG_SUN) && (sunSpec > EPS);
    last_active = o.active;

    if (!o.active)
        return;

    // pre-allocate contexts
    for (auto& ctx_id : contexts_ids)
    {
        ctx_id = RImplementation.alloc_context();
    }

    if (r4draw::selected(Device.dwFrame))
        for (unsigned cascade = 0; cascade < R__NUM_SUN_CASCADES; ++cascade)
            r4casters::prepare(Device.dwFrame, RImplementation.IsRenderingPipScope(), cascade, contexts_ids[cascade]);

    o.mt_calc_enabled = ps_r2_ls_flags.test(R2FLAG_EXP_MT_SUN);
    o.mt_draw_enabled = ps_r2_ls_flags.test(R2FLAG_EXP_MT_SUN_DRAW);
}

void render_sun::calculate()
{
    ZoneScoped;

    need_to_render_sunshafts = RImplementation.Target->need_to_render_sunshafts();
    last_cascade_chain_mode = m_sun_cascades[R__NUM_SUN_CASCADES - 1].reset_chain;

    if (need_to_render_sunshafts)
        m_sun_cascades[R__NUM_SUN_CASCADES - 1].reset_chain = true;

    // Lets begin from base frustum
    // r_3dss_pip_opt_sun_frustum: in the PiP pass with share_sun 0 and item 1's tight path
    // taken, ADD caster-culling planes extruded from the tight PiP view toward the sun.
    // The full rays below always drive cascade fitting (lightXZshift), cascade chaining
    // and the snapped shadow transform, so tight and fallback frames produce identical
    // shadow maps for visible receivers; only casters outside the tight sun-extruded
    // volume are dropped. Main pass and share_sun 1 keep today's path entirely.
    const bool pip_tight_sun = pipdlssg::PipSunUseTightFrustum(ps_r_3dss_pip_opt_sun_frustum != 0,
        RImplementation.IsRenderingPipScope(), r5_options::pick(ps_r_3dss_pip_share_sun, 0) != 0, RImplementation.UsePipTightSunFrustum());
    Fmatrix fullxform_inv = (RImplementation.IsRenderingPipScope() && r5_options::pick(ps_r_3dss_pip_share_sun, 0)) ? RImplementation.GetPipSunInvFull() : Device.mInvFullTransform;
    const Fmatrix tightxform_inv = pip_tight_sun ? RImplementation.GetPipTightSunInvFull() : Fmatrix{};
    xr_vector<sun::ray> tight_chain; // tight rays advanced to the next cascade (mirrors the full chain)

    // Create approximate ortho-xform
    // view: auto find 'up' and 'right' vectors
    Fmatrix mdir_View, mdir_Project;
    Fvector L_dir, L_up, L_right, L_pos;
    L_pos.set(sun->position);
    L_dir.set(sun->direction).normalize();
    L_right.set(1, 0, 0);
    if (_abs(L_right.dotproduct(L_dir)) > .99f)
        L_right.set(0, 0, 1);
    L_up.crossproduct(L_dir, L_right).normalize();
    L_right.crossproduct(L_up, L_dir).normalize();
    mdir_View.build_camera_dir(L_pos, L_dir, L_up);

    // THIS NEED TO BE A CONSTATNT
    Fplane light_top_plane;
    light_top_plane.build_unit_normal(L_pos, L_dir);
    const float dist = light_top_plane.classify(Device.vCameraPosition);

    // Compute volume(s) - something like a frustum for infinite directional light
    // Also compute virtual light position and sector it is inside
    xr_vector<Fplane> cull_planes;

    CFrustum cull_frustum[R__NUM_SUN_CASCADES];
    Fvector3 cull_COP[R__NUM_SUN_CASCADES];
    Fmatrix cull_xform[R__NUM_SUN_CASCADES];

    for (int cascade_ind = 0; cascade_ind < R__NUM_SUN_CASCADES; ++cascade_ind)
    {
        cull_planes.clear();

        // build viewport xform
        const float view_dim = static_cast<float>(RImplementation.o.sun_cascades_smapsize[cascade_ind]);
        const Fmatrix m_viewport{view_dim / 2.f, 0.0f, 0.0f, 0.0f, 0.0f, -view_dim / 2.f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, view_dim / 2.f, view_dim / 2.f, 0.0f, 1.0f};
        Fmatrix m_viewport_inv;

        XMStoreFloat4x4((XMFLOAT4X4*)&m_viewport_inv, XMMatrixInverse(nullptr, XMLoadFloat4x4((XMFLOAT4X4*)&m_viewport)));

        //******************************* Need to be placed after cuboid built **************************
        // COP - 100 km away
        cull_COP[cascade_ind].mad(Device.vCameraPosition, sun->direction, -tweak_COP_initial_offs);

#ifdef DEBUG
        typedef FixedConvexVolume<true> t_cuboid;
#else
        typedef FixedConvexVolume<false> t_cuboid;
#endif

        t_cuboid light_cuboid;
        {
            // Initialize the first cascade rays, then each cascade will initialize rays for next one.
            if (cascade_ind == 0 || m_sun_cascades[cascade_ind].reset_chain)
            {
                Fvector3 near_p, edge_vec;
                light_cuboid.view_frustum_rays.reserve(4);
                for (int p = 0; p < 4; p++)
                {
                    near_p = wform(fullxform_inv, sun::corners[sun::facetable[4][p]]);

                    edge_vec = wform(fullxform_inv, sun::corners[sun::facetable[5][p]]);
                    edge_vec.sub(near_p);
                    edge_vec.normalize();

                    light_cuboid.view_frustum_rays.emplace_back(near_p, edge_vec);
                }
            }
            else
                light_cuboid.view_frustum_rays = m_sun_cascades[cascade_ind].rays;

            light_cuboid.view_ray.P = Device.vCameraPosition;
            light_cuboid.view_ray.D = Device.vCameraDirection;
            light_cuboid.light_ray.P = L_pos;
            light_cuboid.light_ray.D = L_dir;
        }

        float map_size = m_sun_cascades[cascade_ind].size;

        XMStoreFloat4x4((XMFLOAT4X4*)&mdir_Project,
                        XMMatrixOrthographicOffCenterLH(-map_size * 0.5f, map_size * 0.5f, -map_size * 0.5f, map_size * 0.5f, 0.1f,
                                                        dist + /*sqrt(2)*/ 1.41421f * map_size));
        // snap view-position to pixel
        cull_xform[cascade_ind].mul(mdir_Project, mdir_View);
        Fmatrix cull_xform_inv;
        cull_xform_inv.invert(cull_xform[cascade_ind]);

        for (int p = 0; p < 8; p++)
        {
            Fvector3 xf = wform(cull_xform_inv, sun::corners[p]);
            light_cuboid.light_cuboid_points[p] = xf;
        }

        // only side planes
        for (int plane = 0; plane < 4; plane++)
        {
            for (int pt = 0; pt < 4; pt++)
            {
                int asd = sun::facetable[plane][pt];
                light_cuboid.light_cuboid_polys[plane].points[pt] = asd;
            }
        }

        Fvector lightXZshift;
        light_cuboid.compute_caster_model_fixed(cull_planes, lightXZshift, m_sun_cascades[cascade_ind].size, m_sun_cascades[cascade_ind].reset_chain);

        // Initialize rays for the next cascade
        if (cascade_ind < R__NUM_SUN_CASCADES - 1)
            m_sun_cascades[cascade_ind + 1].rays = light_cuboid.view_frustum_rays;

        // r_3dss_pip_opt_sun_frustum: extra culling planes from the tight view only. A
        // throwaway cuboid replays the same extrusion on tight rays; its shift and its
        // advanced rays are discarded (fitting/chaining above stay on the full rays), and
        // only its planes join the caster query frustum built from cull_planes below.
        if (pip_tight_sun)
        {
            t_cuboid tight_cuboid;
            if (cascade_ind == 0 || m_sun_cascades[cascade_ind].reset_chain)
            {
                tight_cuboid.view_frustum_rays.reserve(4);
                for (int p = 0; p < 4; p++)
                {
                    Fvector3 near_p = wform(tightxform_inv, sun::corners[sun::facetable[4][p]]);
                    Fvector3 edge_vec = wform(tightxform_inv, sun::corners[sun::facetable[5][p]]);
                    edge_vec.sub(near_p);
                    edge_vec.normalize();
                    tight_cuboid.view_frustum_rays.emplace_back(near_p, edge_vec);
                }
            }
            else
                tight_cuboid.view_frustum_rays = tight_chain;
            tight_cuboid.view_ray.P = Device.vCameraPosition;
            tight_cuboid.view_ray.D = Device.vCameraDirection;
            tight_cuboid.light_ray.P = L_pos;
            tight_cuboid.light_ray.D = L_dir;
            for (int p = 0; p < LIGHT_CUBOIDVERTICES_COUNT; ++p)
                tight_cuboid.light_cuboid_points[p] = light_cuboid.light_cuboid_points[p];
            for (int plane = 0; plane < LIGHT_CUBOIDSIDEPOLYS_COUNT; ++plane)
                tight_cuboid.light_cuboid_polys[plane] = light_cuboid.light_cuboid_polys[plane];

            xr_vector<Fplane> tight_planes;
            Fvector tight_shift;
            tight_cuboid.compute_caster_model_fixed(tight_planes, tight_shift, m_sun_cascades[cascade_ind].size,
                m_sun_cascades[cascade_ind].reset_chain);
            tight_chain = tight_cuboid.view_frustum_rays;
            // Keep the original planes untouched; add only the tight edge/near planes (drop the
            // trailing cuboid planes) and only if all of them fit the CFrustum plane array.
            // Otherwise skip the extra cull entirely (today's behavior).
            const int extra = pipdlssg::PipSunTightExtraPlaneCount(int(tight_planes.size()), int(LIGHT_CUBOIDSIDEPOLYS_COUNT));
            if (pipdlssg::PipSunCanAppendPlanes(int(cull_planes.size()), extra, FRUSTUM_MAXPLANES))
                for (int i = 0; i < extra; ++i)
                    cull_planes.push_back(tight_planes[i]);
        }

#ifdef DEBUG
        static bool draw_debug = false;
        if (draw_debug && cascade_ind == 0)
            for (u32 it = 0; it < cull_planes.size(); it++)
                RImplementation.Target->dbg_addplane(cull_planes[it], it * 0xFFF);
#endif

        Fvector cam_shifted = L_pos;
        cam_shifted.add(lightXZshift);

        // rebuild the view transform with the shift.
        mdir_View.identity();
        mdir_View.build_camera_dir(cam_shifted, L_dir, L_up);
        cull_xform[cascade_ind].identity();
        cull_xform[cascade_ind].mul(mdir_Project, mdir_View);
        cull_xform_inv.invert(cull_xform[cascade_ind]);

        // Create frustum for query
        cull_frustum[cascade_ind]._clear();
        for (auto& cull_plane : cull_planes)
            cull_frustum[cascade_ind]._add(cull_plane);

        {
            Fvector cam_proj = Device.vCameraPosition;
            const float align_aim_step_coef = 4.f;
            cam_proj.set(floorf(cam_proj.x / align_aim_step_coef) + align_aim_step_coef / 2, 
                         floorf(cam_proj.y / align_aim_step_coef) + align_aim_step_coef / 2,
                         floorf(cam_proj.z / align_aim_step_coef) + align_aim_step_coef / 2);
            cam_proj.mul(align_aim_step_coef);
            Fvector cam_pixel = wform(cull_xform[cascade_ind], cam_proj);
            cam_pixel = wform(m_viewport, cam_pixel);
            Fvector shift_proj = lightXZshift;
            cull_xform[cascade_ind].transform_dir(shift_proj);
            m_viewport.transform_dir(shift_proj);

            const float align_granularity = 4.f;
            shift_proj.x = shift_proj.x > 0 ? align_granularity : -align_granularity;
            shift_proj.y = shift_proj.y > 0 ? align_granularity : -align_granularity;
            shift_proj.z = 0;

            cam_pixel.x = cam_pixel.x / align_granularity - floorf(cam_pixel.x / align_granularity);
            cam_pixel.y = cam_pixel.y / align_granularity - floorf(cam_pixel.y / align_granularity);
            cam_pixel.x *= align_granularity;
            cam_pixel.y *= align_granularity;
            cam_pixel.z = 0;

            cam_pixel.sub(shift_proj);

            m_viewport_inv.transform_dir(cam_pixel);
            cull_xform_inv.transform_dir(cam_pixel);
            Fvector diff = cam_pixel;
            constexpr float sign_test = -1.f;
            diff.mul(sign_test);
            Fmatrix adjust;
            adjust.translate(diff);
            cull_xform[cascade_ind].mulB_44(adjust);
        }

        m_sun_cascades[cascade_ind].cull_xform = cull_xform[cascade_ind];

        s32 limit = RImplementation.o.sun_cascades_smapsize[cascade_ind] - 1;
        sun->X.D[cascade_ind].minX = 0;
        sun->X.D[cascade_ind].maxX = limit;
        sun->X.D[cascade_ind].minY = 0;
        sun->X.D[cascade_ind].maxY = limit;
        sun->X.D[cascade_ind].combine = cull_xform[cascade_ind];
    }

    const auto process_cascade = [&](const u32 cascade_ind) {
        // Begin SMAP-render
        auto& dsgraph = RImplementation.get_context(contexts_ids[cascade_ind]);
        {
            dsgraph.phase = CRender::PHASE_SMAP;
            dsgraph.r_pmask(true, false);
            if (visdigest::mode())
                std::snprintf(dsgraph.vis_shadow.label, sizeof(dsgraph.vis_shadow.label), "sun%u", cascade_ind);

            IRender_Sector::sector_id_t id = RImplementation.get_largest_sector();

            // Fill the database
            dsgraph.build_subspace(id, cull_frustum[cascade_ind], cull_xform[cascade_ind], cull_COP[cascade_ind], TRUE);
        }
    };

    if (ps_r2_ls_flags.test(R2FLAG_EXP_MT_SUN))
    {
        for (int cascade_ind = 0; cascade_ind < R__NUM_SUN_CASCADES; ++cascade_ind)
        {
            sun_cascade_pool.submit_detach(process_cascade, cascade_ind);
        }

        sun_cascade_pool.wait_for_tasks();
    }
    else
    {
        for (int cascade_ind = 0; cascade_ind < R__NUM_SUN_CASCADES; ++cascade_ind)
        {
            process_cascade(cascade_ind);
        }
    }

#ifdef TRACY_ENABLE
    if (RImplementation.IsRenderingPipScope())
    {
        // Cheap caster count: visuals submitted into the PiP sun cascade graphs (total over cascades).
        u32 pip_sun_casters = 0;
        for (int cascade_ind = 0; cascade_ind < R__NUM_SUN_CASCADES; ++cascade_ind)
        {
            auto& dsgraph = RImplementation.get_context(contexts_ids[cascade_ind]);
            pip_sun_casters += dsgraph.mapNormalCount + dsgraph.mapMatrixCount;
        }
        TracyPlot("pip_sun_casters", static_cast<float>(pip_sun_casters));
    }
#endif
}

namespace { bool r4attach_sun_rendered[R__NUM_SUN_CASCADES] = {}; }

void render_sun::render()
{
    // Never carry an earlier frame's "rendered" into this one.
    std::fill(std::begin(r4attach_sun_rendered), std::end(r4attach_sun_rendered), false);

    if (!o.active)
        return;

    if (need_to_render_sunshafts)
        m_sun_cascades[R__NUM_SUN_CASCADES - 1].reset_chain = last_cascade_chain_mode;

    // Capture controller-owned selection before the cascade workers start.
    const unsigned twin_frame = Device.dwFrame;
    const bool twin_pip = RImplementation.IsRenderingPipScope();
    const bool twin = r4attach::twinEnabled(twin_frame);

    // Render shadow-map
    const auto render_cascade = [&](const u32 cascade_ind) {
        // TracyD3D11Zone(HW.profiler_ctx, "render_sun::render_cascade");

        auto& dsgraph = RImplementation.get_context(contexts_ids[cascade_ind]);

        const bool bNormal = dsgraph.mapNormalCount > 0 || dsgraph.mapMatrixCount > 0;
        r4attach_sun_rendered[cascade_ind] = bNormal;
        if (bNormal)
        {
            RImplementation.Target->phase_smap_direct(dsgraph.cmd_list, sun, cascade_ind);
            dsgraph.cmd_list.set_xform_world(Fidentity);
            dsgraph.cmd_list.set_xform_view(Fidentity);
            dsgraph.cmd_list.set_xform_project(sun->X.D[cascade_ind].combine);
            if (twin) r4twin::begin(dsgraph.cmd_list.context_id, twin_frame, twin_pip, int(cascade_ind));
            {
                r4density::Scope density(twin_frame, twin_pip, int(cascade_ind));
                dsgraph.r_dsgraph_render_graph(0);
            }

            // иногда тут творится что то странное с ctable. попробуем пропускать рендеры травы для каскадов на префетче
            if (ps_r2_ls_flags.test(R2FLAG_SUN_DETAILS) && !Device.dwPrecacheFrame)
            {
                if (cascade_ind <= u32(ps_ssfx_grass_shadows.x)) // check cascade
                {
                    RImplementation.Details->Render(dsgraph.cmd_list, true);
                }
            }
            if (twin) r4twin::seal(dsgraph.cmd_list.context_id);
        }
    };

    if (ps_r2_ls_flags.test(R2FLAG_EXP_MT_SUN))
    {
        for (int cascade_ind = 0; cascade_ind < R__NUM_SUN_CASCADES; ++cascade_ind)
        {
            sun_cascade_pool.submit_detach(render_cascade, cascade_ind);
        }

        sun_cascade_pool.wait_for_tasks();
    }
    else
    {
        for (int cascade_ind = 0; cascade_ind < R__NUM_SUN_CASCADES; ++cascade_ind)
        {
            render_cascade(cascade_ind);
        }
    }
}

void render_sun::flush()
{
    if (!o.active)
        return;

    {
        PIX_EVENT(render_sun_flush);

        {
            PIX_EVENT(render_sun_cascade_0);
            accumulate_cascade(0);
        }
        {
            PIX_EVENT(render_sun_cascade_1);
            accumulate_cascade(1);
        }
        {
            PIX_EVENT(render_sun_cascade_2);
            accumulate_cascade(2);
        }
    }

    auto& cmd_list_imm = RImplementation.get_imm_context().cmd_list;
    cmd_list_imm.Invalidate();

    // Restore XForms
    cmd_list_imm.set_xform_world(Fidentity);
    cmd_list_imm.set_xform_view(Device.mView);
    cmd_list_imm.set_xform_project(Device.mProject);
}

void render_sun::accumulate_cascade(u32 cascade_ind)
{
    // TracyD3D11Zone(HW.profiler_ctx, "render_sun::accumulate_cascade");

    auto& dsgraph = RImplementation.get_context(contexts_ids[cascade_ind]);
    r4casters::accumulation(contexts_ids[cascade_ind]);

    // copy stats
    stats[cascade_ind] = dsgraph.cmd_list.stat;

    {
        if (RImplementation.IsRenderingPipScope())
            RImplementation.ApplyPipScissor(dsgraph.cmd_list, true);

        if (cascade_ind == 0)
        {
            PIX_EVENT_CTX(dsgraph.cmd_list, SE_SUN_NEAR);
            RImplementation.Target->accum_direct_cascade(dsgraph.cmd_list, SE_SUN_NEAR, m_sun_cascades[cascade_ind].cull_xform
                , m_sun_cascades[cascade_ind].cull_xform
                , m_sun_cascades[cascade_ind].bias);
        }
        else if (cascade_ind == 1)
        {
            PIX_EVENT_CTX(dsgraph.cmd_list, SE_SUN_MIDDLE);
            RImplementation.Target->accum_direct_cascade(dsgraph.cmd_list, SE_SUN_MIDDLE, m_sun_cascades[cascade_ind].cull_xform
                , m_sun_cascades[cascade_ind - 1].cull_xform
                , m_sun_cascades[cascade_ind].bias);
        }
        else if (cascade_ind == 2)
        {
            PIX_EVENT_CTX(dsgraph.cmd_list, SE_SUN_FAR);
            RImplementation.Target->accum_direct_cascade(dsgraph.cmd_list, SE_SUN_FAR, m_sun_cascades[cascade_ind].cull_xform
                , m_sun_cascades[cascade_ind - 1].cull_xform
                , m_sun_cascades[cascade_ind].bias);
        }

        if (RImplementation.IsRenderingPipScope())
            RImplementation.ApplyPipScissor(dsgraph.cmd_list, false);
    }

    dsgraph.cmd_list.submit(); // TODO: move into release (rename to submit?)
    // -r4_attach_dump_frames: this cascade's depth and matrices, R4 only.
    if (r4attach_sun_rendered[cascade_ind] && r4dump::selected())
        r4dump::sunDepth(RImplementation.Target->rt_smap_sun_cascade[cascade_ind]->pZRT[dsgraph.cmd_list.context_id],
            cascade_ind, RImplementation.IsRenderingPipScope(),
            &m_sun_cascades[cascade_ind].cull_xform.m[0][0], &Device.mView.m[0][0]);
    if (r4attach_sun_rendered[cascade_ind] && r4attach::twinEnabled(Device.dwFrame))
        r4twin::compare(dsgraph.cmd_list.context_id);
    if (r4attach_sun_rendered[cascade_ind] && r4attach::enabled(Device.dwFrame))
    {
        const char* roles[] = {"sun0", "sun1", "sun2"};
        r4attach::dsv(RImplementation.Target->rt_smap_sun_cascade[cascade_ind]->pZRT[dsgraph.cmd_list.context_id],
            Device.dwFrame, RImplementation.IsRenderingPipScope(), roles[cascade_ind]);
    }
    r4attach_sun_rendered[cascade_ind] = false; // consumed: an accumulate without a render dumps nothing
    RImplementation.release_context(dsgraph.context_id);
}

void render_sun::accumulate_only(CBackend& cmd_list)
{
    PIX_EVENT(render_sun_accumulate_only);

    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_xform_view(Device.mView);
    cmd_list.set_xform_project(Device.mProject);

    light* fuckingsun = smart_cast<light*>(RImplementation.Lights.sun_adapted._get());
    if (fuckingsun)
    {
        for (u32 c = 0; c < R__NUM_SUN_CASCADES; ++c)
        {
            const s32 limit = RImplementation.o.sun_cascades_smapsize[c] - 1;
            fuckingsun->X.D[c].minX = 0;
            fuckingsun->X.D[c].maxX = limit;
            fuckingsun->X.D[c].minY = 0;
            fuckingsun->X.D[c].maxY = limit;
            fuckingsun->X.D[c].combine = m_sun_cascades[c].cull_xform;
        }
    }

    {
        PIX_EVENT_CTX(cmd_list, SE_SUN_NEAR);
        RImplementation.Target->accum_direct_cascade(cmd_list, SE_SUN_NEAR, m_sun_cascades[0].cull_xform, m_sun_cascades[0].cull_xform, m_sun_cascades[0].bias);
    }
    {
        PIX_EVENT_CTX(cmd_list, SE_SUN_MIDDLE);
        RImplementation.Target->accum_direct_cascade(cmd_list, SE_SUN_MIDDLE, m_sun_cascades[1].cull_xform, m_sun_cascades[0].cull_xform, m_sun_cascades[1].bias);
    }
    {
        PIX_EVENT_CTX(cmd_list, SE_SUN_FAR);
        RImplementation.Target->accum_direct_cascade(cmd_list, SE_SUN_FAR, m_sun_cascades[2].cull_xform, m_sun_cascades[1].cull_xform, m_sun_cascades[2].bias);
    }

    cmd_list.Invalidate();

    cmd_list.set_xform_world(Fidentity);
    cmd_list.set_xform_view(Device.mView);
    cmd_list.set_xform_project(Device.mProject);
}
