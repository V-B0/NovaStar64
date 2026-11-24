/**
 * @file RtCamera.hpp
 * @brief Splits the RSP's projection matrix into the camera's view and a pure perspective, for the ray tracer.
 *
 * libultra games put the camera's view matrix in one of two places. Super Mario 64 keeps it at the bottom of the
 * modelview stack, so an object's modelview position is already in eye space. Most other games (Ocarina of Time,
 * Majora's Mask, and the libultra sample code) load the perspective into the projection slot and then multiply the
 * view into it (G_MTX_PROJECTION | G_MTX_MUL), which leaves modelview positions in WORLD space and the camera's
 * rotation and position inside the projection.
 *
 * The ray tracer needs eye space (camera at the origin, looking down the view axis): its rays start at the origin
 * and go through the inverse perspective. So it takes the matrix the RSP uses and splits it,
 *
 *     P = V * Pp                         (row vectors: clip = mv_position * P)
 *
 * into a rigid view V (rotation R and translation t) and the pure perspective Pp (zero except [0][0], [1][1],
 * [2][2], [2][3] and [3][2]). Eye space is then mv_position * V. A game that already keeps its view in the modelview
 * stack gets V = identity and nothing changes.
 */
// SPDX-License-Identifier: MIT
#pragma once

#include <cmath>
#include <cstring>
#include <initializer_list>

namespace Nova64::Video {

struct RtCamera {
    /// P is a perspective projection (the world), as opposed to an orthographic one (HUD, menus, fades).
    bool perspective = false;
    /// V is the identity: modelview space already is eye space.
    bool identity = true;

    /// eye = mv * r + t, with row vectors; r is orthonormal.
    float r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    float t[3] = {0, 0, 0};

    /// The pure perspective, row-major in the same convention as the RSP's matrix. Equal to P when V is the identity.
    float persp[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    /// A position in modelview space -> eye space.
    void Position(const float in[3], float out[3]) const {
        const float x = in[0], y = in[1], z = in[2];
        for (int j = 0; j < 3; ++j) out[j] = x * r[0][j] + y * r[1][j] + z * r[2][j] + t[j];
    }

    /// A direction (a normal, the direction toward a light) in modelview space -> eye space.
    void Direction(const float in[3], float out[3]) const {
        const float x = in[0], y = in[1], z = in[2];
        for (int j = 0; j < 3; ++j) out[j] = x * r[0][j] + y * r[1][j] + z * r[2][j];
    }

    /// Splits `p` (16 floats, row-major, the RSP's row-vector projection). A matrix that is not a perspective, or
    /// that does not split into a rigid view and a perspective, is passed through unchanged with V = identity.
    static RtCamera Split(const float* p) {
        RtCamera cam;
        std::memcpy(cam.persp, p, sizeof(cam.persp));

        // Perspective: clip.w comes from the eye-space z, so the first three entries of the last column are the
        // (unit) view axis. An orthographic matrix has zeros there.
        const float n3 = std::sqrt(p[3] * p[3] + p[7] * p[7] + p[11] * p[11]);
        cam.perspective = n3 > 0.5f;
        if (!cam.perspective || std::fabs(n3 - 1.0f) > 0.02f) return cam;

        // clip.w = s * eye.z, with s = -1 for the usual perspective and +1 for a mirrored one.
        for (const float s : {-1.0f, 1.0f}) {
            RtCamera split;
            split.perspective = true;
            if (!TrySplit(p, s, split)) continue;
            return split;
        }
        return cam;
    }

private:
    static float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
    static float Length(const float a[3]) { return std::sqrt(Dot(a, a)); }
    static void Cross(const float a[3], const float b[3], float out[3]) {
        out[0] = a[1] * b[2] - a[2] * b[1];
        out[1] = a[2] * b[0] - a[0] * b[2];
        out[2] = a[0] * b[1] - a[1] * b[0];
    }

    static bool TrySplit(const float* p, float s, RtCamera& out) {
        // Columns of the rotation: P[i][0] = a * R[i][0], P[i][1] = b * R[i][1], P[i][3] = s * R[i][2].
        const float col0[3] = {p[0], p[4], p[8]};
        const float col1[3] = {p[1], p[5], p[9]};
        float axisZ[3] = {p[3] / s, p[7] / s, p[11] / s};
        const float a = Length(col0);
        float b = Length(col1);
        if (a < 1e-6f || b < 1e-6f) return false;

        float axisX[3] = {col0[0] / a, col0[1] / a, col0[2] / a};
        float axisY[3] = {col1[0] / b, col1[1] / b, col1[2] / b};

        // The rotation must be proper (right-handed); if the third axis comes out opposite, the game mirrors one
        // axis of its perspective, which goes into b.
        float cross[3];
        Cross(axisX, axisY, cross);
        if (Dot(cross, axisZ) < 0.0f) {
            for (float& v : axisY) v = -v;
            b = -b;
        }
        // Orthonormal axes, or this is not a rigid view in front of a perspective.
        if (std::fabs(Dot(axisX, axisY)) > 0.02f || std::fabs(Dot(axisX, axisZ)) > 0.02f ||
            std::fabs(Dot(axisY, axisZ)) > 0.02f)
            return false;
        if (std::fabs(Length(axisZ) - 1.0f) > 0.02f) return false;

        // The perspective's own depth terms and the view's translation.
        const float col2[3] = {p[2], p[6], p[10]};
        const float c = Dot(col2, axisZ);
        const float t2 = p[15] / s;
        const float t0 = p[12] / a;
        const float t1 = p[13] / b;
        const float d = p[14] - t2 * c;

        // Rebuild P = V * Pp and compare, so anything that is not of this form is rejected.
        float v[4][4] = {{axisX[0], axisY[0], axisZ[0], 0},
                         {axisX[1], axisY[1], axisZ[1], 0},
                         {axisX[2], axisY[2], axisZ[2], 0},
                         {t0, t1, t2, 1}};
        float pp[4][4] = {{a, 0, 0, 0}, {0, b, 0, 0}, {0, 0, c, s}, {0, 0, d, 0}};
        float worst = 0.0f, scale = 1.0f;
        for (int i = 0; i < 4; ++i) {
            for (int j = 0; j < 4; ++j) {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k) sum += v[i][k] * pp[k][j];
                worst = std::fmax(worst, std::fabs(sum - p[i * 4 + j]));
                scale = std::fmax(scale, std::fabs(p[i * 4 + j]));
            }
        }
        if (worst > 1e-3f * scale) return false;

        for (int i = 0; i < 3; ++i) {
            out.r[i][0] = axisX[i];
            out.r[i][1] = axisY[i];
            out.r[i][2] = axisZ[i];
        }
        out.t[0] = t0;
        out.t[1] = t1;
        out.t[2] = t2;
        for (int i = 0; i < 4; ++i)
            for (int j = 0; j < 4; ++j) out.persp[i * 4 + j] = pp[i][j];

        // A view that is the identity (SM64): keep the original matrix, bit for bit.
        float off = 0.0f;
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) off = std::fmax(off, std::fabs(out.r[i][j] - (i == j ? 1.0f : 0.0f)));
        const float tmax = std::fmax(std::fabs(t0), std::fmax(std::fabs(t1), std::fabs(t2)));
        out.identity = off < 1e-4f && tmax < 1e-3f;
        if (out.identity) std::memcpy(out.persp, p, sizeof(out.persp));
        return true;
    }
};

} // namespace Nova64::Video
