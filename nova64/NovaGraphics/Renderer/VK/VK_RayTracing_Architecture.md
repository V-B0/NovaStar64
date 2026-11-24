# The ray tracer

NovaStar64's ray tracer is a hybrid: the game is rasterised as usual, then a
ray-tracing pass adds shadows, ambient occlusion, colour bleeding and reflections
on top of the finished picture. It is switched on in Settings → Video →
*Ray-traced lighting* or with `NOVA64_RT=1`, and needs Vulkan and the high-level
graphics emulation (the low-level path never sees 3D geometry).

MoltenVK has no `VK_KHR_ray_tracing_pipeline`, so nothing here uses hardware ray
tracing. The BVH is built on the CPU and traversed in compute shaders, which also
means it runs on any Vulkan GPU. (`RTSceneManager::BuildAS` and `VKAccelStruct`
are a hardware path that was written for drivers that do have the extension; it
has never been run.)

## 1. Getting 3D out of an N64 frame

The RSP flattens a scene to 2D before the RDP sees it, so the ray tracer takes the
geometry earlier. `GBIHandler::TransformVertexBatch` puts each vertex into **eye space**
(camera at the origin) when it is loaded, and after culling `GBIHandler::DrawTriangle`
hands the triangle to the scene consumer (`ISceneGeometryConsumer`, implemented by
`RTSceneManager`) together with:

- the eye-space normals the RSP computed for lighting (zero when the triangle is
  drawn unlit) and the per-vertex shade the RSP produced,
- the RSP's lighting terms for each vertex (section 2),
- a material class derived from the RDP state: translucent (water), cutout
  (billboards, invisible to rays), reflective (environment-mapped metal), and
  whether the colour combiner multiplies by shade (`usesShadeInFinalColor`),
- the camera: the perspective projection and the viewport in force.

### Where the camera is

Games keep the camera's view matrix in one of two places. Super Mario 64 puts it at the
bottom of the modelview stack, so an object's modelview position already is its eye-space
position. Ocarina of Time, Majora's Mask and the libultra sample code load the perspective
into the projection slot and then multiply the view into it (`G_MTX_PROJECTION | G_MTX_MUL`);
their modelview positions are in *world* space, and the camera's rotation and position are
hidden inside the projection. A ray tracer that treated modelview space as eye space saw
nothing at all in those games.

`RtCamera::Split` takes the matrix the RSP uses, `P = V * Pp` (row vectors), and separates
the rigid view `V` (a rotation and a translation) from the pure perspective `Pp`. It
recovers `V` from the structure of `P` (the last column is the view's third axis, the first
two columns are its other axes scaled by the field of view) and checks the answer by
multiplying back, so a matrix that is not a view in front of a perspective is passed through
unchanged. Positions, normals and light directions go through `V` into eye space, and
the rays go through `Pp`. SM64's view is the identity, which `Split` reports, and its
matrix is used bit for bit. `NOVA64_RT_SCENE_DEBUG=1` logs the projection and viewport the
ray tracer ends up with.

### What counts as the world

- Only perspective triangles that use the depth buffer (`G_ZBUFFER` and `Z_CMP` or
  `Z_UPD`) are submitted. Triangles drawn under an orthographic projection (HUD, menus, fades)
  live in a different space and would become invisible ghost planes in front of the real
  scene. Triangles drawn without the depth buffer (a sky dome, a backdrop, a 3D icon drawn
  over the picture) are not geometry in the scene: in the BVH a dome around everything
  would shadow everything.
- The viewport is in the pixels of the N64 frame buffer being drawn to (320 x 240 for most games, more for
  high-resolution ones), and the raster maps those onto the window by the frame buffer's size; the ray
  tracer does the same, with that size from `g_fbManager` rather than an assumed 320 x 240.
- A frame can draw with several cameras (the world, an item icon in a small viewport,
  the sky). `SetCamera` is called before each triangle, triangles are counted per camera, and
  `RTSceneManager::Finalize` keeps the camera that drew the most and drops the other
  cameras' triangles, which live in another screen space. (OoT draws a 45x45-pixel item icon
  last; picking the last camera mapped the whole screen through that tiny viewport.)

## 2. Lights

N64 games light every object separately: SM64 gives each object its own light and
bakes its material colour into it, Zelda rewrites the sun every frame for the time
of day, and torches and fires are positional lights. So there is no "the light".
When `DrawTriangle` submits a triangle it also reports the lights in force
(`SceneLighting`: the first directional light, and the brightest point light when
positional lighting is on). `RTSceneManager` interns them into a per-frame **light
table** of up to 15 entries and stamps each triangle with the two indices.

The trace shader shadows every surface toward *its own* light. Nothing is averaged
or smoothed across frames, so a light that moves moves its shadows on the same
frame. Triangles drawn unlit (sky, effects, vertex-coloured terrain) take the
frame's dominant sun.

Light directions and positions are in modelview space, like the normals they are
dotted with, so they go through the camera's view like everything else (identity for
SM64, world to eye for OoT). A point light's falloff is the RSP's own: distance weights
z twice, and `D = 1 + (2·la·d + qa·d²/8) / 65536`.

The RSP lights each vertex as `shade = ambient + sun·N·L + point light + others`, clamped to 1.
`TransformVertexBatch` also records, per vertex and as luminance, the whole term before the
clamp, the sun's share and the point light's share (`TransformedVertex::rtLight`), and the
triangle carries the ambient light. They ride in the spare fourth lanes of the GPU triangle
(`GpuRTTri`), so the trace shader can read back what the game's own lights did at a hit. That
is what lets a shadow remove exactly the sun's share, for any game's lights.

## 3. The frame

Per frame, on the CPU: build the BVH (`RTBVH`: midpoint split on the longest axis,
32-byte nodes, at most two triangles per leaf; about 0.01–0.15 ms for 100–2000
triangles) and fill the uniform buffer, then upload both. On the GPU, three
compute passes read the finished raster image and write the result back onto the
swapchain:

1. **Trace** (half resolution). One primary ray per pixel through the inverse
   projection and the N64 viewport, then, at the hit: soft shadow rays toward the
   surface's sun (jittered across a small disc), a shadow ray toward its point
   light, and cosine-weighted hemisphere rays that give ambient occlusion *and*
   one bounce of colour (a hit contributes the hit surface's baked shade as bounce
   light, a miss contributes sky). Metal and water also get a reflection ray. The
   RSP's lighting terms at the hit are written out for the composite.
2. **Denoise** (half resolution). An edge-aware bilateral blur guided by normal and
   depth, then temporal accumulation (below).
3. **Composite** (full resolution). A joint-bilateral upsample of the half-res
   terms, then a factor on the raster colour that takes the shadows out of the
   game's own lighting:

   `final = raster × (shade − sun·(1−shadow) − point·(1−visibility) − ambient·(1−AO)) / min(shade, 1)`

   with the terms from the RSP (section 2), so the sun takes away only its own share
   and a dim moon or a noon sun are each as strong as the game made them. An
   unshadowed pixel is exactly what the game drew; the ray tracer never adds
   light the game did not. Colour bleeding tints the ambient part. Surfaces the RSP did not
   light (vertex-coloured art, water) have no terms; they get the same ratio for an assumed
   lighting of ambient plus a wrapped sun (`NOVA64_RT_SHADOW` sets the ambient share, 0.5 by
   default), so they are only ever darkened, and a surface turned away from the sun shows
   no shadow. Reflections are added over metal and water. Anything the BVH can't see in
   front of the ray (billboards) is detected by comparing the raster depth buffer and left
   untouched.

### When it runs

The ray tracer lights the finished world, not the picture with the HUD on it. Games draw
their 3D first and the HUD, text and fades after it, so the ray tracer runs at the moment
the game moves from one to the other: at the first overlay primitive (an orthographic
triangle, a texture or fill rectangle) after at least 32 world triangles,
`RTSceneManager::OverlayBegins` flushes the world to the screen, builds the BVH and runs the
passes (`IRenderer::ApplyRayTracing`), and everything drawn afterwards goes over the traced
image. If the frame has no overlay, or is being drawn to a texture, it runs at the end of the
frame as before.

## 4. Stable in motion

There are no motion vectors: triangles have no identity from one frame to the
next. Temporal history is therefore only trusted where the same surface still
covers the same pixel: the shading normal must agree and the eye distance match
within 0.6 % (`historyTrust` in both the trace and denoise shaders). Trust falls
off smoothly, so a slowly drifting view keeps a short history rather than a long
one, and history is clamped to the pixel's spatial neighbourhood (as in TAA) so an
edge cannot ghost. A pixel that fails the test restarts from the current frame.

The result: shadows, AO and colour bleeding converge to a smooth image while the
picture is still, and reset within a frame when something moves. History also
selects the *sample pattern*: a pixel with history rotates its pattern every frame
so the accumulation converges, while a pixel without it keeps one fixed pattern, so
noise stays put on screen instead of boiling.

## 5. Ray budget

A pixel with a long history has its noise averaged away, so the trace shader drops
its rays as history builds: from the full count (2 shadow, 4 AO/GI by default) for
a new or moving surface down to one each after eight frames. Static scenes cost
about 40 % less GPU time; moving ones about 10 % less (2 instead of 4 shadow
rays; going to one or two shadow rays changed the lighting term by under one grey
level against a 16-ray reference). Measured with `NOVA64_RT_STATS=1` on an M4 Pro,
averaged over a 6000-field SM64 run:

| Window | Before | After |
|---|---|---|
| 720p | 2.6 ms | 2.0 ms |
| 1440p | 9.8 ms | 7.5 ms |

Where the time goes at 1440p in motion, with the old 4 shadow rays: about 25 %
primary rays, 25 % shadow rays, 45 % AO/GI rays, the rest denoise, composite and
the two full-resolution copies. Cost follows the number of rays and pixels, not the
scene: these scenes have 100–2000 triangles, the BVH build takes well under a
millisecond, and a leaner triangle test or near-first traversal made no measurable
difference.

## 6. Limits

- One directional and one point light per triangle; the first directional light and
  the brightest point light are the ones shadowed. Other lights contribute to the
  game's shade but cast no shadows.
- Point lights have only been checked with a synthetic light, not a real game's.
- Rays ignore texture alpha (the BVH has none): cutouts are invisible to them and
  translucent surfaces never occlude.
- No motion vectors, so moving surfaces get single-frame quality.
- The world is what is drawn before the first overlay. A game that draws 3D after its HUD
  (an item model in a pause menu, say) gets no ray tracing on that part.
- The camera split assumes the view is a rigid transform in front of a plain perspective. A
  game that bakes a scale into its view gets the old behaviour (modelview space as eye
  space). Games that fold the view into the projection need a perspective to take it out of;
  an orthographic projection is never traced.
- Only Super Mario 64, Ocarina of Time and Majora's Mask have been looked at, and Majora's Mask
  only in its menus.

## Exaggeration

*Ray tracing exaggeration* (Settings → Video, per game in the Simulator, `rayTracingExaggeration` in the
settings file, `NOVA64_RT_EXAGGERATION=<percent>` to override) stretches the dark end of every shadow and
occlusion term in the composite by 100% to 400%: visibility 1 stays 1, visibility 0 stays 0. Where a game gives
the sun only a sliver of a surface's light, a sun-facing surface also loses a share that grows with the setting, so
a shadow always reads. 100% is the game's own lighting.

## Tuning and debugging

See the `NOVA64_RT_*` rows of the environment-variable table in `CONTRIBUTING.md`.
`NOVA64_RT_DEBUG=2` shows only the lighting term, which is the quickest way to see
misalignment or ghosting; `NOVA64_RT_STATS=1` prints scene-update and GPU times.
