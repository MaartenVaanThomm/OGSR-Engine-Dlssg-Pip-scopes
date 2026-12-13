#pragma once

// ============================================================================
// PiP 3D okular (r_3dss_pip_eyecup)
//
// Przy celowaniu przez lunete SUSAT w trybie True PiP soczewka jest powiekszana
// (r_3dss_pip_lens_scale). Zamiast malowac wokol niej plaska obrecz, silnik
// powieksza o ten sam wspolczynnik prawdziwa gumowa muszle oczna z modelu HUD.
//
// Silnik raz na model wylicza z geometrii (kopie wierzcholkow na CPU):
//   - srodek, os i promien soczewki 3DSS (dopasowanie UV -> pozycja),
//   - tylna krawedz muszli, jej promien i polozenie sciany obudowy.
// Co klatke podaje shaderom HUD (deffer_model_hud_*.vs) i soczewki SUSAT
// stale pip_eyecup_* w przestrzeni widoku HUD-a.
//
// v2 (r_3dss_pip_eyecup_body): podmesh modelu, w ktorym jest muszla (korpus
// lunety), rosnie caly razem ze szklem. Ktory draw to korpus, silnik podaje
// stala pip_eyecup_d ustawiana w CSkeletonX::_Render przed kazdym drawem.
// ============================================================================

class dxRender_Visual;

// Wolane z r_dsgraph_insert_dynamic dla soczewki 3DSS na HUD-zie (tylko gdy Is3dssZoomed).
void PipEyecup_OnLensInserted(dxRender_Visual* lens_visual, const Fmatrix& xform);

enum EPipEyecupConst : u32
{
    PEC_C = 0, // xyz: srodek soczewki (widok HUD), w: skala K (0 = wylaczone)
    PEC_A, // xyz: os soczewki skierowana do oka, w: promien soczewki R
    PEC_S, // x: promien pierscienia [R], y/z: rampa h_lo..h_full [R], w: promien tuby [R]
    PEC_T, // x, y: tylne wygaszenie [R], z: dopasowanie szkla (fit), w: poczatek pierscienia h_ring [R]
    PEC_C_OLD, // jak PEC_C, poprzednia klatka (wektory ruchu)
    PEC_A_OLD, // jak PEC_A, poprzednia klatka
    PEC_B, // [v3] x: body (Kb = 1 + (K-1)*body, liczone w shaderze), z/w: rampa wzdluz osi h0..h1 [R]
    PEC_P, // [v8] exit-pupil tube: xy image shift, z field-circle radius (1 = glass radius), w edge width (0 = shadow off)
    PEC_E, // [v13] exit-pupil model: xy eye offset [exit-pupil radii, glass axes], z axial term k, w lose (pipdlssg::PupilVisibility)
    PEC_F, // [v13] x tube-end parallax (ring), y defocus blur radius [R], z soft gradient width [R], w model (2 = exit pupil)
    PEC_COUNT
};

// Wartosc stalej dla biezacej klatki (wolane z binderow stalych shaderow).
Fvector4 PipEyecup_GetConstant(u32 which);
