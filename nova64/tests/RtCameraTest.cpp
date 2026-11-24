/**
 * @file RtCameraTest.cpp
 * @brief Tests of the split of the RSP projection into the camera's view and a pure perspective
 *        (NovaGraphics/Core/RtCamera.hpp), which the ray tracer uses to get games that fold their view into the
 *        projection (OoT, MM) into eye space. No window or graphics needed.
 */
#include "../NovaGraphics/Core/RtCamera.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

using Nova64::Video::RtCamera;

namespace {

int g_failures = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #condition);                                         \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

using Mat = float[16]; // row-major, row-vector convention (clip = v * M)

void Multiply(const float* a, const float* b, float* out) {
    float r[16];
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            float sum = 0.0f;
            for (int k = 0; k < 4; ++k) sum += a[i * 4 + k] * b[k * 4 + j];
            r[i * 4 + j] = sum;
        }
    std::memcpy(out, r, sizeof(r));
}

/// guPerspective-like: w = -z.
void Perspective(float a, float b, float nearZ, float farZ, float* m) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = a;
    m[5] = b;
    m[10] = (nearZ + farZ) / (nearZ - farZ);
    m[11] = -1.0f;
    m[14] = 2.0f * nearZ * farZ / (nearZ - farZ);
}

/// A rigid view (rotation about a unit axis by `angle`, then translation), row-vector form.
void View(const float axis[3], float angle, const float t[3], float* m) {
    const float c = std::cos(angle), s = std::sin(angle), x = axis[0], y = axis[1], z = axis[2];
    // Rodrigues, written for row vectors (the transpose of the column-vector matrix).
    const float col[3][3] = {{c + x * x * (1 - c), x * y * (1 - c) - z * s, x * z * (1 - c) + y * s},
                             {y * x * (1 - c) + z * s, c + y * y * (1 - c), y * z * (1 - c) - x * s},
                             {z * x * (1 - c) - y * s, z * y * (1 - c) + x * s, c + z * z * (1 - c)}};
    std::memset(m, 0, 16 * sizeof(float));
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) m[i * 4 + j] = col[j][i];
    m[12] = t[0];
    m[13] = t[1];
    m[14] = t[2];
    m[15] = 1.0f;
}

void Clip(const float* m, const float v[3], float out[4]) {
    for (int j = 0; j < 4; ++j) out[j] = v[0] * m[0 + j] + v[1] * m[4 + j] + v[2] * m[8 + j] + m[12 + j];
}

bool Near(float a, float b, float tolerance) { return std::fabs(a - b) <= tolerance * std::fmax(1.0f, std::fabs(b)); }

/// The split must reproduce the clip coordinates of any point: clip = (v * V) * Pp.
bool Reproduces(const float* p, const RtCamera& cam) {
    const float points[5][3] = {{0, 0, 0}, {100, -50, 30}, {-400, 250, -900}, {12, 7, 1500}, {-3000, 80, 20}};
    for (const auto& v : points) {
        float want[4], eye[3], got[4];
        Clip(p, v, want);
        cam.Position(v, eye);
        Clip(cam.persp, eye, got);
        for (int j = 0; j < 4; ++j)
            if (!Near(got[j], want[j], 2e-3f)) return false;
    }
    return true;
}

// A game that keeps its view in the modelview stack (SM64) has a plain perspective: nothing to split.
void PlainPerspectiveIsLeftAlone() {
    Mat p;
    Perspective(1.299f, 1.732f, 10.0f, 12800.0f, p);
    const RtCamera cam = RtCamera::Split(p);
    CHECK(cam.perspective);
    CHECK(cam.identity);
    CHECK(std::memcmp(cam.persp, p, sizeof(p)) == 0); // bit for bit
}

void OrthographicIsNotPerspective() {
    Mat p = {2.0f / 320, 0, 0, 0, 0, 2.0f / 240, 0, 0, 0, 0, -0.001f, 0, 0, 0, 0, 1};
    const RtCamera cam = RtCamera::Split(p);
    CHECK(!cam.perspective);
    CHECK(cam.identity);
    CHECK(std::memcmp(cam.persp, p, sizeof(p)) == 0);
}

// The view folded into the projection: view * perspective, as G_MTX_PROJECTION | G_MTX_MUL builds it.
void RecoversAFoldedView() {
    Mat persp, view, p;
    Perspective(1.299f, 1.732f, 10.0f, 12800.0f, persp);
    const float axis[3] = {0.6f, 0.0f, 0.8f}, t[3] = {-120.0f, 340.0f, -2050.0f};
    View(axis, 0.7f, t, view);
    Multiply(view, persp, p);

    const RtCamera cam = RtCamera::Split(p);
    CHECK(cam.perspective);
    CHECK(!cam.identity);
    CHECK(Near(cam.persp[0], 1.299f, 1e-3f));
    CHECK(Near(cam.persp[5], 1.732f, 1e-3f));
    CHECK(Near(cam.persp[11], -1.0f, 1e-6f));
    CHECK(Near(cam.t[0], t[0], 1e-3f) && Near(cam.t[1], t[1], 1e-3f) && Near(cam.t[2], t[2], 1e-3f));
    CHECK(Reproduces(p, cam));
}

// The matrix OoT's first scenes actually load (logged from a run), a tilted camera 335 units back.
void RecoversOotsMatrix() {
    Mat p = {2.799f, 0, 0, 0, 0, 3.338f, -0.448f, -0.447f, 0, -1.669f, -0.896f, -0.894f, 0, 0, 315.917f, 335.410f};
    const RtCamera cam = RtCamera::Split(p);
    CHECK(cam.perspective);
    CHECK(!cam.identity);
    CHECK(Reproduces(p, cam));
    // The rotation is orthonormal, the camera is in front of the eye-space origin.
    for (int i = 0; i < 3; ++i) {
        const float len = cam.r[i][0] * cam.r[i][0] + cam.r[i][1] * cam.r[i][1] + cam.r[i][2] * cam.r[i][2];
        CHECK(Near(len, 1.0f, 2e-2f));
    }
    CHECK(Near(cam.t[2], -335.41f, 1e-3f));
}

// A camera looking straight down has no z in the last column's w: the old "m[2][3] != 0" test called it flat.
void LookingStraightDownIsStillPerspective() {
    Mat persp, view, p;
    Perspective(1.0f, 1.0f, 10.0f, 5000.0f, persp);
    const float axis[3] = {1.0f, 0.0f, 0.0f}, t[3] = {0.0f, 0.0f, -500.0f};
    View(axis, 1.57079633f, t, view); // 90 degrees about x
    Multiply(view, persp, p);
    CHECK(std::fabs(p[11]) < 1e-5f);
    const RtCamera cam = RtCamera::Split(p);
    CHECK(cam.perspective);
    CHECK(!cam.identity);
    CHECK(Reproduces(p, cam));
}

// Several orientations and distances, to catch sign and handedness slips.
void ManyViewsRoundTrip() {
    int tested = 0;
    for (int i = 0; i < 40; ++i) {
        const float angle = 0.15f * static_cast<float>(i) - 3.0f;
        float axis[3] = {std::sin(0.7f * i + 0.3f), std::cos(1.3f * i), std::sin(2.1f * i + 1.0f)};
        const float len = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
        if (len < 0.1f) continue;
        for (float& v : axis) v /= len;
        const float t[3] = {40.0f * i - 700.0f, 25.0f * (i % 7) - 80.0f, -30.0f * i - 100.0f};
        Mat persp, view, p;
        Perspective(0.9f + 0.03f * (i % 5), 1.2f + 0.04f * (i % 3), 5.0f + i, 4000.0f + 100.0f * i, persp);
        View(axis, angle, t, view);
        Multiply(view, persp, p);
        const RtCamera cam = RtCamera::Split(p);
        CHECK(cam.perspective);
        CHECK(Reproduces(p, cam));
        ++tested;
    }
    CHECK(tested > 30);
}

// Something that is not a view in front of a perspective is passed through, as before.
void NonRigidMatrixFallsBack() {
    Mat persp, view, p;
    Perspective(1.3f, 1.7f, 10.0f, 5000.0f, persp);
    const float axis[3] = {0, 1, 0}, t[3] = {0, 0, 0};
    View(axis, 0.4f, t, view);
    view[0] *= 3.0f; // a scale inside the view: not rigid
    view[1] *= 3.0f;
    view[2] *= 3.0f;
    Multiply(view, persp, p);
    const RtCamera cam = RtCamera::Split(p);
    CHECK(cam.identity);
    CHECK(std::memcmp(cam.persp, p, sizeof(p)) == 0);
}

void DirectionsIgnoreTheTranslation() {
    Mat persp, view, p;
    Perspective(1.3f, 1.7f, 10.0f, 5000.0f, persp);
    const float axis[3] = {0, 1, 0}, t[3] = {500, -200, -900};
    View(axis, 1.1f, t, view);
    Multiply(view, persp, p);
    const RtCamera cam = RtCamera::Split(p);
    const float in[3] = {0.0f, 1.0f, 0.0f};
    float out[3];
    cam.Direction(in, out);
    CHECK(Near(out[0] * out[0] + out[1] * out[1] + out[2] * out[2], 1.0f, 1e-3f));
    float origin[3] = {0, 0, 0}, moved[3];
    cam.Position(origin, moved);
    CHECK(Near(moved[0], t[0], 1e-3f) && Near(moved[1], t[1], 1e-3f) && Near(moved[2], t[2], 1e-3f));
}

} // namespace

int main() {
    PlainPerspectiveIsLeftAlone();
    OrthographicIsNotPerspective();
    RecoversAFoldedView();
    RecoversOotsMatrix();
    LookingStraightDownIsStillPerspective();
    ManyViewsRoundTrip();
    NonRigidMatrixFallsBack();
    DirectionsIgnoreTheTranslation();
    if (g_failures == 0) std::printf("RtCamera: all tests passed\n");
    return g_failures == 0 ? 0 : 1;
}
