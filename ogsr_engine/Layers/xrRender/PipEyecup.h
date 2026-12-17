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

// Lens glass discs of the previous registration for r_3dss_pip_opt_lens_bounds (RenderPipScopePass
// runs before this frame's HUD is inserted, so it reads the previous frame and adds a motion pad).
struct SPipLensDisc
{
    Fvector center; // lens center, HUD world space
    Fvector axisU;  // glass u axis, HUD world space (length ~2R)
    Fvector axisV;  // glass v axis, HUD world space (length ~2R)
    float radius;   // glass radius R without the scale, HUD world units
    float scaleK;   // lens scale K at registration
    float fit;      // glass size relative to R (pip_eyecup_t.z for eyecup scopes)
    float expMul = 1.f; // H5: GS-expansion multiplier on top of scaleK*fit (never < 1)
    float gsE = 0.f;    // H5: largest triangle-center offset from the fitted center (bind units)
    float gsD = 0.f;    // H5: largest vertex distance from its own triangle's center (bind units)
    float passR = 0.f;  // fix round 9 (K2): plain-positions bound around the fitted center (bind units)
    float gsStretch = 1.f; // fix round 9 (K1): register-time bind->world stretch upper bound
    bool gsSusat = false; // H5: the SUSAT GS branch scales this mesh (texture name match)
    float thick = -1.f; // fix round 10 (L1): slab off-plane half-thickness, HUD-world units (-1: missing -> sphere envelope)
    u32 frame;      // Device.dwFrame of the registration
    const dxRender_Visual* visual{}; // lens mesh (set signature: which lens this disc is)
};
constexpr u32 kPipMaxLensDiscs = 4;
// What the last registration frame holds (PipLensPrevDiscs out-param).
enum class PipLensFrameStatus
{
    None,     // no lens registration yet
    Overflow,  // more than kPipMaxLensDiscs PiP-sampling meshes in one frame
    Invalid,   // a lens mesh could not be bounded (bad fit, non-rigid skinning)
    EyecupMismatch, // fresh eyecup calibration matches no registered lens disc
    Ready      // every registered disc is bounded (count may still be 0: overlays only)
};
// PiP render-target UV rect rendered by a completed tight pass this frame, half-texel
// inset (see pipdlssg::PipLensClampInset). Read by the lens shader binder
// (pip_lens_clamp_rect in pip_lens_clamp.h); (0,0,-1,-1) whenever the tight path did not
// run (cvar 0, formula frame, skipped PiP, before the first pass), which the shader
// reads as "clamp inactive: sample exactly as before the clamp existed".
extern Fvector4 g_pip_lens_clamp_rect_rt;
// Copies the last registration under a short lock without touching the frame's view cache (safe in
// PiP). The whole generic set is validated first: overflow or any invalid entry yields 0 discs
// with that status, even when a fresh eyecup calibration exists. A fresh eyecup calibration
// only upgrades the disc of its own visual inside the union, never replaces the set.
// Returns the number of discs.
u32 PipLensPrevDiscs(SPipLensDisc (&out)[kPipMaxLensDiscs], PipLensFrameStatus& status);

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

// Exit-pupil model (r_3dss_pip_pupil_model, config pip_optics.ltx): constants of the lens shaders
// (pip_exit_pupil.h), computed once per frame from this frame's lens disc.
enum EPipExitPupilConst : u32
{
    PXP_A = 0, // xy: eye offset from the optical axis the eye has not re-centred [mm, lens u/v axes], z: exit pupil radius [mm], w: 1 = on
    PXP_B, // x: field pupil decentre scale, y: tube (tunneling) amount, z: tube edge softness, w: eye pupil diameter [mm] (0 = from brightness)
    PXP_C, // luminance pass constants: x middle grey, y amount, z floor (the shader reads the adapted brightness from s_tonemap)
    PXP_COUNT
};
Fvector4 PipExitPupil_GetConstant(u32 which);

// g_ads_follow (xrGame ActorCameras.cpp): the scope axis is the direction the HUD weapon is drawn along this frame.
// PipScopeAxis_World: that direction in world axes (false: no fresh one, the PiP keeps the main view).
// PipScopeAxis_GetConstant (shader pip_axis): xy = its screen point minus the screen centre (texture units,
// HUD projection), z = 1 when on.
bool PipScopeAxis_World(Fvector& dir);
// r_3dss_pip_aim_log: once per frame (RenderPipScopePass, before its early-outs) - logs the last frame's aim.
void PipAimLog_Frame();
Fvector4 PipScopeAxis_GetConstant();
