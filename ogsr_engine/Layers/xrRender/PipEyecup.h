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

// Poprzednia rejestracja soczewki dla r_3dss_pip_opt_lens_bounds (RenderPipScopePass dziala
// przed rejestracja HUD tej klatki, wiec czyta klatke wczesniejsza i doklada pad na ruch).
struct SPipLensDisc
{
    Fvector center; // srodek soczewki, swiat HUD-a
    Fvector axisU;  // os u szkla, swiat HUD-a (dlugosc ~2R)
    Fvector axisV;  // os v szkla, swiat HUD-a (dlugosc ~2R)
    float radius;   // promien szkla R (bez skali), jednostki swiata HUD-a
    float scaleK;   // skala soczewki K z rejestracji
    float fit;      // dopasowanie szkla w R (pip_eyecup_t.z)
    u32 frame;      // Device.dwFrame rejestracji
};
// Kopiuje ostatnia rejestracje pod krotkim lockiem, bez dotykania cache widoku klatki
// (bezpieczne w PiP). False, gdy nic uzytecznego nie zarejestrowano.
bool PipLensPrevDisc(SPipLensDisc& out);

enum EPipEyecupConst : u32
{
    PEC_C = 0, // xyz: srodek soczewki (widok HUD), w: skala K (0 = wylaczone)
    PEC_A, // xyz: os soczewki skierowana do oka, w: promien soczewki R
    PEC_S, // x: promien pierscienia [R], y/z: rampa h_lo..h_full [R], w: promien tuby [R]
    PEC_T, // x, y: tylne wygaszenie [R], z: dopasowanie szkla (fit), w: poczatek pierscienia h_ring [R]
    PEC_C_OLD, // jak PEC_C, poprzednia klatka (wektory ruchu)
    PEC_A_OLD, // jak PEC_A, poprzednia klatka
    PEC_B, // [v3] x: body (Kb = 1 + (K-1)*body, liczone w shaderze), z/w: rampa wzdluz osi h0..h1 [R]
    PEC_P, // [v3] cien zrenicy: xy przesuniecie pola widzenia (1 = promien szkla), z sila (0 = wyl.), w miekkosc brzegu
    PEC_COUNT
};

// Wartosc stalej dla biezacej klatki (wolane z binderow stalych shaderow).
Fvector4 PipEyecup_GetConstant(u32 which);
