#pragma once
#include <algorithm>
#include <cmath>

// Long guns of Stalker Weapon Reanimation with a separate aimed grip move the gun with the hands, 8 to 12 cm
// between the hip and the sight line. Their clip for leaving the aim has its own length and its own arc, while
// the rig lowers every gun along one curve. GripReturn puts the gun on that curve and keeps the hands of the clip.
namespace pipads
{
// Rigid pose in the space of the hands model: unit quaternion and position.
struct GripPose
{
    float x{}, y{}, z{}, w{1.f};
    float px{}, py{}, pz{};
};

inline void GripTurn(const GripPose& q, float x, float y, float z, float& ox, float& oy, float& oz)
{
    const float tx = 2.f*(q.y*z-q.z*y), ty = 2.f*(q.z*x-q.x*z), tz = 2.f*(q.x*y-q.y*x);
    ox = x+q.w*tx+q.y*tz-q.z*ty;
    oy = y+q.w*ty+q.z*tx-q.x*tz;
    oz = z+q.w*tz+q.x*ty-q.y*tx;
}

// a after b: a point goes through b first.
inline GripPose GripMul(const GripPose& a, const GripPose& b)
{
    GripPose r;
    r.x = a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y;
    r.y = a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x;
    r.z = a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w;
    r.w = a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z;
    GripTurn(a,b.px,b.py,b.pz,r.px,r.py,r.pz);
    r.px += a.px; r.py += a.py; r.pz += a.pz;
    return r;
}

inline GripPose GripInverse(const GripPose& a)
{
    GripPose r{-a.x,-a.y,-a.z,a.w};
    GripTurn(r,-a.px,-a.py,-a.pz,r.px,r.py,r.pz);
    return r;
}

// Straight line for the position. The turns here are below 20 degrees, where a normalised blend is enough.
inline GripPose GripMix(const GripPose& a, const GripPose& b, float t)
{
    const float u = 1.f-t, s = a.x*b.x+a.y*b.y+a.z*b.z+a.w*b.w < 0.f ? -t : t;
    GripPose r{u*a.x+s*b.x, u*a.y+s*b.y, u*a.z+s*b.z, u*a.w+s*b.w, u*a.px+t*b.px, u*a.py+t*b.py, u*a.pz+t*b.pz};
    const float n = std::sqrt(r.x*r.x+r.y*r.y+r.z*r.z+r.w*r.w);
    if (!(n > 1e-6f)) return b;
    r.x /= n; r.y /= n; r.z /= n; r.w /= n;
    return r;
}

inline float GripDistance(const GripPose& a, const GripPose& b)
{
    return std::sqrt((a.px-b.px)*(a.px-b.px)+(a.py-b.py)*(a.py-b.py)+(a.pz-b.pz)*(a.pz-b.pz));
}

// X-Ray matrices keep the axes in rows i, j, k and the position in c.
template <class Mat>
GripPose GripFrom(const Mat& m)
{
    GripPose r;
    r.px = m.c.x; r.py = m.c.y; r.pz = m.c.z;
    const float trace = m.i.x+m.j.y+m.k.z;
    if (trace > 0.f)
    {
        const float s = 2.f*std::sqrt(trace+1.f);
        r.w = .25f*s; r.x = (m.j.z-m.k.y)/s; r.y = (m.k.x-m.i.z)/s; r.z = (m.i.y-m.j.x)/s;
    }
    else if (m.i.x > m.j.y && m.i.x > m.k.z)
    {
        const float s = 2.f*std::sqrt((std::max)(1e-12f,1.f+m.i.x-m.j.y-m.k.z));
        r.w = (m.j.z-m.k.y)/s; r.x = .25f*s; r.y = (m.j.x+m.i.y)/s; r.z = (m.k.x+m.i.z)/s;
    }
    else if (m.j.y > m.k.z)
    {
        const float s = 2.f*std::sqrt((std::max)(1e-12f,1.f+m.j.y-m.i.x-m.k.z));
        r.w = (m.k.x-m.i.z)/s; r.x = (m.j.x+m.i.y)/s; r.y = .25f*s; r.z = (m.k.y+m.j.z)/s;
    }
    else
    {
        const float s = 2.f*std::sqrt((std::max)(1e-12f,1.f+m.k.z-m.i.x-m.j.y));
        r.w = (m.i.y-m.j.x)/s; r.x = (m.k.x+m.i.z)/s; r.y = (m.k.y+m.j.z)/s; r.z = .25f*s;
    }
    return r;
}

template <class Mat>
void GripTo(const GripPose& q, Mat& m)
{
    GripTurn(q,1.f,0.f,0.f,m.i.x,m.i.y,m.i.z);
    GripTurn(q,0.f,1.f,0.f,m.j.x,m.j.y,m.j.z);
    GripTurn(q,0.f,0.f,1.f,m.k.x,m.k.y,m.k.z);
    m.c.x = q.px; m.c.y = q.py; m.c.z = q.pz;
}

class GripReturn
{
public:
    enum class Clip { Other, Rest, Shot }; // anything else, idle or the aim-out clip, firing from either grip
    struct Input
    {
        unsigned item{};
        bool aiming{};         // the rig is active and the gun is zoomed
        float lowered{1.f};    // share of the rig's way down, 0..1
        Clip clip{Clip::Other};
        GripPose live{};       // gun in the animated hands this frame
        float hip{};           // share of the clips with the hip grip in that pose, 0..1
        GripPose aimed{}, rest{}; // both ends of the aim-out clip
        float dt{};
    };

private:
    enum class Mode { Off, Shot, Lower, Release };
    Mode mode{Mode::Off};
    unsigned item{};
    bool aimed{};
    GripPose shown{}, from{}, fix{};
    float start{}, age{}, before{1.f};

    static float Smooth(float t)
    {
        t = (std::clamp)(t,0.f,1.f);
        return t*t*(3.f-2.f*t);
    }
    void Enter(Mode next)
    {
        mode = next;
        age = 0.f;
        from = next == Mode::Release ? fix : shown;
        start = before; // both describe the frame on screen
    }

public:
    static constexpr float settle = .12f, release = .2f, longest = .8f;
    bool Active() const { return mode != Mode::Off; }
    void Reset() { *this = GripReturn{}; }

    // Correction to apply between the transform of the hands and their bones.
    GripPose Step(const Input& in)
    {
        if (in.item != item)
        {
            Reset();
            item = in.item;
        }
        const float dt = in.dt > 0.f && in.dt < .4f ? in.dt : 0.f;
        age += dt;

        if (in.aiming)
        {
            // Raising again, or still aiming. Let a live correction go.
            if (mode == Mode::Shot || mode == Mode::Lower) Enter(Mode::Release);
            aimed = true;
        }
        else
        {
            if (aimed && mode != Mode::Shot && mode != Mode::Lower && in.clip != Clip::Other &&
                GripDistance(in.aimed,in.rest) > .02f)
                Enter(in.clip == Clip::Shot ? Mode::Shot : Mode::Lower);
            else if (mode == Mode::Shot && in.clip == Clip::Rest)
                Enter(Mode::Lower);
            else if ((mode == Mode::Shot && in.clip == Clip::Other) || (mode == Mode::Lower && in.clip != Clip::Rest))
                Enter(Mode::Release);
            aimed = false;
        }

        switch (mode)
        {
        case Mode::Off: fix = {}; break;
        case Mode::Shot:
            // Keep the kick of every shot. Replace only the grip under it, also while the clips change
            // from aimed shots to hip shots, which takes a tenth of a second and would throw the gun down.
            fix = GripMul(GripMix(in.aimed,in.rest,(std::clamp)(in.lowered,0.f,1.f)),
                          GripInverse(GripMix(in.aimed,in.rest,(std::clamp)(in.hip,0.f,1.f))));
            if (in.lowered >= 1.f && in.hip >= 1.f) Enter(Mode::Release);
            break;
        case Mode::Lower:
        {
            const float way = start < .98f ? (in.lowered-start)/(1.f-start) : Smooth(age/settle);
            const float t = (std::clamp)(way,0.f,1.f);
            fix = GripMul(GripMix(from,in.rest,t),GripInverse(in.live));
            // The clip arrives later than the gun. Hold until it does.
            if (t >= 1.f && (GripDistance(in.live,in.rest) < .002f || age > longest)) Enter(Mode::Release);
            break;
        }
        case Mode::Release:
            fix = GripMix(from,{},Smooth(age/release));
            if (age >= release)
            {
                mode = Mode::Off;
                fix = {};
            }
            break;
        }
        shown = GripMul(fix,in.live);
        before = in.lowered;
        return fix;
    }
};
} // namespace pipads
