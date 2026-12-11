#pragma once

class CLevel;

// Implemented on the game thread. fixed_dt fixes the replay clock and the ImmersionMotion
// integration step at the existing hook sites. Game physics, AI, animation, input settings
// and camera scheduling still follow the engine clock, so runs are repeatable inputs, not
// bit-identical simulations. CSV time is elapsed wall time at present.
namespace ImmersionReplay
{
enum class Channel { CamRoll, CamPitch, CamY, CamSurge, CamLat, WpnYaw, WpnPitch, WpnRoll, WpnX, WpnY, WpnZ, Count };

void RegisterCommands();
void OnFrame();
void OnLevelUnload(CLevel& level);
bool FlashFrame();
void OnPresentedFrame();

bool Recording();
float FixedDt();
bool TakeFixedCameraStep();
void BeginCameraSample(float dt);
void BeginWeaponSample(float dt, float z);
void LogSoftClamp(Channel channel, float before, float after);
void LogSpring(Channel channel, float target, float x, float v);
void LogOutput(Channel channel, float beforeLimit, float output);
} // namespace ImmersionReplay
