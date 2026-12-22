#pragma once
#include "PipAds.h"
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

inline bool SolveArm(IKinematics& bones, bool left, u16 anchor, const Fmatrix& mounted,
                     const Fmatrix& torso, const Fvector& poleDelta)
{
    const u16 upper = left ? Bone(bones,"l_upperarm","bip01_l_upperarm") : Bone(bones,"r_upperarm","bip01_r_upperarm");
    const u16 lower = left ? Bone(bones,"l_forearm","bip01_l_forearm") : Bone(bones,"r_forearm","bip01_r_forearm");
    const u16 hand = left ? Bone(bones,"l_hand","bip01_l_hand") : Bone(bones,"r_hand","bip01_r_hand");
    if (upper == BI_NONE || lower == BI_NONE || hand == BI_NONE || anchor == upper || anchor == lower ||
        !bones.LL_GetBoneVisible(upper) || !bones.LL_GetBoneVisible(lower) || !bones.LL_GetBoneVisible(hand) ||
        bones.LL_GetData(lower).GetParentID() != upper || bones.LL_GetData(hand).GetParentID() != lower)
        return false;
    const Fvector shoulder = bones.LL_GetTransform(upper).c;
    const Fvector elbow = bones.LL_GetTransform(lower).c;
    const Fvector grip = bones.LL_GetTransform(hand).c;
    Fmatrix inv;
    inv.invert(mounted);
    Fvector base, joint, line, pole, move;
    torso.transform_tiny(base,shoulder);
    inv.transform_tiny(base);
    inv.transform_dir(move,poleDelta);
    line.sub(grip,base);
    const float len = line.magnitude();
    const auto reach = SolveReach(shoulder.distance_to(elbow),elbow.distance_to(grip),len);
    if (reach.distance == 0.f || std::abs(reach.distance-len) > .09f) return false;
    line.div(len);
    base.mad(grip,line,-reach.distance);
    pole.sub(elbow,base).add(move);
    pole.mad(line,-pole.dotproduct(line));
    if (pole.square_magnitude() < .000001f) return false;
    pole.normalize_safe();
    joint.mad(base,line,reach.along).mad(pole,reach.height);
    const Fmatrix top = Segment(shoulder,elbow,base,joint);
    const Fmatrix bottom = Segment(elbow,grip,joint,grip);
    if (!_valid(top) || !_valid(bottom)) return false;
    // The clavicle is the fixed end of the chain. Move it with its own
    // shoulder, keeping siblings (in particular the gun anchor) untouched.
    const u16 clavicle = left ? Bone(bones,"l_clavicle","bip01_l_clavicle") :
                                Bone(bones,"r_clavicle","bip01_r_clavicle");
    if (clavicle != BI_NONE && bones.LL_GetData(upper).GetParentID() == clavicle)
    {
        Fmatrix girdle;
        girdle.mul_43(inv,torso);
        Fvector wanted;
        girdle.transform_tiny(wanted,shoulder);
        girdle.c.add(base).sub(wanted);
        if (_valid(girdle)) Transport(bones,clavicle,girdle,upper,anchor);
    }
    Transport(bones,upper,top,lower,anchor);
    Transport(bones,lower,bottom,hand,anchor);
    return true;
}

inline Fmatrix GripDelta(const Fmatrix& view, const Fvector& pivot, const Pose& pose, float amount, float roll, float transition, float direction)
{
    Fmatrix pitch, yaw, bank, turn, axes = view, inv, result;
    axes.c.set(0.f,0.f,0.f);
    inv.invert(axes);
    yaw.rotateY(pose.yaw*amount-(.016f+.007f*direction)*transition);
    pitch.rotateX(pose.pitch*amount+(.034f-.012f*direction)*transition);
    bank.rotateZ(pose.roll*amount*roll-(.078f+.015f*direction)*transition);
    turn.mul_43(yaw,pitch);
    turn.mulB_43(bank);
    result.mul_43(axes,turn);
    result.mulB_43(inv);
    Fvector rotated, travel;
    result.transform_dir(rotated,pivot);
    axes.transform_dir(travel,Fvector{pose.x*amount-(.012f+.003f*direction)*transition,
                                      pose.y*amount-(.013f-.004f*direction)*transition,
                                      pose.z*amount+(.025f-.005f*direction)*transition});
    result.c.sub(pivot,rotated).add(travel);
    return result;
}
} // namespace pipads
