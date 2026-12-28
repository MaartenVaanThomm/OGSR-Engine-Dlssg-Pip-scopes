#pragma once
class IKinematics;

// Called on the evaluated HUD item, before the second scene is submitted.
// Only the bind-space disc survives between frames. No borrowed model is read.
bool PipAds_CurrentLens(IKinematics* model, const Fmatrix& item, u32 session,
                        Fvector& centre, Fvector& normal);
