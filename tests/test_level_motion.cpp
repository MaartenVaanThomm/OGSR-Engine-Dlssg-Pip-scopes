#include "mini_test.h"

#include "../ogsr_engine/Include/level_motion.h"

#include <cmath>
#include <limits>
#include <string>

// CPU-only tests for the portable motion contract in level_motion.h: matrix
// helpers under the row-major, row-vector convention, camera-only and
// rigid-object velocity, and every fail-closed path (no history, non-finite
// previous, behind camera, swapped previous). No D3D/device/game state.

namespace
{
using level_motion::Mat4;
using level_motion::ObjectMotion;
using level_motion::ViewMotion;

// Row-vector convention: translations live in m[12..14].
Mat4 Translation(float dx, float dy, float dz)
{
    Mat4 m = level_motion::identity();
    m.m[12] = dx;
    m.m[13] = dy;
    m.m[14] = dz;
    return m;
}

ViewMotion MakeViewMotion(const Mat4& currentVP, const Mat4& prevVP, bool hasPrevious)
{
    ViewMotion vm{};
    vm.view = level_motion::identity();
    vm.projection = level_motion::identity();
    vm.viewProjection = currentVP;
    vm.prevViewProjection = prevVP;
    vm.hasPrevious = hasPrevious;
    vm.pip = false;
    return vm;
}

TEST(LevelMotion, Mat4HelpersRowVectorConvention)
{
    const Mat4 id = level_motion::identity();
    for (int i = 0; i < 16; ++i)
        CHECK_NEAR(id.m[i], (i % 5 == 0) ? 1.0 : 0.0, 1e-6);

    // v * T translates the point (translation row m[12..14]).
    const Mat4 t = Translation(10.0f, 20.0f, 30.0f);
    const Mat4 composed = level_motion::multiply(Translation(1.0f, 2.0f, 3.0f), t);
    CHECK_NEAR(composed.m[12], 11.0, 1e-6);
    CHECK_NEAR(composed.m[13], 22.0, 1e-6);
    CHECK_NEAR(composed.m[14], 33.0, 1e-6);

    const Mat4 same = level_motion::multiply(t, id);
    for (int i = 0; i < 16; ++i)
        CHECK_NEAR(same.m[i], t.m[i], 1e-6);
}

TEST(LevelMotion, CameraOnlyMotionExpectedSign)
{
    // Static world point, camera moved so the previous frame projected the
    // point half an NDC unit to the left: velocity is (+0.5, 0).
    const ViewMotion vm = MakeViewMotion(level_motion::identity(), Translation(-0.5f, 0.0f, 0.0f), true);
    const float point[3] = {0.25f, 0.1f, 0.0f};
    float velocity[2] = {0.0f, 0.0f};
    std::string error;
    CHECK(level_motion::validateMotion(vm, nullptr, error));
    CHECK(level_motion::computeVelocityNdc(vm, point, nullptr, velocity, error));
    CHECK(error.empty());
    CHECK(velocity[0] > 0.0f);
    CHECK_NEAR(velocity[0], 0.5, 1e-6);
    CHECK_NEAR(velocity[1], 0.0, 1e-6);
}

TEST(LevelMotion, MovingRigidObject)
{
    // Static camera (prev VP == VP), object translated (+0.3, -0.2) since the
    // previous frame: the object-space origin reprojects to that offset.
    const Mat4 vp = level_motion::identity();
    const ViewMotion vm = MakeViewMotion(vp, vp, true);
    ObjectMotion obj{};
    obj.current = Translation(0.3f, -0.2f, 0.0f);
    obj.previous = level_motion::identity();
    obj.hasPrevious = true;
    obj.id = 7;
    const float local[3] = {0.0f, 0.0f, 0.0f};
    float velocity[2] = {0.0f, 0.0f};
    std::string error;
    CHECK(level_motion::validateMotion(vm, &obj, error));
    CHECK(level_motion::computeVelocityNdc(vm, local, &obj, velocity, error));
    CHECK_NEAR(velocity[0], 0.3, 1e-6);
    CHECK_NEAR(velocity[1], -0.2, 1e-6);
}

TEST(LevelMotion, NoMotionZeroVelocity)
{
    const Mat4 vp = level_motion::identity();
    const ViewMotion vm = MakeViewMotion(vp, vp, true);
    ObjectMotion obj{};
    obj.current = level_motion::identity();
    obj.previous = level_motion::identity();
    obj.hasPrevious = true;
    obj.id = 3;
    const float point[3] = {0.4f, -0.7f, 0.2f};
    float velocity[2] = {1.0f, 1.0f};
    std::string error;
    CHECK(level_motion::computeVelocityNdc(vm, point, &obj, velocity, error));
    CHECK_NEAR(velocity[0], 0.0, 1e-6);
    CHECK_NEAR(velocity[1], 0.0, 1e-6);
}

TEST(LevelMotion, PerspectiveDivideApplied)
{
    // Current VP has w = z + 1, so at z = 1 the NDC is halved.
    Mat4 persp = level_motion::identity();
    persp.m[11] = 1.0f; // clip.w picks up +z
    persp.m[15] = 1.0f; // clip.w += 1
    const ViewMotion vm = MakeViewMotion(persp, level_motion::identity(), true);
    const float point[3] = {0.5f, 0.0f, 1.0f};
    float velocity[2] = {0.0f, 0.0f};
    std::string error;
    CHECK(level_motion::computeVelocityNdc(vm, point, nullptr, velocity, error));
    // current NDC x = 0.5 / 2 = 0.25, previous NDC x = 0.5 / 1 = 0.5.
    CHECK_NEAR(velocity[0], -0.25, 1e-6);
    CHECK_NEAR(velocity[1], 0.0, 1e-6);
}

TEST(LevelMotion, HasPreviousFalseRejected)
{
    std::string error;
    float velocity[2] = {0.0f, 0.0f};
    const float point[3] = {0.0f, 0.0f, 0.0f};

    // Structurally valid (prev == current), but velocity needs a real history.
    const Mat4 vp = level_motion::identity();
    const ViewMotion noHistory = MakeViewMotion(vp, vp, false);
    CHECK(level_motion::validateMotion(noHistory, nullptr, error));
    CHECK(!level_motion::computeVelocityNdc(noHistory, point, nullptr, velocity, error));
    CHECK_EQ(error, "motion_no_previous_frame");

    // A stale previous matrix on a no-history view fails validation.
    const ViewMotion stale = MakeViewMotion(vp, Translation(1.0f, 0.0f, 0.0f), false);
    CHECK(!level_motion::validateMotion(stale, nullptr, error));
    CHECK_EQ(error, "motion_prev_without_history");

    // Same rule per object.
    ObjectMotion obj{};
    obj.current = level_motion::identity();
    obj.previous = Translation(1.0f, 0.0f, 0.0f);
    obj.hasPrevious = false;
    const ViewMotion withHistory = MakeViewMotion(vp, vp, true);
    CHECK(!level_motion::validateMotion(withHistory, &obj, error));
    CHECK_EQ(error, "motion_object_prev_without_history");
    obj.previous = obj.current;
    CHECK(level_motion::validateMotion(withHistory, &obj, error));
    CHECK(!level_motion::computeVelocityNdc(withHistory, point, &obj, velocity, error));
    CHECK_EQ(error, "motion_object_no_previous");
}

TEST(LevelMotion, NonFinitePreviousRejected)
{
    std::string error;
    float velocity[2] = {0.0f, 0.0f};
    const float point[3] = {0.0f, 0.0f, 0.0f};

    Mat4 badPrev = level_motion::identity();
    badPrev.m[0] = std::numeric_limits<float>::quiet_NaN();
    const ViewMotion vm = MakeViewMotion(level_motion::identity(), badPrev, true);
    CHECK(!level_motion::validateMotion(vm, nullptr, error));
    CHECK_EQ(error, "motion_non_finite_prev_view_projection");
    CHECK(!level_motion::computeVelocityNdc(vm, point, nullptr, velocity, error));

    ObjectMotion obj{};
    obj.current = level_motion::identity();
    obj.previous = level_motion::identity();
    obj.previous.m[12] = std::numeric_limits<float>::infinity();
    obj.hasPrevious = true;
    const ViewMotion good = MakeViewMotion(level_motion::identity(), level_motion::identity(), true);
    CHECK(!level_motion::validateMotion(good, &obj, error));
    CHECK_EQ(error, "motion_non_finite_object_previous");
    CHECK(!level_motion::computeVelocityNdc(good, point, &obj, velocity, error));
}

TEST(LevelMotion, BehindCameraRejected)
{
    std::string error;
    float velocity[2] = {0.0f, 0.0f};
    const float point[3] = {0.0f, 0.0f, 1.0f};

    // w = -z: the point at z = 1 lands behind the camera.
    Mat4 behind = level_motion::identity();
    behind.m[11] = -1.0f;
    behind.m[15] = 0.0f;

    const ViewMotion curBehind = MakeViewMotion(behind, level_motion::identity(), true);
    CHECK(level_motion::validateMotion(curBehind, nullptr, error));
    CHECK(!level_motion::computeVelocityNdc(curBehind, point, nullptr, velocity, error));
    CHECK_EQ(error, "motion_behind_camera_current");

    const ViewMotion prevBehind = MakeViewMotion(level_motion::identity(), behind, true);
    CHECK(!level_motion::computeVelocityNdc(prevBehind, point, nullptr, velocity, error));
    CHECK_EQ(error, "motion_behind_camera_previous");
}

TEST(LevelMotion, SwappedPreviousProducesWrongVelocity)
{
    // Correct pairing: previous VP translated -0.5 in x gives velocity +0.5.
    // A previous VP swapped in from another view (+0.25) is finite, so it
    // passes validateMotion, but yields the detectably wrong velocity -0.25.
    std::string error;
    const float point[3] = {0.25f, 0.0f, 0.0f};
    float correct[2] = {0.0f, 0.0f};
    float swapped[2] = {0.0f, 0.0f};

    const ViewMotion good = MakeViewMotion(level_motion::identity(), Translation(-0.5f, 0.0f, 0.0f), true);
    CHECK(level_motion::computeVelocityNdc(good, point, nullptr, correct, error));
    CHECK_NEAR(correct[0], 0.5, 1e-6);
    CHECK_NEAR(correct[1], 0.0, 1e-6);

    const ViewMotion wrong = MakeViewMotion(level_motion::identity(), Translation(0.25f, 0.0f, 0.0f), true);
    CHECK(level_motion::validateMotion(wrong, nullptr, error));
    CHECK(level_motion::computeVelocityNdc(wrong, point, nullptr, swapped, error));
    CHECK_NEAR(swapped[0], -0.25, 1e-6);
    CHECK(std::fabs(swapped[0] - correct[0]) > 0.1);
}
} // namespace
