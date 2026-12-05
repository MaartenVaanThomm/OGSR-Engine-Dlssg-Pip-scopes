#include "common.h"
#include "pip_eyecup.h"

uniform float4 s3ds_pip_params;

struct vf
{
    float4 hpos : SV_Position;
    float2 tc0 : TEXCOORD0;
    float3 w_P : POSITION0;
    float3 w_T : TANGENT0;
    float3 w_B : BINORMAL0;
    float3 w_N : NORMAL0;
    float3 v_P : POSITION1;
    float3 v_T : TANGENT1;
    float3 v_B : BINORMAL1;
    float3 v_N : NORMAL1;
};

[maxvertexcount(3)]
void main(triangle vf IN[3], inout TriangleStream<vf> triStream)
{
    if (IN[0].tc0.x > 1.5 || IN[1].tc0.x > 1.5 || IN[2].tc0.x > 1.5)
    {
        if (s3ds_pip_params.x > 0.5)
            return;

        [unroll] for (int i = 0; i < 3; ++i)
            triStream.Append(IN[i]);
        triStream.RestartStrip();
        return;
    }

    float K = (s3ds_pip_params.y > 0.5 && s3ds_pip_params.w > 1.001) ? s3ds_pip_params.w : 1.0;
    if (K <= 1.001)
    {
        [unroll] for (int i = 0; i < 3; ++i)
            triStream.Append(IN[i]);
        triStream.RestartStrip();
        return;
    }

    float2 du1 = IN[1].tc0 - IN[0].tc0;
    float2 du2 = IN[2].tc0 - IN[0].tc0;
    float det = du1.x * du2.y - du1.y * du2.x;
    if (abs(det) < 1e-8)
    {
        [unroll] for (int i = 0; i < 3; ++i)
            triStream.Append(IN[i]);
        triStream.RestartStrip();
        return;
    }

    float2 u0d = IN[0].tc0 - 0.5;
    float w1 = -(u0d.x * du2.y - u0d.y * du2.x) / det;
    float w2 = -(-u0d.x * du1.y + u0d.y * du1.x) / det;
    float w0 = 1.0 - w1 - w2;

    float rim_t = saturate((K - 1.0) / 0.12);
    float hard_t = saturate((K - 1.35) / 0.15);
    float bezel_extra = (0.09 + 0.04 * hard_t) * rim_t;
    float S_mesh = K * (1.0 + bezel_extra) * (0.5 / 0.48);
    // [PiP eyecup v6] lunety z prawdziwa muszla (SUSAT ma wlasny GS, tu PSO): bez malowanej gumy,
    // szklo do 0.48 tc = K * R * fit (tyle samo co otwor w 3dss_base.gs). G36/F2000 i inne: bez zmian.
    if (pip_eyecup_active())
        S_mesh = K * pip_eyecup_t.z * (0.5 / 0.48);

    float4 hpos_C = w0 * IN[0].hpos + w1 * IN[1].hpos + w2 * IN[2].hpos;
    float3 vP_C   = w0 * IN[0].v_P  + w1 * IN[1].v_P  + w2 * IN[2].v_P;
    float3 wP_C   = w0 * IN[0].w_P  + w1 * IN[1].w_P  + w2 * IN[2].w_P;

    [unroll] for (int i = 0; i < 3; ++i)
    {
        vf o = IN[i];
        o.hpos = hpos_C + S_mesh * (IN[i].hpos - hpos_C);
        o.v_P  = vP_C   + S_mesh * (IN[i].v_P  - vP_C);
        o.w_P  = wP_C   + S_mesh * (IN[i].w_P  - wP_C);
        triStream.Append(o);
    }
    triStream.RestartStrip();
}