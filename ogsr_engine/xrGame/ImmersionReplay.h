#pragma once

class CLevel;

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
// Without the flag nothing changes.
namespace ImmersionReplay
{
enum class Channel { CamRoll, CamPitch, CamY, CamSurge, CamLat, WpnYaw, WpnPitch, WpnRoll, WpnX, WpnY, WpnZ, Count };

void RegisterCommands();
void OnFrame();
void OnLevelUnload(CLevel& level);
bool FlashFrame();
// True while the -immersion_sim fixed clock drives the device time.
bool SimClockActive();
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
