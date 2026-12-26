#pragma once

class CLevel;
class CRandom;

// Implemented on the game thread. fixed_dt fixes the replay clock and the ImmersionMotion
// integration step at the existing hook sites. Game physics, AI, animation, input settings
// and camera scheduling still follow the engine clock, so runs are repeatable inputs, not
// bit-identical simulations. CSV time is elapsed wall time at present.
//
// With a leading "cmd pip_bench replay" the PiP bench (pip_bench.cpp) rides on the replay and
// writes <csv>.bench.csv beside it. fixed_dt makes the injected input identical frame for frame
// across runs (every frame consumes exactly fixed_dt of script time, including the first frame
// after a flash of any length), but it does not make the world identical: physics, animation
// (zoom transitions), AI, particles and sound follow the real frame time. A run that renders
// faster therefore plays fewer world seconds for the same script. Compare per-frame statistics
// (and choose fixed_dt close to the expected frame time), not wall-clock events.
//
// Opt-in fixed simulation mode: launch flag "-immersion_sim" (exact, case-sensitive) together with a
// replay whose script has fixed_dt > 0 (otherwise the replay is refused). From the first frame the
// level is playable until the replay ends, Device.dwTimeGlobal/fTimeGlobal/dwTimeDelta/fTimeDelta/
// dwTimeContinual and Device.TimerAsync() advance by exactly fixed_dt per frame; settle and the flash
// are counted in frames; the main-thread Random generator is reseeded. fTimeDeltaReal stays real so
// the PiP bench and DLSS keep measuring real frame time. The clock is paused with the game, never
// runs during loading, and continues monotonically from its last value after the run. Details and
// residual nondeterminism: immersion_sim_clock.h and the launch contract in the commit message.
// Reference mode: launch flag "-immersion_reference" on top of -immersion_sim and -immersion_replay, with a
// script whose fixed_dt is 0.01 (anything else refuses the launch, visibly). It is what an A/A reference pair
// needs beyond -immersion_sim: the fixed clock runs from the first frame (not from the first playable frame)
// at a constant base, so the pre-roll frames, game time, weather and the net-event latency no longer follow
// wall time; the ALife level update and the scheduler stop slicing by wall time; the game script VM, os.time
// and the camera effects draw from fixed seeds; the physics sub-step remainder and the RNG streams are aligned
// at the first recorded frame. The replay must be the one named by -immersion_replay.
// Without the flags nothing changes.
namespace ImmersionReplay
{
enum class Channel { CamRoll, CamPitch, CamY, CamSurge, CamLat, WpnYaw, WpnPitch, WpnRoll, WpnX, WpnY, WpnZ, Count };

void RegisterCommands();
void OnFrame();
void OnLevelUnload(CLevel& level);
bool FlashFrame();
// True while the -immersion_sim fixed clock drives the device time.
bool SimClockActive();
// True when the launch asked for -immersion_reference and it was not refused. Valid from the first
// call, before any replay is armed, and callable from any thread.
bool ReferenceActive();
// Reference mode: once per clock tick, computes every object's skeleton and then places the held items, on the
// main thread before any render work, so no render worker decides when a pose is sampled. A no-op otherwise.
void StepReferenceSkeletons();
// Reference mode: object updates do not depend on the crow list or on what was rendered.
bool ReferenceUpdatesAll();
// Reference mode: steps every live particle system, whatever its visibility. A no-op otherwise.
void StepReferenceParticles();
// Test only: true once the OGSR_VK_RELOAD_AT load was issued.
bool ReloadIssued();
// The time input of every reference-mode seed. Device.dwTimeGlobal, not
// Device.dwFrame: under the fixed clock it matches between two runs, while the
// frame number depends on how long each renderer's boot took.
unsigned int ReferenceTick();
// How many reference starts happened; a consumer resets its own reference stream when it changes.
unsigned int ReferenceStartCount();
// Generator for camera effects (zoom sway, shot kick, psy shake): the main-thread ::Random unless
// ReferenceActive(), then a dedicated fixed-seed stream that the rest of the game cannot disturb.
CRandom& CameraRandom();
// Objects one ALife level-registry pass may update per call in reference mode (replaces its wall-time budget).
u32 ReferenceAlifeObjectBudget();
void OnPresentedFrame();

// True while the leading cmd lines run (the only place "pip_bench replay" is accepted).
bool InLeadingCommands();
// Index of the frame being recorded in the CSV "frame" column, and its 0-based index among the
// non-flash frames (-1 for flash frames). Valid while Recording().
unsigned FrameIndex();
int PlayFrameIndex();

bool Recording();
float FixedDt();
bool TakeFixedCameraStep();
void BeginCameraSample(float dt);
void BeginWeaponSample(float dt, float z);
void LogSoftClamp(Channel channel, float before, float after);
void LogSpring(Channel channel, float target, float x, float v);
void LogOutput(Channel channel, float beforeLimit, float output);
} // namespace ImmersionReplay
