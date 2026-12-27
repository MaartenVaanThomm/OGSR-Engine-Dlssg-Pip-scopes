// SkeletonX.h: interface for the CSkeletonX class.
//
//////////////////////////////////////////////////////////////////////

// N6.1 accessors/hooks by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026, ported from DX12 N6 M1 06b78850d.
#pragma once

#include "FVisual.h"
#include "FProgressive.h"
#include "SkeletonX.h"
#include "../../Include/pip_dlssg_math.h" // slideWindow

struct SEnumVerticesCallback;

class CSkeletonX_ext : public CSkeletonX // shared code for SkeletonX derivates
{
protected:
    virtual void _Load_hw(Fvisual& V, void* data);
    virtual void _CollectBoneFaces(Fvisual* V, u32 iBase, u32 iCount);

    void _EnumBoneVertices(SEnumVerticesCallback& C, Fvisual* V, u16 bone_id, u32 iBase, u32 iCount) const;
    
    virtual void _FillVertices(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, Fvisual* V, u16 bone_id, u32 iBase, u32 iCount);

    virtual BOOL _PickBone(IKinematics::pick_result& r, float range, const Fvector& S, const Fvector& D, Fvisual* V, u16 bone_id, u32 iBase, u32 iCount);

public:
};

class CSkeletonX_ST : public Fvisual, public CSkeletonX_ext
{
private:
    typedef Fvisual inherited1;
    typedef CSkeletonX_ext inherited2;

public:
    CSkeletonX_ST() {}
    virtual ~CSkeletonX_ST() {}

    void Render(CBackend& cmd_list, float lod, bool use_fast_geo) override;
    virtual void Load(const char* N, IReader* data, u32 dwFlags);
    virtual void Copy(dxRender_Visual* pFrom);
    virtual void Release();
    virtual void AfterLoad(CKinematics* parent, u16 child_idx);
    virtual void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id);
    virtual BOOL PickBone(IKinematics::pick_result& r, float dist, const Fvector& start, const Fvector& dir, u16 bone_id);
    virtual void FillVertices(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16 bone_id);

private:
    CSkeletonX_ST(const CSkeletonX_ST& other) = delete;
    void operator=(const CSkeletonX_ST& other) = delete;
};

class CSkeletonX_PM : public Fvisual, public CSkeletonX_ext
{
private:
    typedef Fvisual inherited1;
    typedef CSkeletonX_ext inherited2;

private:
    FSlideWindowItem nSWI;

public:
    CSkeletonX_PM() {}
    virtual ~CSkeletonX_PM() {}

    void Render(CBackend& cmd_list, float lod, bool use_fast_geo) override;
    virtual void Load(const char* N, IReader* data, u32 dwFlags);
    virtual void Copy(dxRender_Visual* pFrom);
    virtual void Release();
    virtual void AfterLoad(CKinematics* parent, u16 child_idx);
    virtual void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id);
    virtual BOOL PickBone(IKinematics::pick_result& r, float dist, const Fvector& start, const Fvector& dir, u16 bone_id);
    virtual void FillVertices(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16 bone_id);

    // [N6.1] -vk_rigid / -r4_rigid producer (ported from DX12 N6 M1 06b78850d):
    // the exact slide window Render below selects for this LOD, computed with
    // the same arithmetic (absolute num_verts bound, offset into the part index
    // replica, triangle count). False when the window table is absent or the
    // index would be out of range, so the producer fails closed instead of
    // guessing a window.
    bool rigidWindow(float lod, u32& numVerts, u32& offset, u32& numTris) const
    {
        if (!nSWI.sw || nSWI.count == 0)
            return false;
        const int lod_id = pipdlssg::slideWindow(lod, nSWI.count);
        if (lod_id < 0 || lod_id >= int(nSWI.count))
            return false;
        numVerts = nSWI.sw[lod_id].num_verts;
        offset = nSWI.sw[lod_id].offset;
        numTris = nSWI.sw[lod_id].num_tris;
        return true;
    }

private:
    CSkeletonX_PM(const CSkeletonX_PM& other) = delete;
    void operator=(const CSkeletonX_PM& other) = delete;
};
