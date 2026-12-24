// SkeletonX.h: interface for the CSkeletonX class.
//
//////////////////////////////////////////////////////////////////////
// N6.1 accessors/hooks by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026, ported from DX12 N6 M1 06b78850d.
// N6.2 skin accessors and replica handle by Claude Sonnet 5.5 (Anthropic, claude-sonnet-5-5), 14 December 2026, ported from DX12 N6 M2 070a99a90.
// N7 M1 retainRigidVertices1W() ownership accessor ported from DX12 fcef15e26 by Mistral Vibe (mistral-large-4-0), 14 December 2026.
#pragma once

#include "SkeletonCustom.h"
#include "SkeletonXVertRender.h"
#include "../xrCDB/cl_intersect.h"
#include "FVisual.h"

// refs
class CKinematics;

struct SEnumVerticesCallback;

class CSkeletonX
{
protected:
    enum
    {
        vertRenderFVF = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_TEX1
    };
    enum
    {
        RM_SKINNING_SOFT,
        RM_SINGLE,
        RM_SKINNING_1B,
        RM_SKINNING_2B,
        RM_SKINNING_3B,
        RM_SKINNING_4B
    };

    CKinematics* Parent; // setted up by parent
    ref_smem<vertBoned1W> Vertices1W; // shared
    ref_smem<vertBoned2W> Vertices2W; // shared
    ref_smem<vertBoned3W> Vertices3W; // shared
    ref_smem<vertBoned4W> Vertices4W; // shared
    ref_smem<u16> BonesUsed; // actual bones which have influence on vertices

    u16 RenderMode{};
    u16 ChildIDX;

    // render-mode specifics
    union
    {
        struct
        { // soft-skinning only
            u32 cache_DiscardID;
            u32 cache_vCount;
            u32 cache_vOffset;
        };
        u32 RMS_boneid; // single-bone-rendering
        u32 RMS_bonecount; // skinning, maximal bone ID
    };

    void _Copy(CSkeletonX* V);
    void _Render(CBackend& cmd_list, ref_geom& hGeom, u32 vCount, u32 iOffset, u32 pCount);
    void _Load(const char* N, IReader* data, u32& dwVertCount);

    virtual void _Load_hw(Fvisual& V, void* data) = 0;
    virtual void _CollectBoneFaces(Fvisual* V, u32 iBase, u32 iCount) = 0;

    void _FillVerticesSoft1W(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16* indices, CBoneData::FacesVec& faces);
    void _FillVerticesSoft2W(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16* indices, CBoneData::FacesVec& faces);
    void _FillVerticesSoft3W(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16* indices, CBoneData::FacesVec& faces);
    void _FillVerticesSoft4W(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16* indices, CBoneData::FacesVec& faces);

    virtual void _FillVertices(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, Fvisual* V, u16 bone_id, u32 iBase, u32 iCount) = 0;

    BOOL _PickBoneSoft1W(IKinematics::pick_result& r, float range, const Fvector& S, const Fvector& D, u16* indices, CBoneData::FacesVec& faces) const;
    BOOL _PickBoneSoft2W(IKinematics::pick_result& r, float range, const Fvector& S, const Fvector& D, u16* indices, CBoneData::FacesVec& faces);
    BOOL _PickBoneSoft3W(IKinematics::pick_result& r, float range, const Fvector& S, const Fvector& D, u16* indices, CBoneData::FacesVec& faces);
    BOOL _PickBoneSoft4W(IKinematics::pick_result& r, float range, const Fvector& S, const Fvector& D, u16* indices, CBoneData::FacesVec& faces);

    virtual BOOL _PickBone(IKinematics::pick_result& r, float range, const Fvector& S, const Fvector& D, Fvisual* V, u16 bone_id, u32 iBase, u32 iCount) = 0;

public:
    BOOL has_visible_bones();
    CSkeletonX()
    {
        Parent = nullptr;
        ChildIDX = u16(-1);
    }

    virtual void SetParent(CKinematics* K) { Parent = K; }
    virtual void AfterLoad(CKinematics* parent, u16 child_idx) = 0;
    virtual void EnumBoneVertices(SEnumVerticesCallback& C, u16 bone_id) = 0;
    virtual BOOL PickBone(IKinematics::pick_result& r, float dist, const Fvector& start, const Fvector& dir, u16 bone_id) = 0;
    virtual void FillVertices(const Fmatrix& view, CSkeletonWallmark& wm, const Fvector& normal, float size, u16 bone_id) = 0;

    // [PiP eyecup] odczyt kopii wierzcholkow trzymanych na CPU przez _Load_hw (bez zmian w buforach GPU)
    CKinematics* PipGetParent() const { return Parent; }

    // [N6.1] -vk_rigid / -r4_rigid identity (ported from DX12 N6 M1 06b78850d).
    // Read-only, no side effects. rigidBone() is meaningful only for RM_SINGLE
    // and returns 0 otherwise, so a caller can never read the overlapping
    // skinning cache fields through it.
    bool rigidSingle() const { return RenderMode == RM_SINGLE; }
    u32 rigidChild() const { return ChildIDX; }
    u32 rigidBone() const { return RenderMode == RM_SINGLE ? RMS_boneid : 0; }
    // CPU replicas for the producer: the whole loaded local-space single-bone
    // vertex block (position and normal live in the records) and the whole u16
    // index replica built by _DuplicateIndices. The reported sizes are the
    // replica sizes the producer must match against Fvisual::vCount / iCount
    // before it reads a single element. Never a GPU read; null when the visual
    // was not loaded in that mode.
    const vertBoned1W* rigidVertices1W(u32& rows) { rows = Vertices1W.size(); return *Vertices1W; }
    // [N7 M1 D] -level_deferred model producer ownership: retains (copies the
    // reference-counted handle, never the raw pointer) the same whole
    // single-bone vertex block rigidVertices1W reports, so the immutable
    // model geometry cache can never outlive - or alias the address of - a
    // freed replica.
    // Model ownership by Muse Spark (Meta, T3 Code).
    ref_smem<vertBoned1W> retainRigidVertices1W() const { return Vertices1W; }
    ref_smem<u16> retainRigidIndices() const { return m_Indices; }
    const u16* rigidIndices(u32& count) { count = m_Indices.size(); return *m_Indices; }
    CKinematics* rigidParent() const { return Parent; }

    // [N6.2] -vk_skin / -r4_skin identity and CPU replica handle (ported unchanged
    // from DX12 N6 M2 070a99a90, DeepSeek V4.1 Flash 1017 and Muse Spark 1.3).
    // Published for the skin producer and the independent R4 observer.
    // skinInfluences() is the joint slot count per vertex (1..4) only for the
    // hardware multibone modes RM_SKINNING_1B..4B; every other render mode -
    // RM_SINGLE and the software fallback included - reports zero, so a caller
    // can never read a single-bone or software part as a skin mesh.
    // skinBones() is RMS_bonecount (the highest referenced joint index + 1,
    // never BonesUsed.size()) when such a mode is eligible, zero otherwise.
    // Both are read-only and have no side effects.
    u32 skinInfluences() const
    {
        switch (RenderMode)
        {
        case RM_SKINNING_1B: return 1;
        case RM_SKINNING_2B: return 2;
        case RM_SKINNING_3B: return 3;
        case RM_SKINNING_4B: return 4;
        default: return 0;
        }
    }
    u32 skinBones() const { return skinInfluences() != 0 ? RMS_bonecount : 0; }

    // CPU replica handle for the skin producer. One call retains
    // the reference-counted shared-memory blocks this part was loaded from, so
    // a producer cache that keeps the handle can never confuse a freed
    // replica's address with a later, unrelated block: real ownership instead
    // of a bare pointer. vertices points at the typed rows selected by
    // skinInfluences() and is never read through another type, rows counts
    // them, index is the whole u16 replica built by _DuplicateIndices, and
    // vertexBlock/indexBlock are the actual shared-memory block identities.
    // False when the part carries no hardware skin replica.
    struct SSkinReplica
    {
        u32 influences = 0;
        u32 rows = 0;
        const void* vertices = nullptr;
        u32 indexCount = 0;
        const u16* index = nullptr;
        const void* vertexBlock = nullptr;
        const void* indexBlock = nullptr;
        ref_smem<vertBoned1W> hold1W;
        ref_smem<vertBoned2W> hold2W;
        ref_smem<vertBoned3W> hold3W;
        ref_smem<vertBoned4W> hold4W;
        ref_smem<u16> holdIndices;
    };
    bool skinReplica(SSkinReplica& out);
    // Nazwa modelu do logu (CSkeletonX jest friend klasy CKinematics, getDebugName() jest tam protected)
    const char* PipModelName() const { return Parent ? Parent->dbg_name.c_str() : ""; }
    // Dopasowanie afiniczne UV -> pozycja (przestrzen bind) dla wierzcholkow soczewki (u <= 1.5).
    // c = pozycja dla UV (0.5, 0.5), du/dv = zmiana pozycji na jednostke u/v, bone = dominujaca kosc.
    // maxRes = worst vertex residual magnitude (bounds the whole surface, not just RMS),
    // rigid = every vertex single-boned to the same bone (otherwise the caller must check
    // that the bones move together in the current pose). usedBones = every bone weighting
    // a disc vertex (for that check).
    bool PipLensFit(Fvector& c, Fvector& du, Fvector& dv, u16& bone, float& rms, float& maxRes, bool& rigid, xr_vector<u16>& usedBones);
    // H5 + fix round 8 (J2): GS-expansion bound over the glass triangles (bind space,
    // see PipLensGsBound in SkeletonX.cpp). passR bounds the plain positions of every
    // non-body triangle (valid at any K); expE/expD bound the GS-expanded positions
    // (valid only when expansionOk). Body triangles (any UV u > 1.5) never reach the
    // PiP-sampling branch and are counted in nBody, not bounded. False when the mesh
    // cannot be bounded (unusable index data, or an unbounded expansion with S > 1).
    // traversed is false on unusable index data: the partial passR is unusable too.
    struct SPipLensGsBound
    {
        float expE = 0.f; // largest triangle-center offset from c (S-scaled separately)
        float expD = 0.f; // largest vertex distance from its own triangle's center
        float passR = 0.f; // largest plain vertex distance from c (all non-body triangles)
        // Fix round 10 (L1): off-plane half-extent of the lens slab (bind space):
        // largest |distance from the lens plane through c| over the plain positions
        // (tPass, every non-body triangle) and over the GS-expanded positions
        // (tE + S * tD, mirroring expE/expD). tOk is false when the fitted axes
        // span no stable plane (then there is no proven normal).
        float tE = 0.f;
        float tD = 0.f;
        float tPass = 0.f;
        bool tOk = false;
        u32 nBody = 0, nPass = 0, nExp = 0, nUnstable = 0; // triangle classes, for the fit log
        bool expansionOk = true; // false when a kept triangle has an unbounded expansion
        // Fix round 9 (K2): false when the index walk bailed early. passR then covers
        // only the walked prefix and bounds nothing at any scale (not even S == 1).
        bool traversed = false;
    };
    bool PipLensGsBound(SPipLensGsBound& b, const Fvector& c, const Fvector& du, const Fvector& dv);
    // Dopisuje pozycje wszystkich wierzcholkow w aktualnej pozie (przestrzen modelu).
    void PipGatherPosed(xr_vector<Fvector>& out);
    // Klucz danych wierzcholkow (wspolna pamiec modelu) i ich liczba.
    const void* PipDataKey(u32& count);

protected:
    void _DuplicateIndices(const char* N, IReader* data);

    //	Index buffer replica since we can't read from index buffer in DX10
    ref_smem<u16> m_Indices;
};

template <typename T_vertex, typename T_buffer>
BOOL pick_bone(T_buffer vertices, CKinematics* Parent, IKinematics::pick_result& r, float dist, const Fvector& S, const Fvector& D, u16* indices, CBoneData::FacesVec& faces)
{
    for (const unsigned short& face : faces)
    {
        const u32 idx = face * 3;
        for (u32 k = 0; k < 3; k++)
        {
            T_vertex& vert = vertices[indices[idx + k]];
            get_pos_bones(vert, r.tri[k], Parent);
        }
        float u, v;
        r.dist = flt_max;
        if (CDB::TestRayTri(S, D, r.tri, u, v, r.dist, true) && (r.dist < dist))
        {
            r.normal.mknormal(r.tri[0], r.tri[1], r.tri[2]);
            return TRUE;
        };
    }
    return FALSE;
}

inline bool CSkeletonX::skinReplica(SSkinReplica& out)
{
    out = SSkinReplica{};
    const u32 influences = skinInfluences();
    if (influences == 0)
        return false;
    switch (influences)
    {
    case 1:
        out.hold1W = Vertices1W;
        out.vertexBlock = Vertices1W._get();
        out.vertices = *Vertices1W;
        out.rows = Vertices1W.size();
        break;
    case 2:
        out.hold2W = Vertices2W;
        out.vertexBlock = Vertices2W._get();
        out.vertices = *Vertices2W;
        out.rows = Vertices2W.size();
        break;
    case 3:
        out.hold3W = Vertices3W;
        out.vertexBlock = Vertices3W._get();
        out.vertices = *Vertices3W;
        out.rows = Vertices3W.size();
        break;
    default:
        out.hold4W = Vertices4W;
        out.vertexBlock = Vertices4W._get();
        out.vertices = *Vertices4W;
        out.rows = Vertices4W.size();
        break;
    }
    out.holdIndices = m_Indices;
    out.indexBlock = m_Indices._get();
    out.index = *m_Indices;
    out.indexCount = m_Indices.size();
    out.influences = influences;
    return out.vertices != nullptr && out.rows != 0 && out.index != nullptr && out.indexCount >= 3;
}
