/* MSAA and the tone maps on WARP or the hardware adapter (C2 step 7, docs/plans/2026-12-01-c2-offscreen-pbr.md):
 * - msaa: the main scene with 1 sample and with 4. Interior pixels resolve to the 1-sample image (the shader
 *   runs once a pixel, at its centre). Edges against the background resolve to the mean of their samples:
 *   the face's shading at the pixel's centre on those of WebGPU's standard sample positions it covers, the
 *   environment on the rest, found by tracing the four positions in C++;
 * - aces: the default frame (ACES, 4 samples) against the C++ shading through the same curve. */
#include "test_post.h"

#include "harness.h"
#include "reference.h"
#include "scene.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace forgedcc;
using namespace forgedcc::render;

namespace rtest {

namespace {

/* WebGPU's standard positions for 4 samples, within the pixel, from its top-left corner. */
constexpr double kSampleX[4] = {0.375, 0.875, 0.125, 0.625};
constexpr double kSampleY[4] = {0.125, 0.375, 0.625, 0.875};

/* What a ray through a point of the image meets. */
struct SampleHit {
  int object = -1; /* the object's index; -1 nothing, -2 the sphere */
  int triangle = -1;
  double3 normal;
};

SampleHit classify(const Scene &s, const RenderWorld &w, double x, double y)
{
  const Hit h = trace(s, pixelRay(w.camera, kSize, kSize, x, y));
  SampleHit r;
  if (h.triangle == -2) {
    r.object = -2;
  }
  else if (h.triangle >= 0) {
    r.object = s.triangles[h.triangle].object;
    r.triangle = h.triangle;
    r.normal = s.triangles[h.triangle].normal;
  }
  return r;
}

/* The same face of the same object, or both nothing. */
bool sameFace(const SampleHit &a, const SampleHit &b)
{
  return a.object == b.object && (a.object < 0 || a.normal.dot(b.normal) > 1.0 - 1e-12);
}

bool render(Renderer &r, RenderCache &cache, const RenderWorld &w, const FrameSettings &settings, FrameOutputs *out,
            const char *image)
{
  if (!checkOk(r.render(cache, w, settings, out), "rendering")) {
    return false;
  }
  if (const char *dir = getenv("FORGEDCC_TEST_OUT")) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, image);
    writePpm(path, out->display);
  }
  return true;
}

double worstChannel(const gpu::Readback &a, uint32_t x, uint32_t y, const double3 &expected)
{
  double e = 0.0;
  for (int c = 0; c < 3; c++) {
    e = std::fmax(e, std::fabs(halfAt(a, x, y, c) - expected[c]));
  }
  return e;
}

void testMsaa(Renderer &r)
{
  reference::Lut lut;
  if (!readLut(r, &lut)) {
    return;
  }
  const RenderWorld w = makeScene();
  RenderCache cache(r.device());
  FrameSettings settings;
  settings.width = settings.height = kSize;
  settings.exposure = float(kExposure);
  settings.toneMap = ToneMap::Reinhard;
  settings.samples = 1;
  FrameOutputs single, four;
  if (!render(r, cache, w, settings, &single, "render_msaa_1")) {
    return;
  }
  settings.samples = 4;
  if (!render(r, cache, w, settings, &four, "render_msaa_4")) {
    return;
  }
  settings.samples = 2;
  FrameOutputs refused;
  CHECK(!r.render(cache, w, settings, &refused).ok());

  /* Interior pixels: the same either way. */
  const Scene scene = traceable(w);
  int interiorPixels = 0;
  double worstInterior = 0.0;
  for (uint32_t y = 2; y < kSize - 2; y += 5) {
    for (uint32_t x = 2; x < kSize - 2; x += 5) {
      const Hit hit = trace(scene, pixelRay(w.camera, kSize, kSize, x + 0.5, y + 0.5));
      if (hit.triangle == -2 || !interior(scene, w.camera, x, y, hit)) {
        continue;
      }
      for (int c = 0; c < 3; c++) {
        worstInterior = std::fmax(worstInterior, std::fabs(halfAt(four.toneMapped, x, y, c) -
                                                           halfAt(single.toneMapped, x, y, c)));
      }
      interiorPixels++;
    }
  }
  printf("msaa: %d interior pixels, worst difference from one sample %.2e\n", interiorPixels, worstInterior);
  CHECK(interiorPixels >= 1000 && worstInterior <= 1e-3);

  /* Edges against the background, every other row. A pixel is tested when its covered samples are on one
   * face, the rest see the environment, and no sample is within 0.01 pixel of an edge (rasterizers snap
   * vertices to 1/256 pixel). */
  const double3 eye = w.camera.world.point(double3(0, 0, 0));
  const double3 background =
      double3(w.lights.environment.color[0], w.lights.environment.color[1], w.lights.environment.color[2]) *
      double(w.lights.environment.intensity);
  int edges = 0, byCoverage[4] = {0, 0, 0, 0};
  double worstEdge = 0.0, singleOff = 0.0;
  for (uint32_t y = 2; y < kSize - 2; y += 2) {
    for (uint32_t x = 2; x < kSize - 2; x++) {
      SampleHit h[4];
      int covered = 0, first = -1;
      bool usable = true;
      for (int k = 0; k < 4 && usable; k++) {
        h[k] = classify(scene, w, x + kSampleX[k], y + kSampleY[k]);
        usable = h[k].object != -2;
        if (h[k].object >= 0) {
          covered++;
          first = first < 0 ? k : first;
        }
      }
      if (!usable || covered == 0 || covered == 4) {
        continue;
      }
      for (int k = 0; k < 4 && usable; k++) {
        usable = h[k].object < 0 || sameFace(h[k], h[first]);
        const double d[4][2] = {{0.01, 0}, {-0.01, 0}, {0, 0.01}, {0, -0.01}};
        for (int j = 0; j < 4 && usable; j++) {
          usable = sameFace(classify(scene, w, x + kSampleX[k] + d[j][0], y + kSampleY[k] + d[j][1]), h[k]);
        }
      }
      if (!usable) {
        continue;
      }
      /* The face's shading at the pixel's centre, on its plane: where the shader runs, inside the face or not. */
      const Ray ray = pixelRay(w.camera, kSize, kSize, x + 0.5, y + 0.5);
      const WorldTriangle &tri = scene.triangles[h[first].triangle];
      const double t = (tri.a - ray.origin).dot(tri.normal) / ray.direction.dot(tri.normal);
      const double3 p = ray.origin + ray.direction * t;
      const double3 face = reference::shade(w.lights, lut, w.objects[tri.object].material, p, tri.normal, eye);
      const double3 expected =
          reference::reinhard((face * double(covered) + background * double(4 - covered)) / 4.0, kExposure);
      const double e = worstChannel(four.toneMapped, x, y, expected);
      if (e > 2e-3 && e > worstEdge) {
        printf("  pixel (%u, %u), %d of 4 covered: GPU %.5f, C++ %.5f\n", x, y, covered,
               halfAt(four.toneMapped, x, y, 0), expected[0]);
      }
      worstEdge = std::fmax(worstEdge, e);
      singleOff = std::fmax(singleOff, worstChannel(single.toneMapped, x, y, expected));
      edges++;
      byCoverage[covered]++;
    }
  }
  printf("msaa: %d edge pixels (1, 2 and 3 of 4 covered: %d, %d, %d), worst %.2e; one sample is off by up to %.2e\n",
         edges, byCoverage[1], byCoverage[2], byCoverage[3], worstEdge, singleOff);
  CHECK(byCoverage[1] >= 20 && byCoverage[2] >= 20 && byCoverage[3] >= 20);
  CHECK(worstEdge <= 2e-3);
  CHECK(singleOff > 2e-2); /* the edges are what the samples change */
}

void testAces(Renderer &r)
{
  reference::Lut lut;
  if (!readLut(r, &lut)) {
    return;
  }
  const RenderWorld w = makeScene();
  RenderCache cache(r.device());
  FrameSettings settings;
  CHECK(settings.toneMap == ToneMap::Aces && settings.samples == 4);
  settings.width = settings.height = kSize;
  settings.exposure = float(kExposure);
  FrameOutputs out;
  if (!render(r, cache, w, settings, &out, "render_aces")) {
    return;
  }
  const Scene scene = traceable(w);
  const double3 eye = w.camera.world.point(double3(0, 0, 0));
  int tested = 0;
  double worst = 0.0, worstDisplay = 0.0, fromReinhard = 0.0;
  for (uint32_t y = 2; y < kSize - 2; y += 5) {
    for (uint32_t x = 2; x < kSize - 2; x += 5) {
      const Ray ray = pixelRay(w.camera, kSize, kSize, x + 0.5, y + 0.5);
      const Hit hit = trace(scene, ray);
      if (hit.triangle == -2 || !interior(scene, w.camera, x, y, hit)) {
        continue;
      }
      double3 radiance;
      if (hit.triangle == -1) {
        const float3 c = w.lights.environment.color;
        radiance = double3(c[0], c[1], c[2]) * double(w.lights.environment.intensity);
      }
      else {
        const WorldTriangle &tri = scene.triangles[hit.triangle];
        radiance = reference::shade(w.lights, lut, w.objects[tri.object].material, ray.origin + ray.direction * hit.t,
                                    tri.normal, eye);
      }
      const double3 expected = reference::aces(radiance, kExposure);
      const double3 reinhard = reference::reinhard(radiance, kExposure);
      worst = std::fmax(worst, worstChannel(out.toneMapped, x, y, expected));
      for (int c = 0; c < 3; c++) {
        const double shown = out.display.data[int((y * kSize + x) * 4 + c)] / 255.0;
        worstDisplay = std::fmax(worstDisplay, std::fabs(shown - reference::encodeSrgb(expected[c])));
        fromReinhard = std::fmax(fromReinhard, std::fabs(expected[c] - reinhard[c]));
      }
      tested++;
    }
  }
  printf("aces: %d pixels, worst %.2e, display %.2e; the curve differs from Reinhard by up to %.3f\n", tested, worst,
         worstDisplay, fromReinhard);
  CHECK(tested >= 1000 && worst <= 2e-3 && worstDisplay <= 1.5 / 255.0);
  CHECK(fromReinhard > 0.05);
}

} // namespace

bool runPostCase(const char *which, Renderer &r)
{
  if (strcmp(which, "msaa") == 0) {
    testMsaa(r);
  }
  else if (strcmp(which, "aces") == 0) {
    testAces(r);
  }
  else {
    return false;
  }
  return true;
}

} // namespace rtest
