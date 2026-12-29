#include "stdafx.h"

#include "feel_vision.h"
#include "render.h"
#include "xr_collide_form.h"
#include "igame_level.h"
#include "../xrCDB/cl_intersect.h"

namespace Feel
{

Vision::Vision(CObject const* owner) : pure_relcase(&Vision::feel_vision_relcase), m_owner(owner) {}
Vision::~Vision() { feel_vision_clear(); }

struct SFeelParam
{
    Vision* parent;
    Vision::feel_visible_Item* item;
    float vis;
    float vis_threshold;
    SFeelParam(Vision* _parent, Vision::feel_visible_Item* _item, float _vis_threshold) : parent(_parent), item(_item), vis(1.f), vis_threshold(_vis_threshold) {}
};

IC BOOL feel_vision_callback(collide::rq_result& result, LPVOID params)
{
    SFeelParam* fp = (SFeelParam*)params;
    float vis = fp->parent->feel_vision_mtl_transp(result.O, result.element, fp->item->O);
    fp->vis *= vis;
    if (nullptr == result.O && fis_zero(vis))
    {
        CDB::TRI* T = g_pGameLevel->ObjectSpace.GetStaticTris() + result.element;
        Fvector* V = g_pGameLevel->ObjectSpace.GetStaticVerts();
        fp->item->Cache.verts[0].set(V[T->verts[0]]);
        fp->item->Cache.verts[1].set(V[T->verts[1]]);
        fp->item->Cache.verts[2].set(V[T->verts[2]]);
    }
    return (fp->vis > fp->vis_threshold);
}

void Vision::o_new(CObject* O)
{
    std::scoped_lock lock{lock_visible};

    auto& I = feel_visible.emplace_back();
    I.O = O;
    I.Cache_vis = 1.f;
    I.Cache.verts[0].set(0, 0, 0);
    I.Cache.verts[1].set(0, 0, 0);
    I.Cache.verts[2].set(0, 0, 0);
    I.fuzzy = -EPS_S;
    I.cp_LP = O->get_new_local_point_on_mesh(I.bone_id);
    I.cp_LAST = O->get_last_local_point_on_mesh(I.cp_LP, I.bone_id);
    I.trans = 1.f;
}

void Vision::o_delete(CObject* O)
{
    std::scoped_lock lock{lock_visible};

    std::erase_if(feel_visible, [O](const auto& item) {
        return item.O == O;
    });
}

void Vision::feel_vision_clear()
{
    {
        std::scoped_lock lock{lock_query};

        seen.clear();
        query.clear();
        diff.clear();
    }

    {
        std::scoped_lock lock{lock_visible};

        feel_visible.clear();
    }
}

void Vision::feel_vision_relcase(CObject* object)
{
    {
        std::scoped_lock lock{lock_query};

        auto Io = std::find(seen.begin(), seen.end(), object);
        if (Io != seen.end())
            seen.erase(Io);
        Io = std::find(query.begin(), query.end(), object);
        if (Io != query.end())
            query.erase(Io);
        Io = std::find(diff.begin(), diff.end(), object);
        if (Io != diff.end())
            diff.erase(Io);
    }

    {
        o_delete(object);
    }
}

void Vision::feel_vision_query(Fmatrix& mFull, Fvector& P)
{
    std::scoped_lock lock{lock_query};

    Frustum.CreateFromMatrix(mFull, FRUSTUM_P_LRTB | FRUSTUM_P_FAR);

    // Traverse object database
    r_spatial.clear();
    g_SpatialSpace->q_frustum(r_spatial, 0, STYPE_VISIBLEFORAI, Frustum);

    // Determine visibility for dynamic part of scene
    clear_and_reserve(seen);
    for (const auto& spatial : r_spatial)
    {
        CObject* object = spatial->dcast_CObject();
        if (object && feel_vision_isRelevant(object))
        {
            seen.push_back(object);
        }
    }
    r_spatial.clear();

    if (seen.size() > 1)
    {
        std::sort(seen.begin(), seen.end());
        auto end = std::unique(seen.begin(), seen.end());
        if (end != seen.end())
            seen.erase(end, seen.end());
    }
}

void Vision::feel_vision_update(CObject* parent, Fvector& P, float dt, float vis_threshold, float body, float grass)
{
    ZoneScoped;

    {
        std::scoped_lock lock{lock_query};

        // B-A = objects, that become visible
        if (!seen.empty())
        {
            auto E = std::remove(seen.begin(), seen.end(), parent);
            seen.resize(E - seen.begin());

            {
                diff.resize(_max(seen.size(), query.size()));
                auto E = std::set_difference(seen.begin(), seen.end(), query.begin(), query.end(), diff.begin());
                diff.resize(E - diff.begin());
                for (auto& i : diff)
                    o_new(i);
            }
        }

        // A-B = objects, that are invisible
        if (!query.empty())
        {
            diff.resize(_max(seen.size(), query.size()));
            auto E = std::set_difference(query.begin(), query.end(), seen.begin(), seen.end(), diff.begin());
            diff.resize(E - diff.begin());
            for (auto& i : diff)
                o_delete(i);
        }

        // Copy results and perform traces
        query = seen;
    }

    o_trace(P, dt, vis_threshold, body, grass);
}
// What is left of the view from P to OP: 0 - something solid is on the way, below vis_threshold - plants are
float Vision::o_ray(feel_visible_Item* I, const Fvector& P, const Fvector& OP, float vis_threshold, float grass, const CObject* ignore)
{
    Fvector D;
    D.sub(OP, P);
    if (fis_zero(D.magnitude()))
        return 1.f;

    float f = D.magnitude() + .2f;
    if (f <= fuzzy_guaranteed)
        return 1.f;

    D.div(f);
    // setup ray defs & feel params
    collide::ray_defs RD(P, D, f, CDB::OPT_CULL, collide::rq_target(collide::rqtStatic | collide::rqtObject | collide::rqtObstacle));
    SFeelParam feel_params(this, I, vis_threshold);
    // check cache
    if (I->Cache.result && I->Cache.similar(P, D, f))
    {
        // similar with previous query
        feel_params.vis = I->Cache_vis;
        //					Log("cache 0");
    }
    else
    {
        float _u, _v, _range;
        if (CDB::TestRayTri(P, D, I->Cache.verts, _u, _v, _range, false) && (_range > 0 && _range < f))
        {
            feel_params.vis = 0.f;
            //						Log("cache 1");
        }
        else
        {
            // cache outdated. real query.
            VERIFY(!fis_zero(RD.dir.magnitude()));

            if (g_pGameLevel->ObjectSpace.RayQuery(RQR, RD, feel_vision_callback, &feel_params, nullptr, ignore))
            {
                I->Cache_vis = feel_params.vis;
                I->Cache.set(P, D, f, TRUE);
            }
            else
            {
                I->Cache.set(P, D, f, FALSE);
            }
            //						Log("query");
        }
    }
    //				Log("Vis",feel_params.vis);

    r_spatial.clear();
    g_SpatialSpace->q_ray(r_spatial, 0, STYPE_VISIBLEFORAI, P, D, f);

    RD.flags = CDB::OPT_ONLYFIRST;

    bool collision_found = false;
    xr_vector<ISpatial*>::const_iterator i = r_spatial.begin();
    xr_vector<ISpatial*>::const_iterator e = r_spatial.end();
    for (; i != e; ++i)
    {
        if (*i == m_owner)
            continue;

        if (*i == I->O)
            continue;

        CObject const* object = (*i)->dcast_CObject();
        RQR.r_clear();
        if (object && object->collidable.model && !object->collidable.model->RayQuery(RQR, RD))
            continue;

        collision_found = true;
        break;
    }

    if (collision_found)
        feel_params.vis = 0.f;

    if (grass > 0.f && feel_params.vis >= vis_threshold)
        feel_params.vis *= ::Render->grass_transparency(P, OP, m_owner->Position().y, I->O->Position().y, grass);

    return feel_params.vis;
}

void Vision::o_trace(Fvector& P, float dt, float vis_threshold, float body, float grass)
{
    ZoneScoped;

    RQR.r_clear();

    std::shared_lock lock{lock_visible};

    ZoneValue(feel_visible.size());

    auto I = feel_visible.begin(), E = feel_visible.end();
    for (; I != E; I++)
    {
        if (nullptr == I->O->CFORM())
        {
            I->fuzzy = -1;
            I->trans = 0.f;
            continue;
        }

        // verify relation
//        if (positive(I->fuzzy) && I->O->Position().similar(I->cp_LR_dst, lr_granularity) && P.similar(I->cp_LR_src, lr_granularity))
//            continue;

        I->cp_LR_dst = I->O->Position();
        I->cp_LR_src = P;

        bool visible = false;
        const bool plants = feel_vision_plants(I->O);
        if (plants && body > 0.f && I->bone_id != u16(-1))
        {
            // The last point seen, then random ones. Points behind something solid do not count: a head over a wall is seen as before
            float seen = 0.f, hidden = 0.f;
            for (int ray = 0; ray <= 8; ray++)
            {
                u16 bone_id = I->bone_id;
                const Fvector LP = ray ? I->O->get_new_local_point_on_mesh(bone_id) : I->cp_LP;
                const Fvector OP = I->O->get_last_local_point_on_mesh(LP, bone_id);
                const float vis = o_ray(&*I, P, OP, vis_threshold, grass, I->O);
                if (vis >= vis_threshold)
                {
                    if (!visible)
                    {
                        visible = true;
                        I->cp_LP = LP;
                        I->bone_id = bone_id;
                        I->cp_LAST = OP;
                    }
                    seen += ray ? 1.f : 0.f;
                }
                else if (vis > 0.f)
                    hidden += ray ? 1.f : 0.f;
            }

            I->seen = I->seen * 0.6f + seen;
            I->hidden = I->hidden * 0.6f + hidden;
            I->part = I->seen + I->hidden > EPS_S ? I->seen / (I->seen + I->hidden) : 1.f;
            visible = visible && I->part >= body;
        }
        else
        {
            I->part = 1.f;
            I->cp_LAST = I->O->get_last_local_point_on_mesh(I->cp_LP, I->bone_id);
            I->trans = o_ray(&*I, P, I->cp_LAST, vis_threshold, plants ? grass : 0.f, nullptr);
            visible = I->trans >= vis_threshold;
            if (!visible) // INVISIBLE, choose next point
                I->cp_LP = I->O->get_new_local_point_on_mesh(I->bone_id);
        }

        I->fuzzy += (visible ? fuzzy_update_vis : -fuzzy_update_novis) * dt;
        clamp(I->fuzzy, -.5f, 1.f);
    }
}

float Vision::feel_vision_get_part(const CObject* _O)
{
    std::shared_lock lock{lock_visible};

    for (const auto& it : feel_visible)
        if (it.O == _O)
            return it.part;
    return 1.f;
}

float Vision::feel_vision_get_transparency(const CObject* _O) const
{
    for (const auto& it : feel_visible)
        if (it.O == _O)
            return it.trans;
    return -1.f;
}
}; // namespace Feel