#pragma once

// HLSL for the native HUD vertex shaders: the 3D eyecup / scope body growth of
// gamedata/shaders/r3/pip_eyecup.h (comments stripped, code unchanged). The
// pip_eyecup_* globals are declared by the including shader's b0 cbuffer, all
// positions in HUD world space (the R4 text works in view space; the mapping is
// rigid, so the same math applies). Claude Sonnet 5.6 (Claude Code).

namespace level_pip_eyecup
{
inline constexpr char source[] = R"EC(
bool pip_eyecup_active() { return pip_eyecup_c.w > 1.001; }
bool pip_eyecup_body_draw() { return pip_eyecup_d.x > 0.5; }



void pip_eyecup_eval_cup(float3 P, float4 C, float4 A, out float3 P_out, out float s, out float s_h, out float s_q, out float3 q, out float3 n)
{
    n = A.xyz;
    float R = max(A.w, 1e-5);
    float3 d = P - C.xyz;
    float h = dot(d, n);
    q = d - h * n;
    float rho_n = length(q) / R;
    float h_n = h / R;



    float r_cup = (h_n >= pip_eyecup_t.w) ? pip_eyecup_s.x : pip_eyecup_s.w;
    float in_cup = (rho_n <= r_cup) ? 1.0 : 0.0;


    float ea = max(pip_eyecup_s.z - pip_eyecup_s.y, 1e-3);
    float ta = saturate((h_n - pip_eyecup_s.y) / ea);
    float wa = ta * ta * (3.0 - 2.0 * ta);
    float dwa = 6.0 * ta * (1.0 - ta) / ea;


    float eb = max(pip_eyecup_t.y - pip_eyecup_t.x, 1e-3);
    float tb = saturate((h_n - pip_eyecup_t.x) / eb);
    float wb = 1.0 - tb * tb * (3.0 - 2.0 * tb);
    float dwb = -6.0 * tb * (1.0 - tb) / eb;

    float k1 = C.w - 1.0;
    s = 1.0 + k1 * in_cup * wa * wb;
    s_h = k1 * in_cup * (dwa * wb + wa * dwb) / R;
    s_q = 0.0;
    P_out = C.xyz + h * n + q * s;
}



float pip_eyecup_herm(float x, float x0, float x1, float y0, float y1, float d0, float d1, out float dy)
{
    float L = max(x1 - x0, 1e-4);
    float m = max((y1 - y0) / L, 1e-4);
    d0 = min(d0, 2.0 * m);
    d1 = min(d1, 2.0 * m);
    float t = saturate((x - x0) / L);
    float t2 = t * t;
    float t3 = t2 * t;
    dy = ((6.0 * t2 - 6.0 * t) * y0 + (6.0 * t - 6.0 * t2) * y1) / L + (3.0 * t2 - 4.0 * t + 1.0) * d0 + (3.0 * t2 - 2.0 * t) * d1;
    return (2.0 * t3 - 3.0 * t2 + 1.0) * y0 + (t3 - 2.0 * t2 + t) * L * d0 + (3.0 * t2 - 2.0 * t3) * y1 + (t3 - t2) * L * d1;
}




void pip_eyecup_eval_body(float3 P, float4 C, float4 A, out float3 P_out, out float s, out float s_h, out float s_q, out float3 q, out float3 n)
{
    n = A.xyz;
    float R = max(A.w, 1e-5);
    float3 d = P - C.xyz;
    float h = dot(d, n);
    q = d - h * n;
    float ql = length(q);
    float rho = ql / R;
    float h_n = h / R;


    float K = C.w;
    float body = saturate(pip_eyecup_b.x);
    float Kb = 1.0 + (K - 1.0) * body;
    float a = pip_eyecup_s.x;
    float a2 = (body >= 0.9999) ? a : max(a * K / Kb + 0.35, a + 0.3);
    float r0 = max(pip_eyecup_d.y, a2 + 0.5);
    float r1 = r0 * Kb + 2.0;


    float f, df;
    if (rho <= a)
    {
        f = K * rho;
        df = K;
    }
    else if (rho < a2)
        f = pip_eyecup_herm(rho, a, a2, K * a, Kb * a2, K, Kb, df);
    else if (rho <= r0)
    {
        f = Kb * rho;
        df = Kb;
    }
    else if (rho < r1)
        f = pip_eyecup_herm(rho, r0, r1, Kb * r0, r1, Kb, 1.0, df);
    else
    {
        f = rho;
        df = 1.0;
    }
    float g = (rho <= a) ? K : f / rho;
    float dg = (rho <= a) ? 0.0 : (df - g) / rho;


    float ea = max(pip_eyecup_b.w - pip_eyecup_b.z, 1e-3);
    float ta = saturate((h_n - pip_eyecup_b.z) / ea);
    float wa = ta * ta * (3.0 - 2.0 * ta);
    float dwa = 6.0 * ta * (1.0 - ta) / ea;


    float eb = max(pip_eyecup_t.y - pip_eyecup_t.x, 1e-3);
    float tb = saturate((h_n - pip_eyecup_t.x) / eb);
    float wb = 1.0 - tb * tb * (3.0 - 2.0 * tb);
    float dwb = -6.0 * tb * (1.0 - tb) / eb;

    float w = wa * wb;
    float dw = dwa * wb + wa * dwb;
    s = 1.0 + (g - 1.0) * w;
    s_h = (g - 1.0) * dw / R;
    s_q = dg * w / (R * max(ql, 1e-6));
    P_out = C.xyz + h * n + q * s;
}

void pip_eyecup_eval(float3 P, float4 C, float4 A, out float3 P_out, out float s, out float s_h, out float s_q, out float3 q, out float3 n)
{
    if (pip_eyecup_body_draw())
        pip_eyecup_eval_body(P, C, A, P_out, s, s_h, s_q, q, n);
    else
        pip_eyecup_eval_cup(P, C, A, P_out, s, s_h, s_q, q, n);
}


float3 pip_eyecup_J(float3 v, float s, float s_h, float s_q, float3 q, float3 n)
{
    float vn = dot(v, n);
    return v + (s - 1.0) * (v - n * vn) + q * (s_h * vn + s_q * dot(q, v));
}


float3 pip_eyecup_normal(float3 N, float s, float s_h, float s_q, float3 q, float3 n)
{
    float3 j0 = pip_eyecup_J(float3(1, 0, 0), s, s_h, s_q, q, n);
    float3 j1 = pip_eyecup_J(float3(0, 1, 0), s, s_h, s_q, q, n);
    float3 j2 = pip_eyecup_J(float3(0, 0, 1), s, s_h, s_q, q, n);
    float3 r = N.x * cross(j1, j2) + N.y * cross(j2, j0) + N.z * cross(j0, j1);
    return r * (length(N) / max(length(r), 1e-6));
}

float3 pip_eyecup_tangent(float3 T, float s, float s_h, float s_q, float3 q, float3 n)
{
    float3 r = pip_eyecup_J(T, s, s_h, s_q, q, n);
    return r * (length(T) / max(length(r), 1e-6));
}

)EC";
} // namespace level_pip_eyecup
