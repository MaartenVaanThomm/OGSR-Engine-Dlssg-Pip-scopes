#pragma once

#include <algorithm>
#include <cmath>

namespace pipads
{
// One full-ADS gait sample per simulation tick. Both poses are offsets from
// the unmodified aim frame, in metres (right, up, forward) and radians
// (yaw right, pitch down, roll right edge up). Never add either twice or
// move lens UVs by the shared motion. The caller owns ADS blending.
struct Stride
{
    float x{}, y{}, z{}, yaw{}, pitch{}, roll{};
    float eyeX{}, eyeY{}, eyeZ{}, eyeYaw{}, eyePitch{}, eyeRoll{};
    // Already included in both outputs. A wall correction must move both by the same delta.
    float sharedX{}, sharedY{}, sharedZ{};
    float fieldX{}, fieldY{}; // reticle and image, as a fraction of the glass radius

    // Local planar velocity in m/s before any other gait filters.
    // StepSide: -1 left, +1 right, 0 no new contact.
    void Update(float right, float forward, bool grounded, bool crouch, int contact, float dt, bool creep = false)
    {
        if (!(dt > 0.f) || !std::isfinite(dt))
            return;
        dt = (std::min)(dt, .1f);
        if (!grounded || !std::isfinite(right) || !std::isfinite(forward))
            right = forward = 0.f;

        // Normalise by the observed speeds. A diagonal blends the two
        // travel directions, without applying two full height changes.
        const float r = (std::clamp)(right,-6.f,6.f) / 1.15f;
        const float f = (std::clamp)(forward,-6.f,6.f) / (forward < 0.f ? .702f : 1.15f);
        const float speed = std::sqrt(r*r + f*f);
        const bool moving = speed > .055f;
        const float strength = moving ? (std::min)(1.f,speed) * (crouch ? .62f : 1.f) : 0.f;
        const float inv = moving ? strength / (std::abs(r) + std::abs(f)) : 0.f;
        const float a = -std::expm1(-14.f * dt);
        front_ += ((std::max)( f,0.f)*inv - front_)*a;
        back_  += ((std::max)(-f,0.f)*inv - back_ )*a;
        plus_  += ((std::max)( r,0.f)*inv - plus_ )*a;
        minus_ += ((std::max)(-r,0.f)*inv - minus_)*a;

        // Keep the new throw independent of the shared eye/shoulder translation.
        // Use the physical heading on diagonals. Any sustained normal stride,
        // including a slow crouch, reaches its own stance limit.
        const float planar2 = right*right + forward*forward;
        const float longitudinal = moving ? forward*forward / (std::max)(planar2,.0001f) : 0.f;
        const float stance = !crouch ? .75f : creep ? .35f : .55f;
        const float travel = (std::clamp)((speed-.055f)/.145f,0.f,1.f);
        throw_ += (stance*longitudinal*travel - throw_)*a;

        // A slower, direction-dependent eye displacement relative to the
        // shared step. This changes eye relief without rotating input.
        const float follow = -std::expm1(-5.1f * dt);
        const float lateral = moving ? strength*r/speed : 0.f;
        const float ahead = moving ? strength*f/speed : 0.f;
        shiftX_ += (-.0071f*lateral - shiftX_)*follow;
        shiftZ_ += (-.0046f*ahead - shiftZ_)*follow;
        if (!moving && front_ + back_ + plus_ + minus_ < .00001f &&
            std::abs(shiftX_) + std::abs(shiftZ_) < .0000001f)
        {
            *this = Stride{};
            return;
        }

        // A cycle has two supports. Use travel as a clock when no marker
        // is available. Correct phase gradually, never snap a visible pose.
        if (moving)
        {
            if (idle_ > .38f)
            {
                phase_ = .80f;
                correction_ = 0.f;
                lastSide_ = 0;
            }
            idle_ = 0.f;
            const float rate = (.56f + .425f*(std::min)(speed,1.35f))*(crouch ? .94f : 1.f);
            phase_ += dt * rate;
            const int side = contact < 0 ? -1 : (contact > 0 ? 1 : 0);
            if (side && (side != lastSide_ || elapsed_ > .68f) && elapsed_ > .16f)
            {
                const float diff = (side > 0 ? .50f : 0.f) - phase_;
                correction_ = diff - std::floor(diff + .5f);
                lastSide_ = side;
                elapsed_ = 0.f;
            }
            const float adjust = (std::clamp)(correction_*(-std::expm1(-10.f*dt)), -.55f*rate*dt, .75f*rate*dt);
            phase_ += adjust;
            correction_ -= adjust;
            phase_ -= std::floor(phase_);
        }
        else
            idle_ = (std::min)(1.f,idle_+dt);
        elapsed_ = (std::min)(1.f,elapsed_+dt);

        const float a1 = phase_ * 6.28318530718f;
        const float c = std::cos(a1), s = std::sin(a1);
        const float c2 = c*c-s*s, s2 = 2.f*c*s;
        // One lateral cycle per pair of steps, two vertical peaks. The
        // envelope is radial, so the two components cannot exceed the limit.
        const float lateralArc = .32f*s;
        fieldX = throw_*lateralArc;
        fieldY = throw_*c2*std::sqrt(1.f-lateralArc*lateralArc);
        // Low-order fits to shared motion. Coefficients in millimetres.
        sharedX = .001f * (
            front_*(-10.f-9.f*s+c2) + back_*(-12.f-11.f*s-3.f*c) +
            plus_*(31.f-s-6.f*c) + minus_*(4.f-7.f*s-15.f*c));
        sharedY = .001f * (
            front_*(-69.f + 6.f*s2 - 16.f*c2) + back_*(-72.f - 13.f*s2 - 13.f*c2) +
            plus_*(-81.f + 5.f*s2 - 18.f*c2) + minus_*(-72.f - 6.f*s2 - 15.f*c2));
        sharedZ = .001f * (
            front_*(27.f+3.f*s2+2.f*c2) + back_*(-10.f-3.f*s2-3.f*c2) +
            plus_*(11.f+5.f*s+2.f*c) + minus_*(8.f+11.f*s-7.f*c));
        eyeX = sharedX + shiftX_;
        eyeY = sharedY;
        eyeZ = sharedZ + shiftZ_;
        // No repeatable head rotation large enough to add a second camera
        // sway. The existing camera owns the non-gait angular effects.
        eyeYaw = eyePitch = eyeRoll = 0.f;

        // Small residual motion of the hands at each transfer of weight.
        const float amount = front_+back_+plus_+minus_;
        x = sharedX;
        y = sharedY + .001f*amount*(.84f-.10f*c-.27f*s+.62f*c2+1.f*s2);
        z = sharedZ + .001f*amount*(-.95f+.21f*c+.05f*s-.54f*c2-.86f*s2);
        yaw   = amount*(-.00052f*c-.00033f*s);
        pitch = amount*( .00024f*c2+.00037f*s2);
        roll  = amount*( .00045f*c+.00034f*s);
    }

private:
    float front_{}, back_{}, plus_{}, minus_{};
    float shiftX_{}, shiftZ_{}, throw_{};
    float phase_{}, correction_{}, idle_{1.f}, elapsed_{1.f};
    int lastSide_{};
};
} // namespace pipads
