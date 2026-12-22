/* What a point light's cube faces draw (part 2 of docs/plans/2026-12-22-cube-shadow-speed.md): cube_draws.
 *
 * A floor and 100 boxes in blocks of 16, under 1, 4 and 16 shadowed lights and 16 unshadowed ones. A face that sees
 * only some of a group of casters draws those members alone, so the casters drawn are exactly the sum, over every
 * face, of the casters whose own bounds the face sees: 125, 485 and 1,857 (313, 1,192 and 4,096 when a face drew
 * whole groups). The frame's time is printed, not judged. */
#include "test_cubes.h"

#include "forgedcc/render/testing/meshes.h"
#include "harness.h"
#include "scene.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace rtest {

using namespace forgedcc::render;

namespace {

RenderWorld manyBoxes(int lights, bool shadowed)
{
  RenderWorld w;
  w.lights.sun.intensity = 0.0f;
  w.lights.sun.shadowed = false;
  w.lights.environment.intensity = 0.0f;
  for (int i = 0; i < lights; i++) {
    PointLight p;
    p.position = double3(-6 + 4.0 * (i % 4), -6 + 4.0 * (i / 4), 1.5 + 0.25 * (i % 3));
    p.intensity = 4.0f;
    p.shadowed = shadowed;
    w.lights.points.append(p);
  }
  w.camera.world = lookAt(double3(0, -14, 9), double3(0, 0, 0), double3(0, 0, 1));
  w.camera.fovY = 0.9;
  w.camera.nearClip = 0.05;
  w.camera.farClip = 100.0;
  w.meshes.append(testing::makePlane(1, 10, 10));
  w.meshes.append(testing::makeBox(2, float3(0.2f, 0.2f, 0.3f)));
  const float3 grey(0.7f, 0.7f, 0.7f);
  w.objects.append(object(1, 1, Mat4d(), grey, 0.0f, 0.9f));
  for (int b = 0; b < 100; b++) {
    const int block = b / 16, k = b % 16;
    const double x = -7.5 + 5.0 * (block % 3) + 0.9 * (k % 4), y = -7.5 + 5.0 * (block / 3) + 0.9 * (k / 4);
    w.objects.append(object(uint32_t(10 + b), 2, Mat4d::translation(double3(x, y, 0.3)), grey, 0.0f, 0.9f));
  }
  return w;
}

void testDraws(Renderer &r)
{
  struct Case {
    int lights;
    bool shadowed;
    uint32_t casters;
  };
  for (const Case &c : {Case{1, true, 125}, Case{4, true, 485}, Case{16, true, 1857}, Case{16, false, 0}}) {
    const RenderWorld w = manyBoxes(c.lights, c.shadowed);
    RenderCache cache(r.device());
    FrameSettings settings;
    settings.width = settings.height = kSize;
    settings.samples = 1;
    settings.toneMap = ToneMap::Reinhard;
    double best = INFINITY;
    for (int frame = 0; frame < 5; frame++) {
      FrameOutputs out;
      const auto t0 = std::chrono::steady_clock::now();
      if (!checkOk(r.render(cache, w, settings, &out), "rendering")) {
        return;
      }
      best = std::fmin(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
      if (frame == 0 || frame == 4) {
        printf("cube_draws: %d %s lights, frame %d: casters drawn %u (expected %u), maps %u\n", c.lights,
               c.shadowed ? "shadowed" : "unshadowed", frame, out.counts.castersDrawn, c.casters,
               out.counts.shadowMaps);
        CHECK(out.counts.castersDrawn == c.casters);
        CHECK(out.counts.shadowMaps == uint32_t(c.shadowed ? c.lights : 0));
      }
    }
    printf("cube_draws: %d %s lights, best of 5 frames %.1f ms (not judged)\n", c.lights,
           c.shadowed ? "shadowed" : "unshadowed", best);
  }
}

} // namespace

bool runCubeDrawsCase(const char *which, Renderer &r)
{
  if (strcmp(which, "cube_draws") != 0) {
    return false;
  }
  testDraws(r);
  return true;
}

} // namespace rtest
