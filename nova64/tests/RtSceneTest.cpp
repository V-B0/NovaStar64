/**
 * @file RtSceneTest.cpp
 * @brief Tests of how the ray tracer's scene is put together (NovaGraphics/RT): which of a frame's cameras is the
 *        world's, when the world counts as finished, what a triangle carries to the GPU, and what is water. No
 *        window or graphics needed.
 */
#include "../NovaGraphics/RT/RTBVH.hpp"
#include "../NovaGraphics/RT/RTSceneManager.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace Nova64::Video::RT;

namespace {

int g_failures = 0;

#define CHECK(condition)                                                                                               \
    do {                                                                                                               \
        if (!(condition)) {                                                                                            \
            std::printf("FAILED %s:%d  %s\n", __FILE__, __LINE__, #condition);                                         \
            ++g_failures;                                                                                              \
        }                                                                                                              \
    } while (0)

/// A triangle lying flat (normal up) with the given leg length, at height y.
SceneTriangle FlatTriangle(float leg, float y, float x0 = 0.0f) {
    SceneTriangle t{};
    const float pos[3][3] = {{x0, y, -100.0f}, {x0 + leg, y, -100.0f}, {x0, y, -100.0f - leg}};
    for (int v = 0; v < 3; ++v) {
        for (int k = 0; k < 3; ++k) t.v[v].worldPos[k] = pos[v][k];
        t.v[v].normal[1] = 1.0f;
    }
    return t;
}

void Perspective(float a, float b, float nearZ, float farZ, float* m) {
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = a;
    m[5] = b;
    m[10] = (nearZ + farZ) / (nearZ - farZ);
    m[11] = -1.0f;
    m[14] = 2.0f * nearZ * farZ / (nearZ - farZ);
}

bool Near(float a, float b) { return std::fabs(a - b) < 1e-5f; }

const float kFullscreen[4] = {160.0f, 160.0f, -120.0f, 120.0f};
const float kItemIcon[4] = {22.5f, 208.5f, -22.5f, 31.5f}; // OoT's 45x45 icon, top right

// A frame draws the world, then a small item icon last: the world's camera is the one with the triangles.
void TheBusiestCameraIsTheWorlds() {
    float world[16], icon[16];
    Perspective(1.3f, 1.7f, 10.0f, 12800.0f, world);
    Perspective(1.7f, 1.7f, 1.0f, 100.0f, icon);

    RTSceneManager scene;
    scene.NewFrame();
    for (int i = 0; i < 40; ++i) {
        scene.SetCamera(world, kFullscreen);
        scene.SubmitTriangle(FlatTriangle(10.0f, 0.0f, 12.0f * i));
    }
    for (int i = 0; i < 5; ++i) {
        scene.SetCamera(icon, kItemIcon);
        scene.SubmitTriangle(FlatTriangle(2.0f, 0.0f, 3.0f * i));
    }
    CHECK(scene.GetTriangleCount() == 45);
    scene.Finalize();

    CHECK(scene.HasCamera());
    CHECK(scene.GetTriangleCount() == 40); // the icon's triangles are gone
    CHECK(scene.Projection()[0] == world[0] && scene.Projection()[5] == world[5]);
    CHECK(scene.Viewport()[0] == kFullscreen[0] && scene.Viewport()[2] == kFullscreen[2]);
    for (const SceneTriangle& t : scene.GetFrameData().triangles) CHECK(t.camera == 0);
}

// The world is drawn with one projection, but a sky pass may use another near and far plane: same camera.
void NearAndFarDoNotMakeANewCamera() {
    float a[16], b[16];
    Perspective(1.3f, 1.7f, 10.0f, 12800.0f, a);
    Perspective(1.3f, 1.7f, 1.0f, 30000.0f, b);
    RTSceneManager scene;
    scene.NewFrame();
    for (int i = 0; i < 10; ++i) {
        scene.SetCamera(i % 2 ? a : b, kFullscreen);
        scene.SubmitTriangle(FlatTriangle(10.0f, 0.0f, 12.0f * i));
    }
    scene.Finalize();
    CHECK(scene.GetTriangleCount() == 10);
}

// A field of view that differs is another camera.
void AnotherFieldOfViewIsAnotherCamera() {
    float a[16], b[16];
    Perspective(1.3f, 1.7f, 10.0f, 12800.0f, a);
    Perspective(0.9f, 1.2f, 10.0f, 12800.0f, b);
    RTSceneManager scene;
    scene.NewFrame();
    for (int i = 0; i < 6; ++i) {
        scene.SetCamera(a, kFullscreen);
        scene.SubmitTriangle(FlatTriangle(10.0f, 0.0f, 12.0f * i));
    }
    for (int i = 0; i < 9; ++i) {
        scene.SetCamera(b, kFullscreen);
        scene.SubmitTriangle(FlatTriangle(10.0f, 0.0f, 12.0f * i));
    }
    scene.Finalize();
    CHECK(scene.GetTriangleCount() == 9);
    CHECK(scene.Projection()[0] == b[0]);
}

// The ray tracer waits for the world to be finished: the first overlay after enough triangles starts it, once.
void TheWorldIsHandedOverWhenOverlaysBegin() {
    float world[16];
    Perspective(1.3f, 1.7f, 10.0f, 12800.0f, world);
    RTSceneManager scene;
    int calls = 0;
    scene.SetOverlayCallback([&]() { ++calls; });

    scene.NewFrame();
    for (int i = 0; i < 31; ++i) {
        scene.SetCamera(world, kFullscreen);
        scene.SubmitTriangle(FlatTriangle(10.0f, 0.0f, 12.0f * i));
    }
    scene.OverlayBegins(); // a stray few triangles are not a world
    CHECK(calls == 0 && !scene.Consumed());

    scene.SetCamera(world, kFullscreen);
    scene.SubmitTriangle(FlatTriangle(10.0f, 0.0f, 400.0f));
    scene.OverlayBegins();
    CHECK(calls == 1 && scene.Consumed());
    scene.OverlayBegins(); // once per frame
    CHECK(calls == 1);

    scene.NewFrame();
    CHECK(!scene.Consumed());
}

// What a lit triangle carries to the GPU: the RSP's lighting terms in the spare lanes, and a flag.
void TheRspLightingReachesTheGpu() {
    SceneTriangle t = FlatTriangle(10.0f, 0.0f);
    t.usesShadeInFinalColor = true;
    t.geometryMode = 0x00020000u; // G_LIGHTING
    t.ambient = 0.3f;
    for (int v = 0; v < 3; ++v) {
        t.v[v].light[0] = 1.2f + 0.1f * v;
        t.v[v].light[1] = 0.5f + 0.1f * v;
        t.v[v].light[2] = 0.1f + 0.1f * v;
    }
    SceneFrameData frame;
    frame.triangles.push_back(t);
    RTBVH bvh;
    bvh.Build(frame);
    CHECK(bvh.TriangleCount() == 1);
    const GpuRTTri& g = bvh.Triangles()[0];
    CHECK(Near(g.v0[3], 1.2f) && Near(g.v1[3], 1.3f) && Near(g.v2[3], 1.4f));
    CHECK(Near(g.n0[3], 0.5f) && Near(g.n1[3], 0.6f) && Near(g.n2[3], 0.7f));
    CHECK(Near(g.c0[3], 0.1f) && Near(g.c1[3], 0.2f) && Near(g.c2[3], 0.3f));
    CHECK(Near(g.ambient, 0.3f));
    CHECK((g.material & RT_MAT_LIT) != 0);

    // Unlit (vertex-coloured art) triangles have no lighting to go by.
    frame.triangles[0].geometryMode = 0;
    bvh.Build(frame);
    CHECK((bvh.Triangles()[0].material & RT_MAT_LIT) == 0);
    CHECK((bvh.Triangles()[0].material & RT_MAT_USES_SHADE) != 0);

    // And a combiner that ignores the shade does not make the lighting visible either.
    frame.triangles[0].geometryMode = 0x00020000u;
    frame.triangles[0].usesShadeInFinalColor = false;
    bvh.Build(frame);
    CHECK((bvh.Triangles()[0].material & RT_MAT_LIT) == 0);
}

// A lake is water; a character's round drop shadow in a small room is not, however large it is next to the room.
void WaterIsLakeScale() {
    // A small room (about 500 units across, so a thousandth of its diagonal squared is only 270): a drop-shadow
    // decal 30 units across (area 450) is bigger than that, but it is not a lake.
    SceneFrameData room;
    for (int i = 0; i < 4; ++i) room.triangles.push_back(FlatTriangle(120.0f, -50.0f, 130.0f * i));
    SceneTriangle decal = FlatTriangle(30.0f, -49.0f, 40.0f);
    decal.isTranslucent = true;
    room.triangles.push_back(decal);
    RTBVH bvh;
    bvh.Build(room);
    int translucent = 0, cutouts = 0;
    for (const GpuRTTri& g : bvh.Triangles()) {
        translucent += (g.material & RT_MAT_TRANSLUCENT) != 0;
        cutouts += (g.material & RT_MAT_CUTOUT) != 0;
    }
    CHECK(translucent == 0 && cutouts == 1);

    // A pool in the same room, 150 units across (area 11250), is water.
    SceneFrameData pool = room;
    pool.triangles.back() = FlatTriangle(150.0f, -49.0f, 40.0f);
    pool.triangles.back().isTranslucent = true;
    bvh.Build(pool);
    translucent = 0;
    for (const GpuRTTri& g : bvh.Triangles()) translucent += (g.material & RT_MAT_TRANSLUCENT) != 0;
    CHECK(translucent == 1);

    // A lake in a big scene.
    SceneFrameData field;
    field.triangles.push_back(FlatTriangle(9000.0f, -50.0f, -4000.0f));
    SceneTriangle lake = FlatTriangle(2000.0f, -49.0f, 0.0f);
    lake.isTranslucent = true;
    field.triangles.push_back(lake);
    bvh.Build(field);
    translucent = 0;
    for (const GpuRTTri& g : bvh.Triangles()) translucent += (g.material & RT_MAT_TRANSLUCENT) != 0;
    CHECK(translucent == 1);
}

} // namespace

int main() {
    TheBusiestCameraIsTheWorlds();
    NearAndFarDoNotMakeANewCamera();
    AnotherFieldOfViewIsAnotherCamera();
    TheWorldIsHandedOverWhenOverlaysBegin();
    TheRspLightingReachesTheGpu();
    WaterIsLakeScale();
    if (g_failures == 0) std::printf("RtScene: all tests passed\n");
    return g_failures == 0 ? 0 : 1;
}
