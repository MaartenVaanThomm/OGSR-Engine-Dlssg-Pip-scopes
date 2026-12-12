#pragma once

class dx10StateManager
{
public:
    explicit dx10StateManager(CBackend& cmd_list_in);
    ~dx10StateManager() = default;

    //	Set all states to default
    void Reset();
    //	Sends states to DX10 runtime, creates new state objects if nesessary
    void Apply();

    //	Unmaps all constant bindings.
    void UnmapConstants();

    //	Set appropriate state. The fastest method. Prefer this code.
    void SetRasterizerState(ID3DRasterizerState* pRState);
    void SetDepthStencilState(ID3DDepthStencilState* pDSState);
    void SetBlendState(ID3DBlendState* pBlendState);
    void SetStencilRef(UINT uiStencilRef);
    void SetAlphaRef(UINT uiAlphaRef);

    void BindAlphaRef(R_constant* C);

    //	The slowest (but finer) method
    //	Can create state objects in runtime
    //	These functions accept only DX9 style constants
    //	Don't use these directly. Only via cmd_list to allow it
    //	to route calls to DX9
    //	TODO: replace u32 with appropriate DX9 enums to avoid confusion
    void SetStencil(u32 Enable, u32 Func, u32 Ref, u32 Mask, u32 WriteMask, u32 Fail, u32 Pass, u32 ZFail);
    void SetDepthFunc(u32 Func);
    void SetDepthEnable(u32 Enable);
    void SetColorWriteEnable(u32 WriteMask);
    void SetCullMode(u32 Mode);
    void SetFillMode(u32 Mode);
    void SetMultisample(u32 Enable);
    void SetSampleMask(u32 Mask);

    void EnableScissoring(BOOL bEnable = TRUE);

    //	Read-only access to the state that the next Apply() would send (or already sent).
    //	Resolves pending desc edits (m_b*Changed) on a copy; does not create state objects
    //	and does not change any flag. Valid before or after Apply().
    void GetEffectiveRasterizerDesc(D3D_RASTERIZER_DESC& out) const;
    void GetEffectiveDepthStencilDesc(D3D_DEPTH_STENCIL_DESC& out) const;
    void GetEffectiveBlendDesc(D3D_BLEND_DESC& out) const;
    UINT GetStencilRef() const { return m_uiStencilRef; }
    UINT GetSampleMask() const { return m_uiSampleMask; }
    //	Apply() always passes a zero blend factor (constexpr in Apply); no cached value exists.
    static void GetBlendFactor(FLOAT out[4]) { out[0] = out[1] = out[2] = out[3] = 0.f; }

    //	Functions which override value even if new state was set up.
    //	Reset value to current state's value if override is disabled.
    void OverrideScissoring(bool bOverride = true, BOOL bValue = TRUE);

private:
    void ValidateRDesc();
    void ValidateDSDesc();
    void ValidateBDesc();

private:
    //	All states are supposed to live along all application lifetime
    ID3DRasterizerState* m_pRState; //	Weak link
    ID3DDepthStencilState* m_pDepthStencilState; //	Weak link
    ID3DBlendState* m_pBlendState; //	Weak link

    UINT m_uiStencilRef;
    UINT m_uiAlphaRef;

    //	If will need more constants create support class instead
    R_constant* m_cAlphaRef;

    //	Appropriate state should be applied
    bool m_bRSNeedApply;
    bool m_bDSSNeedApply;
    bool m_bBSNeedApply;

    //	Appropriate state is invalid.
    //	Get a new state from cache by description before apply.
    bool m_bRSChanged;
    bool m_bDSSChanged;
    bool m_bBSChanged;

    //	Appropriate description is invalid.
    //	Init description before changing.
    bool m_bRDInvalid;
    bool m_bDSDInvalid;
    bool m_bBDInvalid;

    //	Cached state descriptions
    //	Valid only if *Valid flag is set
    D3D_RASTERIZER_DESC m_RDesc;
    D3D_DEPTH_STENCIL_DESC m_DSDesc;
    D3D_BLEND_DESC m_BDesc;

    bool m_bOverrideScissoring;
    BOOL m_bOverrideScissoringValue;
    UINT m_uiSampleMask;

    CBackend& cmd_list;
};
