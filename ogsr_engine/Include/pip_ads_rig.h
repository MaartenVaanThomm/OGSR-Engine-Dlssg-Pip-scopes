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
// Blur radii are in pixels at 1080p. Recovery rates are inverse seconds.
// Only deliberate cross-axis input drives focus. Do not feed camera sway,
// axial travel, projection jitter or the recoil effector back into this filter.
struct FocusSettings
{
    float strength{3.f}, speed{10.f}, sensitivity{1.f}, deadzone{3.f};
    float shotStrength{5.f}, shotSpeed{12.f};
};

struct FocusState
{
    float rate{}, movement{}, shot{};
    bool pending{};

    void OnShot() { pending = true; }

    void Step(const FocusSettings& cfg, float dt, float yawRate, float pitchRate,
              bool strafe, float side, float lift, float lean)
    {
        if (!(dt > 0.f) || !std::isfinite(dt)) return;
        if (dt > .1f) { *this = {}; return; }
        const float angular = std::sqrt(yawRate*yawRate+pitchRate*pitchRate);
        const float lateral = strafe ? side : 0.f;
        const float transverse = std::sqrt(lateral*lateral+lift*lift);
        // Equivalent angular speed for body motion, with a 2 m reference.
        const float degrees = (angular+.5f*transverse+.3f*std::abs(lean))*57.2957795f;
        const float drive = std::isfinite(degrees) ? (std::min)(degrees,720.f) : 0.f;
        rate += (drive-rate)*(-std::expm1(-dt/.026f));
        const float excess = (std::max)(0.f,rate-cfg.deadzone);
        const float goal = Ease(-std::expm1(-excess*cfg.sensitivity/32.f));
        const float response = goal > movement ? 55.f : cfg.speed;
        movement += (goal-movement)*(-std::expm1(-response*dt));
        shot = pending ? 1.f : shot*std::exp(-cfg.shotSpeed*dt);
        pending = false;
        if (movement < .0001f && goal == 0.f) movement = 0.f;
        if (shot < .0001f) shot = 0.f;
    }

    float Radius(const FocusSettings& cfg) const
    {
        // Overlapping triggers must never stack two filters or accumulate on bursts.
        return (std::max)(cfg.strength*movement,cfg.shotStrength*(pending ? 1.f : shot));
    }
};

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
    float inertia{1.f};
    bool guided{}; // shared two-hand drive for scoped reference mode
    bool mouseDriven{true}; // otherwise the angles may come from recoil or a camera effector
    float kg{3.5f}, stamina{1.f};
    float right{}, forward{}, accelX{}, accelZ{};
    float impulse{}, mount{};
    bool grounded{true}, reference{true};
    bool body{true}, crouch{}, ladder{};
    float heightRate{}, leanRate{}, speedY{}, contactSpeed{};
    int footfall{}; // signed leg event from the actor animation, zero if absent
};

struct Pose
{
    float x{}, y{}, z{}, yaw{}, pitch{}, roll{};
    float eyeX{}, eyeY{}, eyeYaw{}, eyePitch{};
    float strideSide{}, strideLift{}; // shared by the hands and the PiP projection, metres
    float shoulderX{}, shoulderY{}, shoulderZ{}, elbow{};
    float twist{}, cant{}, brace{};
    float carryX{}, carryY{}; // legacy unbraced mode only, already included in x and y
    float stockYaw{}, stockPitch{}, stockRoll{}; // angular part of the same momentum
};

// Measured before the procedural turn. The defaults are used for an integral
// HUD or while the first sample of a new weapon is being prepared.
struct StockGeometry
{
    pipdlssg::StockPoint shoulder{.135f,-.125f,-.080f};
    pipdlssg::StockPoint wrist{.022f,-.142f,.111f};
    pipdlssg::StockPoint front{-.044f,-.096f,.371f};
};

inline float WristLeverage(pipdlssg::StockPoint wrist, pipdlssg::StockPoint front)
{
    return .26f/(std::clamp)(front.z-wrist.z,.19f,.36f);
}

inline pipdlssg::SupportedStock RifleMotion(const Pose& p, const StockGeometry& g, float amount, float roll)
{
    const auto travel = pipdlssg::StockPoint{p.x,p.y,p.z}*amount;
    const auto base = pipdlssg::StockArc(g.wrist,g.wrist+pipdlssg::StockPoint{0,0,1},
        travel,p.yaw*amount,p.pitch*amount,p.roll*amount*roll);
    const float lever = amount*WristLeverage(g.wrist,g.front);
    return pipdlssg::SeatStock(base,g.shoulder,g.front,p.stockYaw*lever,p.stockPitch*lever,p.stockRoll*amount*roll);
}

inline pipdlssg::StockPoint EyeFromStock(const Pose& p, const StockGeometry& g, float amount, float roll)
{
    // Do not feed step, recoil or the previous eye offset back into the camera.
    const float lever = amount*WristLeverage(g.wrist,g.front);
    const auto turn = pipdlssg::StockArc(g.shoulder,g.front,{},p.stockYaw*lever,p.stockPitch*lever,p.stockRoll*amount*roll);
    return pipdlssg::FollowStock(turn,g.wrist);
}

// Motion of the support relative to the eye. Keep the angular mouse response
// independent of locomotion, and never write offsets back into the actor.
struct Body
{
    Axis heave, rock, sweep, lean, settle, compression;
    float peakDown{}, phase{}, side{1.f}, distanceSinceBeat{1.f}, contactAge{10.f};
    bool airborne{};
    float walkingTime{}, supportLeg{};
    int beats{}, landings{};

    void Begin(const Input& in, float dt, float load)
    {
        if (!(dt > 0.f)) return;
        if (in.ladder)
        {
            airborne = false;
            peakDown = 0.f;
        }
        else if (!in.grounded)
        {
            peakDown = (std::max)(peakDown,-in.speedY);
            airborne = true;
        }
        else if (airborne)
        {
            const float impact = (std::max)(peakDown,in.contactSpeed);
            if (peakDown > 1.8f)
            {
                const float k = Unit((impact-1.5f)/6.5f)/load;
                compression.v -= .29f*k;
                ++landings;
            }
            airborne = false;
            peakDown = 0.f;
        }
    }

    // Consume an animation contact once. Recover a cadence from distance only
    // when the current leg animation does not supply usable step markers.
    float Contact(const Input& in, float walking, float dt, bool first)
    {
        contactAge += dt;
        if (walking < .07f || in.ladder)
        {
            phase = 0.f;
            walkingTime = supportLeg = 0.f;
            distanceSinceBeat = 1.f;
            contactAge = 10.f;
            return 0.f;
        }
        walkingTime = (std::min)(1.f,walkingTime+dt);
        const float stride = in.crouch ? .52f : .76f;
        const float travel = walking*dt/stride;
        distanceSinceBeat += travel;
        phase += travel;
        const bool marker = first && in.footfall != 0;
        if (!marker && (phase < 1.f || contactAge < .12f)) return 0.f;
        if (marker)
        {
            contactAge = 0.f;
            phase = -.35f; // allow the next animation marker to arrive first
            side = in.footfall > 0 ? 1.f : -1.f;
        }
        else
            phase -= 1.f;
        const float leg = side;
        side = -side;
        if (distanceSinceBeat < .40f) return 0.f;
        distanceSinceBeat = 0.f;
        supportLeg = leg;
        ++beats;
        return leg;
    }

    // Move the load from one planted foot to the next by distance travelled.
    // A marker can correct the target, never the positions of either hand.
    struct Transfer { float side{}, dip{}; };
    Transfer Stride(float strength) const
    {
        if (supportLeg == 0.f) return {};
        const float u = Unit(distanceSinceBeat);
        const float c = std::cos(3.14159265f*u);
        return {supportLeg*strength*c,strength*(.32f+.68f*(2.f*c*c-1.f))};
    }

    void Step(const Input& in, float load, float tension, float s, float cross, float forwardDip)
    {
        const float vertical = in.ladder ? 0.f : in.heightRate+.24f*in.speedY;
        const float tilt = in.ladder ? 0.f : in.leanRate;
        heave.Advance(-.0055f*std::tanh(vertical*.70f)*load,20.f*tension,.74f,s);
        lean.Advance(-.0045f*std::tanh(tilt*.46f)*load,18.f*tension,.67f,s);
        rock.Advance(3.2f*lean.x,15.f*tension,.69f,s);
        compression.Advance(0.f,22.f*tension,.67f,s);
        sweep.Advance(.0046f*cross,19.f*tension,.82f,s);
        settle.Advance(-.00275f*forwardDip,20.f*tension,.80f,s);
    }
};

// Transverse motion of the hands relative to the presented view.
// A turn at constant speed has no tangential acceleration. On braking the
// support slows first, leaving the grip moving in the original direction.
// Do not detect a stop by counting empty mouse packets or play a canned kick.
struct ArmMomentum
{
    Axis side{}, lift{};
    float rateX{}, rateY{}, priorX{}, priorY{};

    void Advance(float horizontal, float vertical, float drive, float tension, float s)
    {
        // Condition only the estimate used by the arms. Low report rates can
        // deliver a moving mouse as alternating empty and non-empty frames.
        const float k = -std::expm1(-36.f*s);
        rateX += (horizontal-rateX)*k;
        rateY += (vertical-rateY)*k;
        const float speed2 = rateX*rateX+rateY*rateY;
        const float gain = (.25f+.75f*speed2/(speed2+.0036f))/std::sqrt(1.f+speed2/.81f);
        const float nextX = gain*rateX, nextY = gain*rateY;
        // Integrate -lever * angular acceleration over the substep. Positive
        // pitch moves the view down. Two half impulses centre the forcing.
        const float dvX = -.5f*.32f*drive*(nextX-priorX);
        const float dvY =  .5f*.27f*drive*(nextY-priorY);
        priorX = nextX;
        priorY = nextY;
        side.v += dvX;
        lift.v += dvY;
        side.Advance(0.f,17.f*tension,.68f,s);
        lift.Advance(0.f,19.f*tension,.72f,s);
        side.v += dvX;
        lift.v += dvY;
    }

    void Apply(Pose& p, float amount) const
    {
        // Limit the vector as a whole. A diagonal flick has the same envelope
        // as a horizontal one. Keep this term outside the older pose limiter.
        const float d = std::sqrt(side.x*side.x+lift.x*lift.x);
        const float k = amount*(d > .0000001f ? Bound(d,.0055f)/d : 1.f);
        p.carryX = k*side.x;
        p.carryY = k*lift.x;
        p.x += p.carryX;
        p.y += p.carryY;
        // The hands move furthest. The proximal chain follows part way and
        // the existing IK takes up the remaining travel at the elbow.
        p.shoulderX += .32f*p.carryX;
        p.shoulderY += .28f*p.carryY;
        p.twist += 1.15f*p.carryX;
        p.cant -= .85f*p.carryX;
        p.elbow += .58f*p.carryY;
        p.brace += .35f*p.carryX;
    }
};

// Only angular momentum is driven by the mouse. Neither grip has a free
// transverse spring. Both lie on the arc of the same rigid object.
struct GuideAxis
{
    float load{};
    Axis front{};

    void Step(float demand, float mass, float frequency, float dt)
    {
        // Retain the component still carried by the arms while braking.
        // An opposed correction takes up the slack without resetting a spring.
        const float catchUp = Unit(-demand*front.x/(front.x*front.x+.0016f));
        // A final, shorter substep is common at 90 and 144 Hz. Centre
        // both drive and load in time before advancing the analytic springs.
        const float k = -std::expm1(-.5f*(14.f+10.f*catchUp)*dt);
        const float mid = load+(demand-load)*k;
        load = mid+(demand-mid)*k;
        // A slowing turn unloads into the same angular spring. Reject stored
        // motion on a deliberate reversal, without treating a silent packet
        // as a new stop or keeping a target after input has ended.
        const float braking = Unit((mid-demand)*mid/(mid*mid+.0006f));
        const float coast = mid*braking*(1.f-catchUp)*Unit(1.f+mid*demand/.0007f);
        front.Advance((demand+3.10f*coast)*mass,(19.8f+3.f*catchUp)*frequency,.80f,dt);
    }
};

struct ShoulderDrive
{
    GuideAxis horizontal{}, vertical{};
    Axis roll{};
    float rateX{}, rateY{};

    void Step(float u, float v, float mass, float frequency, float dt)
    {
        // scope-axis #258: estimate turn rate over 18 ms, then spring the
        // relative angle only. Keep the low-speed response proportional.
        const float k = -std::expm1(-.5f*dt/.018f);
        const float x = rateX+(u-rateX)*k, y = rateY+(v-rateY)*k;
        rateX = x+(u-x)*k;
        rateY = y+(v-y)*k;
        const float speed = std::sqrt(x*x+y*y);
        const float gain = speed > .00001f ? Bound(speed,1.8f)/speed : 1.f;
        const float previous = horizontal.front.x;
        horizontal.Step(x*gain,mass,frequency,dt);
        vertical.Step(y*gain,mass,frequency,dt);
        roll.Advance(.5f*(previous+horizontal.front.x),12.96f*frequency,.78f,dt);
    }

    void Apply(Pose& p, float amount) const
    {
        // No second compression of ordinary wrist angles. Protect only the
        // elbow targets at extreme drive. Positive pitch points down.
        const float h = horizontal.front.x, v = vertical.front.x;
        p.stockYaw = .070f*amount*h;
        p.stockPitch = .066f*amount*v;
        p.stockRoll = -.006f*amount*roll.x;
        p.elbow -= .006f*amount*std::tanh(v);
        p.brace += amount*(.004f*std::tanh(h)-.003f*std::tanh(v));
    }
};

struct Rig
{
    Axis lateral, lift, depth, lead, tilt, bank;
    Axis eyeX, eyeY, shoulderX, shoulderY, shoulderZ, elbow;
    Axis kick, rise, rock, step, strideX, brake;
    Axis turn, lean, support, strideRoll, headLean;
    Body body{};
    ArmMomentum momentum{};
    ShoulderDrive guide{};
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
        const bool guided = in.guided && in.reference && in.inertia > 0.f;
        const float h = guided ? 0.f : std::tanh(u/1.30f);
        const float p = guided ? 0.f : std::tanh(v/1.15f);
        const float scale = .31f+.69f*Ease(std::abs(u)/2.0943951f);
        const float drive = (std::min)(load,1.22f);
        const float walking = in.grounded ? std::sqrt(in.right*in.right+in.forward*in.forward) : 0.f;
        const float gait = Unit(walking/1.8f);
        const float driving = in.reference ? 1.f : .55f;
        const float impulse = (std::clamp)(in.impulse,0.f,3.f)/load;
        if (dt > 0.f && impulse > 0.f)
        {
            kick.v = (std::max)(kick.v-1.10f*impulse,-2.4f);
            rise.v = (std::max)(rise.v-1.85f*impulse,-4.f);
            rock.v = (std::min)(rock.v+.75f*impulse,2.f);
        }
        // Keep the coupled stages (eye -> shoulders, rotation -> depth) on small steps.
        float left = (std::clamp)(dt,0.f,.1f);
        const bool carry = in.reference && in.inertia > 0.f && in.mount > .42f;
        if (left > 0.f)
        {
            if (!carry || guided) momentum = {};
            if (!carry || !guided) guide = {};
        }
        if (in.body) body.Begin(in,left,load);
        else if (left > 0.f) body = {};
        bool first = true;
        while (left > 0.f)
        {
            const float s = (std::min)(left,1.f/240.f);
            left -= s;
            if (carry)
            {
                const float mx = in.mouseDriven ? u : 0.f, my = in.mouseDriven ? v : 0.f;
                const float brace = in.body && in.crouch && in.grounded && !in.ladder ? 1.14f : 1.f;
                if (guided) guide.Step(mx,my,drive/brace,tension*brace,s);
                else momentum.Advance(mx,my,drive,tension,s);
            }
            // The supported eye follows the current stock transform at presentation.
            // Never layer a second, opposing translation or delayed look on top.
            lagX = Follow(lagX,guided ? 0.f : u,response,s);
            lagY = Follow(lagY,guided ? 0.f : v,response,s);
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
            // The presented eye only shares the strafe component. A wrist
            // switch or inertia change cannot steer the camera through bank.
            headLean.Advance(.003f*in.right,14.f*tension,.70f,s);
            lean.Advance(.22f*bank.x,14.f*tension,.70f,s);
            support.Advance(.016f*h-.009f*p+.12f*kick.x,17.f*tension,.72f,s);
            shoulderX.Advance(guided ? 0.f : .31f*(eyeX.x-.22f*Bound(lagX,.04f)),22.f*tension,.72f,s);
            shoulderY.Advance(guided ? 0.f : .31f*(eyeY.x+.22f*Bound(lagY,.03f)),22.f*tension,.72f,s);
            shoulderZ.Advance(.31f*depth.x,21.f*tension,.74f,s);
            elbow.Advance(.020f*p-.012f*h,16.f*tension,.7f,s);
            // The first push off the ground settles. A permanent strafe offset
            // would suppress the next contact on the opposite side.
            const float push = 1.f-.90f*Ease((body.walkingTime-.14f)/.26f);
            strideX.Advance(-Bound(.00012f*in.accelX,.003f)-.001f*push*in.right,21.f,.8f,s);
            brake.Advance(-Bound(.00012f*in.accelZ,.004f),18.f,.74f,s);
            float stepGoal = 0.f, rollGoal = 0.f;
            if (in.body)
            {
                const float leg = body.Contact(in,walking,s,first);
                const float strength = gait*(in.crouch ? .64f : 1.f);
                const auto transfer = body.Stride(strength);
                const float forward = walking >= .07f ? in.forward/walking : 0.f;
                const float strafe = walking >= .07f ? in.right/walking : 0.f;
                const float cross = transfer.side*(1.f-.18f*push*std::abs(strafe));
                stepGoal = -.00285f*transfer.dip;
                rollGoal = .0056f*transfer.side;
                // Keep a small heel strike on top of the continuous weight transfer.
                if (leg != 0.f)
                {
                    step.v -= .021f*strength;
                    strideRoll.v += .030f*strength*leg;
                    body.sweep.v += .032f*strength*leg;
                    body.settle.v -= .025f*strength*forward;
                }
                body.Step(in,load,tension,s,cross,forward*transfer.dip);
            }
            else
            {
                phase += walking*s;
                if (phase >= .76f)
                {
                    phase -= .76f;
                    step.v -= .057f*gait;
                    strideRoll.v += .145f*foot*gait;
                    foot = -foot;
                }
            }
            first = false;
            step.Advance(stepGoal,in.body ? 24.f : 20.f,in.body ? .82f : .67f,s);
            strideRoll.Advance(rollGoal,in.body ? 18.f : 15.f,in.body ? .82f : .72f,s);
            kick.Advance(0.f,26.f*tension,.67f,s);
            rise.Advance(0.f,24.f*tension,.61f,s);
            rock.Advance(0.f,19.f*tension,.70f,s);
        }
        Pose result;
        const float bob = body.heave.x+body.compression.x;
        const float sway = body.lean.x+body.sweep.x;
        result.strideSide = in.body ? body.sweep.x : 0.f;
        result.strideLift = in.body ? step.x : 0.f;
        result.eyeX = (guided ? 0.f : eyeX.x)+.023f*headLean.x+.19f*sway;
        result.eyeY = (guided ? 0.f : eyeY.x)+.25f*step.x+.21f*bob;
        result.eyeYaw = guided ? 0.f : -Bound(.20f*lagX,.011f);
        result.eyePitch = guided ? 0.f : -Bound(.18f*lagY,.009f);
        result.x = Bound(lateral.x+strideX.x-.052f*turn.x+sway,.022f);
        result.y = Bound(lift.x+step.x+.17f*kick.x+bob,.017f);
        result.z = Bound(depth.x+brake.x+kick.x+body.settle.x+.31f*bob,.040f);
        result.yaw = lead.x-.70f*sway;
        result.pitch = tilt.x+Bound(rise.x,.068f)-1.65f*bob;
        result.roll = bank.x+Bound(rock.x,.052f)+strideRoll.x+body.rock.x;
        result.shoulderX = shoulderX.x+.60f*sway;
        result.shoulderY = shoulderY.x+.56f*bob;
        result.shoulderZ = shoulderZ.x+.22f*kick.x+.43f*body.settle.x;
        result.elbow = elbow.x;
        result.twist = turn.x;
        result.cant = lean.x+headLean.x+.45f*strideRoll.x+.52f*body.rock.x;
        result.brace = support.x-.8f*bob;
        if (carry)
        {
            const float amount = (std::min)(in.inertia,1.5f)*Ease((in.mount-.42f)/.51f);
            if (guided) guide.Apply(result,amount);
            else momentum.Apply(result,amount);
        }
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

// Replace only the component induced by turning around the seated shoulder.
// A positive horizontal swing closes the soft stop on the right, with the
// near, sharp lip on the left. Work in the HUD basis before projecting into
// the actual lens UV axes, including mirrored meshes.
struct TurnOptics
{
    pipdlssg::StockPoint correction{};
    Projection image{};
};

inline TurnOptics RegisterTurn(const pipdlssg::StockFrame& swing, pipdlssg::StockPoint viewOrigin,
                               pipdlssg::StockPoint follow, float sx, float sy)
{
    const float x = swing.k.x, y = swing.k.y;
    const float angle = std::hypot(x,y);
    if (!(angle > .000001f)) return {};
    // Express the incremental swing around the displayed eye, excluding the
    // part the eye already followed. Preserve axial relief and all base motion.
    const auto turn = swing.Move(viewOrigin*(-1.f))+viewOrigin-swing.Rotate(follow);
    constexpr float pupilLever = .122f;
    const auto bias = swing.i*(pupilLever*x-turn.Dot(swing.i)) + swing.j*(pupilLever*y-turn.Dot(swing.j));
    // Keep fine corrections on the control ray. A large swing can displace
    // the ink and the same captured texel together, never the control input.
    const float shift = .048f*Ease((angle-.064f)/.050f);
    return {bias,{sx*x*shift,-sy*y*shift}};
}

// Differential projection of the walking component only. The magnified scene
// moves across the ocular as its axis crosses the control ray. The reticle uses
// the same displacement. Never feed this back into either camera or the shot.
inline Projection WalkImage(const Pose& p, float amount, float eyeGain, float sx, float sy,
                            float power, float gain)
{
    if (!(power > 1.f && gain > 0.f && amount > 0.f && sx > 0.f && sy > 0.f)) return {};
    // Effective support length in metres. Remove the part already followed by
    // the eye and include the counter-rotation used in Pose::yaw.
    constexpr float lever = .34f;
    const float x = p.strideSide*((1.f-.19f*eyeGain)/lever-.70f);
    const float y = p.strideLift*(1.f-.25f*eyeGain)/lever;
    const float scale = .5f*(power-1.f)*gain*amount;
    const float dx = -x*sx*scale, dy = y*sy*scale;
    // Soft radial limit in fractions of viewport height, including diagonals.
    const float radius = std::hypot(dx*(sy/sx),dy);
    const float limit = .030f;
    const float k = 1.f/std::sqrt(1.f+(radius/limit)*(radius/limit));
    return {dx*k,dy*k};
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
