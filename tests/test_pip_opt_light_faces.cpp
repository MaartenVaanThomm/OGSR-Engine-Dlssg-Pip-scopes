#include "mini_test.h"

#include "../ogsr_engine/Include/pip_dlssg_math.h"

#include <cmath>

using namespace pipdlssg;

namespace
{
// Axis-aligned box frustum in CFrustum convention (outside-positive, normalized planes):
// x in [x0, x1], y in [y0, y1], z in [z0, z1].
void BoxFrustum(PipFrustumPlane* p, float x0, float x1, float y0, float y1, float z0, float z1)
{
    p[0] = {-1.f, 0.f, 0.f, x0}; // x >= x0
    p[1] = {1.f, 0.f, 0.f, -x1}; // x <= x1
    p[2] = {0.f, -1.f, 0.f, y0};
    p[3] = {0.f, 1.f, 0.f, -y1};
    p[4] = {0.f, 0.f, -1.f, z0}; // z >= z0
    p[5] = {0.f, 0.f, 1.f, -z1}; // z <= z1
}

bool FaceVisible(float px, float py, float pz, float dx, float dy, float dz, float range,
    const PipFrustumPlane* planes, int n)
{
    return PipBoundMayBeVisible(PipOmniFaceBoundFromDir(px, py, pz, dx, dy, dz, range), planes, n);
}
} // namespace

TEST(PipLightFaces, BoundCenterAndRadius)
{
    const PipOmniFaceBound b = PipOmniFaceBoundFromDir(10.f, 20.f, 30.f, 1.f, 0.f, 0.f, 8.f);
    CHECK_NEAR(b.cx, 14.f, 1e-6);
    CHECK_NEAR(b.cy, 20.f, 1e-6);
    CHECK_NEAR(b.cz, 30.f, 1e-6);
    CHECK_NEAR(b.r, 8.f * kPipOmniFaceBoundR, 1e-6);
    CHECK_NEAR(kPipOmniFaceBoundR, 0.821f, 1e-6);
}

TEST(PipLightFaces, BoundCoversWholeFaceVolume)
{
    // Every point of the pyramid cap (sphere patch) must be inside the bound sphere,
    // for all 6 cube-face directions. Reference math in double precision.
    const double R = 7.0;
    const double boundR = static_cast<double>(kPipOmniFaceBoundR) * R;
    const double dirs[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const auto& d : dirs)
    {
        const PipOmniFaceBound b = PipOmniFaceBoundFromDir(
            0.f, 0.f, 0.f, static_cast<float>(d[0]), static_cast<float>(d[1]), static_cast<float>(d[2]), static_cast<float>(R));
        CHECK_NEAR(b.cx, d[0] * R * 0.5, 1e-5);
        // Sample the cap: center, 4 edge midpoints, 4 corners (face-local frame).
        const double s2 = 1.0 / std::sqrt(2.0), s3 = 1.0 / std::sqrt(3.0);
        const double cap[9][3] = {
            {0, 0, 1}, {s2, 0, s2}, {-s2, 0, s2}, {0, s2, s2}, {0, -s2, s2}, {s3, s3, s3}, {-s3, s3, s3}, {s3, -s3, s3}, {-s3, -s3, s3}};
        for (const auto& q : cap)
        {
            // Rotate (0,0,1)-frame sample into the face direction (faces are axis-aligned).
            double w[3] = {q[0] * R, q[1] * R, q[2] * R};
            double v[3];
            if (d[0] == 1) { v[0] = w[2]; v[1] = w[1]; v[2] = w[0]; }
            else if (d[0] == -1) { v[0] = -w[2]; v[1] = w[1]; v[2] = -w[0]; }
            else if (d[1] == 1) { v[0] = w[0]; v[1] = w[2]; v[2] = w[1]; }
            else if (d[1] == -1) { v[0] = w[0]; v[1] = -w[2]; v[2] = -w[1]; }
            else if (d[2] == 1) { v[0] = w[0]; v[1] = w[1]; v[2] = w[2]; }
            else { v[0] = -w[0]; v[1] = w[1]; v[2] = -w[2]; }
            const double dist = std::sqrt(
                (v[0] - b.cx) * (v[0] - b.cx) + (v[1] - b.cy) * (v[1] - b.cy) + (v[2] - b.cz) * (v[2] - b.cz));
            CHECK(dist <= boundR);
        }
        // Apex (light position) is exactly range/2 from the center.
        const double apex = std::sqrt(b.cx * b.cx + b.cy * b.cy + b.cz * b.cz);
        CHECK_NEAR(apex, R * 0.5, 1e-5);
    }
}

TEST(PipLightFaces, FaceInsideFrustumIsKept)
{
    PipFrustumPlane p[6];
    BoxFrustum(p, -5.f, 5.f, -5.f, 5.f, 1.f, 12.f);
    const float dirs[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const auto& d : dirs)
        CHECK(FaceVisible(0.f, 0.f, 6.f, d[0], d[1], d[2], 2.f, p, 6));
}

TEST(PipLightFaces, LightFarOutsideFrustumRejectsAllFaces)
{
    PipFrustumPlane p[6];
    BoxFrustum(p, 4.f, 6.f, 4.f, 6.f, 4.f, 6.f);
    const float dirs[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const auto& d : dirs)
        CHECK(!FaceVisible(0.f, 0.f, 0.f, d[0], d[1], d[2], 1.f, p, 6));
}

TEST(PipLightFaces, PerFaceDecisionAtFrustumWall)
{
    // Light just outside x = 4, range 1: the +X face reaches the wall, the -X face does not.
    PipFrustumPlane p[6];
    BoxFrustum(p, 4.f, 6.f, -1.f, 1.f, 4.f, 6.f);
    CHECK(FaceVisible(3.5f, 0.f, 5.f, 1.f, 0.f, 0.f, 1.f, p, 6)); // bound center on the wall
    CHECK(!FaceVisible(3.5f, 0.f, 5.f, -1.f, 0.f, 0.f, 1.f, p, 6)); // bound center 1.0 out, r 0.821
    CHECK(FaceVisible(3.5f, 0.f, 5.f, 0.f, 1.f, 0.f, 1.f, p, 6)); // sideways: 0.5 out, kept
}

TEST(PipLightFaces, ApexInsideFrustumAlwaysKeepsFace)
{
    // Flare-safety property: when the light position itself is inside every plane, the bound
    // center is at most range/2 outside, which is less than the bound radius, so no face
    // pointing anywhere can be rejected.
    PipFrustumPlane p[6];
    BoxFrustum(p, 4.f, 6.f, -1.f, 1.f, 4.f, 6.f);
    const float dirs[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (const auto& d : dirs)
        CHECK(FaceVisible(5.f, 0.f, 5.f, d[0], d[1], d[2], 1.f, p, 6));
}

TEST(PipLightFaces, DegenerateInputKeepsFace)
{
    PipFrustumPlane p[6];
    BoxFrustum(p, -5.f, 5.f, -5.f, 5.f, 1.f, 12.f);
    CHECK(FaceVisible(99.f, 99.f, 99.f, 1.f, 0.f, 0.f, 0.f, p, 6)); // zero range
    CHECK(FaceVisible(99.f, 99.f, 99.f, 1.f, 0.f, 0.f, -2.f, p, 6)); // negative range
    CHECK(FaceVisible(99.f, 99.f, 99.f, 1.f, 0.f, 0.f, 2.f, nullptr, 0)); // empty frustum
    CHECK(FaceVisible(99.f, 99.f, 99.f, 1.f, 0.f, 0.f, 2.f, p, 0)); // empty frustum
}

TEST(PipLightFaces, BoundCoversDenseFaceVolumeSamples)
{
    // Dense samples of the whole face volume: points in the light ball within the widest
    // cone the du_sphere_part vertices span (54.74 deg, the cap corners), at all radii.
    // Every sample must lie inside the bound sphere, for a non-axis face direction too.
    const double R = 5.0;
    const double dirs[3][3] = {{1, 0, 0}, {0, 0, -1}, {0.577350269, 0.577350269, 0.577350269}};
    for (const auto& d : dirs)
    {
        const PipOmniFaceBound b = PipOmniFaceBoundFromDir(
            1.f, 2.f, 3.f, static_cast<float>(d[0]), static_cast<float>(d[1]), static_cast<float>(d[2]), static_cast<float>(R));
        // Face-local frame: dir plus two perpendiculars.
        double up[3] = {0, 1, 0};
        if (std::fabs(d[1]) > 0.9)
            up[0] = 1, up[1] = 0;
        double t1[3] = {d[1] * up[2] - d[2] * up[1], d[2] * up[0] - d[0] * up[2], d[0] * up[1] - d[1] * up[0]};
        const double l1 = std::sqrt(t1[0] * t1[0] + t1[1] * t1[1] + t1[2] * t1[2]);
        for (double& c : t1)
            c /= l1;
        const double t2[3] = {d[1] * t1[2] - d[2] * t1[1], d[2] * t1[0] - d[0] * t1[2], d[0] * t1[1] - d[1] * t1[0]};
        const double maxAng = 0.9553166; // 54.7356 deg: cap corner angle of du_sphere_part
        for (int ia = 0; ia <= 8; ++ia)
            for (int ip = 0; ip < 16; ++ip)
                for (int ir = 0; ir <= 4; ++ir)
                {
                    const double ang = maxAng * ia / 8.0, phi = 6.283185307 * ip / 16.0, rad = R * ir / 4.0;
                    double p[3];
                    for (int k = 0; k < 3; ++k)
                        p[k] = (k == 0 ? 1.0 : k == 1 ? 2.0 : 3.0) +
                            rad * (std::cos(ang) * d[k] + std::sin(ang) * (std::cos(phi) * t1[k] + std::sin(phi) * t2[k]));
                    const double dist = std::sqrt(
                        (p[0] - b.cx) * (p[0] - b.cx) + (p[1] - b.cy) * (p[1] - b.cy) + (p[2] - b.cz) * (p[2] - b.cz));
                    CHECK(dist <= static_cast<double>(b.r) + 1e-4);
                }
    }
}

TEST(PipLightFaces, ScissorCullTanExpandsAndClamps)
{
    // Farthest scissor edge at NDC 0.4, PiP tangent 0.2: margin widens, never past full.
    CHECK_NEAR(PipScissorCullTan(0.4f, 0.2f, 0.05f, 0.02f), (0.4f * 1.05f + 0.02f) * 0.2f, 1e-6);
    CHECK_NEAR(PipScissorCullTan(0.99f, 0.2f, 0.05f, 0.02f), 0.2f, 1e-6); // clamped to full edge
    CHECK_NEAR(PipScissorCullTan(0.f, 0.2f, 0.05f, 0.02f), 0.02f * 0.2f, 1e-6);
}

TEST(PipLightFaces, FaceInScissorStripOutsideViewBaseIsKept)
{
    // Submission frustum (ViewBase-like, x <= 4) vs scissor-covering frustum (x <= 6):
    // a face lighting only the strip between them must survive the scissor test.
    PipFrustumPlane viewBase[6], scissor[6];
    BoxFrustum(viewBase, -5.f, 4.f, -5.f, 5.f, 1.f, 12.f);
    BoxFrustum(scissor, -5.f, 6.f, -5.f, 5.f, 1.f, 12.f);
    // +X face from x = 5, range 2: bound center x = 6, radius 0.821 * 2 = 1.642. It is
    // 2.0 past the ViewBase wall (x = 4), beyond the bound radius, so ViewBase rejects it;
    // it sits on the scissor wall (x = 6), so the scissor frustum keeps it. (From x = 4.2
    // the bound center would be only 1.2 past the wall, inside the radius: the conservative
    // sphere bound would correctly keep the face there, so that geometry cannot test this.)
    CHECK(!FaceVisible(5.f, 0.f, 6.f, 1.f, 0.f, 0.f, 2.f, viewBase, 6)); // outside ViewBase
    CHECK(FaceVisible(5.f, 0.f, 6.f, 1.f, 0.f, 0.f, 2.f, scissor, 6)); // inside scissor frustum
}

TEST(PipLightFaces, ZeroDirectionFallsBackWithoutNaN)
{
    const PipOmniFaceBound b = PipOmniFaceBoundFromDir(1.f, 2.f, 3.f, 0.f, 0.f, 0.f, 4.f);
    CHECK(std::isfinite(b.cx) && std::isfinite(b.cy) && std::isfinite(b.cz) && std::isfinite(b.r));
    CHECK_NEAR(b.cx, 1.f, 1e-6);
    CHECK_NEAR(b.cz, 3.f + 2.f, 1e-6); // +Z fallback, half range along it
}
