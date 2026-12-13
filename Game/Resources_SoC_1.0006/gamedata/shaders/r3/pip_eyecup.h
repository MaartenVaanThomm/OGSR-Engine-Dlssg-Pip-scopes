#ifndef PIP_EYECUP_H
#define PIP_EYECUP_H

// ============================================================================
// PiP 3D okular (silnik: r_3dss_pip_eyecup, r_3dss_pip_eyecup_body)
// Przy celowaniu przez SUSAT prawdziwa gumowa muszla oczna z modelu HUD rosnie
// razem z soczewka PiP (r_3dss_pip_lens_scale). Wszystko w przestrzeni widoku HUD.
// v2: podmesh korpusu lunety (silnik ustawia pip_eyecup_d.x = 1 dla tego drawa)
// rosnie caly, rowno wokol osi szkla - jak powiekszenie widoku lunety z 1x.
// Gdy pip_eyecup_c.w <= 1 (brak lunety SUSAT, wylaczone, stary silnik) nic sie nie zmienia.
// ============================================================================

uniform float4 pip_eyecup_c; // xyz: srodek soczewki, w: skala K
uniform float4 pip_eyecup_a; // xyz: os soczewki w strone oka, w: promien soczewki R
uniform float4 pip_eyecup_s; // x: promien pierscienia [R], y/z: rampa h_lo..h_full [R], w: promien tuby [R]
uniform float4 pip_eyecup_t; // x/y: wygaszenie za krawedzia muszli [R], z: dopasowanie szkla, w: poczatek pierscienia [R]
uniform float4 pip_eyecup_c_old; // jak wyzej, poprzednia klatka (wektory ruchu)
uniform float4 pip_eyecup_a_old;
uniform float4 pip_eyecup_b; // [v3] x: body (Kb = 1 + (K-1)*body), z/w: rampa wzdluz osi h0..h1 [R]
uniform float4 pip_eyecup_d; // [v2] per draw: x = 1 dla podmeshu korpusu lunety, y: od tego promienia [R] powrot do 1
uniform float4 pip_eyecup_p; // [v8] exit-pupil tube: xy image shift, z field-circle radius (1 = glass radius), w edge width (0 = shadow off)

uniform float4 pip_eyecup_e; // [v13] exit-pupil model: xy eye offset M [exit-pupil radii, glass axes], z axial term k, w lose
uniform float4 pip_eyecup_f; // [v13] x tube-end parallax (ring), y defocus blur [R], z soft gradient width [R], w model (2 = exit pupil)

bool pip_eyecup_active() { return pip_eyecup_c.w > 1.001; }
bool pip_pupil_exit_model() { return pip_eyecup_f.w > 1.5; }

// [v13] Exit-pupil model (engine: pipdlssg::PupilVisibility, keep the two the same). q = glass point (1 = glass
// radius). The centre stays clear for small moves: the field circle (radius 1 / (1 + |k|)) moves half of M away from the
// eye, so the eye's side fades over a soft gradient; the far tube end, a unit circle moved ring * M towards the eye,
// cuts a sharp crescent on the other side; the whole image goes only when |M| reaches lose (the eye out of the pupil).
float pip_pupil_visibility(float2 q, float edge)
{
    float2 M = pip_eyecup_e.xy;
    float rho = 1.0 / (1.0 + abs(pip_eyecup_e.z));
    float vsoft = 1.0 - smoothstep(rho, rho + max(pip_eyecup_f.z, 0.01), length(q + 0.5 * M));
    float vsharp = 1.0 - smoothstep(1.0, 1.0 + max(edge, 1e-3), length(q - pip_eyecup_f.x * M));
    float lose = max(pip_eyecup_e.w, 0.05);
    float vall = 1.0 - smoothstep(0.5 * lose, lose, length(M));
    return vsoft * vsharp * vall;
}
bool pip_eyecup_body_draw() { return pip_eyecup_d.x > 0.5; }

// Tylko muszla (v1): skala promieniowa s i jej pochodna wzdluz osi (na jednostke widoku) w punkcie P.
// Deformacja: P' = C + h*n + s*q, gdzie h = (P-C).n, q = (P-C) - h*n.
void pip_eyecup_eval_cup(float3 P, float4 C, float4 A, out float3 P_out, out float s, out float s_h, out float s_q, out float3 q, out float3 n)
{
    n = A.xyz;
    float R = max(A.w, 1e-5);
    float3 d = P - C.xyz;
    float h = dot(d, n);
    q = d - h * n;
    float rho_n = length(q) / R;
    float h_n = h / R;

    // tylko wnetrze muszli: pierscien (od t.w do krawedzi) albo wezsza tuba przed nim.
    // Twarde ciecie: daszek, montaz i reszta broni poza tym promieniem nie sa przesuwane.
    float r_cup = (h_n >= pip_eyecup_t.w) ? pip_eyecup_s.x : pip_eyecup_s.w;
    float in_cup = (rho_n <= r_cup) ? 1.0 : 0.0;

    // rampa przed szklem (od strony obudowy) do pelnej skali
    float ea = max(pip_eyecup_s.z - pip_eyecup_s.y, 1e-3);
    float ta = saturate((h_n - pip_eyecup_s.y) / ea);
    float wa = ta * ta * (3.0 - 2.0 * ta);
    float dwa = 6.0 * ta * (1.0 - ta) / ea;

    // wygaszenie dalej za krawedzia muszli (w strone oka)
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

// Monotoniczna krzywa Hermite'a z (x0, y0, nachylenie d0) do (x1, y1, nachylenie d1); dy = pochodna.
// Nachylenia ograniczone do 2x sredniego (Fritsch-Carlson), wiec krzywa zawsze rosnie.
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

// [v2] Caly korpus lunety: wokol osi skala K (muszla) -> Kb (obudowa), daleko od osi i daleko
// z przodu plynny powrot do 1. Mapowanie promienia jest rosnace dla kazdego h, a h sie nie zmienia,
// wiec siatka nigdy sie nie zawija. s_q: pochodna s po |q| podzielona przez |q|.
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

    // [v3] wszystko z K = C.w: przy narastaniu skali stara klatka (C_old.w) dostaje dokladnie swoja geometrie
    float K = C.w;
    float body = saturate(pip_eyecup_b.x);
    float Kb = 1.0 + (K - 1.0) * body;
    float a = pip_eyecup_s.x;
    float a2 = (body >= 0.9999) ? a : max(a * K / Kb + 0.35, a + 0.3);
    float r0 = max(pip_eyecup_d.y, a2 + 0.5);
    float r1 = r0 * Kb + 2.0;

    // f(rho): nowy promien [R]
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

    // wzdluz osi: pelna skala od h1 do krawedzi muszli, przed h0 (daleko z przodu) bez zmian
    float ea = max(pip_eyecup_b.w - pip_eyecup_b.z, 1e-3);
    float ta = saturate((h_n - pip_eyecup_b.z) / ea);
    float wa = ta * ta * (3.0 - 2.0 * ta);
    float dwa = 6.0 * ta * (1.0 - ta) / ea;

    // wygaszenie dalej za krawedzia muszli (w strone oka), jak w trybie muszli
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

// Jakobian deformacji zastosowany do wektora (styczne)
float3 pip_eyecup_J(float3 v, float s, float s_h, float s_q, float3 q, float3 n)
{
    float vn = dot(v, n);
    return v + (s - 1.0) * (v - n * vn) + q * (s_h * vn + s_q * dot(q, v));
}

// Normalna po deformacji: macierz dopelnien algebraicznych (det * J^-T)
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

#endif
