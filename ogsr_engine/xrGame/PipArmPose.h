#pragma once
#include "PipAds.h"
#include "../Include/pip_ads_mount.h"
#include "../xr_3da/bone.h"

// Called on the evaluated HUD pose only, before attachment. The hands, fingers and
// gun anchor stay in the moving grip frame. Re-solve the two proximal segments
// towards the authored wrist, with the shoulder transported by the torso instead.
namespace pipads
{
inline u16 Bone(IKinematics& bones, const char* primary, const char* fallback)
{
    const u16 id = bones.LL_BoneID(primary);
    return id == BI_NONE ? bones.LL_BoneID(fallback) : id;
}

inline Fmatrix Segment(const Fvector& start, const Fvector& end, const Fvector& a, const Fvector& b)
{
    Fvector u,v,n;
    u.sub(end,start).normalize_safe();
    v.sub(b,a).normalize_safe();
    n.crossproduct(u,v);
    const float sn = n.magnitude();
    Fmatrix rot;
    rot.identity();
    if (sn > .000001f)
    {
        n.div(sn);
        rot.rotation(n,std::atan2(sn,u.dotproduct(v)));
    }
    Fvector origin;
    rot.transform_dir(origin,start);
    rot.c.sub(a,origin);
    return rot;
}

inline void Transport(IKinematics& bones, u16 id, const Fmatrix& delta, u16 stop, u16 anchor)
{
    if (id == stop || id == anchor || !bones.LL_GetBoneVisible(id)) return;
    auto& bone = bones.LL_GetData(id);
    Fmatrix& local = bones.LL_GetTransform(id);
    local.mulA_43(delta);
    bones.LL_GetTransform_R(id).mul_43(local,bone.m2b_transform);
    for (const auto* child : bone.children)
        Transport(bones,child->GetSelfID(),delta,stop,anchor);
}

struct ArmChain
{
    u16 upper = BI_NONE, lower = BI_NONE, hand = BI_NONE, clavicle = BI_NONE;
    bool valid{};
};

inline ArmChain ReadArm(IKinematics* model, bool left, u16 anchor)
{
    if (!model) return {};
    IKinematics& bones = *model;
    const u16 upper = left ? Bone(bones,"l_upperarm","bip01_l_upperarm") : Bone(bones,"r_upperarm","bip01_r_upperarm");
    const u16 lower = left ? Bone(bones,"l_forearm","bip01_l_forearm") : Bone(bones,"r_forearm","bip01_r_forearm");
    const u16 hand = left ? Bone(bones,"l_hand","bip01_l_hand") : Bone(bones,"r_hand","bip01_r_hand");
    const u16 clavicle = left ? Bone(bones,"l_clavicle","bip01_l_clavicle") : Bone(bones,"r_clavicle","bip01_r_clavicle");
    if (upper == BI_NONE || lower == BI_NONE || hand == BI_NONE || anchor == upper || anchor == lower ||
        !bones.LL_GetBoneVisible(upper) || !bones.LL_GetBoneVisible(lower) || !bones.LL_GetBoneVisible(hand) ||
        bones.LL_GetData(lower).GetParentID() != upper || bones.LL_GetData(hand).GetParentID() != lower)
        return {};
    return {upper,lower,hand,clavicle,true};
}

inline pipdlssg::StockPoint Point(const Fvector& v) { return {v.x,v.y,v.z}; }
inline Fvector Vector(pipdlssg::StockPoint v) { return Fvector{v.x,v.y,v.z}; }

inline Fmatrix InHud(const Fmatrix& view,const Fmatrix& inv,const pipdlssg::StockFrame& frame)
{
    Fmatrix local, result;
    local.set(Vector(frame.i),Vector(frame.j),Vector(frame.k),Vector(frame.c));
    result.mul_43(view,local);
    result.mulB_43(inv);
    return result;
}

struct Mount
{
    Fmatrix motion, torso, rifle, seated;
    Fvector pivot{}, contact{};
    StockGeometry geometry{};
    pipdlssg::StockFrame swing{};
    float span{}, lever{};
    bool supported{};
};

// Warp neither wrist separately. Resolve both contacts from the animated
// skeletons before any write, in the same HUD basis as the gun anchor.
inline Mount Support(const Fmatrix& view, const Fmatrix& right, const Fmatrix& left,
                     const Fvector& rear, const Fvector& other, const Fvector& grip, const Fvector& hand,
                     const Pose& pose, float amount, float roll)
{
    Mount mount{};
    Fmatrix inv, r, l;
    inv.invert(view);
    r.mul_43(inv,right);
    l.mul_43(inv,left);
    Fvector a,b,f,w;
    r.transform_tiny(a,rear);
    l.transform_tiny(b,other);
    l.transform_tiny(f,hand);
    r.transform_tiny(w,grip);
    const float span = w.distance_to(f);
    if (!_valid(a) || !_valid(b) || !_valid(f) || !_valid(w) || !(span > .06f && span < 1.f) ||
        a.distance_to_sqr(b) > 1.f || a.distance_to_sqr(w) > 1.f) return mount;
    const auto shoulder = Point(a);
    const auto centre = (shoulder+Point(b))*.5f;
    const auto chest = pipdlssg::StockArc(centre,centre+pipdlssg::StockPoint{0,0,1},
        pipdlssg::StockPoint{pose.shoulderX,pose.shoulderY,pose.shoulderZ}*amount,
        pose.twist*amount,0.f,pose.cant*amount);
    mount.geometry = {shoulder,Point(w),Point(f)};
    const auto stock = RifleMotion(pose,mount.geometry,amount,roll);
    mount.torso = InHud(view,inv,chest);
    mount.swing = stock.swing;
    mount.seated = InHud(view,inv,stock.base);
    mount.motion = InHud(view,inv,stock.swing);
    mount.rifle = InHud(view,inv,stock.rifle);
    mount.span = span;
    mount.lever = WristLeverage(Point(w),Point(f));
    view.transform_tiny(mount.pivot,a);
    view.transform_tiny(mount.contact,Vector(stock.seat));
    mount.supported = _valid(mount.torso) && _valid(mount.seated) && _valid(mount.motion) && _valid(mount.rifle);
    return mount;
}

inline bool SolveArm(IKinematics& bones, const ArmChain& chain, u16 anchor, const Fmatrix& mounted,
                     const Fmatrix& torso, const Fvector& poleDelta, float share, bool pinned=false,
                     float guardHip=0.f, float tuckRight=0.f, float hudTangent=0.f)
{
    if (!chain.valid) return false;
    const u16 upper = chain.upper, lower = chain.lower, hand = chain.hand, clavicle = chain.clavicle;
    const Fvector shoulder = bones.LL_GetTransform(upper).c;
    const Fvector elbow = bones.LL_GetTransform(lower).c;
    const Fvector grip = bones.LL_GetTransform(hand).c;
    Fmatrix inv;
    inv.invert(mounted);
    Fvector base, joint, line, pole, move;
    torso.transform_tiny(base,shoulder);
    inv.transform_tiny(base);
    inv.transform_dir(move,poleDelta);
    const bool collar = clavicle != BI_NONE && clavicle != anchor &&
        bones.LL_GetData(upper).GetParentID() == clavicle && bones.LL_GetBoneVisible(clavicle);
    Fmatrix girdle;
    girdle.mul_43(inv,torso);
    Fvector bend = elbow;
    // The right wrist and the shoulder joint are already the original distance
    // apart. Keep the elbow pole in the body frame as the hand turns.
    if (pinned) girdle.transform_tiny(bend,elbow);
    if (collar && share > 0.f)
    {
        Fvector root, wrist;
        girdle.transform_tiny(root,bones.LL_GetTransform(clavicle).c);
        girdle.transform_tiny(wrist,grip);
        const auto tip = pipdlssg::ClavicleTip(Point(root),Point(base),Point(grip)-Point(wrist),share);
        const Fmatrix swivel = Segment(root,base,root,Vector(tip));
        girdle.mulA_43(swivel);
        girdle.transform_tiny(base,shoulder);
        girdle.transform_tiny(bend,elbow);
    }
    if (!pinned && (guardHip > 0.f || tuckRight > 0.f))
    {
        // The HUD matrices already have the camera origin subtracted.
        Fvector arm;
        mounted.transform_tiny(arm,base);
        const pipdlssg::StockPoint shoulderView{arm.dotproduct(Device.vCameraRight),
            arm.dotproduct(Device.vCameraTop),arm.dotproduct(Device.vCameraDirection)};
        const float aspect = Device.dwHeight ? float(Device.dwWidth)/float(Device.dwHeight) : 1.f;
        const auto shift = SleeveShift(shoulderView,hudTangent,aspect,guardHip,tuckRight);
        Fvector change;
        change.mul(Device.vCameraTop,shift.y).mad(Device.vCameraDirection,shift.z);
        inv.transform_dir(change);
        if (change.square_magnitude() > 0.f)
        {
            Fvector target, span;
            target.add(base,change);
            span.sub(target,grip);
            // Limit the correction to the reach of this animation's arm.
            const float length = span.magnitude();
            const auto limited = SolveReach(shoulder.distance_to(elbow),elbow.distance_to(grip),length);
            if (length > .001f && limited.distance > 0.f)
            {
                target.mad(grip,span,limited.distance/length);
                bend.add(target).sub(base);
                base = target;
            }
        }
        if (tuckRight > 0.f)
        {
            // Turn the elbow in and down while the hand stays on the grip.
            change.mul(Device.vCameraRight,-.05f*tuckRight).mad(Device.vCameraTop,-.10f*tuckRight);
            inv.transform_dir(change);
            move.add(change);
        }
    }
    line.sub(grip,base);
    const float len = line.magnitude();
    const auto reach = SolveReach(shoulder.distance_to(elbow),elbow.distance_to(grip),len);
    if (!(len > .00001f) || reach.distance == 0.f || std::abs(reach.distance-len) > .09f) return false;
    line.div(len);
    if (!pinned) base.mad(grip,line,-reach.distance);
    else if (std::abs(reach.distance-len) > .0002f) return false;
    pole.sub(bend,base).add(move);
    pole.mad(line,-pole.dotproduct(line));
    if (pole.square_magnitude() < .000001f) return false;
    pole.normalize_safe();
    joint.mad(base,line,reach.along).mad(pole,reach.height);
    const Fmatrix top = Segment(shoulder,elbow,base,joint);
    const Fmatrix bottom = Segment(elbow,grip,joint,grip);
    if (!_valid(top) || !_valid(bottom)) return false;
    // Transfer any remaining reach correction to the whole clavicle.
    if (collar)
    {
        Fvector wanted;
        girdle.transform_tiny(wanted,shoulder);
        girdle.c.add(base).sub(wanted);
        if (_valid(girdle)) Transport(bones,clavicle,girdle,upper,anchor);
    }
    Transport(bones,upper,top,lower,anchor);
    Transport(bones,lower,bottom,hand,anchor);
    return true;
}

inline void TracePoint(const char* label, u32 frame, const Fmatrix& view, const Fmatrix& undo, const Fvector& point)
{
    Fmatrix inv;
    inv.invert(view);
    Fvector raw, pos, diff;
    undo.transform_tiny(raw,point);
    inv.transform_tiny(pos,point);
    diff.sub(point,raw);
    inv.transform_dir(diff);
    Msg("[pip_point] f=%u point=%s pos_mm=%.3f,%.3f,%.3f inertial_mm=%.3f,%.3f,%.3f",
        frame,label,1000.f*pos.x,1000.f*pos.y,1000.f*pos.z,1000.f*diff.x,1000.f*diff.y,1000.f*diff.z);
}

// Fallback for an integral HUD or an unrecognised skeleton. It still carries
// the whole weapon through the same command, with the nominal grip spacing.
inline Fmatrix GripDelta(const Fmatrix& view, const Fvector& pivot, const Pose& pose, float amount, float roll,
                         Mount& mount)
{
    Fmatrix inv;
    inv.invert(view);
    Fvector local;
    inv.transform_tiny(local,pivot);
    const auto wrist = Point(local);
    mount.geometry.wrist = wrist;
    mount.geometry.front = wrist+pipdlssg::StockPoint{0,0,.26f};
    const auto stock = RifleMotion(pose,mount.geometry,amount,roll);
    mount.swing = stock.swing;
    mount.motion = InHud(view,inv,stock.swing);
    return InHud(view,inv,stock.rifle);
}

inline Fmatrix MountGesture(const Fmatrix& view, const pipmount::Layer& gesture, float scale)
{
    Fmatrix axes = view, inv, local, result;
    axes.c.set(0.f,0.f,0.f);
    inv.invert(axes);
    local.setHPB(gesture.yaw*scale,gesture.pitch*scale,gesture.roll*scale);
    local.translate_over(Fvector{gesture.x*scale,gesture.y*scale,gesture.z*scale});
    result.mul_43(axes,local);
    result.mulB_43(inv);
    return result;
}
} // namespace pipads
