#pragma once

#include "IRenderDetailModel.h"

class ECORE_API CDetail : public IRender_DetailModel
{
    void LoadGeom();

public:
    ref_geom DetailGeom;
    ID3DVertexBuffer* DetailVb{};
    ID3DIndexBuffer* DetailIb{};

    // Lies on the ground, like leaves
    bool flat() const { return bv_bb.max.y * m_fMaxScale < 0.1f; }
    // The plan of the grass sets its height
    bool tall() const { return bv_bb.max.y * m_fMaxScale > 0.5f; }
    // Scale to the sides for a height of the plan: halfway between the height and the usual size
    float plan_width(float height) const { return _sqrt(height * m_fMaxScale * 0.9f * (m_fMinScale * 0.5f + m_fMaxScale * 0.9f) * 0.5f); }

    void Optimize() const;

    void Load(IReader* S, LPCSTR texture = nullptr);
    virtual void Unload();

    virtual void transfer(Fmatrix& mXform, fvfVertexOut* vDest, u32 C, u16* iDest, u32 iOffset);
    virtual void transfer(Fmatrix& mXform, fvfVertexOut* vDest, u32 C, u16* iDest, u32 iOffset, float du, float dv);

    virtual ~CDetail();
};
