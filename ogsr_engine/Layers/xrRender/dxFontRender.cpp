#include "stdafx.h"
#include "dxFontRender.h"

#include "level_ui_collect.h"
#include "level_ui_native.h"

#include "../../xr_3da/GameFont.h"

dxFontRender::dxFontRender() {}

dxFontRender::~dxFontRender()
{
    pShader.destroy();
    pGeom.destroy();
}

void dxFontRender::Initialize(LPCSTR cShader, LPCSTR cTexture)
{
    pShader.create(cShader, cTexture);
    pGeom.create(FVF::F_TL, RImplementation.Vertex.Buffer(), RImplementation.QuadIB);
}

extern ENGINE_API BOOL g_bRendering;
extern ENGINE_API Fvector2 g_current_font_scale;

void dxFontRender::RenderFragment(CGameFont& owner, u32& i, bool shadow_mode, float dX, float dY, u32 length, u32 last)
{
    // fill vertices

    // N6 M4 D: one collector check per font batch. Shadow and foreground are
    // separate fragments and therefore separate portable draws in issue order.
    level_ui_collect::begin_font(shadow_mode);

    // lock AGP memory
    u32 vOffset = 0;
    // 2E: capture only while the native presenter collects (no D3D11 issue).
    const bool captureOnly = level_ui_tap::collecting();
    static xr_vector<FVF::TL> scratch;
    FVF::TL* v;
    if (captureOnly)
    {
        scratch.resize(size_t(length) * 4);
        v = scratch.data();
    }
    else
        v = (FVF::TL*)RImplementation.Vertex.Lock(length * 4, pGeom.stride(), vOffset);
    const FVF::TL* start = v;

    for (; i < last; i++)
    {
        const CGameFont::String& PS = owner.strings[i];

        wide_char wsStr[MAX_MB_CHARS];

        u32 len = owner.IsMultibyte() ? mbhMulti2Wide(wsStr, nullptr, MAX_MB_CHARS, PS.string) : xr_strlen(PS.string);

        if (len)
        {
            float X = float(iFloor(PS.x)) + dX;
            float Y = float(iFloor(PS.y)) + dY;

            float S = PS.height * g_current_font_scale.y * owner.GetHeightScale(); // g_current_font_scale это еще один скейлинг шрифтов для pp эффектов похоже

            float Y2 = Y + S;
            float fSize = 0;

            if (PS.align)
            {
                fSize = owner.IsMultibyte() ? owner.SizeOf_(wsStr) : owner.SizeOf_(PS.string); // уже с  * owner.GetWidthScale()
            }

            switch (PS.align)
            {
            case CGameFont::alCenter: X -= (iFloor(fSize * 0.5f)) * g_current_font_scale.x; break;
            case CGameFont::alRight: X -= iFloor(fSize) * g_current_font_scale.x; break;
            }

            u32 clr, clr2;
            clr2 = clr = PS.color;

            if (owner.uFlags & CGameFont::fsGradient)
            {
                const u32 _R = color_get_R(clr) / 2;
                const u32 _G = color_get_G(clr) / 2;
                const u32 _B = color_get_B(clr) / 2;
                const u32 _A = color_get_A(clr);

                clr2 = color_rgba(_R, _G, _B, _A);
            }

            if (shadow_mode)
            {
                const float Y = 0.299f * color_get_R(clr) + 0.587f * color_get_G(clr) + 0.114f * color_get_B(clr);

                if (Y >= 40.f)
                {
                    const u32 min_alpha = _min(color_get_A(clr), 220u);
                    clr2 = clr = color_argb(min_alpha, 20u, 20u, 20u);
                }
                else
                    break;
            }

            X -= 0.5f;
            Y -= 0.5f;
            Y2 -= 0.5f;

            for (u32 j = 0; j < len; j++)
            {
                const Fvector l = owner.IsMultibyte() ? owner.GetCharTC(wsStr[1 + j]) : owner.GetCharTC((u8)PS.string[j]);

                const float scw = l.z * g_current_font_scale.x * owner.GetWidthScale();

                const float fTCWidth = l.z / owner.vTS.x;

                if (!fis_zero(l.z))
                {
                    const float tu = (l.x / owner.vTS.x);
                    const float tv = (l.y / owner.vTS.y);

                    // N6 M4 D: mirror the exact v->set arguments before the
                    // mapped writes; QuadIB order (0,1,2,3,2,1) is applied at
                    // submission. Inert unless the collector is armed.
                    level_ui_collect::push_font_vertex(X, Y2, clr2, tu, tv + owner.fTCHeight);
                    v->set(X, Y2, clr2, tu, tv + owner.fTCHeight);
                    v++;
                    level_ui_collect::push_font_vertex(X, Y, clr, tu, tv);
                    v->set(X, Y, clr, tu, tv);
                    v++;

                    level_ui_collect::push_font_vertex(X + scw, Y2, clr2, tu + fTCWidth, tv + owner.fTCHeight);
                    v->set(X + scw, Y2, clr2, tu + fTCWidth, tv + owner.fTCHeight);
                    v++;
                    level_ui_collect::push_font_vertex(X + scw, Y, clr, tu + fTCWidth, tv);
                    v->set(X + scw, Y, clr, tu + fTCWidth, tv);
                    v++;
                }

                X += scw * owner.GetInterval().x;

                if (owner.IsMultibyte())
                {
                    if (IsSpaceCharacter(wsStr[1 + j]))
                        X += owner.GetfXStep() * owner.GetInterval().x * owner.GetWidthScale();
                }
            }
        }
    }

    // Unlock and draw
    const u32 vCount = (u32)(v - start);
    if (!captureOnly)
        RImplementation.Vertex.Unlock(vCount, pGeom.stride());
    if (vCount)
    {
        if (!captureOnly)
        {
            RCache.set_Geometry(pGeom);
            RCache.Render(D3DPT_TRIANGLELIST, vOffset, 0, vCount, 0, vCount / 2);
        }

        // N6 M4 D: submit right after the real issue. The font role comes from
        // the actual pixel shader of the font element, never from a shader name
        // guess; the atlas is the active texture at issue.
        if (level_ui_collect::font_active())
        {
            CTexture* texture = RCache.get_ActiveTexture(0);
            const char* ps = nullptr;
            Shader* shader = pShader._get();
            if (shader)
            {
                ShaderElement* element = shader->E[0]._get();
                if (element && !element->passes.empty())
                {
                    SPass* pass = element->passes[0]._get();
                    if (pass && pass->ps._get())
                        ps = pass->ps._get()->cName.c_str();
                }
            }
            level_ui_collect::submit_font(Device.dwWidth, Device.dwHeight, ps,
                texture ? texture->GetUiImageName() : nullptr, texture ? texture->get_Width() : 0,
                texture ? texture->get_Height() : 0);
        }
    }
}

void dxFontRender::OnRender(CGameFont& owner)
{
    VERIFY(g_bRendering);

    if (owner.strings.empty()) // early exit if there is no text to render
        return;

    if (pShader)
    {
        if (HW.nativeOnly)
        {
            if (!level_ui_tap::collecting())
                level_ui_native::unsupported("ui_capture_required");
            level_ui_native::bindShaderMetadata(pShader._get());
        }
        else
            RCache.set_Shader(pShader);
    }

    if (!(owner.uFlags & CGameFont::fsValid))
    {
        CTexture* T = RCache.get_ActiveTexture(0);
        owner.vTS.set((int)T->get_Width(), (int)T->get_Height());
        owner.fTCHeight = owner.fHeight / float(owner.vTS.y);
        owner.uFlags |= CGameFont::fsValid;
    }

    for (u32 i = 0; i < owner.strings.size();)
    {
        // calculate first-fit
        int count = 1;
        u32 length = owner.SmartLength(owner.strings[i].string);
        while (i + count < owner.strings.size())
        {
            const u32 L = owner.SmartLength(owner.strings[i + count].string);
            if (L + length < MAX_MB_CHARS)
            {
                count++;
                length += L;
            }
            else
                break;
        }

        const u32 last = i + count;

        u32 di = i;
        if (ps_r2_ls_flags_ext.test(R2FLAGEXT_FONT_SHADOWS)) // if (!owner.NoShadow())
            RenderFragment(owner, di, true, 2, 2, length, last);
        RenderFragment(owner, i, false, 0, 0, length, last);
    }
}