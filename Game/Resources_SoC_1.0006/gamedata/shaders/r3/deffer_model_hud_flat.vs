#include "common.h"
#include "skin.h"
#include "pip_eyecup.h"

uniform float3x4 m_WV_old; // [PiP eyecup] poprzednia klatka, do wektorow ruchu
uniform float4x4 m_P_old;

v2p_flat _main(v_model I, float3 psp)
{
    // world-space  N
    float3 N_w = mul(m_W, I.N);

    // Eye-space pos/normal
    v2p_flat O;
    float3 Pe = mul(m_WV, I.P);
    O.hpos = mul(m_WVP, I.P);
    O.hpos_curr = O.hpos;
    O.hpos_old = mul(m_WVP_old, I.P_old);

    // [PiP eyecup] prawdziwa muszla oczna rosnie razem z soczewka PiP (SUSAT)
    float pe_s = 1.0, pe_sh = 0.0, pe_sq = 0.0;
    float3 pe_q = 0, pe_n = 0;
    bool pe_on = false;
    if (pip_eyecup_active())
    {
        float3 Pd;
        pip_eyecup_eval(Pe, pip_eyecup_c, pip_eyecup_a, Pd, pe_s, pe_sh, pe_sq, pe_q, pe_n);
        if (pe_s != 1.0 || pe_sh != 0.0 || pe_sq != 0.0)
        {
            pe_on = true;
            Pe = Pd;
            O.hpos = mul(m_P, float4(Pe, 1.0));
            O.hpos_curr = O.hpos;

            float3 Po = mul(m_WV_old, I.P_old);
            float3 Pod, qo, no;
            float so, sho, sqo;
            pip_eyecup_eval(Po, pip_eyecup_c_old, pip_eyecup_a_old, Pod, so, sho, sqo, qo, no);
            O.hpos_old = mul(m_P_old, float4(Pod, 1.0));
        }
    }
    O.hpos.xy = get_taa_jitter(O.hpos);
    O.N = mul((float3x3)m_WV, (float3)I.N);
    if (pe_on) // [PiP eyecup] normalna po deformacji
        O.N = pip_eyecup_normal(O.N, pe_s, pe_sh, pe_sq, pe_q, pe_n);

    O.tcdh = float4(I.tc.xyyy);

    //  Hemi cube lighting
    float3 Nw = mul((float3x3)m_W, (float3)I.N);
    float3 hc_pos = (float3)hemi_cube_pos_faces;
    float3 hc_neg = (float3)hemi_cube_neg_faces;
    float3 hc_mixed = (Nw < 0) ? hc_neg : hc_pos;
    float hemi_val = dot(hc_mixed, abs(Nw));
    hemi_val = saturate(hemi_val);

    O.position = float4(Pe, hemi_val); // Use L_material.x for old behaviour;

#if defined(USE_R2_STATIC_SUN) && !defined(USE_LM_HEMI)
    O.tcdh.w = L_material.y; // (,,,dir-occlusion)
#endif

#ifdef USE_TDETAIL
    O.tcdbump = O.tcdh * dt_params; // dt tc
#endif

    // HUD Rain drops - SSS Update 17
    // https://www.moddb.com/mods/stalker-anomaly/addons/screen-space-shaders/
    if (!all(psp))
        O.RDrops.xyz = I.P.xyz;
    else
        O.RDrops.xyz = psp;

    O.RDrops.w = Nw.y; // Normal-Y [ World Space ]

    return O;
}

/////////////////////////////////////////////////////////////////////////
#ifdef SKIN_NONE
v2p_flat main(v_model v) { return _main(v, 0); }
#endif

#ifdef SKIN_0
v2p_flat main(v_model_skinned_0 v) { return _main(skinning_0(v), v.P); }
#endif

#ifdef SKIN_1
v2p_flat main(v_model_skinned_1 v) { return _main(skinning_1(v), v.P); }
#endif

#ifdef SKIN_2
v2p_flat main(v_model_skinned_2 v) { return _main(skinning_2(v), v.P); }
#endif

#ifdef SKIN_3
v2p_flat main(v_model_skinned_3 v) { return _main(skinning_3(v), v.P); }
#endif

#ifdef SKIN_4
v2p_flat main(v_model_skinned_4 v) { return _main(skinning_4(v), v.P); }
#endif

FXVS;
