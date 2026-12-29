#include "stdafx.h"
#include "../../Include/r5_diag_gate.h"
#include "dxUIRender.h"

#include "dxUIShader.h"

#include "level_ui_collect.h"
#include "level_ui_native.h"
#include "../xrRenderDX10/r5_device.h"
#include "../xrRenderPC_R4/level_flare_bridge.h"
#include "../../Include/r5_audit.h"

dxUIRender UIRenderImpl;

void dxUIRender::CreateUIGeom()
{
    hGeom_TL.create(FVF::F_TL, RImplementation.Vertex.Buffer(), nullptr);
    hGeom_LIT.create(FVF::F_LIT, RImplementation.Vertex.Buffer(), nullptr);
}

void dxUIRender::DestroyUIGeom()
{
    hGeom_TL = nullptr;
    hGeom_LIT = nullptr;
}

void dxUIRender::SetShader(IUIShader& shader)
{
    dxUIShader* pShader = smart_cast<dxUIShader*>(&shader);
    VERIFY(&pShader);
    VERIFY(pShader->hShader);
    if (HW.nativeOnly)
    {
        // Outside a capture a bind draws nothing; FlushPrimitive stops real draws.
        m_worldShader = pShader->hShader._get();
        if (level_ui_tap::collecting())
            level_ui_native::bindShaderMetadata(pShader->hShader._get());
    }
    else
        RCache.set_Shader(pShader->hShader);

    // N6 M4 D: the backend keeps no readable shader pointer after the bind, and
    // a batch may bind its shader after StartPrimitive (the crosshair does), so
    // snapshot the actual pixel shader identity here. Inert when the opt-in
    // collector is not armed; the snapshot is cleared so it can never go stale.
    if (!level_ui_tap::collecting())
    {
        level_ui_collect::clear_ui_shader();
        return;
    }

    const char* ps = nullptr;
    Shader* boundShader = pShader->hShader._get();
    if (boundShader)
    {
        ShaderElement* element = boundShader->E[0]._get();
        if (element && !element->passes.empty())
        {
            SPass* pass = element->passes[0]._get();
            if (pass && pass->ps._get())
                ps = pass->ps._get()->cName.c_str();
        }
    }
    level_ui_collect::observe_ui_shader(ps);
}

void dxUIRender::SetAlphaRef(int aref)
{
    if (HW.nativeOnly)
    {
        // Zero is the default/reset and needs no API work. A real alpha-ref
        // dependency is not representable in the frozen portable Draw packet;
        // stop rather than dropping it silently.
        if (aref != 0)
            level_ui_native::unsupported("ui_alpha_ref");
        return;
    }
    // CHK_DX(HW.pDevice->SetRenderState(D3DRS_ALPHAREF,aref));
    RCache.set_AlphaRef(aref);
}

void dxUIRender::SetScissor(Irect* rect)
{
    if (!HW.nativeOnly) // native scissor input is the portable clip below
    {
        RCache.set_Scissor(rect);
        RCache.StateManager.OverrideScissoring(rect ? true : false, TRUE);
    }

    // N6 M4 D: set_Scissor applies the rectangle and forgets it, so mirror the
    // exact clip here for the portable stream. Four integers, no allocation.
    if (rect)
        level_ui_collect::set_clip(true, rect->x1, rect->y1, rect->x2, rect->y2);
    else
        level_ui_collect::set_clip(false, 0, 0, 0, 0);
}

void dxUIRender::GetActiveTextureResolution(Fvector2& res)
{
    CTexture* T = RCache.get_ActiveTexture(0);
    res.set(float(T->get_Width()), float(T->get_Height()));
}

LPCSTR dxUIRender::UpdateShaderName(LPCSTR tex_name, LPCSTR sh_name)
{
    string_path buff;
    const u32 v_dev = CAP_VERSION(HW.Caps.raster_major, HW.Caps.raster_minor);
    const u32 v_need = CAP_VERSION(2, 0);
    
    if ((v_dev >= v_need) && FS.exist(buff, fsgame::game_textures, tex_name, ".ogm"))
        return "hud\\movie";
    else
        return sh_name;
}

void dxUIRender::PushPoint(float x, float y, float z, u32 C, float u, float v)
{
    //.	VERIFY(m_PointType==pttLIT);
    switch (m_PointType)
    {
    case pttLIT:
        LIT_pv->set(x, y, z, C, u, v);
        ++LIT_pv;
        break;
    case pttTL:
        // N6 M4 D: mirror the original TL arguments before the mapped write;
        // FVF::TL::set regenerates z/w, which the portable layout leaves to the
        // vertex shader. Inert unless an armed TL batch is being captured.
        level_ui_collect::push_ui_vertex(x, y, C, u, v);
        TL_pv->set(x, y, C, u, v);
        ++TL_pv;
        break;
    }
}

void dxUIRender::StartPrimitive(u32 iMaxVerts, ePrimitiveType primType, ePointType pointType)
{
    VERIFY(PrimitiveType == ptNone);
    VERIFY(m_PointType == pttNone);

    m_iMaxVerts = iMaxVerts;
    PrimitiveType = primType;
    m_PointType = pointType;

    // N6 M4 D: the single collector check of a UI batch; the default path only
    // pays one storing call. Unsupported layouts fail loudly once when armed.
    level_ui_collect::Topology topology = level_ui_collect::Topology::None;
    if (primType == ptTriList)
        topology = level_ui_collect::Topology::TriangleList;
    else if (primType == ptLineList)
        topology = level_ui_collect::Topology::LineList;
    level_ui_collect::begin_ui(topology, pointType == pttTL);

    // 2E: while the native presenter captures, the UI is capture only. Vertices
    // go to CPU scratch and nothing is issued to D3D11.
    m_captureOnly = level_ui_tap::collecting();
    m_worldCapture = HW.nativeOnly && !m_captureOnly && pointType == pttLIT;
    m_worldShader = nullptr;
    if (m_captureOnly || m_worldCapture)
    {
        if (m_PointType == pttTL)
        {
            m_scratch.resize(size_t(m_iMaxVerts) * sizeof(FVF::TL));
            TL_start_pv = TL_pv = reinterpret_cast<FVF::TL*>(m_scratch.data());
        }
        else
        {
            m_scratch.resize(size_t(m_iMaxVerts) * sizeof(FVF::LIT));
            LIT_start_pv = LIT_pv = reinterpret_cast<FVF::LIT*>(m_scratch.data());
        }
        return;
    }

    switch (m_PointType)
    {
    case pttLIT:
        LIT_start_pv = (FVF::LIT*)RImplementation.Vertex.Lock(m_iMaxVerts, hGeom_LIT.stride(), vOffset);
        LIT_pv = LIT_start_pv;
        break;
    case pttTL:
        TL_start_pv = (FVF::TL*)RImplementation.Vertex.Lock(m_iMaxVerts, hGeom_TL.stride(), vOffset);
        TL_pv = TL_start_pv;
        break;
    }
}

void dxUIRender::FlushPrimitive()
{
    u32 primCount = 0;
    _D3DPRIMITIVETYPE d3dPrimType = D3DPT_FORCE_DWORD;
    std::ptrdiff_t p_cnt = 0;

    switch (m_PointType)
    {
    case pttLIT:
        p_cnt = LIT_pv - LIT_start_pv;
        VERIFY(u32(p_cnt) <= m_iMaxVerts);

        if (!m_captureOnly && !m_worldCapture)
        {
            RImplementation.Vertex.Unlock(u32(p_cnt), hGeom_LIT.stride());
            if (!HW.nativeOnly)
                RCache.set_Geometry(hGeom_LIT);
        }
        break;
    case pttTL:
        p_cnt = TL_pv - TL_start_pv;
        VERIFY(u32(p_cnt) <= m_iMaxVerts);

        if (!m_captureOnly)
        {
            RImplementation.Vertex.Unlock(u32(p_cnt), hGeom_TL.stride());
            if (!HW.nativeOnly)
                RCache.set_Geometry(hGeom_TL);
        }
        break;
    default: NODEFAULT;
    }

    //	Update data for primitive type
    switch (PrimitiveType)
    {
    case ptTriStrip:
        primCount = (u32)(p_cnt - 2);
        d3dPrimType = D3DPT_TRIANGLESTRIP;
        break;
    case ptTriList:
        primCount = (u32)(p_cnt / 3);
        d3dPrimType = D3DPT_TRIANGLELIST;
        break;
    case ptLineStrip:
        primCount = (u32)(p_cnt - 1);
        d3dPrimType = D3DPT_LINESTRIP;
        break;
    case ptLineList:
        primCount = (u32)(p_cnt / 2);
        d3dPrimType = D3DPT_LINELIST;
        break;
    default: NODEFAULT;
    }

    // World-space primitives other than bullet tracers (device screens) have no
    // native presenter. Stop only when one would actually draw.
    if (HW.nativeOnly && !m_captureOnly && primCount > 0)
    {
        if (!m_worldCapture || PrimitiveType != ptTriList)
            level_ui_native::unsupported("ui_world_draw");
        submitWorldBatch(std::ptrdiff_t(primCount) * 3);
        primCount = 0;
    }

    if (primCount > 0)
    {
        if (!m_captureOnly)
        {
            r5_audit::count(r5_audit::Id::UiDraw);
            RCache.Render(d3dPrimType, vOffset, primCount);
        }

        // N6 M4 D: submit strictly after the real issue, in issue order, with
        // the vertex count the primitive actually consumed. Only the bound
        // atlas descriptor and the display extent are read; never upload memory.
        if (level_ui_collect::ui_active())
        {
            CTexture* texture = RCache.get_ActiveTexture(0);
            const u32 drawn = (PrimitiveType == ptTriList) ? primCount * 3 : primCount * 2;
            level_ui_collect::submit_ui(Device.dwWidth, Device.dwHeight, drawn,
                texture ? texture->GetUiImageName() : nullptr, texture ? texture->get_Width() : 0,
                texture ? texture->get_Height() : 0);
        }
    }

    PrimitiveType = ptNone;
    m_PointType = pttNone;
}

void dxUIRender::submitWorldBatch(std::ptrdiff_t count)
{
    ShaderElement* const element = m_worldShader ? m_worldShader->E[0]._get() : nullptr;
    SPass* const pass = element && !element->passes.empty() ? element->passes[0]._get() : nullptr;
    if (!pass || !pass->ps._get() || xr_strcmp(pass->ps._get()->cName.c_str(), "effects_bullet_tracer") != 0 ||
        !pass->T || !m_worldIdentity)
        level_ui_native::unsupported("ui_world_draw");

    const char* textureName = nullptr;
    for (const auto& stage : *pass->T)
    {
        CTexture* const texture = stage.second._get();
        if (texture && texture->cName.size() && texture->cName.c_str()[0] != '$')
            textureName = texture->cName.c_str();
    }

    // The flare loader caches one image, so keep the tracer's own reference.
    static shared_str cachedName;
    static std::shared_ptr<const level_post_pp::NoiseImage> cached;
    if (textureName && (!cached || cachedName != textureName))
    {
        cached = level_flare_bridge::detail::load(textureName);
        cachedName = textureName;
    }

    level_world_ui::logLine = [](const char* line) { Msg("%s", line); };
    if (r5_diag_gate::has("-m3_omit_tracers"))
    {
        level_world_ui::drop("omit_switch", Device.dwFrame, size_t(count));
        return;
    }

    level_world_ui::Stream stream;
    stream.frame = Device.dwFrame;
    static_assert(sizeof(stream.viewProjection) == sizeof(Fmatrix), "Fmatrix size mismatch");
    std::memcpy(stream.viewProjection, &Device.mFullTransform, sizeof(stream.viewProjection));
    stream.viewZ[0] = Device.mView._13;
    stream.viewZ[1] = Device.mView._23;
    stream.viewZ[2] = Device.mView._33;
    stream.viewZ[3] = Device.mView._43;
    stream.texture = cached;
    static_assert(sizeof(FVF::LIT) == sizeof(level_world_ui::Vertex), "LIT layout mismatch");
    stream.vertices.resize(size_t(count));
    std::memcpy(stream.vertices.data(), LIT_start_pv, size_t(count) * sizeof(FVF::LIT));
    r5::enqueueWorldUi(std::move(stream)); // drops are counted and logged inside
}

void dxUIRender::CacheSetXformWorld(const Fmatrix& M)
{
    if (HW.nativeOnly)
    {
        m_worldIdentity = std::memcmp(&M, &Fidentity, sizeof(Fmatrix)) == 0;
        if (level_ui_tap::collecting())
            level_ui_native::unsupported("ui_world_transform");
        return;
    }
    RCache.set_xform_world(M);
}

void dxUIRender::CacheSetCullMode(CullMode m)
{
    if (HW.nativeOnly)
    {
        if (level_ui_tap::collecting())
            level_ui_native::unsupported("ui_cull_mode");
        return;
    }
    RCache.set_CullMode(CULL_NONE + m);
}
