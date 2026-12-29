#pragma once
// N6 M4 UI capture tap (worker H). Portable header shared by xrGame
// (Level.cpp, MainMenu.cpp) and the renderer (xrRenderDX10/dx10HW.cpp holds
// the definitions, D's dxUIRender/dxFontRender submit through it).
//
// No Windows, engine or renderer dependencies: xrGame must never include a
// renderer header, and this tap is the only UI-capture header allowed there.
// The full portable frame types live in Include/level_ui.h (worker B);
// translation units that build or consume frames include both headers.
//
// The portable frame types come straight from Include/level_ui.h (worker B,
// stdlib-only, so this header stays includible from xrGame). The tap
// functions have external linkage and are defined once in
// Layers/xrRenderDX10/dx10HW.cpp, never anonymous-static per TU: the static
// build links everything into one EXE, so Level.cpp and MainMenu.cpp call
// the same capture state the Present hook closes.
// Author (N6 M4 UI capture): Muse Code (muse-spark-1.3)

#include "../../Include/level_ui.h"

namespace level_ui_tap {
// True while a gameplay or paused-menu UI capture is open on this device
// frame: armed once at the begin hook below, closed at CHW::Present.
// D checks it once at the start of each batch to keep the default path
// cheap. False in every mode except an exact valid -level_ui run.
bool collecting();
// Loud capture failure: logs one LEVELUI error line and aborts. D calls it
// for unknown layouts or roles while collecting; the bridge calls it for
// nested or stray captures. Silent no-op only before any failure.
void fail(const char* token);
// Append one portable batch in actual RCache issue order. Called by D right
// after the batch's real RCache.Render; stray submits outside an open
// capture fail loudly, submits with the mode off are ignored.
void submit(level_ui::Draw&& draw);
// Begin the gameplay UI capture. Called from CLevel::OnRender immediately
// before HUD().RenderUI(), never during inactive or no-world prelevel
// loading (which has no collected UI).
void game();
// Begin the paused-menu UI capture. Called from CMainMenu::OnRender
// immediately before DoRenderDialogs().
void menu();
// 2E: begin the loading screen capture. A no-op while a capture is already
// open, so the in-frame load screen renderer merges with the level UI.
void loading();
// Console and tutorial/intro sequencer: capture when nothing else has.
void overlay();
void invalidateSave(const char* path);
// 3D PDA screen: a second capture around the PDA draw, which runs before
// game(). Native-only; no-op otherwise. Its draws are presented offscreen.
void pda();
void pdaEnd();
// Negative control -r5_ui_freeze.
bool freezeMovies();
// Exact-parsed -level_ui_exit_menu: true only on an armed valid mode with
// the switch present exactly once. MainMenu.cpp tests only this value for
// the auto-quit gate, never a substring of the raw command line.
bool exitMenu();
} // namespace level_ui_tap
