// SkeletonX.cpp: implementation of the CSkeletonX class.
//
//////////////////////////////////////////////////////////////////////

#include "stdafx.h"

#include "../../xr_3da/Render.h"
#include "SkeletonX.h"
#include "SkeletonCustom.h"
#include "../../xr_3da/fmesh.h"
#include "../../xrCDB/cl_intersect.h"
#include "PipEyecup.h"
#include "../../Include/pip_dlssg_math.h" // PipLensFrameResolve (pure registration decision)
#include <mutex>
#include <atomic>

Fvector4 g_pip_lens_clamp_rect_rt{0.f, 0.f, -1.f, -1.f}; // H2: u1 < u0 = clamp inactive

namespace
{
// [PiP eyecup v2] ustawia pip_eyecup_d dla biezacego drawa (definicja na koncu pliku)
void pec_set_draw_constant(CBackend& cmd_list, const CSkeletonX* X);
} // namespace

//////////////////////////////////////////////////////////////////////
// Body Part
//////////////////////////////////////////////////////////////////////
void CSkeletonX::AfterLoad(CKinematics* parent, u16 child_idx)
{
    SetParent(parent);
    ChildIDX = child_idx;
    pipMeshId = 0;
}
void CSkeletonX::_Copy(CSkeletonX* B)
{
    Parent = nullptr;
    ChildIDX = B->ChildIDX;
    pipMeshId = 0;
    Vertices1W = B->Vertices1W;
    Vertices2W = B->Vertices2W;
    Vertices3W = B->Vertices3W;
    Vertices4W = B->Vertices4W;
    BonesUsed = B->BonesUsed;

    // caution - overlapped (union)
    cache_DiscardID = B->cache_DiscardID;
    cache_vCount = B->cache_vCount;
    cache_vOffset = B->cache_vOffset;
    RenderMode = B->RenderMode;
    RMS_boneid = B->RMS_boneid;
    RMS_bonecount = B->RMS_bonecount;

    m_Indices = B->m_Indices;
}

bool fill_array(Fvector4* bones_array, CKinematics* parent, bool need_old, u32 size)
{
    if (!bones_array)
        return false;

    for (u32 mid = 0; mid < size; mid++)
    {
        const Fmatrix& M = (need_old) ? parent->LL_GetTransform_R_old(u16(mid)) : parent->LL_GetTransform_R(u16(mid));

        bones_array->set(M._11, M._21, M._31, M._41);
        bones_array++;
        bones_array->set(M._12, M._22, M._32, M._42);
        bones_array++;
        bones_array->set(M._13, M._23, M._33, M._43);
        bones_array++;
    }
    return true;
}

//////////////////////////////////////////////////////////////////////
void CSkeletonX::_Render(CBackend& cmd_list, ref_geom& hGeom, u32 vCount, u32 iOffset, u32 pCount)
{
    Parent->StoreVisualMatrix(cmd_list.xforms.m_w);
    cmd_list.set_xform_world_old(Parent->mOldWorldMartrix);
    pec_set_draw_constant(cmd_list, this); // [PiP eyecup v2] czy ten draw to korpus lunety (SUSAT, od v6 takze PSO)

    cmd_list.stat.r.s_dynamic.add(vCount);
    switch (RenderMode)
    {
    case RM_SKINNING_SOFT: {
        ASSERT_FMT(RenderMode != RM_SKINNING_SOFT, "cannot use soft render!");
    }break;
    case RM_SINGLE: {
        Fmatrix W;
        W.mul_43(cmd_list.xforms.m_w, Parent->LL_GetTransform_R(u16(RMS_boneid)));
        Fmatrix O;
        O.mul_43(cmd_list.xforms.m_w_old, Parent->LL_GetTransform_R_old(u16(RMS_boneid)));
        cmd_list.set_xform_world(W);
        cmd_list.set_xform_world_old(O);
        cmd_list.set_Geometry(hGeom);
        cmd_list.Render(D3DPT_TRIANGLELIST, 0, 0, vCount, iOffset, pCount);
        cmd_list.stat.r.s_dynamic_inst.add(vCount);
    }
    break;
    case RM_SKINNING_1B:
    case RM_SKINNING_2B:
    case RM_SKINNING_3B:
    case RM_SKINNING_4B: {
        // transfer matrices
        const u32 c_bones_array_size = RMS_bonecount * sizeof(Fvector4) * 3;
        const u32 c_bones_array_size_old = c_bones_array_size;

        static const shared_str s_bones_array_const{"sbones_array"}, s_bones_array_const_old{"sbones_array_old"};

        Fvector4* c_bones_array{};
        Fvector4* c_bones_array_old{};
        cmd_list.get_ConstantDirect(s_bones_array_const, c_bones_array_size, reinterpret_cast<void**>(&c_bones_array), nullptr, nullptr);
        cmd_list.get_ConstantDirect(s_bones_array_const_old, c_bones_array_size_old, reinterpret_cast<void**>(&c_bones_array_old), nullptr, nullptr);

        if (!fill_array(c_bones_array, Parent, false, RMS_bonecount) || !fill_array(c_bones_array_old, Parent, true, RMS_bonecount))
        {
            static bool logged{}; // чтоб не спамить в лог по сто раз за кадр.
            if (!logged)
            {
                logged = true;
                Msg("!![%s] Can't get/create some bone array for model [%s] with [%u] bones. Most likely, an incorrect shader is assigned there.", __FUNCTION__,
                    this->Parent->dbg_name.c_str(), RMS_bonecount);
            }
        }

        // render
        cmd_list.set_Geometry(hGeom);
        cmd_list.Render(D3DPT_TRIANGLELIST, 0, 0, vCount, iOffset, pCount);
        if (RM_SKINNING_1B == RenderMode)
            cmd_list.stat.r.s_dynamic_1B.add(vCount);
        else if (RM_SKINNING_2B == RenderMode)
            cmd_list.stat.r.s_dynamic_2B.add(vCount);
        else if (RM_SKINNING_3B == RenderMode)
            cmd_list.stat.r.s_dynamic_3B.add(vCount);
        else if (RM_SKINNING_4B == RenderMode)
            cmd_list.stat.r.s_dynamic_4B.add(vCount);
    }
    break;
    }

    cmd_list.set_xform_world_old(Fidentity);
}

void CSkeletonX::_Load(const char* N, IReader* data, u32& dwVertCount)
{
    pipMeshId = 0;
    xr_vector<u16> bids;

    // Load vertices
    R_ASSERT(data->find_chunk(OGF_VERTICES));

    constexpr u16 hw_bones_cnt = 254;

    u16 sw_bones_cnt = 0;

    u32 dwVertType, it/*, size, crc*/;
    dwVertType = data->r_u32();
    dwVertCount = data->r_u32();

    RenderMode = RM_SKINNING_SOFT;
    Render->shader_option_skinning(-1);

    switch (dwVertType)
    {
    case OGF_VERTEXFORMAT_FVF_1L: // 1-Link
    case 1: {
        //size = dwVertCount * sizeof(vertBoned1W);
        const vertBoned1W* pVO = (vertBoned1W*)data->pointer();

        for (it = 0; it < dwVertCount; ++it)
        {
            const vertBoned1W& VB = pVO[it];
            u16 mid = (u16)VB.matrix;

            if (bids.end() == std::find(bids.begin(), bids.end(), mid))
                bids.push_back(mid);

            sw_bones_cnt = _max(sw_bones_cnt, mid);
        }
        if (1 == bids.size())
        {
            // HW- single bone
            RenderMode = RM_SINGLE;
            RMS_boneid = *bids.begin();
            Render->shader_option_skinning(0);
        }
        else if (sw_bones_cnt <= hw_bones_cnt)
        {
            // HW- one weight
            RenderMode = RM_SKINNING_1B;
            RMS_bonecount = sw_bones_cnt + 1;
            Render->shader_option_skinning(1);
        }
        else
        {
            // software
            //crc = crc32(data->pointer(), size);
            Vertices1W.create(dwVertCount, (vertBoned1W*)data->pointer());
            Render->shader_option_skinning(-1);
        }
    }
    break;
    case OGF_VERTEXFORMAT_FVF_2L: // 2-Link
    case 2: {
        //size = dwVertCount * sizeof(vertBoned2W);
        const vertBoned2W* pVO = (vertBoned2W*)data->pointer();

        for (it = 0; it < dwVertCount; ++it)
        {
            const vertBoned2W& VB = pVO[it];
            sw_bones_cnt = _max(sw_bones_cnt, VB.matrix0);
            sw_bones_cnt = _max(sw_bones_cnt, VB.matrix1);

            if (bids.end() == std::find(bids.begin(), bids.end(), VB.matrix0))
                bids.push_back(VB.matrix0);

            if (bids.end() == std::find(bids.begin(), bids.end(), VB.matrix1))
                bids.push_back(VB.matrix1);
        }
        //.			R_ASSERT(sw_bones_cnt<=hw_bones_cnt);
        if (sw_bones_cnt <= hw_bones_cnt)
        {
            // HW- two weights
            RenderMode = RM_SKINNING_2B;
            RMS_bonecount = sw_bones_cnt + 1;
            Render->shader_option_skinning(2);
        }
        else
        {
            // software
            //crc = crc32(data->pointer(), size);
            Vertices2W.create(dwVertCount, (vertBoned2W*)data->pointer());
            Render->shader_option_skinning(-1);
        }
    }
    break;
    case OGF_VERTEXFORMAT_FVF_3L: // 3-Link
    case 3: {
        //size = dwVertCount * sizeof(vertBoned3W);
        const vertBoned3W* pVO = (vertBoned3W*)data->pointer();

        for (it = 0; it < dwVertCount; ++it)
        {
            const vertBoned3W& VB = pVO[it];
            for (unsigned short i : VB.m)
            {
                sw_bones_cnt = _max(sw_bones_cnt, i);

                if (bids.end() == std::find(bids.begin(), bids.end(), i))
                    bids.push_back(i);
            }
        }
        //.			R_ASSERT(sw_bones_cnt<=hw_bones_cnt);
        if ((sw_bones_cnt <= hw_bones_cnt))
        {
            RenderMode = RM_SKINNING_3B;
            RMS_bonecount = sw_bones_cnt + 1;
            Render->shader_option_skinning(3);
        }
        else
        {
            //crc = crc32(data->pointer(), size);
            Vertices3W.create(dwVertCount, (vertBoned3W*)data->pointer());
            Render->shader_option_skinning(-1);
        }
    }
    break;
    case OGF_VERTEXFORMAT_FVF_4L: // 4-Link
    case 4: {
        //size = dwVertCount * sizeof(vertBoned4W);
        const vertBoned4W* pVO = (vertBoned4W*)data->pointer();

        for (it = 0; it < dwVertCount; ++it)
        {
            const vertBoned4W& VB = pVO[it];

            for (unsigned short i : VB.m)
            {
                sw_bones_cnt = _max(sw_bones_cnt, i);

                if (bids.end() == std::find(bids.begin(), bids.end(), i))
                    bids.push_back(i);
            }
        }
        //.			R_ASSERT(sw_bones_cnt<=hw_bones_cnt);
        if (sw_bones_cnt <= hw_bones_cnt)
        {
            RenderMode = RM_SKINNING_4B;
            RMS_bonecount = sw_bones_cnt + 1;
            Render->shader_option_skinning(4);
        }
        else
        {
            //crc = crc32(data->pointer(), size);
            Vertices4W.create(dwVertCount, (vertBoned4W*)data->pointer());
            Render->shader_option_skinning(-1);
        }
    }
    break;
    default: FATAL("Invalid vertex type in skinned model '%s'", N); break;
    }
    if (bids.size() > 1)
    {
        //crc = crc32(&*bids.begin(), bids.size() * sizeof(u16));
        BonesUsed.create(bids.size(), &*bids.begin());
    }
}

BOOL CSkeletonX::has_visible_bones()
{
    if (RM_SINGLE == RenderMode)
    {
        return Parent->LL_GetBoneVisible((u16)RMS_boneid);
    }

    for (u32 it = 0; it < BonesUsed.size(); it++)
        if (Parent->LL_GetBoneVisible(BonesUsed[it]))
        {
            return TRUE;
        }
    return FALSE;
}

void get_pos_bones(const vertBoned1W& v, Fvector& p, CKinematics* Parent)
{
    const Fmatrix& xform = Parent->LL_GetBoneInstance((u16)v.matrix).mRenderTransform;
    xform.transform_tiny(p, v.P);
}

void get_pos_bones(const vertBoned2W& vert, Fvector& p, CKinematics* Parent)
{
    Fvector P0, P1;

    const Fmatrix& xform0 = Parent->LL_GetBoneInstance(vert.matrix0).mRenderTransform;
    const Fmatrix& xform1 = Parent->LL_GetBoneInstance(vert.matrix1).mRenderTransform;
    xform0.transform_tiny(P0, vert.P);
    xform1.transform_tiny(P1, vert.P);
    p.lerp(P0, P1, vert.w);
}

void get_pos_bones(const vertBoned3W& vert, Fvector& p, CKinematics* Parent)
{
    const Fmatrix& M0 = Parent->LL_GetBoneInstance(vert.m[0]).mRenderTransform;
    const Fmatrix& M1 = Parent->LL_GetBoneInstance(vert.m[1]).mRenderTransform;
    const Fmatrix& M2 = Parent->LL_GetBoneInstance(vert.m[2]).mRenderTransform;

    Fvector P0, P1, P2;
    M0.transform_tiny(P0, vert.P);
    P0.mul(vert.w[0]);
    M1.transform_tiny(P1, vert.P);
    P1.mul(vert.w[1]);
    M2.transform_tiny(P2, vert.P);
    P2.mul(1.0f - vert.w[0] - vert.w[1]);

    p = P0;
    p.add(P1);
    p.add(P2);
}
void get_pos_bones(const vertBoned4W& vert, Fvector& p, CKinematics* Parent)
{
    const Fmatrix& M0 = Parent->LL_GetBoneInstance(vert.m[0]).mRenderTransform;
    const Fmatrix& M1 = Parent->LL_GetBoneInstance(vert.m[1]).mRenderTransform;
    const Fmatrix& M2 = Parent->LL_GetBoneInstance(vert.m[2]).mRenderTransform;
    const Fmatrix& M3 = Parent->LL_GetBoneInstance(vert.m[3]).mRenderTransform;

    Fvector P0, P1, P2, P3;
    M0.transform_tiny(P0, vert.P);
    P0.mul(vert.w[0]);
    M1.transform_tiny(P1, vert.P);
    P1.mul(vert.w[1]);
    M2.transform_tiny(P2, vert.P);
    P2.mul(vert.w[2]);
    M3.transform_tiny(P3, vert.P);
    P3.mul(1.0f - vert.w[0] - vert.w[1] - vert.w[2]);

    p = P0;
    p.add(P1);
    p.add(P2);
    p.add(P3);
}

//-----------------------------------------------------------------------------------------------------
// Wallmarks
//-----------------------------------------------------------------------------------------------------

BOOL CSkeletonX::_PickBoneSoft1W(IKinematics::pick_result& r, float dist, const Fvector& S, const Fvector& D, u16* indices, CBoneData::FacesVec& faces) const
{
    return pick_bone<vertBoned1W>(Vertices1W, Parent, r, dist, S, D, indices, faces);
}

BOOL CSkeletonX::_PickBoneSoft2W(IKinematics::pick_result& r, float dist, const Fvector& S, const Fvector& D, u16* indices, CBoneData::FacesVec& faces)
{
    return pick_bone<vertBoned2W>(Vertices2W, Parent, r, dist, S, D, indices, faces);
}

BOOL CSkeletonX::_PickBoneSoft3W(IKinematics::pick_result& r, float dist, const Fvector& S, const Fvector& D, u16* indices, CBoneData::FacesVec& faces)
{
    return pick_bone<vertBoned3W>(Vertices3W, Parent, r, dist, S, D, indices, faces);
}

BOOL CSkeletonX::_PickBoneSoft4W(IKinematics::pick_result& r, float dist, const Fvector& S, const Fvector& D, u16* indices, CBoneData::FacesVec& faces)
{
    return pick_bone<vertBoned4W>(Vertices4W, Parent, r, dist, S, D, indices, faces);
}

// Fill Vertices
void CSkeletonX::_FillVerticesSoft1W(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16* indices, CBoneData::FacesVec& faces)
{
    VERIFY(*Vertices1W);
    for (const unsigned short& face : faces)
    {
        Fvector p[3];
        const u32 idx = face * 3;
        CSkeletonWallmark::WMFace F;
        for (u32 k = 0; k < 3; k++)
        {
            vertBoned1W& vert = Vertices1W[indices[idx + k]];
            F.bone_id[k][0] = (u16)vert.matrix;
            F.bone_id[k][1] = F.bone_id[k][0];
            F.bone_id[k][2] = F.bone_id[k][0];
            F.bone_id[k][3] = F.bone_id[k][0];
            F.weight[k][0] = 0.f;
            F.weight[k][1] = 0.f;
            F.weight[k][2] = 0.f;
            const Fmatrix& xform = Parent->LL_GetBoneInstance(F.bone_id[k][0]).mRenderTransform;
            F.vert[k].set(vert.P);
            xform.transform_tiny(p[k], F.vert[k]);
        }
        Fvector test_normal;
        test_normal.mknormal(p[0], p[1], p[2]);
        const float cosa = test_normal.dotproduct(normal);
        if (cosa < EPS)
            continue;
        if (CDB::TestSphereTri(wm.ContactPoint(), size, p))
        {
            Fvector UV;
            for (u32 k = 0; k < 3; k++)
            {
                Fvector2& uv = F.uv[k];
                view.transform_tiny(UV, p[k]);
                uv.x = (1 + UV.x) * .5f;
                uv.y = (1 - UV.y) * .5f;
            }
            wm.m_Faces.push_back(F);
        }
    }
}

void CSkeletonX::_FillVerticesSoft2W(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16* indices, CBoneData::FacesVec& faces)
{
    VERIFY(*Vertices2W);
    for (const unsigned short& face : faces)
    {
        Fvector p[3];
        const u32 idx = face * 3;
        CSkeletonWallmark::WMFace F;
        for (u32 k = 0; k < 3; k++)
        {
            Fvector P0, P1;
            vertBoned2W& vert = Vertices2W[indices[idx + k]];
            F.bone_id[k][0] = vert.matrix0;
            F.bone_id[k][1] = vert.matrix1;
            F.bone_id[k][2] = F.bone_id[k][1];
            F.bone_id[k][3] = F.bone_id[k][1];
            F.weight[k][0] = vert.w;
            F.weight[k][1] = 0.f;
            F.weight[k][2] = 0.f;
            Fmatrix& xform0 = Parent->LL_GetBoneInstance(F.bone_id[k][0]).mRenderTransform;
            Fmatrix& xform1 = Parent->LL_GetBoneInstance(F.bone_id[k][1]).mRenderTransform;
            F.vert[k].set(vert.P);
            xform0.transform_tiny(P0, F.vert[k]);
            xform1.transform_tiny(P1, F.vert[k]);
            p[k].lerp(P0, P1, F.weight[k][0]);
        }
        Fvector test_normal;
        test_normal.mknormal(p[0], p[1], p[2]);
        const float cosa = test_normal.dotproduct(normal);
        if (cosa < EPS)
            continue;
        if (CDB::TestSphereTri(wm.ContactPoint(), size, p))
        {
            Fvector UV;
            for (u32 k = 0; k < 3; k++)
            {
                Fvector2& uv = F.uv[k];
                view.transform_tiny(UV, p[k]);
                uv.x = (1 + UV.x) * .5f;
                uv.y = (1 - UV.y) * .5f;
            }
            wm.m_Faces.push_back(F);
        }
    }
}

void CSkeletonX::_FillVerticesSoft3W(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16* indices, CBoneData::FacesVec& faces)
{
    VERIFY(*Vertices3W);
    for (const unsigned short& face : faces)
    {
        Fvector p[3];
        const u32 idx = face * 3;
        CSkeletonWallmark::WMFace F;

        for (u32 k = 0; k < 3; k++)
        {
            const vertBoned3W& vert = Vertices3W[indices[idx + k]];
            F.bone_id[k][0] = vert.m[0];
            F.bone_id[k][1] = vert.m[1];
            F.bone_id[k][2] = vert.m[2];
            F.bone_id[k][3] = F.bone_id[k][2];
            F.weight[k][0] = vert.w[0];
            F.weight[k][1] = vert.w[1];
            F.weight[k][2] = 0.f;
            vert.get_pos(F.vert[k]);
            get_pos_bones(vert, p[k], Parent);
        }
        Fvector test_normal;
        test_normal.mknormal(p[0], p[1], p[2]);
        const float cosa = test_normal.dotproduct(normal);
        if (cosa < EPS)
            continue;

        if (CDB::TestSphereTri(wm.ContactPoint(), size, p))
        {
            Fvector UV;
            for (u32 k = 0; k < 3; k++)
            {
                Fvector2& uv = F.uv[k];
                view.transform_tiny(UV, p[k]);
                uv.x = (1 + UV.x) * .5f;
                uv.y = (1 - UV.y) * .5f;
            }
            wm.m_Faces.push_back(F);
        }
    }
}

void CSkeletonX::_FillVerticesSoft4W(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16* indices, CBoneData::FacesVec& faces)
{
    VERIFY(*Vertices4W);
    for (const unsigned short& face : faces)
    {
        Fvector p[3];
        const u32 idx = face * 3;
        CSkeletonWallmark::WMFace F;

        for (u32 k = 0; k < 3; k++)
        {
            const vertBoned4W& vert = Vertices4W[indices[idx + k]];
            F.bone_id[k][0] = vert.m[0];
            F.bone_id[k][1] = vert.m[1];
            F.bone_id[k][2] = vert.m[2];
            F.bone_id[k][3] = vert.m[3];
            F.weight[k][0] = vert.w[0];
            F.weight[k][1] = vert.w[1];
            F.weight[k][2] = vert.w[2];
            vert.get_pos(F.vert[k]);
            get_pos_bones(vert, p[k], Parent);
        }
        Fvector test_normal;
        test_normal.mknormal(p[0], p[1], p[2]);
        const float cosa = test_normal.dotproduct(normal);
        if (cosa < EPS)
            continue;

        if (CDB::TestSphereTri(wm.ContactPoint(), size, p))
        {
            Fvector UV;
            for (u32 k = 0; k < 3; k++)
            {
                Fvector2& uv = F.uv[k];
                view.transform_tiny(UV, p[k]);
                uv.x = (1 + UV.x) * .5f;
                uv.y = (1 - UV.y) * .5f;
            }
            wm.m_Faces.push_back(F);
        }
    }
}

void CSkeletonX::_DuplicateIndices(const char* N, IReader* data)
{
    //	We will have trouble with container since don't know were to take readable indices
    VERIFY(!data->find_chunk(OGF_ICONTAINER));
    //	Index buffer replica since we can't read from index buffer in DX10
    // ref_smem<u16>			Indices;
    R_ASSERT(data->find_chunk(OGF_INDICES));
    const u32 iCount = data->r_u32();

    //u32 size = iCount * 2;
    //u32 crc = crc32(data->pointer(), size);
    m_Indices.create(iCount, (u16*)data->pointer());
}

//////////////////////////////////////////////////////////////////////
// [PiP eyecup] PiP 3D okular - patrz PipEyecup.h
//////////////////////////////////////////////////////////////////////
namespace
{
struct SPipVert
{
    Fvector P; // pozycja w przestrzeni bind modelu
    float u, v;
    u32 nb; // liczba kosci
    u16 bone[4];
    float w[4];
};

void pip_vert(const vertBoned1W& s, SPipVert& d)
{
    d.P = s.P;
    d.u = s.u;
    d.v = s.v;
    d.nb = 1;
    d.bone[0] = u16(s.matrix);
    d.w[0] = 1.f;
}
void pip_vert(const vertBoned2W& s, SPipVert& d)
{
    d.P = s.P;
    d.u = s.u;
    d.v = s.v;
    d.nb = 2;
    d.bone[0] = s.matrix0;
    d.bone[1] = s.matrix1;
    d.w[0] = 1.f - s.w; // jak vertHW_2W::get_pos_bones: lerp(P0, P1, w)
    d.w[1] = s.w;
}
void pip_vert(const vertBoned3W& s, SPipVert& d)
{
    d.P = s.P;
    d.u = s.u;
    d.v = s.v;
    d.nb = 3;
    for (u32 i = 0; i < 3; ++i)
        d.bone[i] = s.m[i];
    d.w[0] = s.w[0];
    d.w[1] = s.w[1];
    d.w[2] = 1.f - s.w[0] - s.w[1];
}
void pip_vert(const vertBoned4W& s, SPipVert& d)
{
    d.P = s.P;
    d.u = s.u;
    d.v = s.v;
    d.nb = 4;
    for (u32 i = 0; i < 4; ++i)
        d.bone[i] = s.m[i];
    d.w[0] = s.w[0];
    d.w[1] = s.w[1];
    d.w[2] = s.w[2];
    d.w[3] = 1.f - s.w[0] - s.w[1] - s.w[2];
}

u16 pip_dominant_bone(const SPipVert& v)
{
    u32 best = 0;
    for (u32 i = 1; i < v.nb; ++i)
        if (v.w[i] > v.w[best])
            best = i;
    return v.bone[best];
}
} // namespace

bool CSkeletonX::PipLensFit(Fvector& c, Fvector& du, Fvector& dv, u16& bone, float& rms, float& maxRes, bool& rigid, xr_vector<u16>& usedBones)
{
    // Least squares: P = c + (u - 0.5) * du + (v - 0.5) * dv  (planar lens disc mapping)
    double M[3][3]{}, B[3][3]{};
    u32 used{};
    xr_vector<std::pair<u16, u32>> votes;
    bool all_single = true; // every disc vertex single-boned (rigidity in bind space)
    u16 first_bone = u16(-1);
    usedBones.clear();

    const auto for_each_vertex = [this](auto&& body) {
        SPipVert pv;
        for (u32 i = 0, n = Vertices1W.size(); i < n; ++i)
        {
            pip_vert(Vertices1W[i], pv);
            body(pv);
        }
        for (u32 i = 0, n = Vertices2W.size(); i < n; ++i)
        {
            pip_vert(Vertices2W[i], pv);
            body(pv);
        }
        for (u32 i = 0, n = Vertices3W.size(); i < n; ++i)
        {
            pip_vert(Vertices3W[i], pv);
            body(pv);
        }
        for (u32 i = 0, n = Vertices4W.size(); i < n; ++i)
        {
            pip_vert(Vertices4W[i], pv);
            body(pv);
        }
    };

    for_each_vertex([&](const SPipVert& pv) {
        if (pv.u <= 1.5f) // nakladka 2D korpusu ma u > 1.5 (jak w 3dss_*.gs)
        {
            const double x[3] = {1.0, double(pv.u) - 0.5, double(pv.v) - 0.5};
            for (int i = 0; i < 3; ++i)
            {
                for (int j = 0; j < 3; ++j)
                    M[i][j] += x[i] * x[j];
                B[i][0] += x[i] * pv.P.x;
                B[i][1] += x[i] * pv.P.y;
                B[i][2] += x[i] * pv.P.z;
            }
            const u16 b = pip_dominant_bone(pv);
            auto it = std::find_if(votes.begin(), votes.end(), [b](const std::pair<u16, u32>& e) { return e.first == b; });
            if (it == votes.end())
                votes.emplace_back(b, 1u);
            else
                ++it->second;
            if (pv.nb != 1)
                all_single = false;
            else if (first_bone == u16(-1))
                first_bone = pv.bone[0];
            else if (pv.bone[0] != first_bone)
                all_single = false; // same weight count, different bone: not rigid in bind space
            for (u32 k = 0; k < pv.nb; ++k)
                if (std::find(usedBones.begin(), usedBones.end(), pv.bone[k]) == usedBones.end())
                    usedBones.push_back(pv.bone[k]);
            ++used;
        }
    });

    rms = used ? 0.f : -1.f; // -1: no disc vertices (e.g. only the 2D body overlay)
    maxRes = 0.f;
    rigid = false;
    if (used < 6)
        return false;
    // Set before every failure return below, so callers never read uninitialized outputs.

    const double det = M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) +
        M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0]);
    if (std::abs(det) < 1e-12)
        return false;

    double I[3][3];
    I[0][0] = (M[1][1] * M[2][2] - M[1][2] * M[2][1]) / det;
    I[0][1] = (M[0][2] * M[2][1] - M[0][1] * M[2][2]) / det;
    I[0][2] = (M[0][1] * M[1][2] - M[0][2] * M[1][1]) / det;
    I[1][0] = (M[1][2] * M[2][0] - M[1][0] * M[2][2]) / det;
    I[1][1] = (M[0][0] * M[2][2] - M[0][2] * M[2][0]) / det;
    I[1][2] = (M[0][2] * M[1][0] - M[0][0] * M[1][2]) / det;
    I[2][0] = (M[1][0] * M[2][1] - M[1][1] * M[2][0]) / det;
    I[2][1] = (M[0][1] * M[2][0] - M[0][0] * M[2][1]) / det;
    I[2][2] = (M[0][0] * M[1][1] - M[0][1] * M[1][0]) / det;

    Fvector S[3];
    for (int i = 0; i < 3; ++i)
    {
        double s[3]{};
        for (int k = 0; k < 3; ++k)
            for (int a = 0; a < 3; ++a)
                s[a] += I[i][k] * B[k][a];
        S[i].set(float(s[0]), float(s[1]), float(s[2]));
    }
    c = S[0];
    du = S[1];
    dv = S[2];

    u32 best_votes{};
    for (const auto& [b, n] : votes)
        if (n > best_votes)
        {
            best_votes = n;
            bone = b;
        }

    double err{}, worst{};
    for_each_vertex([&](const SPipVert& pv) {
        if (pv.u <= 1.5f)
        {
            Fvector f;
            f.mad(c, du, pv.u - 0.5f).mad(dv, pv.v - 0.5f);
            const double d2 = double(f.distance_to_sqr(pv.P));
            err += d2;
            if (d2 > worst)
                worst = d2;
        }
    });
    rms = float(std::sqrt(err / double(used)));
    // Residuals are linear in position, so the worst vertex residual bounds the whole
    // surface (every triangle interior interpolates its vertices). A UV-degenerate triangle
    // passes the GS through unscaled and stays inside the unscaled disc, also covered.
    maxRes = float(std::sqrt(worst));
    rigid = all_single;
    return true;
}

// H5 + fix round 8 (J2): replicate the lens GS expansion for the triangles that reach
// the PiP-sampling branch. The GS (3dss_reticle.gs:20-81, susat likewise) scales every
// non-body triangle (all three UVs <= 1.5) about the extrapolated lens UV center; body
// triangles (any UV u > 1.5) never reach the PiP sample: the GS drops them while PiP is
// on (3dss_reticle.gs:20-31, s3ds_pip_params.x > 0.5) and the PS discards them
// (3dss_reticle.ps:552-555), so they are skipped and only counted. The opaque bezel
// (past the glass edge) only reads the main scene and returns before any PiP sample
// (3dss_reticle.ps:583-586; the first glass-section PiP reads are at :881/:896), but a
// per-triangle skip is not decidable from CPU data: the bezel blend width depends on
// the screen-space derivative, which the CPU cannot bound, so rim triangles are kept
// and an unstable one still invalidates the expansion. Expanded positions are
// C + S*(P - C) with the per-triangle center C, so the drawn radius from the fitted
// center c is expE + S*expD for the mesh scale S; passR bounds the plain positions of
// every kept triangle (used when S == 1, where the GS passes everything through).
// A triangle the GS passes through unscaled (|det| below the GS threshold) bounds its
// plain positions. False when the mesh cannot be bounded: more than one populated
// weight array (the index replica would be ambiguous), missing or inconsistent index
// data, or an unstable center extrapolation (the caller falls back to the formula,
// except at S == 1 where passR still applies).
bool CSkeletonX::PipLensGsBound(SPipLensGsBound& b, const Fvector& c, const Fvector& du, const Fvector& dv)
{
    b = SPipLensGsBound{};
    // Fix round 10 (L1): the lens-plane normal for the slab half-thickness. It needs
    // the same stable-plane test as the projection (PipLensProjectSlab): a
    // near-parallel axis pair has no proven normal, so tOk stays false and the
    // caller keeps the sphere envelope.
    Fvector n;
    n.crossproduct(du, dv);
    if (n.square_magnitude() > du.square_magnitude() * dv.square_magnitude() * 1e-6f)
    {
        n.normalize();
        b.tOk = true;
    }
    const u32 n1 = Vertices1W.size(), n2 = Vertices2W.size(), n3 = Vertices3W.size(), n4 = Vertices4W.size();
    if ((n1 ? 1 : 0) + (n2 ? 1 : 0) + (n3 ? 1 : 0) + (n4 ? 1 : 0) != 1)
        return false;
    // Fix round 10 (L1): off-plane |distance from the lens plane| accumulator
    // (bind units). A non-finite offset bounds nothing: it unproves the thickness
    // (the radius path is untouched and keeps its own behavior).
    Fvector d;
    const auto noteOff = [&](const Fvector& P, const Fvector& org, float& acc) {
        d.sub(P, org);
        const float o = _abs(d.dotproduct(n));
        if (!std::isfinite(o))
            b.tOk = false;
        else if (b.tOk)
            acc = _max(acc, o);
    };
    const u32 vCount = n1 + n2 + n3 + n4; // exactly one array is populated
    const u32 iCount = m_Indices.size();
    if (iCount < 3 || (iCount % 3) != 0)
        return false;
    for (u32 t = 0; t < iCount; t += 3)
    {
        const u32 ii[3] = {m_Indices[t], m_Indices[t + 1], m_Indices[t + 2]};
        if (ii[0] >= vCount || ii[1] >= vCount || ii[2] >= vCount)
            return false;
        SPipVert v[3];
        if (n1)
        {
            pip_vert(Vertices1W[ii[0]], v[0]);
            pip_vert(Vertices1W[ii[1]], v[1]);
            pip_vert(Vertices1W[ii[2]], v[2]);
        }
        else if (n2)
        {
            pip_vert(Vertices2W[ii[0]], v[0]);
            pip_vert(Vertices2W[ii[1]], v[1]);
            pip_vert(Vertices2W[ii[2]], v[2]);
        }
        else if (n3)
        {
            pip_vert(Vertices3W[ii[0]], v[0]);
            pip_vert(Vertices3W[ii[1]], v[1]);
            pip_vert(Vertices3W[ii[2]], v[2]);
        }
        else
        {
            pip_vert(Vertices4W[ii[0]], v[0]);
            pip_vert(Vertices4W[ii[1]], v[1]);
            pip_vert(Vertices4W[ii[2]], v[2]);
        }
        if (v[0].u > 1.5f || v[1].u > 1.5f || v[2].u > 1.5f)
        {
            ++b.nBody; // GS-dropped / PS-discarded while PiP is on: no PiP sample
            continue;
        }
        const pipdlssg::PipGsLensCenterResult lc =
            pipdlssg::PipGsLensCenter(v[0].u, v[0].v, v[1].u, v[1].v, v[2].u, v[2].v);
        if (!lc.ok)
        {
            // Unstable extrapolation: the expanded positions are unbounded, but the
            // plain ones are still bounded (used at S == 1). The triangle is kept and
            // invalidates the expansion (a rim skip is not decidable, see above).
            ++b.nUnstable;
            b.expansionOk = false;
            for (int k = 0; k < 3; ++k)
            {
                b.passR = _max(b.passR, v[k].P.distance_to(c));
                noteOff(v[k].P, c, b.tPass);
            }
            continue;
        }
        if (!lc.expand)
        {
            ++b.nPass;
            for (int k = 0; k < 3; ++k)
            {
                b.passR = _max(b.passR, v[k].P.distance_to(c));
                noteOff(v[k].P, c, b.tPass);
            }
            continue;
        }
        ++b.nExp;
        Fvector C;
        C.x = lc.w0 * v[0].P.x + lc.w1 * v[1].P.x + lc.w2 * v[2].P.x;
        C.y = lc.w0 * v[0].P.y + lc.w1 * v[1].P.y + lc.w2 * v[2].P.y;
        C.z = lc.w0 * v[0].P.z + lc.w1 * v[1].P.z + lc.w2 * v[2].P.z;
        b.expE = _max(b.expE, C.distance_to(c));
        noteOff(C, c, b.tE);
        for (int k = 0; k < 3; ++k)
        {
            b.expD = _max(b.expD, v[k].P.distance_to(C));
            b.passR = _max(b.passR, v[k].P.distance_to(c));
            noteOff(v[k].P, c, b.tPass);
            noteOff(v[k].P, C, b.tD);
        }
    }
    // Fix round 9 (K2): the whole index stream was walked, so passR covers every kept
    // triangle. The early returns above leave traversed false: their partial passR
    // bounds nothing at any scale.
    b.traversed = true;
    // Fix round 10 (L1): the accumulated thickness must be finite, else it bounds
    // nothing (the caller keeps the sphere envelope).
    if (!std::isfinite(b.tE + b.tD + b.tPass))
        b.tOk = false;
    return b.expansionOk;
}

void CSkeletonX::PipGatherPosed(xr_vector<Fvector>& out)
{
    if (!Parent)
        return;
    const u16 bone_count = Parent->LL_BoneCount();
    const auto add = [&](const SPipVert& pv) {
        Fvector p{}, t;
        bool ok = true;
        for (u32 k = 0; k < pv.nb; ++k)
        {
            if (pv.bone[k] >= bone_count)
            {
                ok = false;
                break;
            }
            Parent->LL_GetTransform_R(pv.bone[k]).transform_tiny(t, pv.P);
            p.mad(t, pv.w[k]);
        }
        if (ok)
            out.push_back(p);
    };
    SPipVert pv;
    for (u32 i = 0, n = Vertices1W.size(); i < n; ++i)
    {
        pip_vert(Vertices1W[i], pv);
        add(pv);
    }
    for (u32 i = 0, n = Vertices2W.size(); i < n; ++i)
    {
        pip_vert(Vertices2W[i], pv);
        add(pv);
    }
    for (u32 i = 0, n = Vertices3W.size(); i < n; ++i)
    {
        pip_vert(Vertices3W[i], pv);
        add(pv);
    }
    for (u32 i = 0, n = Vertices4W.size(); i < n; ++i)
    {
        pip_vert(Vertices4W[i], pv);
        add(pv);
    }
}

// Both cache lookups hold g_pec_lock. Assign only to visuals that reach them.
// Copies can share vertex storage but have different parents or index buffers.
u64 CSkeletonX::PipMeshId()
{
    static u64 nextId{};
    if (!pipMeshId)
        pipMeshId = ++nextId;
    return pipMeshId;
}

extern float g_3dss_pip_lens_scale_eff; // [PiP okular v3] xrGame\Weapon.cpp: konsola albo config broni, z narastaniem
// g_ads_follow, applied this frame (xrGame ActorCameras.cpp): weight, aim ahead of the view (deg), eye shift (mm)
extern float g_ads_follow_w;
extern float g_ads_follow_lag[2];
extern float g_ads_follow_eye[2];
extern float g_ads_log_roll; // the weapon's roll from the hands (deg), g_ads_arms
extern float g_ads_log_kick; // the kick back (mm), g_ads_kick
extern int g_ads_follow;
extern float g_3dss_pip_body_eff; // [PiP okular v3] xrGame\Weapon.cpp: r_3dss_pip_eyecup_body albo body z configu broni
extern float g_3dss_pip_aim_k; // [PiP okular v4] xrGame\Weapon.cpp: postep ruchu broni do oka 0..1

namespace
{
struct SPecCalib
{
    u64 meshId{};
    u32 used_stamp{};
    bool ok{};
    u16 bone{};
    Fvector c{}, du{}, dv{}, n{}; // przestrzen bind; n wskazuje strone oka
    float h_rim{0.25f}; // tylna krawedz muszli [R od srodka soczewki, + w strone oka]
    float rho_cup{1.25f}; // promien zewnetrzny pierscienia muszli [R]
    float rho_tube{1.1f}; // promien tuby przed pierscieniem [R]
    float h_ring{0.45f}; // poczatek pierscienia (od strony obudowy) [R]
    float rho_in{1.f}; // promien otworu muszli przy krawedzi [R]
    float h_face{-1.f}; // sciana obudowy, z ktorej wychodzi muszla [R]
    u32 body_cnt{}; // [v2] podmeshe korpusu lunety (te, w ktorych lezy pierscien muszli)
    u16 body_idx[4]{}; // [v2] indeksy w CKinematics::children (takie same w kazdej kopii modelu)
};

struct SPecFrame
{
    u32 frame{u32(-1)};
    const dxRender_Visual* lens{}; // lens mesh this calibration was registered for
    Fvector c_w{}, n_w{}; // swiat HUD-a
    Fvector du_w{}, dv_w{}; // [v3] osie u/v szkla w swiecie HUD-a (cien zrenicy)
    float R{}, K{};
    Fvector4 s{}, t{};
    Fvector4 b{}, d{}; // [v2] stale korpusu: pip_eyecup_b (binder) i pip_eyecup_d (per draw)
    u32 body_cnt{};
    const CSkeletonX* body[4]{}; // [v2] podmeshe korpusu w biezacej kopii modelu HUD
};

struct SPecView
{
    u32 frame{u32(-1)}; // klatka, dla ktorej policzono v[]
    bool had_reg{}; // czy v[] policzono juz po rejestracji soczewki w tej klatce
    Fvector4 v[PEC_COUNT]{};
    bool cur_ok{}, last_ok{};
    u32 cur_frame{u32(-1)}, last_frame{u32(-1)};
    Fvector4 cur_c{}, cur_a{}, last_c{}, last_a{}; // biezaca i poprzednia klatka (wektory ruchu)
    u32 pupil_frame{u32(-1)}; // [v3] klatka, w ktorej policzono cien zrenicy
    bool pupil_ok{};
    Fvector2 pupil_base{}; // [v4] stale przesuniecie oka (ustawienie broni), znika powoli
    Fvector2 cam_w{}; // [v4] wygladzony obrot kamery [rad/s] w osiach ekranu
    Fvector2 cam_v{}; // [v4b] wygladzona predkosc kamery [m/s] w osiach ekranu
    Fvector2 cov_x{}, cov_v{}; // [v5] zakrycie od ruchu: wektor (dlugosc = czesc powierzchni szkla 0..1, kierunek przesuniecia pola) i jego predkosc
    Fvector2 geo_s{}, geo_v{}; // [v5] przesuniecie pola od prawdziwego polozenia oka wzgledem osi szkla [R] i jego predkosc
    float info_cov_max{}, info_w_max{}, info_v_max{}, info_i_max{}; // [v5] szczyty dla r_3dss_pip_pupil_info
    float info_cov{}; // [v5] biezace zakrycie
    Fvector cam_pos{}, cam_dir{}, cam_vel{}; // [v4] kamera z poprzedniej klatki
    Fvector4 pupil_p{};
};

std::mutex g_pec_lock;
xr_vector<SPecCalib> g_pec_cache;
u32 g_pec_stamp{};
SPecFrame g_pec_reg;
SPecView g_pec_view;
std::atomic<u32> g_pec_draw_frame{u32(-1)}; // [v2] klatka, w ktorej stan per-draw (g_pec_reg.body/d) jest gotowy

// r_3dss_pip_opt_lens_bounds: glass discs of every 3DSS HUD lens, also for scopes without the 3D
// eyecup (their lens GS scales the glass to radius 0.5 * K in lens UV, see 3dss_reticle.gs). Used
// only for the PiP scissor / cull bounds, never for shader constants. Guarded by g_pec_lock.
struct SPipLensFitCache
{
    pipdlssg::PipLensKey key{};
    bool ok{}; // disc fitted
    bool has_disc{}; // the mesh has lens disc vertices (false: pure 2D body overlay)
    bool rigid{}; // every disc vertex single-boned to `bone` (else checked per pose below)
    u16 bone{};
    u16 bones[8]{}; // all bones weighting disc vertices (move-together check when !rigid)
    u32 bone_count{};
    bool bones_complete{}; // false when more than 8 bones weight the disc: cannot be bounded
    Fvector c{}, du{}, dv{}; // bind space
    float fit{1.f}; // glass radius factor, > 1 covers vertices off the fitted plane
    bool triOk{}; // H5: per-triangle GS-expansion analysis passed (see PipLensGsBound)
    float gsE{}, gsD{}; // H5: expanded-bound shape (drawn radius = gsE + S*gsD)
    float passR{}; // J2: plain-positions bound around c (used when the GS passes through)
    float tE{}, tD{}, tPass{}; // fix round 10 (L1): slab off-plane shape (bind units)
    bool tOk{}; // fix round 10 (L1): the off-plane shape has a proven normal
    CSkeletonX::SPipLensGsBound gsCls{}; // J2: expansion bound + triangle classes, for the fit log
};
struct SPipLensFrame
{
    u32 frame{u32(-1)};
    bool invalid{}; // a lens that may sample the PiP image could not be bounded this frame
    bool overflow{}; // more than kPipMaxLensDiscs such lenses in one frame
    u32 count{};
    const dxRender_Visual* visual[kPipMaxLensDiscs]{};
    SPipLensDisc disc[kPipMaxLensDiscs]{};
};
// True when every bone weighting the disc has (nearly) the same current transform as the
// fit bone, so the mesh moves rigidly with it this frame and the fitted disc still bounds
// it. A skinned lens whose bones part ways cannot be bounded: the caller falls back.
bool pip_lens_bones_together(CKinematics* Kin, const SPipLensFitCache& fit)
{
    if (fit.bone >= Kin->LL_BoneCount())
        return false;
    const Fmatrix& ref = Kin->LL_GetTransform_R(fit.bone);
    for (u32 i = 0; i < fit.bone_count; ++i)
    {
        if (fit.bones[i] >= Kin->LL_BoneCount())
            return false;
        const Fmatrix& m = Kin->LL_GetTransform_R(fit.bones[i]);
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c)
                if (_abs(m.m[r][c] - ref.m[r][c]) > 1e-3f)
                    return false;
        // Translation lives in row 3 (Fmatrix i/j/k/c layout, m[3][0..2]); rows 0..2
        // alone miss a bone that kept its orientation but moved.
        for (int c = 0; c < 3; ++c)
            if (_abs(m.m[3][c] - ref.m[3][c]) > 1e-3f)
                return false;
    }
    return true;
}
xr_vector<SPipLensFitCache> g_pip_lens_cache;
SPipLensFrame g_pip_lens;

// H5: which lens GS scales this mesh: SUSAT by texture name (same rule as 3dss.s),
// everything else uses the generic GS. ASCII case-insensitive like pip_cfg (l10n-safe).
bool pip_lens_is_susat(const char* tex)
{
    if (!tex)
        return false;
    for (const char* s = tex; *s; ++s)
    {
        const char c0 = (*s >= 'A' && *s <= 'Z') ? char(*s - 'A' + 'a') : *s;
        if (c0 != 's')
            continue;
        const char* t = s + 1;
        const char want[5] = {'u', 's', 'a', 't', 0};
        int k = 0;
        while (want[k] && t[k])
        {
            const char ck = (t[k] >= 'A' && t[k] <= 'Z') ? char(t[k] - 'A' + 'a') : t[k];
            if (ck != want[k])
                break;
            ++k;
        }
        if (!want[k])
            return true;
    }
    return false;
}

const SPipLensFitCache& pip_lens_fit(CSkeletonX* X, const char* tex)
{
    const pipdlssg::PipLensKey key{X->PipMeshId(), pip_lens_is_susat(tex)};
    for (const SPipLensFitCache& e : g_pip_lens_cache)
        if (e.key == key)
            return e;

    if (g_pip_lens_cache.size() >= 64)
        g_pip_lens_cache.clear();
    SPipLensFitCache e;
    e.key = key;
    float rms{}, maxRes{};
    bool rigid{};
    xr_vector<u16> usedBones;
    e.ok = X->PipLensFit(e.c, e.du, e.dv, e.bone, rms, maxRes, rigid, usedBones);
    e.has_disc = e.ok || rms >= 0.f;
    e.rigid = rigid;
    e.bone_count = _min(u32(usedBones.size()), 8u);
    for (u32 i = 0; i < e.bone_count; ++i)
        e.bones[i] = usedBones[i];
    e.bones_complete = u32(usedBones.size()) <= 8u;
    float R = 0.f;
    if (e.ok)
    {
        R = 0.25f * (e.du.magnitude() + e.dv.magnitude());
        // The worst vertex residual bounds the whole surface (not RMS only): a nonplanar
        // outlier or a degenerate triangle fan would otherwise escape the disc.
        e.ok = R > EPS_S && maxRes <= 0.25f * R && e.bones_complete;
        if (e.ok)
            e.fit = 1.02f + maxRes / R;
    }
    if (e.ok)
    {
        // H5: same texture rule as the lens GS choice in 3dss.s (susat by name, PSO and
        // the rest use the generic GS). J2: the passthrough bound is cached alongside
        // the expanded one, and the expansion result no longer folds into e.ok: an
        // unstable triangle invalidates the expansion only (used when S > 1), while
        // plain positions stay bounded (used when the GS passes through, S == 1).
        e.triOk = X->PipLensGsBound(e.gsCls, e.c, e.du, e.dv);
        // Fix round 9 (K2): an early index-traversal failure leaves a partial passR
        // that bounds nothing, so the fit is unusable at every scale (formula path).
        e.ok = pipdlssg::PipLensFitUsable(e.ok, e.gsCls.traversed);
        e.passR = e.gsCls.passR;
        e.gsE = e.gsCls.expE;
        e.gsD = e.gsCls.expD;
        e.tE = e.gsCls.tE;
        e.tD = e.gsCls.tD;
        e.tPass = e.gsCls.tPass;
        e.tOk = e.gsCls.tOk;
    }
    Msg("* [PiP lens bounds] %s, texture %s: %s, fit %.3f (rms %.4f, max %.4f of R %.4f, %s, %u bones, gs %s E %.4f D %.4f pass %.4f, thick %sE %.4f D %.4f pass %.4f, tri body %u/pass %u/exp %u/unstable %u)", X->PipModelName(), tex,
        e.ok ? "lens disc fitted" : (e.has_disc ? "lens disc fit FAILED, formula bounds" : "2D overlay, ignored"), e.fit, rms, maxRes, R,
        e.rigid ? "rigid" : "skinned, pose-checked", u32(usedBones.size()), e.triOk ? (e.key.susat ? "susat" : "generic") : "UNBOUNDED", e.gsE, e.gsD, e.passR,
        e.tOk ? "" : "N/A ", e.tE, e.tD, e.tPass,
        e.gsCls.nBody, e.gsCls.nPass, e.gsCls.nExp, e.gsCls.nUnstable);
    return g_pip_lens_cache.emplace_back(e);
}

// Called for every 3DSS lens visual inserted into the HUD graph while zoomed.
void pip_lens_register(dxRender_Visual* lens_visual, const Fmatrix& xform)
{
    if (!ps_r_3dss_pip || !ps_r_3dss_pip_opt_lens_bounds || !ps_r_3dss_pip_3d_body || !lens_visual || !lens_visual->shader._get())
        return;
    const float K = clampr(g_3dss_pip_lens_scale_eff, 1.0f, 2.5f); // = s3ds_pip_params.w of the lens shader
    // J2: no K <= 1.001 early-out. At S == 1 the GS passes every triangle through
    // unscaled, so the cached passthrough bound applies and the tight path can run.

    std::scoped_lock lock(g_pec_lock);
    SPipLensFrame& F = g_pip_lens;
    if (F.frame != Device.dwFrame)
    {
        F.frame = Device.dwFrame;
        F.invalid = false;
        F.overflow = false;
        F.count = 0;
    }

    CSkeletonX* X = dynamic_cast<CSkeletonX*>(lens_visual);
    CKinematics* Kin = X ? X->PipGetParent() : nullptr;
    if (!Kin)
    {
        F.invalid = true;
        return;
    }
    const SPipLensFitCache& fit = pip_lens_fit(X, lens_visual->shader->dbg_texture_name.c_str());
    if (!fit.has_disc)
        return;
    if (!fit.ok || fit.bone >= Kin->LL_BoneCount())
    {
        F.invalid = true;
        return;
    }
    // A skinned (non-rigid) lens is bounded only while all its bones move together.
    if (!fit.rigid && !pip_lens_bones_together(Kin, fit))
    {
        F.invalid = true;
        return;
    }
    // J2: the mesh scale decides which cached bound applies. The calibration fit of
    // this lens (same frame pair as the discs) selects the eyecup GS branch; otherwise
    // the generic/SUSAT branch scales it. An unbounded expansion rejects the mesh only
    // while the GS actually expands (S > 1); at S == 1 every triangle draws at its
    // plain positions, bounded by passR.
    float eyecupFit = -1.f;
    if (g_pec_reg.lens == lens_visual && g_pec_reg.frame + 1 == Device.dwFrame && g_pec_reg.t.z > 0.f)
        eyecupFit = g_pec_reg.t.z;
    const float gsS = pipdlssg::PipGsMeshScale(K, fit.key.susat, eyecupFit);
    if (gsS > 1.f && !fit.triOk)
    {
        F.invalid = true;
        return;
    }

    Fmatrix M;
    M.mul_43(xform, Kin->LL_GetTransform_R(fit.bone));
    // Fix round 9 (K1): gsE/gsD/passR are bind-space but the disc is HUD-world. The
    // mesh-to-world map stretches bind distances by at most the Gershgorin bound of
    // its 3x3 (exact for rotations and uniform scales), so the world-space mesh
    // radius is stretch * the bind-space one. A non-finite or degenerate map bounds
    // nothing: formula path for this frame.
    const float stretch = pipdlssg::PipStretchBoundGershgorin(
        M.m[0][0], M.m[0][1], M.m[0][2], M.m[1][0], M.m[1][1], M.m[1][2], M.m[2][0], M.m[2][1], M.m[2][2]);
    if (!(stretch > 0.f) || !std::isfinite(stretch))
    {
        F.invalid = true;
        return;
    }
    SPipLensDisc d{};
    M.transform_tiny(d.center, fit.c);
    M.transform_dir(d.axisU, fit.du);
    M.transform_dir(d.axisV, fit.dv);
    d.radius = 0.25f * (d.axisU.magnitude() + d.axisV.magnitude());
    if (!(d.radius > EPS_S))
        return; // collapsed (hidden) bone: nothing is rasterized
    d.scaleK = K;
    d.fit = fit.fit;
    d.frame = Device.dwFrame;
    d.visual = lens_visual;
    // H5 + J2 + fix round 9 (K1/K2): fold the GS expansion into a multiplier on the
    // disc. rExp is HUD-world now; the multiplier never goes below 1.
    const float rBase = K * d.fit * d.radius;
    const float rExp = stretch * pipdlssg::PipGsBoundRadius(fit.passR, fit.gsE, fit.gsD, gsS);
    d.expMul = (rExp > rBase && rBase > 0.f) ? rExp / rBase : 1.f;
    // Fix round 10 (L1): slab off-plane half-thickness in HUD-world units. The mesh
    // scale applies to the expanded part (mirroring PipGsBoundRadius), converted
    // with the same stretch as the radius. Missing or non-finite -> -1: the
    // projection keeps the sphere envelope instead of a smaller rect.
    d.thick = -1.f;
    if (fit.tOk)
    {
        const float tWorld = stretch * _max(fit.tPass, fit.tE + gsS * fit.tD);
        if (std::isfinite(tWorld) && tWorld >= 0.f)
            d.thick = tWorld;
    }
    d.gsE = fit.gsE;
    d.gsD = fit.gsD;
    d.passR = fit.passR;
    d.gsStretch = stretch;
    d.gsSusat = fit.key.susat;

    u32 i = 0;
    while (i < F.count && F.visual[i] != lens_visual)
        ++i;
    if (i >= kPipMaxLensDiscs)
    {
        F.invalid = true;
        F.overflow = true;
        return;
    }
    F.visual[i] = lens_visual;
    F.disc[i] = d;
    F.count = _max(F.count, i + 1);
}

// [v6] lunety z prawdziwa muszla rosnaca ze szklem i cieniem zrenicy: rodzina SUSAT i PSO (ta sama regula co w 3dss.s:
// soczewka "wpn_3dss_susat" -> 3dss_reticle_susat, "wpn_3dss_pso1" -> 3dss_reticle_pso; G36/F2000 maja wlasne tekstury)
bool pec_is_eyecup_scope(const shared_str& tex)
{
    if (!tex.size())
        return false;
    char low[512];
    u32 i = 0;
    for (const char* s = tex.c_str(); *s && i + 1 < sizeof(low); ++s, ++i)
        low[i] = char(tolower(u8(*s)));
    low[i] = 0;
    return strstr(low, "susat") != nullptr || strstr(low, "3dss_pso") != nullptr;
}

bool pec_is_scope_lense(dxRender_Visual* v)
{
    if (!v || !v->shader._get())
        return false;
    const ShaderElement* e = v->shader->E[0]._get();
    return e && e->flags.iScopeLense;
}

void pec_calibrate(SPecCalib& cal, CSkeletonX* X, const Fmatrix& xform)
{
    cal.ok = false;
    CKinematics* Kin = X->PipGetParent();
    if (!Kin)
        return;

    float rms{}, maxRes{};
    bool rigid{};
    xr_vector<u16> usedBones;
    if (!X->PipLensFit(cal.c, cal.du, cal.dv, cal.bone, rms, maxRes, rigid, usedBones) || cal.bone >= Kin->LL_BoneCount())
    {
        if (rms >= 0.f) // nakladka 2D korpusu (u > 1.5) to nie blad
            Msg("! [PiP eyecup] %s: nie udalo sie dopasowac soczewki 3DSS", X->PipModelName());
        return;
    }

    Fvector n;
    n.crossproduct(cal.du, cal.dv);
    const float R_bind = 0.25f * (cal.du.magnitude() + cal.dv.magnitude());
    if (n.magnitude() < EPS_S || R_bind < EPS_S)
        return;
    n.normalize();

    // Soczewka w aktualnej pozie (przestrzen modelu)
    const Fmatrix& Rb = Kin->LL_GetTransform_R(cal.bone);
    Fvector cp, np, dup, dvp;
    Rb.transform_tiny(cp, cal.c);
    Rb.transform_dir(np, n);
    np.normalize_safe();
    Rb.transform_dir(dup, cal.du);
    Rb.transform_dir(dvp, cal.dv);
    const float Rp = 0.25f * (dup.magnitude() + dvp.magnitude());
    if (Rp < EPS_S)
        return;

    // Os ma wskazywac oko: pozycja kamery HUD-a przeniesiona do przestrzeni modelu
    Fmatrix iv, ix;
    if (!iv.invert_b(Device.mView_hud) || !ix.invert_b(xform))
        return;
    Fvector eye_m;
    ix.transform_tiny(eye_m, iv.c);
    Fvector to_eye;
    to_eye.sub(eye_m, cp);
    if (to_eye.dotproduct(np) < 0.f)
    {
        n.invert();
        np.invert();
    }
    cal.n = n;

    // Wierzcholki pozostalych czesci modelu (bez soczewki i nakladki 2D) w ukladzie soczewki, jednostki R
    static xr_vector<Fvector> pts;
    pts.clear();
    struct SChildRange
    {
        u16 idx;
        u32 beg, end;
    };
    static xr_vector<SChildRange> ranges; // [v2] ktore wierzcholki pochodza z ktorego podmeshu
    ranges.clear();
    u16 child_idx = 0;
    for (dxRender_Visual* ch : Kin->children)
    {
        const u16 ci = child_idx++;
        if (pec_is_scope_lense(ch))
            continue;
        CSkeletonX* S = dynamic_cast<CSkeletonX*>(ch);
        if (S)
        {
            const u32 beg = u32(pts.size());
            S->PipGatherPosed(pts);
            ranges.push_back({ci, beg, u32(pts.size())});
        }
    }

    Fvector e1, e2;
    const Fvector ref = (_abs(np.y) < 0.9f) ? Fvector{0.f, 1.f, 0.f} : Fvector{1.f, 0.f, 0.f};
    e1.crossproduct(np, ref).normalize();
    e2.crossproduct(np, e1);

    struct SL
    {
        float h, rho;
        int sec;
    };
    static xr_vector<SL> L;
    L.clear();
    L.reserve(pts.size());
    for (const Fvector& p : pts)
    {
        Fvector d;
        d.sub(p, cp);
        const float h = d.dotproduct(np);
        Fvector q;
        q.mad(d, np, -h);
        const float ang = atan2f(q.dotproduct(e2), q.dotproduct(e1));
        L.push_back({h / Rp, q.magnitude() / Rp, iFloor((ang + PI) / PI_MUL_2 * 8.f) & 7});
    }

    // Przekroje co 0.05R wzdluz osi, w 8 kierunkach wokol osi: najwiekszy i najmniejszy promien.
    // Przekroj jest "osiowy", gdy cos jest w co najmniej 5 kierunkach (muszla, tuba),
    // a nie tylko z jednej strony (daszek, montaz, kolba). Promien przekroju = mediana kierunkow.
    constexpr float BS = 0.05f, HMIN = -6.f, HMAX = 4.f;
    constexpr int NB = 200;
    static float smax[NB][8], smin[NB][8], bhmin[NB], bhmax[NB];
    for (int b = 0; b < NB; ++b)
    {
        for (int s = 0; s < 8; ++s)
        {
            smax[b][s] = -1.f;
            smin[b][s] = 9.f;
        }
        bhmin[b] = 9.f;
        bhmax[b] = -9.f;
    }
    for (const SL& l : L)
    {
        if (l.rho >= 2.3f || l.h < HMIN || l.h >= HMAX)
            continue;
        const int b = iFloor((l.h - HMIN) / BS);
        if (b < 0 || b >= NB)
            continue;
        smax[b][l.sec] = _max(smax[b][l.sec], l.rho);
        smin[b][l.sec] = _min(smin[b][l.sec], l.rho);
        bhmin[b] = _min(bhmin[b], l.h);
        bhmax[b] = _max(bhmax[b], l.h);
    }
    const auto bin_h = [&](int b) { return HMIN + float(b) * BS; };
    const auto sectors = [&](int b) {
        int c = 0;
        for (int s = 0; s < 8; ++s)
            c += (smax[b][s] >= 0.f) ? 1 : 0;
        return c;
    };
    const auto axial = [&](int b) { return sectors(b) >= 5; };
    const auto median_of = [](float* v, int c) {
        std::sort(v, v + c);
        return v[(c - 1) / 2];
    };
    const auto env = [&](int b) {
        float v[8];
        int c = 0;
        for (int s = 0; s < 8; ++s)
            if (smax[b][s] >= 0.f)
                v[c++] = smax[b][s];
        return c ? median_of(v, c) : -1.f;
    };
    const auto inner = [&](int b) {
        float v[8];
        int c = 0;
        for (int s = 0; s < 8; ++s)
            if (smin[b][s] > 0.6f && smin[b][s] < 9.f)
                v[c++] = smin[b][s];
        return c ? median_of(v, c) : -1.f;
    };

    // 1. tylna krawedz muszli: najdalej w strone oka polozony przekroj osiowy
    int b_rim = -1;
    for (int b = NB - 1; b >= 0 && b_rim < 0; --b)
        if (axial(b) && env(b) <= 2.2f && bin_h(b) <= 4.f)
            b_rim = b;
    if (b_rim < 0)
    {
        Msg("! [PiP eyecup] %s: nie znaleziono muszli wokol soczewki", X->PipModelName());
        return;
    }
    const float h_rim = bhmax[b_rim];

    // 2. promien zewnetrzny pierscienia: najszerszy przekroj osiowy do 0.4R od krawedzi
    float r_ring = 0.f;
    for (int b = b_rim; b >= 0 && bin_h(b + 1) >= h_rim - 0.4f; --b)
        if (axial(b))
            r_ring = _max(r_ring, env(b));
    clamp(r_ring, 1.02f, 2.2f);

    // 3. pierscien: idac do przodu, dopoki przekroje osiowe sa tak szerokie jak pierscien
    int b_top = -1;
    for (int b = b_rim; b >= 0 && bin_h(b + 1) >= h_rim - 0.4f && b_top < 0; --b)
        if (axial(b) && env(b) >= r_ring - 0.06f)
            b_top = b;
    int b_low = (b_top >= 0) ? b_top : b_rim;
    for (int b = b_low - 1; b >= 0 && bin_h(b) >= h_rim - 1.f; --b)
    {
        if (!axial(b))
            continue;
        if (env(b) >= r_ring - 0.06f)
            b_low = b;
        else
            break;
    }
    const float h_ring = bhmin[b_low] - 0.02f;

    // 4. tuba przed pierscieniem (do 2R)
    float r_tube = -1.f;
    for (int b = 0; b < NB; ++b)
        if (axial(b) && bin_h(b + 1) <= h_ring && bin_h(b) >= h_ring - 2.f)
            r_tube = _max(r_tube, env(b));
    if (r_tube < 0.f)
        r_tube = r_ring;
    r_tube = clampr(r_tube, 0.9f, r_ring);

    // 5. otwor muszli: najmniejszy promien wewnetrzny przekrojow od pierscienia do krawedzi
    float rho_in = flt_max;
    for (int b = b_low; b <= b_rim; ++b)
        if (axial(b))
        {
            const float v = inner(b);
            if (v > 0.f)
                rho_in = _min(rho_in, v);
        }
    if (rho_in == flt_max)
        rho_in = 1.f;

    // 6. sciana obudowy: idac do przodu od pierscienia, pierwszy przekroj, w ktorym cos
    //    szerszego niz pierscien otacza os z co najmniej 3 z 8 stron
    static u8 wmask[NB];
    static float wmax[NB];
    for (int b = 0; b < NB; ++b)
    {
        wmask[b] = 0;
        wmax[b] = -flt_max;
    }
    const float thr = r_ring * 1.1f + 0.05f;
    for (const SL& l : L)
    {
        if (l.rho <= thr || l.rho >= 2.6f || l.h < HMIN || l.h >= HMAX)
            continue;
        const int b = iFloor((l.h - HMIN) / BS);
        if (b < 0 || b >= NB)
            continue;
        wmask[b] |= u8(1u << l.sec);
        wmax[b] = _max(wmax[b], l.h);
    }
    float h_face = h_ring - 1.5f;
    bool face_found = false;
    for (int b = iFloor((h_ring - HMIN) / BS) - 1; b >= 0 && !face_found; --b)
    {
        const u32 m = u32(wmask[b]) | (b > 0 ? u32(wmask[b - 1]) : 0u);
        u32 cnt = 0;
        for (u32 bit = m; bit; bit &= bit - 1)
            ++cnt;
        if (cnt >= 3)
        {
            h_face = (wmax[b] > -flt_max) ? wmax[b] : wmax[b - 1];
            face_found = true;
        }
    }
    h_face = _min(h_face, h_ring - 0.05f);

    // 7. [v2] korpus lunety: podmeshe, w ktorych lezy pierscien muszli
    cal.body_cnt = 0;
    u32 body_verts = 0;
    char body_list[64]{};
    int body_pos = 0;
    for (const SChildRange& r : ranges)
    {
        u32 hits = 0;
        for (u32 i = r.beg; i < r.end && i < L.size(); ++i)
        {
            const SL& l = L[i];
            if (l.h >= h_ring - 0.02f && l.h <= h_rim + 0.02f && l.rho > 0.9f * rho_in && l.rho < r_ring + 0.1f)
                ++hits;
        }
        if (hits >= 8 && cal.body_cnt < 4)
        {
            cal.body_idx[cal.body_cnt++] = r.idx;
            body_verts += r.end - r.beg;
            const int w = snprintf(body_list + body_pos, sizeof(body_list) - body_pos, "%s%u", body_pos ? "," : "", u32(r.idx));
            if (w > 0 && body_pos + w < int(sizeof(body_list)))
                body_pos += w;
        }
    }

    cal.h_rim = h_rim;
    cal.rho_cup = r_ring;
    cal.rho_tube = r_tube;
    cal.h_ring = h_ring;
    cal.rho_in = rho_in;
    cal.h_face = h_face;
    cal.ok = true;

    Msg("* [PiP eyecup] %s: soczewka R=%.4f (kosc %u, blad %.3fR); muszla: krawedz h=%.2fR, pierscien od h=%.2fR promien %.2fR, tuba %.2fR, otwor %.2fR; "
        "obudowa h=%.2fR%s; wierzcholkow %u",
        X->PipModelName(), Rp, u32(cal.bone), rms / R_bind, h_rim, h_ring, r_ring, r_tube, rho_in, h_face, face_found ? "" : " (domyslna)",
        u32(L.size()));

    // Profil (diagnostyka z logu): h:promien przekroju/liczba kierunkow, co 0.1R od krawedzi do przodu
    char prof[1024]{};
    int pos = 0;
    for (int i = 0; i < 40 && pos < int(sizeof(prof)) - 24; ++i)
    {
        const int b = b_rim - 2 * i;
        if (b < 0)
            break;
        int bb = b;
        if (sectors(bb) == 0 && bb > 0 && sectors(bb - 1) > 0)
            bb = b - 1;
        const int w = (sectors(bb) == 0) ? snprintf(prof + pos, sizeof(prof) - pos, " %.1f:-", bin_h(b))
                                         : snprintf(prof + pos, sizeof(prof) - pos, " %.1f:%.2f/%d", bin_h(b), env(bb), sectors(bb));
        if (w <= 0)
            break;
        pos += w;
    }
    Msg("* [PiP eyecup] profil h:promien/kierunki [R]:%s", prof);

    if (cal.body_cnt)
        Msg("* [PiP eyecup] korpus lunety: podmesh %s, wierzcholkow %u", body_list, body_verts);
    else
        Msg("! [PiP eyecup] %s: nie znaleziono podmeshu korpusu lunety - rosnie tylko muszla", X->PipModelName());
}

SPecCalib* pec_find_or_calibrate(CSkeletonX* X, const Fmatrix& xform)
{
    if (!X->PipHasVertices())
        return nullptr;

    const u64 meshId = X->PipMeshId();
    ++g_pec_stamp;
    for (SPecCalib& c : g_pec_cache)
        if (c.meshId == meshId)
        {
            c.used_stamp = g_pec_stamp;
            return &c;
        }

    if (g_pec_cache.size() >= 16)
    {
        auto oldest = std::min_element(g_pec_cache.begin(), g_pec_cache.end(),
                                       [](const SPecCalib& a, const SPecCalib& b) { return a.used_stamp < b.used_stamp; });
        g_pec_cache.erase(oldest);
    }

    SPecCalib& cal = g_pec_cache.emplace_back();
    cal.meshId = meshId;
    cal.used_stamp = g_pec_stamp;
    pec_calibrate(cal, X, xform);
    return &cal;
}

// [v5] Geometria cienia zrenicy (ta sama co w 3dss_reticle_susat.ps): szklo to kolo |q| <= 1, pole widzenia
// to kolo o srodku s (|s| = d) i krawedzi |q - s| = 1, za ktora cien narasta: alfa = smootherstep(1, 1 + w, |q - s|).
float pec_pupil_alpha(float r, float w)
{
    const float x = clampr((r - 1.f) / w, 0.f, 1.f);
    return x * x * x * (x * (x * 6.f - 15.f) + 10.f);
}

// dlugosc luku okregu o promieniu rho (srodek w odleglosci d od srodka szkla) lezacego wewnatrz szkla
float pec_arc_in_lens(float rho, float d)
{
    if (d < 1e-6f)
        return (rho <= 1.f) ? 2.f * PI * rho : 0.f;
    const float c = (rho * rho + d * d - 1.f) / (2.f * rho * d);
    if (c <= -1.f)
        return 2.f * PI * rho;
    if (c >= 1.f)
        return 0.f;
    return 2.f * rho * acosf(c);
}

// pole wspolne kol o promieniach r1, r2, ktorych srodki dzieli d
float pec_circle_overlap(float r1, float r2, float d)
{
    if (d >= r1 + r2)
        return 0.f;
    if (d <= _abs(r1 - r2))
    {
        const float r = _min(r1, r2);
        return PI * r * r;
    }
    const float a = acosf(clampr((d * d + r1 * r1 - r2 * r2) / (2.f * d * r1), -1.f, 1.f));
    const float b = acosf(clampr((d * d + r2 * r2 - r1 * r1) / (2.f * d * r2), -1.f, 1.f));
    const float k = (-d + r1 + r2) * (d + r1 - r2) * (d - r1 + r2) * (d + r1 + r2);
    return r1 * r1 * a + r2 * r2 * b - 0.5f * _sqrt(_max(k, 0.f));
}

// czesc powierzchni szkla (0..1) zakryta cieniem przy przesunieciu pola o d [R] (polcien liczony proporcjonalnie)
float pec_soft_cover(float d, float w)
{
    if (d <= 0.f)
        return 0.f;
    if (d >= 2.f + w)
        return 1.f;
    // polcien: Simpson po promieniu od srodka pola, od 1 do min(1 + w, 1 + d)
    const float b = _min(1.f + w, 1.f + d);
    const int N = 64; // parzyste
    const float h = (b - 1.f) / float(N);
    float acc = 0.f;
    for (int i = 0; i <= N; ++i)
    {
        const float rho = 1.f + h * float(i);
        const float f = pec_pupil_alpha(rho, w) * pec_arc_in_lens(rho, d);
        acc += f * ((i == 0 || i == N) ? 1.f : ((i & 1) ? 4.f : 2.f));
    }
    float area = acc * h / 3.f;
    // pelny cien dalej niz 1 + w od srodka pola
    if (d > w)
        area += PI - pec_circle_overlap(1.f, 1.f + w, d);
    return clampr(area / PI, 0.f, 1.f);
}

// odwrotnie: przesuniecie pola dla zadanej czesci zakrytej (pec_soft_cover rosnie z d)
float pec_shift_of_cover(float c, float w)
{
    if (c <= 0.f)
        return 0.f;
    if (c >= 1.f)
        return 2.f + w;
    float lo = 0.f, hi = 2.f + w;
    for (int i = 0; i < 30; ++i)
    {
        const float m = 0.5f * (lo + hi);
        if (pec_soft_cover(m, w) < c)
            lo = m;
        else
            hi = m;
    }
    return 0.5f * (lo + hi);
}

void pec_update_view()
{
    SPecView& V = g_pec_view;
    const u32 F = Device.dwFrame;
    if (V.cur_frame != F)
    {
        V.last_ok = V.cur_ok;
        V.last_frame = V.cur_frame;
        V.last_c = V.cur_c;
        V.last_a = V.cur_a;
        V.cur_ok = false;
        V.cur_frame = F;
    }
    V.frame = F;
    V.had_reg = (g_pec_reg.frame == F);

    const bool on = ps_r_3dss_pip_eyecup && V.had_reg && g_pec_reg.K > 1.001f;
    if (!on)
    {
        for (Fvector4& v : V.v)
            v.set(0.f, 0.f, 0.f, 0.f);
        V.cur_ok = false;
        return;
    }

    Fvector cv, nv;
    Device.mView_hud.transform_tiny(cv, g_pec_reg.c_w);
    Device.mView_hud.transform_dir(nv, g_pec_reg.n_w);
    nv.normalize_safe();

    V.v[PEC_C].set(cv.x, cv.y, cv.z, g_pec_reg.K);
    V.v[PEC_A].set(nv.x, nv.y, nv.z, g_pec_reg.R);
    V.v[PEC_S] = g_pec_reg.s;
    V.v[PEC_T] = g_pec_reg.t;
    V.v[PEC_B] = g_pec_reg.b;

    // [v4] Cien zrenicy: "oko" wzgledem osi szkla jako sprezyna z tlumieniem. Napedzaja ja:
    //  - prawdziwe boczne polozenie oka wzgledem osi szkla (takze w trakcie przykladania i opuszczania broni),
    //  - obrot kamery (rozgladanie, odrzut, kolysanie przy celowaniu): bron zostaje w tyle,
    //  - przyspieszenie kamery (kucanie, wstawanie, ladowanie, kroki, strafe): glowa przesuwa sie wzgledem broni.
    // Jednostki: promienie R, osie u/v szkla. Liczony raz na klatke.
    if (V.pupil_frame != F)
    {
        const float strength = clampr(ps_r_3dss_pip_pupil, 0.f, 2.f);
        Fvector uv_, vv_, E, ev;
        Device.mView_hud.transform_dir(uv_, g_pec_reg.du_w);
        Device.mView_hud.transform_dir(vv_, g_pec_reg.dv_w);
        uv_.normalize_safe();
        vv_.normalize_safe();
        E.invert(cv);
        ev.mad(E, nv, -E.dotproduct(nv));
        const float invR = 1.f / _max(g_pec_reg.R, EPS_S);
        const Fvector2 e{ev.dotproduct(uv_) * invR, ev.dotproduct(vv_) * invR};

        const float dt = Device.fTimeDelta;
        const bool cont = V.pupil_ok && V.pupil_frame + 1 == F && dt > 0.f && dt < 0.25f;
        const Fvector& cp = Device.vCameraPosition;
        const Fvector& cd = Device.vCameraDirection;
        if (!cont)
        {
            // poczatek celowania: oko tam, gdzie naprawde jest (bron jeszcze w drodze -> ciemno, potem sie rozjasnia)
            V.pupil_base.set(0.f, 0.f);
            V.cam_w.set(0.f, 0.f);
            V.cam_v.set(0.f, 0.f);
            V.cam_vel.set(0.f, 0.f, 0.f);
        }
        else
        {
            // obrot [rad/s] i predkosc [m/s] kamery w osiach ekranu (x w prawo, y w gore), lekko wygladzone
            Fvector dd;
            dd.sub(cd, V.cam_dir);
            const float wx = clampr(dd.dotproduct(Device.vCameraRight) / dt, -12.f, 12.f);
            const float wy = clampr(dd.dotproduct(Device.vCameraTop) / dt, -12.f, 12.f);
            Fvector vel;
            vel.sub(cp, V.cam_pos).div(dt);
            if (vel.square_magnitude() > 30.f * 30.f)
                vel = V.cam_vel; // teleport albo skok pozycji
            V.cam_vel = vel;
            const float kw = 1.f - expf(-dt / 0.03f);
            const float ka = 1.f - expf(-dt / 0.05f);
            V.cam_w.x += (wx - V.cam_w.x) * kw;
            V.cam_w.y += (wy - V.cam_w.y) * kw;
            V.cam_v.x += (clampr(vel.dotproduct(Device.vCameraRight), -15.f, 15.f) - V.cam_v.x) * ka;
            V.cam_v.y += (clampr(vel.dotproduct(Device.vCameraTop), -15.f, 15.f) - V.cam_v.y) * ka;

            // stale, nieruchome przesuniecie oka (ustawienie broni) znika w ~2 s; tylko gdy bron juz stoi przy oku
            if (g_3dss_pip_aim_k >= 0.999f)
            {
                const float kb = 1.f - expf(-dt / 2.f);
                V.pupil_base.x += (e.x - V.pupil_base.x) * kb;
                V.pupil_base.y += (e.y - V.pupil_base.y) * kb;
            }
        }
        V.cam_pos = cp;
        V.cam_dir = cd;

        // [v5] Cien zrenicy wprost jako czesc POWIERZCHNI szkla (0..100%), bez sztucznego limitu glebokosci.
        //  - natezenie ruchu: kazde zrodlo daje (predkosc - prog) / (predkosc pelnego zacmienia - prog), 1 = pelne;
        //    obrot kamery (rozgladanie, odrzut) i ruch glowy w plaszczyznie ekranu (kucanie, wstawanie, strafe,
        //    wychyly, skok). Wklady sumuja sie jak wektory, wiec kierunek cienia wynika z kierunku ruchu.
        //  - zakrycie = limit * min(1, natezenie)^krzywa; narasta w r_3dss_pip_pupil_attack, wraca w r_3dss_pip_pupil_time
        //    (krytycznie tlumione; r_3dss_pip_pupil_spring 1 = lekkie odbicie).
        //  - procent -> przesuniecie pola przez dokladne pole cienia na szkle z tym samym polcieniem co w shaderze:
        //    40% to 40% powierzchni szkla, 100% to calkiem czarno.
        //  - prawdziwe przesuniecie oka wzgledem osi szkla (przykladanie, kolysanie, animacje odrzutu) dochodzi osobno,
        //    fizycznie i bez limitu.
        // Strony jak w v4c: obrot w prawo -> cien z prawej (ujemne r_3dss_pip_pupil_turn odwraca), kucniecie -> u gory,
        // wstawanie -> u dolu, strafe -> od strony przeciwnej do ruchu.
        const bool spring = ps_r_3dss_pip_pupil_spring != 0;
        const float G = 0.8f * strength; // przesuniecie oka [R] -> przesuniecie pola
        const float soft = clampr(ps_r_3dss_pip_pupil_soft, 0.02f, 1.f);
        const float cap = clampr(ps_r_3dss_pip_pupil_cap, 0.f, 1.f);
        const float turn = clampr(ps_r_3dss_pip_pupil_turn, -3.f, 3.f);
        const float move = clampr(ps_r_3dss_pip_pupil_move, 0.f, 3.f);

        // natezenie od obrotu [deg/s]
        const float w_rad = _sqrt(V.cam_w.x * V.cam_w.x + V.cam_w.y * V.cam_w.y);
        const float w_deg = w_rad * (180.f / PI);
        const float w_dz = clampr(ps_r_3dss_pip_pupil_deadzone, 0.f, 180.f);
        const float w_full = _max(ps_r_3dss_pip_pupil_full, w_dz + 1.f);
        const float i_rot = _max(w_deg * _abs(turn) - w_dz, 0.f) / (w_full - w_dz);
        // natezenie od ruchu glowy [m/s] (ruch do przodu i do tylu nie przesuwa oka w bok)
        const float v_ms = _sqrt(V.cam_v.x * V.cam_v.x + V.cam_v.y * V.cam_v.y);
        const float v_dz = clampr(ps_r_3dss_pip_pupil_move_deadzone, 0.f, 10.f);
        const float v_full = _max(ps_r_3dss_pip_pupil_move_full, v_dz + 0.05f);
        const float i_mov = _max(v_ms * move - v_dz, 0.f) / (v_full - v_dz);

        // wektor natezenia w osiach ekranu = kierunek przesuniecia pola (cien wchodzi od przeciwnej strony)
        Fvector2 iv{0.f, 0.f};
        if (i_rot > 0.f && w_rad > 1e-6f)
        {
            const float k = (turn >= 0.f ? -1.f : 1.f) * i_rot / w_rad;
            iv.x += V.cam_w.x * k;
            iv.y += V.cam_w.y * k;
        }
        if (i_mov > 0.f && v_ms > 1e-6f)
        {
            iv.x += V.cam_v.x * (i_mov / v_ms);
            iv.y += V.cam_v.y * (i_mov / v_ms);
        }
        iv.x *= strength;
        iv.y *= strength;
        const float il = _sqrt(iv.x * iv.x + iv.y * iv.y);
        const float cov_t = (il > 1e-6f) ? cap * powf(_min(il, 1.f), clampr(ps_r_3dss_pip_pupil_curve, 0.2f, 4.f)) : 0.f;
        Fvector2 tg{0.f, 0.f};
        if (il > 1e-6f)
            tg.set(iv.x * (cov_t / il), iv.y * (cov_t / il));

        if (cont)
        {
            const float xl = _sqrt(V.cov_x.x * V.cov_x.x + V.cov_x.y * V.cov_x.y);
            if (cov_t >= xl)
            {
                // narastanie: szybkie (szarpniecie bronia -> od razu ciemno)
                const float at = clampr(ps_r_3dss_pip_pupil_attack, 0.f, 1.f);
                const float kt = (at > 1e-4f) ? 1.f - expf(-dt / at) : 1.f;
                const Fvector2 nx{V.cov_x.x + (tg.x - V.cov_x.x) * kt, V.cov_x.y + (tg.y - V.cov_x.y) * kt};
                V.cov_v.set((nx.x - V.cov_x.x) / dt, (nx.y - V.cov_x.y) / dt);
                V.cov_x = nx;
            }
            else
            {
                // powrot w r_3dss_pip_pupil_time: krytycznie tlumiony (albo sprezyna z lekkim odbiciem)
                const float T = clampr(ps_r_3dss_pip_pupil_time, 0.05f, 3.f);
                const float zeta = spring ? 0.7f : 1.f;
                const float w0 = 4.f / (zeta * T);
                int n = iCeil(dt * w0 / 0.25f);
                n = (n < 1) ? 1 : ((n > 64) ? 64 : n);
                const float h = dt / float(n);
                for (int i = 0; i < n; ++i)
                {
                    V.cov_v.x += (w0 * w0 * (tg.x - V.cov_x.x) - 2.f * zeta * w0 * V.cov_v.x) * h;
                    V.cov_v.y += (w0 * w0 * (tg.y - V.cov_x.y) - 2.f * zeta * w0 * V.cov_v.y) * h;
                    V.cov_x.x += V.cov_v.x * h;
                    V.cov_x.y += V.cov_v.y * h;
                }
            }
            const float nl = _sqrt(V.cov_x.x * V.cov_x.x + V.cov_x.y * V.cov_x.y);
            if (nl > cap && nl > 1e-6f)
            {
                V.cov_x.x *= cap / nl;
                V.cov_x.y *= cap / nl;
            }

            // prawdziwe polozenie oka wzgledem osi szkla, bez limitu; jak w v4 przez sprezyne z czasem
            // r_3dss_pip_pupil_time (glowa uklada sie na kolbie, kolysanie HUD-a nie migocze)
            const Fvector2 gt{(e.x - V.pupil_base.x) * G, (e.y - V.pupil_base.y) * G};
            const float T = clampr(ps_r_3dss_pip_pupil_time, 0.05f, 3.f);
            const float zeta = spring ? 0.7f : 1.f;
            const float w0 = 4.f / (zeta * T);
            int n = iCeil(dt * w0 / 0.25f);
            n = (n < 1) ? 1 : ((n > 64) ? 64 : n);
            const float h = dt / float(n);
            for (int i = 0; i < n; ++i)
            {
                V.geo_v.x += (w0 * w0 * (gt.x - V.geo_s.x) - 2.f * zeta * w0 * V.geo_v.x) * h;
                V.geo_v.y += (w0 * w0 * (gt.y - V.geo_s.y) - 2.f * zeta * w0 * V.geo_v.y) * h;
                V.geo_s.x += V.geo_v.x * h;
                V.geo_s.y += V.geo_v.y * h;
            }
        }
        else
        {
            // poczatek celowania: oko tam, gdzie naprawde jest (bron jeszcze w drodze -> ciemno, potem sie rozjasnia)
            V.cov_x.set(0.f, 0.f);
            V.cov_v.set(0.f, 0.f);
            V.geo_s.set(e.x * G, e.y * G);
            V.geo_v.set(0.f, 0.f);
        }
        V.pupil_ok = true;

        // przesuniecie pola w osiach szkla: geometria + zakrycie od ruchu przeliczone na przesuniecie
        float sx = V.geo_s.x, sy = V.geo_s.y;
        const float cl = _sqrt(V.cov_x.x * V.cov_x.x + V.cov_x.y * V.cov_x.y);
        if (cl > 1e-6f)
        {
            const float d = pec_shift_of_cover(cl, soft);
            const float ox = V.cov_x.x * (d / cl), oy = V.cov_x.y * (d / cl); // osie ekranu
            sx += ox * uv_.x + oy * uv_.y;
            sy += ox * vv_.x + oy * vv_.y;
        }
        float sl = _sqrt(sx * sx + sy * sy);
        const float s_lim = 2.f + soft + 0.25f; // dalej niz pelne zacmienie nic sie juz nie zmienia
        if (sl > s_lim)
        {
            sx *= s_lim / sl;
            sy *= s_lim / sl;
            sl = s_lim;
        }
        if (strength <= 0.001f)
            sx = sy = sl = 0.f;
        V.pupil_p.set(sx, sy, strength > 0.001f ? 1.f : 0.f, soft);
        V.pupil_frame = F;

        // r_3dss_pip_pupil_info: biezace zakrycie i szczyty od ostatniego sprawdzenia
        V.info_cov = pec_soft_cover(sl, soft);
        V.info_cov_max = _max(V.info_cov_max, V.info_cov);
        V.info_w_max = _max(V.info_w_max, w_deg);
        V.info_v_max = _max(V.info_v_max, v_ms);
        V.info_i_max = _max(V.info_i_max, il);
    }
    V.v[PEC_P] = V.pupil_p;

    if (V.last_ok && V.last_frame + 1 == F)
    {
        V.v[PEC_C_OLD] = V.last_c;
        V.v[PEC_A_OLD] = V.last_a;
    }
    else
    {
        V.v[PEC_C_OLD] = V.v[PEC_C];
        V.v[PEC_A_OLD] = V.v[PEC_A];
    }

    V.cur_ok = true;
    V.cur_c = V.v[PEC_C];
    V.cur_a = V.v[PEC_A];
}

// [v2] Wolane z CSkeletonX::_Render przed kazdym drawem. Stala pip_eyecup_d nie ma bindera
// (bindery odpalaja sie tylko przy zmianie tablicy stalych), wiec ustawiamy ja tu: 1 dla podmeshu
// korpusu lunety, 0 dla reszty (rece, komora, dzwignia). Bez SUSAT-a przy oku nic nie robi.
void pec_set_draw_constant(CBackend& cmd_list, const CSkeletonX* X)
{
    const u32 F = Device.dwFrame;
    if (g_pec_draw_frame.load(std::memory_order_acquire) != F)
        return; // shadery HUD-a i tak nic nie deformuja (pip_eyecup_c.w == 0)

    static const shared_str s_const{"pip_eyecup_d"};
    ref_constant C = cmd_list.get_c(s_const);
    if (!C)
        return; // shader bez deformacji HUD-a (swiat, cienie itd.)

    thread_local u32 t_frame{u32(-1)};
    thread_local u32 t_cnt{};
    thread_local Fvector4 t_d{};
    thread_local const CSkeletonX* t_body[4]{};
    if (t_frame != F)
    {
        std::scoped_lock lock(g_pec_lock);
        t_frame = F;
        t_cnt = g_pec_reg.body_cnt;
        t_d = g_pec_reg.d;
        for (u32 i = 0; i < 4; ++i)
            t_body[i] = g_pec_reg.body[i];
    }

    for (u32 i = 0; i < t_cnt; ++i)
        if (t_body[i] == X)
        {
            cmd_list.set_c(&*C, t_d);
            return;
        }
    cmd_list.set_c(&*C, 0.f, 0.f, 0.f, 0.f);
}
} // namespace

void PipEyecup_OnLensInserted(dxRender_Visual* lens_visual, const Fmatrix& xform)
{
    pip_lens_register(lens_visual, xform); // r_3dss_pip_opt_lens_bounds: all lenses, eyecup or not

    if (!ps_r_3dss_pip || !ps_r_3dss_pip_3d_body || !ps_r_3dss_pip_eyecup)
        return;

    const float K = clampr(g_3dss_pip_lens_scale_eff, 1.0f, 2.5f); // [v3] konsola albo config broni, z narastaniem
    if (K <= 1.001f || !lens_visual || !lens_visual->shader._get())
        return;

    std::scoped_lock lock(g_pec_lock);

    if (g_pec_reg.frame == Device.dwFrame)
        return; // juz zarejestrowane w tej klatce

    if (!pec_is_eyecup_scope(lens_visual->shader->dbg_texture_name))
        return; // SUSAT (TRs 301, IL 86, SGI 5k, Gauss) i PSO (AK-74, Abakan, Grom, Wal, SWD, SWU, Wintoriez, RPG-7)

    CSkeletonX* X = dynamic_cast<CSkeletonX*>(lens_visual);
    if (!X || !X->PipGetParent())
        return;

    const SPecCalib* cal = pec_find_or_calibrate(X, xform);
    if (!cal || !cal->ok)
        return;

    CKinematics* Kin = X->PipGetParent();
    if (cal->bone >= Kin->LL_BoneCount())
        return;

    Fmatrix M;
    M.mul_43(xform, Kin->LL_GetTransform_R(cal->bone));

    Fvector c_w, n_w, du_w, dv_w;
    M.transform_tiny(c_w, cal->c);
    M.transform_dir(n_w, cal->n);
    M.transform_dir(du_w, cal->du);
    M.transform_dir(dv_w, cal->dv);
    n_w.normalize_safe();
    const float R = 0.25f * (du_w.magnitude() + dv_w.magnitude());
    if (R < EPS_S)
        return;

    // Ksztalt deformacji (jednostki R): tylko muszla (pierscien + tuba), reszta broni bez zmian
    const float h_rim = cal->h_rim;
    const float r_ring = (ps_r_3dss_pip_eyecup_radius >= 1.0f) ? ps_r_3dss_pip_eyecup_radius : cal->rho_cup;
    const float r_tube = _min(cal->rho_tube, r_ring);
    const float h_face = (ps_r_3dss_pip_eyecup_depth > 0.01f) ? (h_rim - ps_r_3dss_pip_eyecup_depth) : cal->h_face;
    // od plaszczyzny szkla do krawedzi zawsze pelna skala (inaczej miedzy szklem a guma bylaby szpara)
    const float h_full = _min(-0.05f, cal->h_ring);
    float h_lo = h_full - _max(ps_r_3dss_pip_eyecup_flare * (h_full - h_face), 0.03f);
    h_lo = _min(_max(h_lo, h_face + 0.02f), h_full - 0.01f);

    g_pec_reg.frame = Device.dwFrame;
    g_pec_reg.lens = lens_visual;
    g_pec_reg.c_w = c_w;
    g_pec_reg.n_w = n_w;
    g_pec_reg.du_w = du_w;
    g_pec_reg.dv_w = dv_w;
    g_pec_reg.R = R;
    g_pec_reg.K = K;
    g_pec_reg.s.set(r_ring + 0.05f, h_lo, h_full, r_tube + 0.05f);
    // szklo konczy sie na wewnetrznej krawedzi gumy (auto) albo na wartosci z konsoli
    const float fit = (ps_r_3dss_pip_eyecup_fit >= 0.5f) ? clampr(ps_r_3dss_pip_eyecup_fit, 0.8f, 1.2f) : clampr(cal->rho_in, 0.85f, 1.0f);
    g_pec_reg.t.set(h_rim + 0.5f, h_rim + 1.5f, fit, cal->h_ring);

    // [v2] korpus lunety rosnie razem ze szklem (r_3dss_pip_eyecup_body: 0 = tylko muszla jak v1, 1 = cala luneta).
    // Oko patrzy wzdluz osi szkla, wiec rowne skalowanie wokol osi powieksza widok lunety z 1x jak lupa:
    // kazda czesc rosnie o ten sam kat, kolejnosc zaslaniania sie nie zmienia, bez sciskania montazu.
    // Daleko z przodu (granatnik, tlumik w tym samym podmeshu; zza obudowy niewidoczne) plynny powrot do 1.
    // [v3] Kb, promien przejscia muszla->korpus i powrot do 1 liczy shader z pip_eyecup_c.w (K), wiec przy
    // narastaniu skali poprzednia klatka (wektory ruchu) dostaje dokladnie swoja geometrie.
    const float body = clampr(g_3dss_pip_body_eff, 0.f, 1.f);
    g_pec_reg.b.set(body, 0.f, h_face - 9.f, h_face - 5.5f);
    g_pec_reg.d.set(1.f, 5.5f, 0.f, 0.f); // korpus SUSAT miesci sie w ~4.7R, PSO w ~3.7R (90% wierzcholkow); od 5.5R powrot do 1
    g_pec_reg.body_cnt = 0;
    if (body > 0.001f)
        for (u32 i = 0; i < cal->body_cnt; ++i)
            if (cal->body_idx[i] < Kin->children.size())
                if (const CSkeletonX* S = dynamic_cast<const CSkeletonX*>(Kin->children[cal->body_idx[i]]))
                    g_pec_reg.body[g_pec_reg.body_cnt++] = S;
    g_pec_draw_frame.store(Device.dwFrame, std::memory_order_release);
}

Fvector4 PipEyecup_GetConstant(u32 which)
{
    std::scoped_lock lock(g_pec_lock);
    // licz raz na klatke; ponownie tylko gdy soczewke zarejestrowano dopiero po pierwszym odczycie
    if (g_pec_view.frame != Device.dwFrame || (!g_pec_view.had_reg && g_pec_reg.frame == Device.dwFrame))
        pec_update_view();
    return which < PEC_COUNT ? g_pec_view.v[which] : Fvector4{};
}

// ---- Exit-pupil model (r_3dss_pip_pupil_model) ----
// The eye's offset from the scope's optical axis darkens the lens (pip_exit_pupil.h). Mechanism after
// xray-monolith-bodycam: the offset is measured on the eye-relief plane, the eye re-centres slowly within
// a limit, and only what it has not caught up with reaches the shader. Optical data per lens texture
// from pip_optics.ltx.
extern float g_fov; // xrGame\Actor.cpp, degrees
extern float g_3dss_pip_fov; // xrGame\Actor.cpp, scope view FOV in degrees
namespace
{
struct SPipOptic
{
    float mag{}, objective{}, relief{80.f}, field{.55f}, speed{5.f}, accel{80.f}, limit{7.f}, tunnel{.04f}, tunnel_soft{.018f};
};
struct SPipExitPupil
{
    u32 frame{u32(-1)};
    u32 ok_frame{u32(-1)};
    pipdlssg::PipEyeTrack track{};
    Fvector4 v[PXP_COUNT]{};
    float raw_x{}, raw_y{}, exit_mm{}, mag{}, relief{};
    float follow_w{}, lag[2]{}, eye[2]{}, roll{}, kick{}; // aiming this frame (ActorCameras.cpp), for r_3dss_pip_aim_log
    shared_str lens;
};
SPipExitPupil g_pxp;
bool g_pip_optics_loaded{};
SPipOptic g_pip_optic_default;
xr_map<xr_string, SPipOptic> g_pip_optics; // lens texture name (lower case, no folder) -> optic

void pip_optic_read(const CInifile& ini, LPCSTR sect, SPipOptic& o)
{
    const auto f = [&](LPCSTR key, float& value) {
        if (ini.line_exist(sect, key))
            value = ini.r_float(sect, key);
    };
    f("magnification", o.mag);
    f("objective_mm", o.objective);
    f("eye_relief_mm", o.relief);
    f("pupil_field", o.field);
    f("tracking_speed", o.speed);
    f("tracking_accel_mm_s2", o.accel);
    f("tracking_limit_mm", o.limit);
    f("tunneling", o.tunnel);
    f("tunneling_softness", o.tunnel_soft);
}

// [default] first; every other section starts from it, takes its optic record (key optic) and then its own keys.
void pip_optics_load()
{
    g_pip_optics_loaded = true;
    g_pip_optics.clear();
    g_pip_optic_default = {};
    string_path fn;
    FS.update_path(fn, "$game_config$", "pip_optics.ltx");
    if (!FS.exist(fn))
    {
        Msg("! [PiP optics] %s not found: built-in defaults", fn);
        return;
    }
    CInifile ini(fn, TRUE, TRUE, FALSE);
    if (ini.section_exist("default"))
        pip_optic_read(ini, "default", g_pip_optic_default);
    for (const auto& item : ini.sections_ordered())
    {
        LPCSTR sect = item.first.c_str();
        const xr_string name = pipdlssg::ToLowerAscii<xr_string>(sect);
        if (name == "default")
            continue;
        SPipOptic o = g_pip_optic_default;
        if (ini.line_exist(sect, "optic"))
        {
            LPCSTR record = ini.r_string(sect, "optic");
            if (ini.section_exist(record))
                pip_optic_read(ini, record, o);
            else
                Msg("! [PiP optics] [%s]: optic record [%s] not found", sect, record);
        }
        pip_optic_read(ini, sect, o);
        g_pip_optics[name] = o;
    }
    Msg("* [PiP optics] loaded %s: %u sections", fn, u32(g_pip_optics.size()));
}

const SPipOptic& pip_optic_for(const dxRender_Visual* lens, shared_str& tex_out)
{
    if (!g_pip_optics_loaded)
        pip_optics_load();
    tex_out = shared_str();
    if (lens && lens->shader._get() && lens->shader->dbg_texture_name.size())
    {
        tex_out = lens->shader->dbg_texture_name;
        LPCSTR base = tex_out.c_str();
        for (LPCSTR p = base; *p; ++p)
            if (*p == '\\' || *p == '/')
                base = p + 1;
        const auto it = g_pip_optics.find(pipdlssg::ToLowerAscii<xr_string>(base));
        if (it != g_pip_optics.end())
            return it->second;
    }
    return g_pip_optic_default;
}

// Once per frame, after this frame's lens registration (pip_lens_register). Caller holds g_pec_lock.
void pip_exit_pupil_update()
{
    SPipExitPupil& P = g_pxp;
    if (P.frame == Device.dwFrame)
        return;
    P.frame = Device.dwFrame;
    for (Fvector4& v : P.v)
        v.set(0.f, 0.f, 0.f, 0.f);
    const SPipLensFrame& F = g_pip_lens;
    if (!ps_r_3dss_pip_exit_pupil || !ps_r_3dss_pip || F.frame != Device.dwFrame || !F.count)
    {
        P.track.valid = false;
        return;
    }
    const SPipLensDisc& d = F.disc[0];
    const SPipOptic& o = pip_optic_for(F.visual[0], P.lens);
    Fvector c, u, v;
    Device.mView_hud.transform_tiny(c, d.center);
    Device.mView_hud.transform_dir(u, d.axisU);
    Device.mView_hud.transform_dir(v, d.axisV);
    const float cc[3]{c.x, c.y, c.z}, uu[3]{u.x, u.y, u.z}, vv[3]{v.x, v.y, v.z};
    float rx{}, ry{};
    if (!pipdlssg::PipEyeOffsetMm(cc, uu, vv, _max(o.relief, 1.f), rx, ry))
    {
        P.track.valid = false;
        return;
    }
    float mag = o.mag;
    if (!(mag > 0.01f) && g_3dss_pip_fov > 0.1f && g_fov > g_3dss_pip_fov)
        mag = tanf(deg2rad(g_fov) * .5f) / tanf(deg2rad(g_3dss_pip_fov) * .5f);
    const float share = shader_exports.get_custom_params("s3ds_param_1").z; // 3DSS authored exit pupil (3d_exit_pupil)
    const float exit_mm = pipdlssg::PipExitPupilMm(o.objective, mag, share, d.radius);

    // A gap (lens not drawn last frame) is a new aim: the eye starts settled where it is.
    if (P.ok_frame + 1 != Device.dwFrame)
        P.track.valid = false;
    P.ok_frame = Device.dwFrame;
    float tx = rx, ty = ry;
    pipdlssg::PipLimitOffset(tx, ty, o.limit);
    pipdlssg::PipEyeTrackStep(P.track, tx, ty, Device.fTimeDelta, o.speed, o.accel);

    P.raw_x = rx;
    P.raw_y = ry;
    P.exit_mm = exit_mm;
    P.mag = mag;
    P.relief = o.relief;
    {
        P.follow_w = g_ads_follow_w;
        P.lag[0] = g_ads_follow_lag[0];
        P.lag[1] = g_ads_follow_lag[1];
        P.eye[0] = g_ads_follow_eye[0];
        P.eye[1] = g_ads_follow_eye[1];
        P.roll = g_ads_log_roll;
        P.kick = g_ads_log_kick;
    }
    P.v[PXP_A].set(rx - P.track.x, ry - P.track.y, exit_mm * .5f, 1.f);
    P.v[PXP_B].set(o.field, o.tunnel, o.tunnel_soft, ps_r_3dss_pip_eye_pupil);
    const float amount = ps_r2_ls_flags.test(R2FLAG_TONEMAP) ? ps_r2_tonemap_amount : 0.f;
    P.v[PXP_C].set(1.f + (ps_r2_tonemap_middlegray - 1.f) * amount, amount, 1.f + (ps_r2_tonemap_low_lum - 1.f) * amount, 0.f);
}
} // namespace

// r_3dss_pip_aim_log: one aim through a PiP scope (lens drawn on consecutive frames) is one log session.
namespace
{
struct SPipAimLog
{
    bool open{};
    u32 last_frame{u32(-1)};
    float t0{}, t_next{};
    u32 lines{}, samples{}, over_half{};
    float max_lag{}, max_eye{}, max_res{}, max_res_k{};
};
SPipAimLog g_pal;
} // namespace

void PipAimLog_Frame()
{
    std::scoped_lock lock(g_pec_lock);
    SPipAimLog& L = g_pal;
    const SPipExitPupil& P = g_pxp;
    const bool sample = ps_r_3dss_pip_aim_log && P.ok_frame != u32(-1) && P.ok_frame + 1 == Device.dwFrame && P.ok_frame != L.last_frame;
    if (!sample)
    {
        if (L.open && (!ps_r_3dss_pip_aim_log || Device.dwFrame > L.last_frame + 2))
        {
            L.open = false;
            Msg("* [PiP aim] end: %.2f s, %u frames | max aim ahead of view %.2f deg | max eye shift %.2f mm | max eye offset from the "
                "tracked eye %.2f mm = %.2f of the exit pupil radius | frames above 0.5 of the radius: %.0f%%",
                Device.fTimeGlobal - L.t0, L.samples, L.max_lag, L.max_eye, L.max_res, L.max_res_k,
                L.samples ? 100.f * float(L.over_half) / float(L.samples) : 0.f);
        }
        return;
    }
    const float t = Device.fTimeGlobal;
    const float exit_r = _max(P.exit_mm * .5f, 0.01f);
    const float res = _sqrt(P.v[PXP_A].x * P.v[PXP_A].x + P.v[PXP_A].y * P.v[PXP_A].y);
    const float res_k = res / exit_r;
    const float lag = _sqrt(P.lag[0] * P.lag[0] + P.lag[1] * P.lag[1]);
    const float eye = _sqrt(P.eye[0] * P.eye[0] + P.eye[1] * P.eye[1]);
    if (!L.open)
    {
        L = SPipAimLog{};
        L.open = true;
        L.t0 = L.t_next = t;
        Msg("* [PiP aim] start: lens %s | exit pupil %.2f mm, magnification %.2f, eye relief %.0f mm | eye pupil %s | g_ads_follow %d, weight %.2f",
            P.lens.size() ? P.lens.c_str() : "-", P.exit_mm, P.mag, P.relief,
            ps_r_3dss_pip_eye_pupil > 0.f ? "fixed (r_3dss_pip_eye_pupil)" : "from brightness", g_ads_follow, P.follow_w);
    }
    L.last_frame = P.ok_frame;
    ++L.samples;
    L.max_lag = _max(L.max_lag, lag);
    L.max_eye = _max(L.max_eye, eye);
    L.max_res = _max(L.max_res, res);
    L.max_res_k = _max(L.max_res_k, res_k);
    if (res_k > .5f)
        ++L.over_half;
    if (t >= L.t_next)
    {
        L.t_next = t + .2f;
        ++L.lines;
        Msg("* [PiP aim] %.2f s | aim ahead of view %.2f, %.2f deg | eye shift %.2f, %.2f mm | eye offset %.2f, %.2f mm, from the tracked "
            "eye %.2f, %.2f mm = %.2f of the exit pupil radius | hands roll %.2f deg | kick %.2f mm | weight %.2f",
            t - L.t0, P.lag[0], P.lag[1], P.eye[0], P.eye[1], P.raw_x, P.raw_y, P.v[PXP_A].x, P.v[PXP_A].y, res_k, P.roll, P.kick, P.follow_w);
    }
}

extern Fvector g_ads_aim_dir;
extern u32 g_ads_aim_frame;

bool PipScopeAxis_World(Fvector& dir)
{
    // Only while the follow is applied (aiming, or on the way in/out): from the hip the lens stays as before.
    if (!ps_r_3dss_pip || !(g_ads_follow_w > 0.f) || g_ads_aim_frame == u32(-1) || g_ads_aim_frame + 1 < Device.dwFrame)
        return false;
    dir = g_ads_aim_dir;
    return _valid(dir) && dir.square_magnitude() > 0.5f;
}

Fvector4 PipScopeAxis_GetConstant()
{
    Fvector d;
    if (!PipScopeAxis_World(d))
        return {};
    const Fmatrix& H = Device.mFullTransform_hud; // HUD view at the eye, lens projection
    const Fvector p{d.x * 100.f, d.y * 100.f, d.z * 100.f};
    const float w = p.x * H._14 + p.y * H._24 + p.z * H._34 + H._44;
    if (!(w > 1e-4f))
        return {};
    const float u = 0.5f * (p.x * H._11 + p.y * H._21 + p.z * H._31 + H._41) / w;
    const float v = -0.5f * (p.x * H._12 + p.y * H._22 + p.z * H._32 + H._42) / w;
    if (!std::isfinite(u) || !std::isfinite(v))
        return {};
    return {clampr(u, -0.5f, 0.5f), clampr(v, -0.5f, 0.5f), 1.f, 0.f};
}

Fvector4 PipExitPupil_GetConstant(u32 which)
{
    std::scoped_lock lock(g_pec_lock);
    pip_exit_pupil_update();
    return which < PXP_COUNT ? g_pxp.v[which] : Fvector4{};
}

u32 PipLensPrevDiscs(SPipLensDisc (&out)[kPipMaxLensDiscs], PipLensFrameStatus& status)
{
    std::scoped_lock lock(g_pec_lock);
    // The whole generic set first: overflow or any invalid entry yields no disc, even when
    // a fresh eyecup calibration exists (it must never hide the fallback or drop the other
    // lenses of a multi-mesh HUD). A fresh eyecup calibration with no matching generic
    // disc means an inconsistent set (wrong texture routing or a missed registration), so
    // it invalidates the set instead of being silently dropped.
    const bool hasFrame = g_pip_lens.frame != u32(-1);
    const bool eyecup = hasFrame && g_pec_reg.frame == g_pip_lens.frame && g_pec_reg.lens && g_pec_reg.K > 1.001f && g_pec_reg.R > EPS_S;
    bool eyecupMatched = false;
    if (eyecup)
        for (u32 i = 0; i < g_pip_lens.count; ++i)
            if (g_pip_lens.visual[i] == g_pec_reg.lens)
                eyecupMatched = true;
    switch (pipdlssg::PipLensFrameResolve(hasFrame, g_pip_lens.overflow, g_pip_lens.invalid, eyecup, eyecupMatched))
    {
    case pipdlssg::PipLensFrameDecision::Overflow:
        status = PipLensFrameStatus::Overflow;
        return 0;
    case pipdlssg::PipLensFrameDecision::Invalid:
        status = PipLensFrameStatus::Invalid;
        return 0;
    case pipdlssg::PipLensFrameDecision::EyecupMismatch:
        status = PipLensFrameStatus::EyecupMismatch;
        return 0;
    case pipdlssg::PipLensFrameDecision::None:
        status = PipLensFrameStatus::None;
        return 0;
    default:
        break;
    }
    for (u32 i = 0; i < g_pip_lens.count; ++i)
        out[i] = g_pip_lens.disc[i];
    status = PipLensFrameStatus::Ready;
    // A fresh eyecup calibration (it drives the lens shader constants) only upgrades the
    // disc of its own visual inside the union. Stale eyecup data is ignored: the generic
    // union already bounds every registered lens.
    if (eyecup)
    {
        for (u32 i = 0; i < g_pip_lens.count; ++i)
        {
            if (g_pip_lens.visual[i] == g_pec_reg.lens)
            {
                // J1: gsE was measured around the generic fit center, but the disc is
                // re-centered on the calibration center: carry the center distance, so
                // the expanded extent still covers the glass around the new center.
                const Fvector oldC = out[i].center;
                const float cDist = oldC.distance_to(g_pec_reg.c_w);
                out[i].center = g_pec_reg.c_w;
                out[i].axisU = g_pec_reg.du_w;
                out[i].axisV = g_pec_reg.dv_w;
                out[i].radius = g_pec_reg.R;
                out[i].scaleK = g_pec_reg.K;
                // The generic fit was validated to cover the mesh; keep the wider of the two.
                out[i].fit = _max(out[i].fit, g_pec_reg.t.z);
                // H5: same expansion bound for the calibration geometry (same lens, so the
                // generic triangle data transfers up to the center-swap approximation).
                // Fix round 9 (K1/K2): gsE/gsD/passR are bind-space, so they scale by
                // the register-time stretch into HUD-world units; the passthrough
                // bound caps the expansion from below; the center distance goes on top.
                const float s2 = pipdlssg::PipGsMeshScale(g_pec_reg.K, out[i].gsSusat, g_pec_reg.t.z);
                const float rBase2 = g_pec_reg.K * out[i].fit * g_pec_reg.R;
                const float rExp2 =
                    cDist + out[i].gsStretch * pipdlssg::PipGsBoundRadius(out[i].passR, out[i].gsE, out[i].gsD, s2);
                out[i].expMul = (rExp2 > rBase2 && rBase2 > 0.f) ? rExp2 / rBase2 : 1.f;
                // Fix round 10 (L1): the re-centering moves the slab off-plane with the
                // center: only the offset along the new lens normal widens the
                // half-thickness (the in-plane part is already inside expMul through
                // the full center distance above). A degenerate new plane or a
                // non-finite result drops the thickness: the projection keeps the
                // sphere envelope.
                if (out[i].thick >= 0.f)
                {
                    Fvector nW;
                    nW.crossproduct(g_pec_reg.du_w, g_pec_reg.dv_w);
                    const float refW2 =
                        g_pec_reg.du_w.square_magnitude() * g_pec_reg.dv_w.square_magnitude();
                    if (nW.square_magnitude() > refW2 * 1e-6f)
                    {
                        nW.normalize();
                        Fvector sh;
                        sh.sub(g_pec_reg.c_w, oldC);
                        const float tNew = out[i].thick + _abs(sh.dotproduct(nW));
                        out[i].thick = (std::isfinite(tNew) && tNew >= 0.f) ? tNew : -1.f;
                    }
                    else
                        out[i].thick = -1.f;
                }
                out[i].frame = g_pec_reg.frame;
                break;
            }
        }
    }
    return g_pip_lens.count;
}

// [v5] r_3dss_pip_pupil_info (xrRender_console.cpp): biezace zakrycie, szczyty od ostatniego wywolania i ustawienia
void PipEyecup_PupilInfo()
{
    std::scoped_lock lock(g_pec_lock);
    SPecView& V = g_pec_view;
    Msg("[PiP okular] cien zrenicy: teraz %.0f%% | od ostatniego sprawdzenia: max %.0f%%, obrot max %.0f deg/s, ruch glowy max %.2f m/s, natezenie max %.2f",
        V.info_cov * 100.f, V.info_cov_max * 100.f, V.info_w_max, V.info_v_max, V.info_i_max);
    Msg("[PiP okular] obrot: od %.0f do %.0f deg/s (x%.2f) | ruch: od %.2f do %.2f m/s (x%.2f) | krzywa %.2f, narastanie %.2f s, powrot %.2f s, polcien %.2f, limit %.0f%%, sila %.2f, sprezyna %d",
        ps_r_3dss_pip_pupil_deadzone, ps_r_3dss_pip_pupil_full, ps_r_3dss_pip_pupil_turn, ps_r_3dss_pip_pupil_move_deadzone, ps_r_3dss_pip_pupil_move_full,
        ps_r_3dss_pip_pupil_move, ps_r_3dss_pip_pupil_curve, ps_r_3dss_pip_pupil_attack, ps_r_3dss_pip_pupil_time, ps_r_3dss_pip_pupil_soft,
        ps_r_3dss_pip_pupil_cap * 100.f, ps_r_3dss_pip_pupil, ps_r_3dss_pip_pupil_spring);
    V.info_cov_max = V.info_w_max = V.info_v_max = V.info_i_max = 0.f;
    const SPipExitPupil& P = g_pxp;
    Msg("[PiP exit pupil] r_3dss_pip_pupil_model %d, lens %s (frame %u, now %u): eye offset %.2f, %.2f mm, not re-centred %.2f, %.2f mm, exit pupil %.2f mm, magnification %.2f, eye pupil %s",
        ps_r_3dss_pip_exit_pupil, P.lens.size() ? P.lens.c_str() : "-", P.ok_frame, Device.dwFrame, P.raw_x, P.raw_y, P.v[PXP_A].x, P.v[PXP_A].y, P.exit_mm, P.mag,
        ps_r_3dss_pip_eye_pupil > 0.f ? "fixed (r_3dss_pip_eye_pupil)" : "from brightness");
}
