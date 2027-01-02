#pragma once

#include <algorithm>
#include <cmath>
#include "pip_ads_shake.h"

namespace pipads
{
// Extra travel of the two optical stops in view space, in metres.
// The camera, reticle projection and distortion always use the physical eye.
struct PupilTravel
{
    float x{}, y{}, closing{};

    PupilTravel ForPreset(int level) const
    {
        // Only the two least sensitive stops need extra travel.
        // The second soft aperture is available at all four settings.
        return level == 1 || level == 2 ? *this : PupilTravel{0.f,0.f,closing};
    }
};

// Reference lens registration from the measured ocular and objective
// planes. HUDs place their ocular at different depths d. A lateral eye
// shift E contributes -E/d to its screen slope, and -E/(d+L) to the mark.
// Restore both angular excursions without scaling the physical pupil.
constexpr float ocularRelief = .08426f;
constexpr float objectiveLength = .18f;
struct SightParallax
{
    float housing{}, objective{};
};

inline SightParallax RegisterSight(float depth)
{
    if (!(depth > .012f && depth < .45f)) return {};
    const float housing = (ocularRelief-depth)/ocularRelief;
    // The projected objective already inherits the entire housing shift.
    return {housing,-housing*objectiveLength/(ocularRelief+objectiveLength)};
}

// Classic ADS, driven once per simulation step by the unmodified aim direction.
// The caller owns ADS blending, locomotion, camera effects and the shot ray.
struct FollowView
{
    // Absolute X-Ray setHPB angles in radians. Shift along the resulting
    // right/up axes in metres. speed is the angular follow rate in 1/s.
    float heading{}, pitch{}, roll{}, x{}, y{}, speed{4.f};
    float hipX{}, hipY{}, ironX{}, ironY{};
    float turnRate{}, liftRate{}; // look rates in units of 125 deg/s, right and down positive
    PupilTravel extra{};

    void Reset() { *this = FollowView{}; }

    // Only the look delta should enter the camera lag. Carry native camera
    // changes (including recoil and its recovery) through all histories at once.
    void CarryCamera(float aimH, float aimP, float lookH, float lookP)
    {
        if (!ready) return;
        const double dh = Wrap(double(aimH)-previousH-lookH);
        const double dp = Wrap(double(aimP)-previousP-lookP);
        if (!std::isfinite(dh) || !std::isfinite(dp) ||
            (std::abs(dh)<1.e-6 && std::abs(dp)<1.e-6)) return;
        auto move = [&](Orientation& q) {
            q = Orientation::FromHPB(Wrap(q.Heading(smoothH)+dh),
                std::clamp(q.Pitch()+dp,-.5*pi,.5*pi), q.Bank(smoothH));
        };
        move(eye);
        move(head);
        smoothH = Wrap(smoothH+dh);
        smoothP = std::clamp(smoothP+dp,-.5*pi,.5*pi);
        previousH = Wrap(previousH+dh);
        previousP = Wrap(previousP+dp);
    }

    void Update(float aimHeading, float aimPitch, float seconds, float aimRate = 25.f, float aiming = 1.f, float centering = 1.f,
                const Locomotion& gait = {})
    {
        if (seconds == 0.f)
            return; // Freeze the complete filter history during pause.
        if (!std::isfinite(aimHeading) || !std::isfinite(aimPitch))
        {
            Reset();
            return;
        }
        if (!ready || !std::isfinite(seconds) || seconds < 0.f || seconds > .4f)
        {
            Reset();
            heading = aimHeading;
            pitch = aimPitch;
            previousH = smoothH = aimHeading;
            previousP = smoothP = aimPitch;
            eye = head = Orientation::FromHPB(aimHeading, aimPitch, 0.);
            ready = true;
            return;
        }

        // The steps of the form k*dt below, and the .033333 s limit on the two lag stages, are the
        // reference's own filters: Unreal's FInterpTo in Slop-Ray, bodycam_reference/camera.cpp at
        // 51b9a3a4. They depend slightly on the frame rate there too. Replacing them with
        // 1-exp(-k*dt) would change the transferred response, so keep them as they are.
        const double dt = (std::max)(.0005, double(seconds));
        // A rightward look decreases X-Ray heading. Measure actual changes
        // after pitch limits and input scaling, including the +/-pi seam.
        const double step = 125. * rad * dt;
        const double u = Wrap(previousH - aimHeading) / step;
        const double v = Wrap(previousP - aimPitch) / step;
        previousH = aimHeading;
        previousP = aimPitch;
        turnRate = float(u);
        liftRate = float(v);

        const double rate = std::isfinite(aimRate) ? std::clamp(double(aimRate),1.,60.) : 25.;
        const double control = Unit(rate * dt);
        smoothH = Wrap(smoothH + control * Wrap(aimHeading - smoothH));
        smoothP = Wrap(smoothP + control * Wrap(aimPitch - smoothP));

        // The lean available at the beginning of the step supplies the bank
        // target. Keep the two stages in order through a sudden reversal.
        const double ads = Unit(aiming);
        // From the hip a strafe banks against the turn. Above 2.5 m/s, that
        // is in a sprint, the lean of the turn adds to its bank.
        const double turn = -8. * std::clamp(u / 3., -1., 1.) + 5. * std::clamp(double(gait.strafe), -1., 1.) +
            (gait.speed > 2.5f ? 15. * lean : 0.);
        const double braced = gait.peek ? 1. : ads;
        const double leanScale = 30. - 7.5 * Unit((double(gait.speed) - 1.2) / .8);
        bankDegrees = Approach(bankDegrees, braced * leanScale * lean + (1.-braced) * turn, dt * 8.);
        const double response = 3. + 7. * Unit((u + v - .5) / 1.5);
        const double loose = -.4 * std::clamp((u+v)*.5, -1., 1.);
        leanDemand = Approach(leanDemand, ads * std::clamp(-u, -1., 1.) + (1.-ads) * loose, dt * response);
        lean = Approach(lean, leanDemand, dt * 12.);

        const double drive = Unit(std::abs(u) + std::abs(v) - 1.);
        speed = float(Approach(speed, 4. + 12. * drive, dt * 5.));
        headRate = Approach(headRate, 2. + 14. * drive, dt * 5.);
        const auto target = Orientation::FromHPB(smoothH, smoothP, bankDegrees * rad);
        const double lagDt = (std::min)(dt, .033333);
        eye.Towards(target, lagDt * speed);
        head.Towards(target, lagDt * headRate);
        const double h = eye.Heading(smoothH);
        const double p = eye.Pitch();
        heading = float(h);
        pitch = float(p);
        // Only the independently tracked head supplies the presented roll.
        roll = float(.43 * head.Bank(smoothH));

        // Track the two excursions separately so a change of stance never rescales stored motion.
        const double looseResponse = -std::expm1(-6.4 * seconds);
        hipX = float(-.025 * hipSide.Track(Wrap(aimHeading - h) / (19. * rad), looseResponse));
        hipY = float(.01375 * hipLift.Track(Wrap(aimPitch - p) / (19. * rad), looseResponse));

        const double responseXY = -std::expm1(-11.2 * seconds);
        const double dx = Wrap(aimHeading - h) / (3. * rad);
        const double dy = Wrap(aimPitch - p) / (2. * rad);
        x = float(-.006 * side.Track(dx, responseXY));
        y = float(.0033 * lift.Track(dy, responseXY));

        // Irons share the measured eye box. Only their return to the sight line is tunable.
        const double rateIron = std::isfinite(centering) ? std::clamp(double(centering), .5, 4.) : 1.;
        ironX = float(-.006 * ironSide.Track(dx, responseXY, true, rateIron));
        ironY = float(.0033 * ironLift.Track(dy, responseXY, true, rateIron));

        // Keep the original tracking histories intact. Only the part of the
        // filtered demand outside the old +/-1 range can reach the stops.
        const auto excess = [](double t) { return t - std::clamp(t, -1., 1.); };
        extra.x = float(-.006 * excess(pupilSide.Track(dx, responseXY, false)));
        extra.y = float(.0033 * excess(pupilLift.Track(dy, responseXY, false)));

        // Follow angular eye travel over its existing response time. No
        // footfall, axial motion or camera recoil is a closing trigger.
        const double turnOffset = Unit(std::hypot(x/.006,y/.0033));
        extra.closing = float(extra.closing + responseXY*(turnOffset-extra.closing));
    }

private:
    static constexpr double pi = 3.14159265358979323846;
    static constexpr double rad = pi / 180.;
    static double Unit(double t) { return std::clamp(t, 0., 1.); }
    static double Wrap(double angle) { return std::remainder(angle, 2. * pi); }
    static double Approach(double value, double target, double alpha)
    {
        const double error = target - value;
        return std::abs(error) < 1.e-4 ? target : value + Unit(alpha) * error;
    }

    struct Offset
    {
        double prior{}, goal{}, position{};

        double Track(double error, double alpha, bool bounded = true, double returning = 1.)
        {
            const bool sameSide = error * prior > 0.;
            if (sameSide && std::abs(error) < std::abs(prior) && position * error >= 0.)
            {
                // Transport the offset with the closing angle. Cancel any
                // outstanding outward travel without snapping on reversal.
                const double retain = (std::max)(1. - alpha, error / prior);
                position *= returning == 1. ? retain : std::pow(retain, returning);
                goal = position;
            }
            else
            {
                const double change = sameSide ? goal - prior : 0.;
                goal = bounded ? std::clamp(error + change, -1., 1.) : error + change;
                position += alpha * (goal - position);
            }
            prior = error;
            return position;
        }
    };

    // Unit quaternion in X-Ray coordinates. Spherical interpolation keeps
    // coupled horizontal, vertical and banking motion on a single short arc.
    struct Orientation
    {
        double i{}, j{}, k{}, w{1.};

        static Orientation FromHPB(double h, double p, double b)
        {
            // Ry(-heading) Rx(-pitch) Rz(-bank), matching Fmatrix::setHPB.
            const double sh = std::sin(-.5 * h), ch = std::cos(.5 * h);
            const double sp = std::sin(-.5 * p), cp = std::cos(.5 * p);
            const double sb = std::sin(-.5 * b), cb = std::cos(.5 * b);
            return {ch * sp * cb + sh * cp * sb, sh * cp * cb - ch * sp * sb,
                    ch * cp * sb - sh * sp * cb, ch * cp * cb + sh * sp * sb};
        }

        void Towards(Orientation goal, double t)
        {
            double dot = i * goal.i + j * goal.j + k * goal.k + w * goal.w;
            if (dot < 0.)
            {
                dot = -dot;
                goal = {-goal.i, -goal.j, -goal.k, -goal.w};
            }
            if ((std::max)({std::abs(i - goal.i), std::abs(j - goal.j),
                            std::abs(k - goal.k), std::abs(w - goal.w)}) <= 1.e-4)
            {
                *this = goal;
                return;
            }

            double a = 1. - t, b = t;
            if (dot < .9999)
            {
                const double angle = std::acos(dot);
                const double scale = 1. / std::sin(angle);
                a = std::sin(angle * a) * scale;
                b = std::sin(angle * b) * scale;
            }
            const double di = a * i + b * goal.i, dj = a * j + b * goal.j;
            const double dk = a * k + b * goal.k, dw = a * w + b * goal.w;
            const double inv = 1. / std::sqrt(di * di + dj * dj + dk * dk + dw * dw);
            *this = {di * inv, dj * inv, dk * inv, dw * inv};
        }

        double Heading(double atPole) const
        {
            const double right = 2. * (i * k + w * j);
            const double forward = 1. - 2. * (i * i + j * j);
            return right * right + forward * forward < 1.e-20 ? atPole : std::atan2(-right, forward);
        }
        double Pitch() const { return std::asin(std::clamp(2. * (j * k - w * i), -1., 1.)); }
        double Bank(double atPole) const
        {
            const double elevation = 2. * (j * k - w * i);
            if (std::abs(elevation) > .999999)
                return Wrap((elevation > 0. ? -1. : 1.) * Heading(atPole) - 2. * std::atan2(k, w));
            return std::atan2(-2. * (i * j + w * k), 1. - 2. * (i * i + k * k));
        }
    };

    bool ready{};
    double previousH{}, previousP{}, smoothH{}, smoothP{};
    double leanDemand{}, lean{}, bankDegrees{}, headRate{2.};
    Orientation eye{}, head{};
    Offset side{}, lift{}, pupilSide{}, pupilLift{}, hipSide{}, hipLift{}, ironSide{}, ironLift{};
};
} // namespace pipads
