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
#include "../../Include/pip_dlssg_math.h"
#include <mutex>
#include <atomic>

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
}
void CSkeletonX::_Copy(CSkeletonX* B)
{
    Parent = nullptr;
    ChildIDX = B->ChildIDX;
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

bool CSkeletonX::PipLensFit(Fvector& c, Fvector& du, Fvector& dv, u16& bone, float& rms)
{
    // Najmniejsze kwadraty: P = c + (u - 0.5) * du + (v - 0.5) * dv  (mapowanie planarne tarczy soczewki)
    double M[3][3]{}, B[3][3]{};
    u32 used{};
    xr_vector<std::pair<u16, u32>> votes;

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
            ++used;
        }
    });

    rms = -1.f; // brak wierzcholkow tarczy (np. sama nakladka 2D korpusu)
    if (used < 6)
        return false;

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

    double err{};
    for_each_vertex([&](const SPipVert& pv) {
        if (pv.u <= 1.5f)
        {
            Fvector f;
            f.mad(c, du, pv.u - 0.5f).mad(dv, pv.v - 0.5f);
            err += double(f.distance_to_sqr(pv.P));
        }
    });
    rms = float(std::sqrt(err / double(used)));
    return true;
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

const void* CSkeletonX::PipDataKey(u32& count)
{
    if ((count = Vertices1W.size()) != 0)
        return *Vertices1W;
    if ((count = Vertices2W.size()) != 0)
        return *Vertices2W;
    if ((count = Vertices3W.size()) != 0)
        return *Vertices3W;
    if ((count = Vertices4W.size()) != 0)
        return *Vertices4W;
    return nullptr;
}

extern int g_pip_aim_path_log;
extern int g_immersion_shot_axis;
extern bool TracePipFrame(u32 frame);
extern float g_3dss_pip_lens_scale_eff; // [PiP okular v3] xrGame\Weapon.cpp: konsola albo config broni, z narastaniem
extern float g_3dss_pip_body_eff; // [PiP okular v3] xrGame\Weapon.cpp: r_3dss_pip_eyecup_body albo body z configu broni
extern float g_3dss_pip_aim_k; // [PiP okular v4] xrGame\Weapon.cpp: postep ruchu broni do oka 0..1

namespace
{
struct SPecCalib
{
    const void* key{};
    u32 count{};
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
    float info_cov_max{}, info_shift_max{}; // [v9] peaks since the last r_3dss_pip_pupil_info
    float info_cov{}; // [v5] biezace zakrycie
    float info_e{}, info_k{}, info_dist{}, info_rest{}; // [v8] eye offset from the axis [R], field radius, eye distance and rest distance [R]
    bool info_rest_known{}; // [v11] false: no s3ds_pip_rest export this frame (not aiming)
    float log_until{-1.f}, log_t0{}; // [v7] r_3dss_pip_pupil_log: logging window end and its start time [s]
    float log_shots{}; // [v7] last seen shot counter (shader_exports "s3ds_pip_shot")
    Fvector4 pupil_p{};
    Fvector4 pupil_e{}, pupil_f{}; // [v13] exit-pupil model (PEC_E, PEC_F)
    Fvector2 info_tilt{}; // [v13] scope tilt against the aim pose [rad], for the log
};

std::mutex g_pec_lock;
xr_vector<SPecCalib> g_pec_cache;
u32 g_pec_stamp{};
SPecFrame g_pec_reg;
SPecView g_pec_view;
std::atomic<u32> g_pec_draw_frame{u32(-1)}; // [v2] klatka, w ktorej stan per-draw (g_pec_reg.body/d) jest gotowy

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

    float rms{};
    if (!X->PipLensFit(cal.c, cal.du, cal.dv, cal.bone, rms) || cal.bone >= Kin->LL_BoneCount())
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
    u32 count{};
    const void* key = X->PipDataKey(count);
    if (!key)
        return nullptr;

    ++g_pec_stamp;
    for (SPecCalib& c : g_pec_cache)
        if (c.key == key && c.count == count)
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
    cal.key = key;
    cal.count = count;
    cal.used_stamp = g_pec_stamp;
    pec_calibrate(cal, X, xform);
    return &cal;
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

    if ((g_pip_aim_path_log || TracePipFrame(F)) && cv.z > 0.f && g_pec_reg.R > 0.f)
    {
        static u32 lastLogged = u32(-1);
        if (lastLogged != F)
        {
            lastLogged = F;
            Msg("[romeo_lens] frame=%u centre=%.6f,%.6f,%.6f radius=%.6f scale=%.4f axis=%.6f,%.6f,%.6f",
                F,cv.x,cv.y,cv.z,g_pec_reg.R,g_pec_reg.K,nv.x,nv.y,nv.z);
        }
    }

    V.v[PEC_C].set(cv.x, cv.y, cv.z, g_pec_reg.K);
    V.v[PEC_A].set(nv.x, nv.y, nv.z, g_pec_reg.R);
    V.v[PEC_S] = g_pec_reg.s;
    V.v[PEC_T] = g_pec_reg.t;
    V.v[PEC_B] = g_pec_reg.b;

    // [v9] Exit-pupil "tube" (pipdlssg::Tube*, Include/pip_dlssg_math.h): like looking into a tube, the image fills
    // a field circle that slides off centre when the eye leaves the scope axis; the uncovered part of the glass
    // shows the dark inside of the scope. The reticle is painted on the glass and stays. Only the geometry of the
    // eye against the glass drives it (the weapon's motion moves the glass), with no spring of its own:
    //  - the sideways eye offset from the glass axis against its value at rest, times r_3dss_pip_pupil_shift ->
    //    image shift towards the eye's side;
    //  - the eye distance against rest -> the field circle shrinks (tunnel, r_3dss_pip_pupil_relief; since v12 it
    //    closes to a dark glass, separately for the eye too near and too far, r_3dss_pip_pupil_tunnel).
    // [v11] Rest is geometry, not learnt: the game exports where the eye would be relative to the weapon if the
    // weapon stood exactly in its aim pose (s3ds_pip_rest, CHudItem::UpdateHudAdditional: every motion of this
    // frame -- the aim-in still on its way, ImmersionMotion sway, approach error and kick, wall collision -- taken
    // out). The same every frame, every aim and every game start, for any scope. Units: glass radii, glass axes
    // u/v. Once per frame.
    const auto& romeo = shader_exports.get_custom_params("s3ds_pip_romeo");
    const bool ownField = romeo.y > 0.5f && (romeo.z > 0.5f || romeo.w > 0.f ||
                          shader_exports.get_custom_params("s3ds_pip_romeo_view").w > 0.5f);
    const auto& fx = shader_exports.get_custom_params("s3ds_pip_romeo_fx");
    const Fvector4 rest_x = shader_exports.get_custom_params("s3ds_pip_rest");
    const bool rest_ok = rest_x.w > 0.5f;
    if (!pipdlssg::UsePupilGeometry(ownField, fx.w, rest_ok))
    {
        // Bez aktywnej osi zostaje pole Romeo. Nie zostawiaj danych poprzedniej broni.
        V.pupil_p.set(0.f, 0.f, 0.f, 0.f);
        V.pupil_e.set(0.f, 0.f, 0.f, 0.f);
        V.pupil_f.set(0.f, 0.f, 0.f, 0.f);
        V.pupil_ok = false;
        V.pupil_frame = F;
    }
    else if (V.pupil_frame != F)
    {
        const float strength = clampr(ps_r_3dss_pip_pupil, 0.f, 2.f);
        Fvector uv_, vv_, E, ev;
        Device.mView_hud.transform_dir(uv_, g_pec_reg.du_w);
        Device.mView_hud.transform_dir(vv_, g_pec_reg.dv_w);
        uv_.normalize_safe();
        vv_.normalize_safe();
        E.invert(cv);
        const float dist = E.dotproduct(nv); // eye distance along the glass axis (nv points to the eye)
        ev.mad(E, nv, -dist);
        const float invR = 1.f / _max(g_pec_reg.R, EPS_S);
        const Fvector2 e{ev.dotproduct(uv_) * invR, ev.dotproduct(vv_) * invR};

        const float dt = Device.fTimeDelta;
        const bool cont = V.pupil_ok && V.pupil_frame + 1 == F && dt > 0.f && dt < 0.25f;

        // Rest from geometry: the exported eye (camera-relative world, w = 1 while aiming) measured against this
        // visible glass gives the eye distance and offset the weapon has in its aim pose. Without it (not aiming)
        // rest is the eye itself: no shift, no tunnel.
        Fvector2 base = e;
        float rest_d = dist;
        if (rest_ok)
        {
            Fvector rv{}, Er{}, er{};
            Device.mView_hud.transform_tiny(rv, Fvector{rest_x.x, rest_x.y, rest_x.z});
            Er.sub(rv, cv);
            rest_d = Er.dotproduct(nv);
            er.mad(Er, nv, -rest_d);
            base.set(er.dotproduct(uv_) * invR, er.dotproduct(vv_) * invR);
        }
        // [v13] Scope tilt against the aim pose (s3ds_pip_rest_dir: the view direction carried by the weapon's motion,
        // HudItem.cpp), in glass axes [rad]: the view direction against the scope axis now, minus the same in the aim pose
        Fvector2 tilt{0.f, 0.f};
        if (rest_ok)
        {
            const Fvector4 rd_x = shader_exports.get_custom_params("s3ds_pip_rest_dir");
            if (rd_x.w > 0.5f)
            {
                Fvector rdv{}, fwv{}, dv{};
                Device.mView_hud.transform_dir(rdv, Fvector{rd_x.x, rd_x.y, rd_x.z});
                Device.mView_hud.transform_dir(fwv, Device.vCameraDirection);
                dv.sub(fwv, rdv);
                tilt.set(dv.dotproduct(uv_), dv.dotproduct(vv_));
            }
        }
        // [v12] Tunnel: r_3dss_pip_pupil_tunnel 1 closes it to 0 -- the eye nearer than in the aim pose (the kick pushes
        // the eyepiece to the eye) at r_3dss_pip_pupil_close_near, farther (the weapon forward on the arms during the
        // aim-in) at r_3dss_pip_pupil_close_far; the soft edge closes with it, so 0 is a fully dark glass. 0 keeps the
        // curve before v12 (1 / (1 + 8 * relief * deviation), never 0).
        const float relief = clampr(ps_r_3dss_pip_pupil_relief, 0.f, 3.f);
        const float edge = clampr(ps_r_3dss_pip_pupil_edge, 0.01f, 1.f);
        const bool exit_model = ps_r_3dss_pip_pupil_tunnel >= 2;
        const bool closing = ps_r_3dss_pip_pupil_tunnel == 1;
        const float field = closing ? pipdlssg::TubeFieldRadiusClosing(rest_d, dist, relief, clampr(ps_r_3dss_pip_pupil_close_near, 0.02f, 1.f),
                                                                       clampr(ps_r_3dss_pip_pupil_close_far, 0.05f, 3.f)) :
                                      pipdlssg::TubeFieldRadius(rest_d, dist, relief);
        const float field_sh = exit_model ? 1.f : (closing ? pipdlssg::TubeFieldWithEdge(field, edge) : field); // what the shader draws

        // [v13] Exit-pupil model (r_3dss_pip_pupil_tunnel 2, after the GAMMA reference): no field circle cut; the centre
        // stays clear for small moves and the image goes from the side the eye leaves to -- a soft gradient on the eye's
        // side, a sharp crescent of the far tube end on the other, all of it only once the eye is out of the exit pupil
        // (pipdlssg::PupilVisibility, mirrored in the lens shaders). A wrong eye distance gives a soft tunnel and a
        // defocus blur that clears as the eye comes to its place.
        const float exit_r = clampr(ps_r_3dss_pip_pupil_exit, 0.02f, 1.f);
        const float pex = (e.x - base.x) / exit_r, pey = (e.y - base.y) / exit_r;
        const float pk = (rest_d > EPS_S && rest_ok) ? (dist / rest_d - 1.f) * relief / clampr(ps_r_3dss_pip_pupil_depth, 0.02f, 2.f) : 0.f;
        const float plose = clampr(ps_r_3dss_pip_pupil_lose, 0.2f, 5.f), pring = clampr(ps_r_3dss_pip_pupil_ring, 0.f, 2.f);
        // the far tube end: shifted by the eye offset (ring) and by the scope tilt (tilt, glass radii per radian), towards
        // the side the muzzle swung to, so the sharp crescent shows on the other side
        const float ptilt = clampr(ps_r_3dss_pip_pupil_tilt, 0.f, 60.f);
        float sensitivity = 1.f;
        Fvector2 turnOffset{0.f,0.f}, turnTilt{0.f,0.f};
        pipdlssg::WalkOptics walk{};
        if (ownField && exit_model)
        {
            const Fvector4 pan = shader_exports.get_custom_params("s3ds_pip_turn_eye");
            sensitivity = clampr(pan.w,0.f,32.f);
            if (sensitivity != 1.f)
            {
                const Fvector4 dir = shader_exports.get_custom_params("s3ds_pip_turn_dir");
                Fvector de{}, dd{};
                Device.mView_hud.transform_dir(de,Fvector{pan.x,pan.y,pan.z});
                Device.mView_hud.transform_dir(dd,Fvector{dir.x,dir.y,dir.z});
                de.mad(nv,-de.dotproduct(nv));
                turnOffset.set(de.dotproduct(uv_)*invR,de.dotproduct(vv_)*invR);
                turnTilt.set(dd.dotproduct(uv_),dd.dotproduct(vv_));
            }
            const Fvector4 step = shader_exports.get_custom_params("s3ds_pip_walk");
            if (step.w > 0.f && cv.z > EPS_S)
            {
                // Srodek tej samej soczewki, w tej samej klatce, bez warstwy kroku.
                const auto column = [](const char* name) {
                    const Fvector4 v = shader_exports.get_custom_params(name);
                    return Fvector{v.x,v.y,v.z};
                };
                const auto& c = g_pec_reg.c_w;
                Fvector centre{step.x,step.y,step.z}, neutral{};
                centre.mad(column("s3ds_pip_walk_i"),c.x);
                centre.mad(column("s3ds_pip_walk_j"),c.y);
                centre.mad(column("s3ds_pip_walk_k"),c.z);
                Device.mView_hud.transform_tiny(neutral,centre);
                walk = pipdlssg::ProjectWalkOptics(cv,neutral,nv,uv_,vv_,invR,g_pec_reg.K*g_pec_reg.t.z,
                                                  exit_r,step.w,g_immersion_shot_axis != 0);
            }
            if ((step.w > 0.f || sensitivity != 1.f) && (g_pip_aim_path_log || TracePipFrame(F)))
                Msg("[romeo_optics] frame=%u turn=%.3f walk=%.3f image=%.5f,%.5f eye=%.5f,%.5f",
                    F,sensitivity,step.w,walk.imageX,walk.imageY,walk.eyeX,walk.eyeY);
        }
        const auto px = pipdlssg::MountedPupilAxis(e.x-base.x,tilt.x,turnOffset.x,turnTilt.x,sensitivity,walk.eyeX,exit_r,pring,ptilt);
        const auto py = pipdlssg::MountedPupilAxis(e.y-base.y,tilt.y,turnOffset.y,turnTilt.y,sensitivity,walk.eyeY,exit_r,pring,ptilt);
        const float pcx = px.farEnd, pcy = py.farEnd;
        const float psoft = clampr(ps_r_3dss_pip_pupil_soft, 0.05f, 2.f);
        // defocus: r_3dss_pip_pupil_blur_move = how much an eye offset (a move while aiming) blurs, _blur_depth = how much
        // a wrong eye distance (the aim-in) blurs; 0.5 / 0.5 = Lunety_zrenica
        const float bm = clampr(ps_r_3dss_pip_pupil_blur_move, 0.f, 3.f) * _sqrt(pex * pex + pey * pey);
        const float bd = clampr(ps_r_3dss_pip_pupil_blur_depth, 0.f, 3.f) * pk;
        const float pblur = clampr(ps_r_3dss_pip_pupil_blur, 0.f, 0.3f) * _min(_sqrt(bm * bm + bd * bd), 1.f);
        const float gain = clampr(ps_r_3dss_pip_pupil_shift, 0.f, 8.f);

        V.pupil_ok = true;

        // Image shift in glass axes: the eye offset from the axis against rest, times r_3dss_pip_pupil_shift. The
        // image goes towards the eye's side (far end of a tube), so the dark appears on the side the eye left.
        const float full = exit_model ? 2.f : pipdlssg::TubeShiftFullDark(field_sh, edge);
        float sx = ((e.x - base.x) * gain + walk.imageX) * strength;
        float sy = ((e.y - base.y) * gain + walk.imageY) * strength;
        const float sl = _sqrt(sx * sx + sy * sy); // beyond a fully dark glass nothing changes
        if (sl > full)
        {
            sx *= full / sl;
            sy *= full / sl;
        }

        const pipdlssg::TubeParams P{sx, sy, field_sh};
        if (strength > 0.001f)
        {
            V.pupil_p.set(sx, sy, field_sh, edge); // w > 0: shadow on (pip_eyecup.h)
            V.pupil_e.set(px.eye * strength, py.eye * strength, pk * strength, exit_model ? plose : 0.f); // w > 0: exit model
            V.pupil_f.set(pcx * strength, pcy * strength, psoft, exit_model ? pblur * strength : 0.f);
            if (ownField && (g_pip_aim_path_log || TracePipFrame(F)))
                Msg("[romeo_pupil] frame=%u mix=%.4f shift=%.5f,%.5f eye=%.5f,%.5f far=%.5f,%.5f k=%.5f exit=%d",
                    F,fx.w-1.f,sx,sy,V.pupil_e.x,V.pupil_e.y,V.pupil_f.x,V.pupil_f.y,V.pupil_e.z,int(exit_model));
        }
        else
        {
            V.pupil_p.set(0.f, 0.f, 0.f, 0.f);
            V.pupil_e.set(0.f, 0.f, 0.f, 0.f);
            V.pupil_f.set(0.f, 0.f, 0.f, 0.f);
        }
        V.pupil_frame = F;

        // r_3dss_pip_pupil_info: current state and peaks since the last check
        V.info_cov = (strength <= 0.001f) ? 0.f :
            exit_model ? pipdlssg::PupilCoverage(px.eye * strength, py.eye * strength, pk * strength, plose, pcx * strength, pcy * strength, edge, psoft, 16) : pipdlssg::TubeCoverage(P, edge, 16);
        V.info_cov_max = _max(V.info_cov_max, V.info_cov);
        V.info_shift_max = _max(V.info_shift_max, _min(sl, full));
        V.info_e = _sqrt((e.x - base.x) * (e.x - base.x) + (e.y - base.y) * (e.y - base.y));
        V.info_k = exit_model ? pk : field;
        V.info_tilt = tilt;
        V.info_dist = dist * invR;
        V.info_rest = rest_d * invR;
        V.info_rest_known = rest_ok;

        // r_3dss_pip_pupil_log: one line per frame for 1.5 s from the first PiP frame of an aim and 0.6 s after
        // each shot through the scope, to tune the shadow from real numbers. Columns: time since the window
        // started [s], aim factor, image shift (glass axes, glass radii) and its length, eye offset from the axis
        // against rest [R], eye distance / rest distance, field radius, dark part of the glass; "STRZAL" marks the
        // frame a shot arrived.
        {
            const float now = Device.fTimeGlobal;
            const float shots = shader_exports.get_custom_params("s3ds_pip_shot").x;
            const bool shot = cont && shots != V.log_shots;
            V.log_shots = shots;
            if (ps_r_3dss_pip_pupil_log)
            {
                if (!cont)
                {
                    V.log_t0 = now;
                    V.log_until = now + 1.5f;
                    Msg("[PiP log] --- wejscie w celowanie%s", rest_ok ? "" : " (brak pozy celowania z gry: bez tunelu)");
                }
                if (shot)
                {
                    if (now > V.log_until)
                        V.log_t0 = now;
                    V.log_until = _max(V.log_until, now + 0.6f);
                }
                // 2: every frame while aiming (corrections too), not only after the aim-in and the shots
                if (now <= V.log_until || (ps_r_3dss_pip_pupil_log >= 2 && rest_ok))
                    Msg("[PiP log] t=%.3f aim=%.2f obraz=%.3f,%.3f |%.3f| oko=%.3f odl=%.4f %s=%.2f przechyl=%.2f,%.2f ciemne=%.0f%%%s", now - V.log_t0,
                        g_3dss_pip_aim_k, sx, sy, _sqrt(sx * sx + sy * sy), V.info_e, dist / _max(rest_d, EPS_S), exit_model ? "os" : "pole", V.info_k,
                        rad2deg(V.info_tilt.x), rad2deg(V.info_tilt.y), V.info_cov * 100.f, shot ? " STRZAL" : "");
            }
        }
    }
    V.v[PEC_P] = V.pupil_p;
    V.v[PEC_E] = V.pupil_e;
    V.v[PEC_F] = V.pupil_f;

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

// [v5] r_3dss_pip_pupil_info (xrRender_console.cpp): current state, peaks since the last call and the settings
void PipEyecup_PupilInfo()
{
    std::scoped_lock lock(g_pec_lock);
    SPecView& V = g_pec_view;
    Msg("[PiP okular] cien zrenicy: teraz %.0f%% | od ostatniego sprawdzenia: max %.0f%%, przesuniecie obrazu max %.3f R",
        V.info_cov * 100.f, V.info_cov_max * 100.f, V.info_shift_max);
    Msg("[PiP okular] oko: przesuniecie od osi %.3f R, odleglosc %.2f R (przy pelnym celowaniu %.2f R%s), promien pola %.2f",
        V.info_e, V.info_dist, V.info_rest, V.info_rest_known ? " z geometrii" : ", brak - nie celujesz", V.info_k);
    Msg("[PiP okular] przesuniecie obrazu x%.2f, krawedz %.2f, tunel x%.2f (%s, zamkniety: blizej %.2f / dalej %.2f), sila %.2f", ps_r_3dss_pip_pupil_shift,
        ps_r_3dss_pip_pupil_edge, ps_r_3dss_pip_pupil_relief, ps_r_3dss_pip_pupil_tunnel >= 2 ? "zrenica wyjsciowa" : (ps_r_3dss_pip_pupil_tunnel ? "domykany" : "stary"), ps_r_3dss_pip_pupil_close_near,
        ps_r_3dss_pip_pupil_close_far, ps_r_3dss_pip_pupil);
    Msg("[PiP okular] zrenica wyjsciowa: promien %.2f, tolerancja odleglosci %.2f, polksiezyc %.2f, gradient %.2f, calosc znika od %.2f, rozostrzenie %.2f",
        ps_r_3dss_pip_pupil_exit, ps_r_3dss_pip_pupil_depth, ps_r_3dss_pip_pupil_ring, ps_r_3dss_pip_pupil_soft, ps_r_3dss_pip_pupil_lose, ps_r_3dss_pip_pupil_blur);
    V.info_cov_max = V.info_shift_max = 0.f;
}
