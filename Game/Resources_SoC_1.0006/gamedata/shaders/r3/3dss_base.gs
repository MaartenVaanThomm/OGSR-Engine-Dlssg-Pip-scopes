#include "common.h"
#include "pip_eyecup.h"

uniform float4 s3ds_pip_params;

[maxvertexcount(3)]
void main(triangle v2p_flat IN[3], inout TriangleStream<v2p_flat> triStream)
{
    if (IN[0].tcdh.x > 1.5 || IN[1].tcdh.x > 1.5 || IN[2].tcdh.x > 1.5)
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

    float2 du1 = IN[1].tcdh.xy - IN[0].tcdh.xy;
    float2 du2 = IN[2].tcdh.xy - IN[0].tcdh.xy;
    float det = du1.x * du2.y - du1.y * du2.x;
    if (abs(det) < 1e-8)
    {
        [unroll] for (int i = 0; i < 3; ++i)
            triStream.Append(IN[i]);
        triStream.RestartStrip();
        return;
    }

    float2 u0d = IN[0].tcdh.xy - 0.5;
    float w1 = -(u0d.x * du2.y - u0d.y * du2.x) / det;
    float w2 = -(-u0d.x * du1.y + u0d.y * du1.x) / det;
    float w0 = 1.0 - w1 - w2;

    // Cut depth/stencil hole ONLY behind the enlarged glass (+2% tucked safely under the opaque inner bezel)
    // so the outer 3D rubber eyecup / metal housing behind the bezel rim stays 100% solid (zero sky gaps on PSO/SUSAT!)
    float rim_t = saturate((K - 1.0) / 0.08);
    float S_hole = K * (1.0 + 0.02 * rim_t) * (0.5 / 0.48);
    // [PiP eyecup] prawdziwa muszla z modelu otacza szklo: otwor dokladnie tak duzy jak powiekszone szklo
    if (pip_eyecup_active())
        S_hole = K * pip_eyecup_t.z * (0.5 / 0.48);

    float4 hpos_C     = w0 * IN[0].hpos         + w1 * IN[1].hpos         + w2 * IN[2].hpos;
    float4 hpos_old_C = w0 * IN[0].hpos_old     + w1 * IN[1].hpos_old     + w2 * IN[2].hpos_old;
    float3 pos_C      = w0 * IN[0].position.xyz + w1 * IN[1].position.xyz + w2 * IN[2].position.xyz;

    [unroll] for (int i = 0; i < 3; ++i)
    {
        v2p_flat o = IN[i];
        o.hpos = hpos_C + S_hole * (IN[i].hpos - hpos_C);
        o.hpos.z *= 0.5;
        o.hpos_curr = o.hpos;
        o.hpos_old = hpos_old_C + S_hole * (IN[i].hpos_old - hpos_old_C);
        o.position.xyz = pos_C + S_hole * (IN[i].position.xyz - pos_C);
        triStream.Append(o);
    }
    triStream.RestartStrip();
}