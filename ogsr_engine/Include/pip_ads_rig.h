#pragma once
#include "pip_dlssg_math.h"

// Radians, metres, seconds. Local +X right, +Y up, +Z forward.
// Control stays authoritative; only presentation gets a relative eye and a moving grip.
namespace pipads
{
inline float Unit(float x) { return (std::clamp)(x, 0.f, 1.f); }
inline float Ease(float x) { x = Unit(x); return x*x*(3.f-2.f*x); }
inline float Bound(float x, float limit) { return limit*std::tanh(x/limit); }

// The speed is local to the pose. Never integrate or smooth the player's look input here.
inline float StepMount(float phase, float& speed, bool raising, float seconds, float dt)
{
    if (!(dt > 0.f) || !std::isfinite(dt)) return phase;
    const float duration = (std::clamp)(seconds,.09f,1.5f);
    const float target = (raising ? 1.f : -1.f)/duration;
    const float tau = .075f*duration;
    const float k = -std::expm1(-dt/tau);
    // Exact distance travelled during acceleration, including changes of direction.
    const float next = phase + target*dt + (speed-target)*tau*k;
    speed += (target-speed)*k;
    if (next >= 1.f || next <= 0.f) speed = 0.f;
    return Unit(next);
}

inline float MountPose(float phase)
{
    const float x = Unit(phase);
    const float mid = x*(1.f-x);
    return Ease(x)+1.4f*mid*mid; // lift first, then seat the ocular
}

struct Axis
{
    float x{}, v{};
    void Advance(float goal, float rate, float damping, float dt)
    {
        float a, b;
        pipdlssg::AnalyticDampedSpringStep(x, v, goal, rate, damping, dt, a, b);
        x = a;
        v = b;
    }
};

struct Input
{
    float horizontal{}, vertical{}; // actual angular travel per second
    float kg{3.5f}, stamina{1.f};
    float right{}, forward{}, accelX{}, accelZ{};
    float impulse{}, mount{}, mountSpeed{};
    bool grounded{true}, reference{true};
};

struct Pose
{
    float x{}, y{}, z{}, yaw{}, pitch{}, roll{};
    float eyeX{}, eyeY{}, eyeYaw{}, eyePitch{};
    float shoulderX{}, shoulderY{}, shoulderZ{}, elbow{};
    float twist{}, cant{}, brace{};
};

struct Rig
{
    Axis lateral, lift, depth, lead, tilt, bank;
    Axis eyeX, eyeY, shoulderX, shoulderY, shoulderZ, elbow;
    Axis kick, rise, rock, step, strideX, brake;
    Axis turn, lean, support, seat, strideRoll;
    float foot{1.f};
    float lagX{}, lagY{}, phase{};
    static float Follow(float error, float speed, float response, float seconds)
    {
        // Integrate error against continuous input. No second delay on recovery.
        const float equilibrium = speed / response;
        return equilibrium + (error - equilibrium)*std::exp(-response*seconds);
    }

    Pose Update(const Input& in, float dt)
    {
        const float mass = (std::clamp)(in.kg,1.4f,8.f)/3.5f;
        const float load = std::sqrt(mass);
        const float tension = (.6f+.4f*Unit(in.stamina))/std::sqrt(load);
        const float u = in.horizontal, v = in.vertical;
        const float speed = std::sqrt(u*u+v*v);
        const float response = 15.f+15.f*Ease(speed/2.1f);
        const float h = std::tanh(u/1.30f), p = std::tanh(v/1.15f);
        const float scale = .31f+.69f*Ease(std::abs(u)/2.0943951f);
        const float drive = (std::min)(load,1.22f);
        const float walking = in.grounded ? std::sqrt(in.right*in.right+in.forward*in.forward) : 0.f;
        const float gait = Unit(walking/1.8f);
        const float driving = in.reference ? 1.f : .55f;
        const float approach = Ease((in.mount-.50f)/.33f)*(1.f-Ease((in.mount-.83f)/.17f));
        const float impulse = (std::clamp)(in.impulse,0.f,3.f)/load;
        if (dt > 0.f && impulse > 0.f)
        {
            kick.v = (std::max)(kick.v-1.10f*impulse,-2.4f);
            rise.v = (std::max)(rise.v-1.85f*impulse,-4.f);
            rock.v = (std::min)(rock.v+.75f*impulse,2.f);
        }
        // Keep the coupled stages (eye -> shoulders, rotation -> depth) on small steps.
        float left = (std::clamp)(dt,0.f,.1f);
        while (left > 0.f)
        {
            const float s = (std::min)(left,1.f/240.f);
            left -= s;
            lagX = Follow(lagX,u,response,s);
            lagY = Follow(lagY,v,response,s);
            eyeX.Advance(-.006f*std::tanh(lagX/.05236f),35.f,1.f,s);
            eyeY.Advance( .0033f*std::tanh(lagY/.03491f),35.f,1.f,s);
            // Classic-inspired wrist or independent Reference-inspired look channels.
            // Horizontal input excites side travel, heading and bank; vertical drives lift and pitch.
            const float side = in.reference ? .012f*scale : .004f;
            lateral.Advance(-side*h*drive,19.f*tension,in.reference ? .60f : 1.f,s);
            lift.Advance((in.reference ? .009f : .003f)*p*drive,18.f*tension,1.f,s);
            lead.Advance(.037f*h*drive,32.f*tension,1.f,s);
            tilt.Advance(.029f*p*drive,28.f*tension,in.reference ? .60f : 1.f,s);
            bank.Advance(-.112f*h*drive,14.f*tension,in.reference ? .52f : 1.f,s);
            depth.Advance(.010f*h*h+.007f*p*p+.055f*std::abs(bank.x),15.f*tension,.75f,s);
            // Sustained turns load the shoulder girdle. A short reversal changes
            // the wrist first, while the two shoulders retain their angular velocity.
            turn.Advance(driving*(.046f*h+.006f*in.right),12.f*tension,.76f,s);
            lean.Advance(.22f*bank.x+.003f*in.right,14.f*tension,.70f,s);
            support.Advance(.016f*h-.009f*p+.12f*kick.x,17.f*tension,.72f,s);
            seat.Advance(-.0048f*approach*Unit(in.mountSpeed*.30f),32.f*tension,.63f,s);
            shoulderX.Advance(.31f*(eyeX.x-.22f*Bound(lagX,.04f)),22.f*tension,.72f,s);
            shoulderY.Advance(.31f*(eyeY.x+.22f*Bound(lagY,.03f)),22.f*tension,.72f,s);
            shoulderZ.Advance(.31f*depth.x,21.f*tension,.74f,s);
            elbow.Advance(.020f*p-.012f*h,16.f*tension,.7f,s);
            strideX.Advance(-Bound(.00012f*in.accelX,.003f)-.001f*in.right,21.f,.8f,s);
            brake.Advance(-Bound(.00012f*in.accelZ,.004f),18.f,.74f,s);
            // Step contacts estimated from distance on the ground, independent of turn rate.
            phase += walking*s;
            if (phase >= .76f)
            {
                phase -= .76f;
                step.v -= .057f*gait;
                strideRoll.v += .145f*foot*gait;
                foot = -foot;
            }
            step.Advance(0.f,20.f,.67f,s);
            strideRoll.Advance(0.f,15.f,.72f,s);
            kick.Advance(0.f,26.f*tension,.67f,s);
            rise.Advance(0.f,24.f*tension,.61f,s);
            rock.Advance(0.f,19.f*tension,.70f,s);
        }
        Pose result;
        result.eyeX = eyeX.x+.023f*lean.x;
        result.eyeY = eyeY.x+.25f*step.x;
        result.eyeYaw = -Bound(.20f*lagX,.011f);
        result.eyePitch = -Bound(.18f*lagY,.009f);
        result.x = Bound(lateral.x+strideX.x-.052f*turn.x,.022f);
        result.y = Bound(lift.x+step.x+.17f*kick.x+.22f*seat.x,.017f);
        result.z = Bound(depth.x+brake.x+kick.x+seat.x,.040f);
        result.yaw = lead.x;
        result.pitch = tilt.x+Bound(rise.x,.068f)+1.2f*seat.x;
        result.roll = bank.x+Bound(rock.x,.052f)+strideRoll.x;
        result.shoulderX = shoulderX.x;
        result.shoulderY = shoulderY.x;
        result.shoulderZ = shoulderZ.x+.22f*kick.x;
        result.elbow = elbow.x;
        result.twist = turn.x;
        result.cant = lean.x+.45f*strideRoll.x;
        result.brace = support.x;
        return result;
    }
};

// Projection offsets in the main view and the full-resolution PiP capture.
struct Projection { float x{}, y{}; };
inline Projection Project(float x, float y, float z, float sx, float sy)
{
    if (z < .001f) return {};
    return {.5f*x*sx/z,-.5f*y*sy/z};
}

// Triangle in the plane selected by the authored elbow; move the shoulder only for reach.
struct Reach { float distance{}, along{}, height{}; };
inline Reach SolveReach(float upper, float lower, float requested)
{
    if (upper <= .001f || lower <= .001f || requested <= .001f) return {};
    const float d = (std::clamp)(requested,std::abs(upper-lower)+.0001f,upper+lower-.0001f);
    const float a = .5f*(d+(upper*upper-lower*lower)/d);
    return {d,a,std::sqrt((std::max)(0.f,upper*upper-a*a))};
}
} // namespace pipads
