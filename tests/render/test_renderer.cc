/* The renderer on WARP or the hardware adapter (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md):
 *
 *   forgedcc_render_tests <case> <warp|hardware>
 *
 * Cases: lut, main, prepass, shadow, and those of test_ibl.h, test_post.h, test_rules.h and test_programs.h.
 * Exits 0 on success, 1 on a failure, and 77 when asked for hardware on a machine that has none. With FORGEDCC_TEST_OUT set to a
 * folder, the cases that make images write them there as PPMs. */
#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/gpu/readback.h"
#include "forgedcc/render/renderer.h"
#include "forgedcc/render/shadow.h"
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"
#include "harness.h"
#include "reference.h"
#include "scene.h"
#include "test_area.h"
#include "test_soft.h"
#include "test_sky.h"
#include "test_scatter.h"
#include "test_transparent.h"
#include "test_average.h"
#include "test_cached_frames.h"
#include "test_cubes.h"
#include "test_frame.h"
#include "test_ibl.h"
#include "test_post.h"
#include "test_programs.h"
#include "test_rules.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace forgedcc;
using namespace forgedcc::render;
using coredcc::Status;
using litestl::util::Vector;
using namespace rtest;

namespace {

void testLut(Renderer &r)
{
  reference::Lut lut;
  if (!readLut(r, &lut)) {
    return;
  }
  CHECK(lut.size == 128);
  double worst = 0.0;
  for (int y = 0; y < 128; y++) {
    for (int x = 0; x < 128; x++) {
      double a, b;
      lut.texel(x, y, &a, &b);
      if (!(std::isfinite(a) && std::isfinite(b) && a >= 0 && b >= 0)) {
        printf("FAILED: texel (%d, %d) is (%g, %g)\n", x, y, a, b);
        failures++;
        return;
      }
      worst = a + b > worst ? a + b : worst;
    }
  }
  /* Energy: the scale and bias sum to at most 1 (to the half floats' rounding). */
  CHECK(worst <= 1.0 + 2e-3);
  /* Smooth, seen from the normal: nearly everything comes back, nearly none of it as B. */
  double a, b;
  lut.texel(127, 0, &a, &b);
  CHECK(a + b > 0.95 && b < 0.02);
  /* Grazing reflection raises B, the Fresnel part. */
  double ga, gb;
  lut.texel(4, 0, &ga, &gb);
  CHECK(gb > b);
  printf("lut: max A+B %.4f; smooth at normal (%.4f, %.4f), grazing (%.4f, %.4f)\n", worst, a, b, ga, gb);

  /* At 16 texel centres, against the same estimator in double (1024 samples), and for the record against
   * a near-exact one (65,536 samples): the table's own error. */
  const int at[4] = {0, 42, 85, 127};
  double worstSame = 0.0, worstExact = 0.0;
  for (int j : at) {
    for (int i : at) {
      const double NoV = (i + 0.5) / 128.0, roughness = (j + 0.5) / 128.0;
      double ta, tb, sa, sb, xa, xb;
      lut.texel(i, j, &ta, &tb);
      reference::integrateBrdf(NoV, roughness, 1024, &sa, &sb);
      reference::integrateBrdf(NoV, roughness, 65536, &xa, &xb);
      worstSame = std::fmax(worstSame, std::fmax(std::fabs(ta - sa), std::fabs(tb - sb)));
      worstExact = std::fmax(worstExact, std::fmax(std::fabs(ta - xa), std::fabs(tb - xb)));
    }
  }
  printf("lut: against the same estimator %.2e, against 65,536 samples %.2e\n", worstSame, worstExact);
  CHECK(worstSame <= 2e-3);
}

void testMain(Renderer &r)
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
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, settings, &out), "rendering")) {
    return;
  }
  CHECK(out.counts.objectsDrawn == 4);
  CHECK(out.toneMapped.width == kSize && out.toneMapped.bytesPerTexel == 8);
  CHECK(out.display.width == kSize && out.display.bytesPerTexel == 4);
  if (const char *dir = getenv("FORGEDCC_TEST_OUT")) {
    char path[512];
    snprintf(path, sizeof(path), "%s/render_main.ppm", dir);
    writePpm(path, out.display);
  }

  const Scene scene = traceable(w);
  const double3 eye = w.camera.world.point(double3(0, 0, 0));
  auto gpuMapped = [&](uint32_t x, uint32_t y, int c) {
    uint16_t h;
    memcpy(&h, &out.toneMapped.data[int((y * kSize + x) * 8 + c * 2)], 2);
    return double(reference::halfToFloat(h));
  };
  int tested[5] = {0, 0, 0, 0, 0};
  double worst = 0.0, worstDisplay = 0.0;
  int background = 0;
  for (uint32_t y = 2; y < kSize - 2; y += 5) {
    for (uint32_t x = 2; x < kSize - 2; x += 5) {
      const Ray ray = pixelRay(w.camera, kSize, kSize, x + 0.5, y + 0.5);
      const Hit hit = trace(scene, ray);
      double3 expected;
      if (hit.triangle == -1) {
        /* The background is the environment, away from the edges, which its samples blend. */
        if (!interior(scene, w.camera, x, y, hit)) {
          continue;
        }
        expected = reference::reinhard(double3(0.25, 0.3, 0.4), kExposure);
        background++;
      }
      else if (hit.triangle >= 0) {
        if (!interior(scene, w.camera, x, y, hit)) {
          continue;
        }
        const WorldTriangle &tri = scene.triangles[hit.triangle];
        const RenderObject &o = w.objects[tri.object];
        const double3 position = ray.origin + ray.direction * hit.t;
        expected = reference::reinhard(reference::shade(w.lights, lut, o.material, position, tri.normal, eye), kExposure);
        tested[o.id]++;
      }
      else {
        continue;
      }
      for (int c = 0; c < 3; c++) {
        const double e = std::fabs(gpuMapped(x, y, c) - expected[c]);
        if (e > 2e-3 && e > worst) {
          printf("  pixel (%u, %u) channel %d: GPU %.5f, C++ %.5f\n", x, y, c, gpuMapped(x, y, c), expected[c]);
        }
        worst = e > worst ? e : worst;
        const double shown = out.display.data[int((y * kSize + x) * 4 + c)] / 255.0;
        const double d = std::fabs(shown - reference::encodeSrgb(expected[c]));
        worstDisplay = d > worstDisplay ? d : worstDisplay;
      }
    }
  }
  printf("main: pixels tested: plane %d, box %d, metal box %d, background %d; worst %.2e, display %.2e\n", tested[1],
         tested[2], tested[4], background, worst, worstDisplay);
  CHECK(tested[1] >= 30 && tested[2] >= 30 && tested[4] >= 30 && background >= 30);
  CHECK(worst <= 2e-3);
  CHECK(worstDisplay <= 1.5 / 255.0);
}

/* The prepass's outputs against the same rays: ids, linear depth and normals at interior pixels. */
void testPrepass(Renderer &r)
{
  const RenderWorld w = makeScene();
  RenderCache cache(r.device());
  FrameSettings settings;
  settings.width = settings.height = kSize;
  settings.outputs.display = settings.outputs.toneMapped = false;
  settings.outputs.depth = settings.outputs.normal = settings.outputs.id = true;
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, settings, &out), "rendering")) {
    return;
  }
  CHECK(out.display.data.size() == 0 && out.toneMapped.data.size() == 0);
  CHECK(out.depth.width == kSize && out.depth.bytesPerTexel == 4);
  CHECK(out.normal.width == kSize && out.normal.bytesPerTexel == 8);
  CHECK(out.id.width == kSize && out.id.bytesPerTexel == 4);
  if (out.depth.width != kSize || out.normal.width != kSize || out.id.width != kSize) {
    return;
  }

  /* The id table: every object, in order, with its source. */
  CHECK(out.ids.size() == 4);
  for (int i = 0; i < int(out.ids.size()) && i < int(w.objects.size()); i++) {
    CHECK(out.ids[i].id == w.objects[i].id && out.ids[i].source == w.objects[i].source);
  }

  auto idAt = [&](uint32_t x, uint32_t y) {
    uint32_t v;
    memcpy(&v, &out.id.data[int((y * kSize + x) * 4)], 4);
    return v;
  };
  auto depthAt = [&](uint32_t x, uint32_t y) {
    float v;
    memcpy(&v, &out.depth.data[int((y * kSize + x) * 4)], 4);
    return double(v);
  };
  auto normalAt = [&](uint32_t x, uint32_t y, int c) {
    uint16_t h;
    memcpy(&h, &out.normal.data[int((y * kSize + x) * 8 + c * 2)], 2);
    return double(reference::halfToFloat(h));
  };

  if (const char *dir = getenv("FORGEDCC_TEST_OUT")) {
    /* For viewing: each id as a color, and normals mapped from [-1, 1] to [0, 255]. */
    gpu::Readback ids = out.id, normals = out.id;
    for (uint32_t i = 0; i < kSize * kSize; i++) {
      uint32_t id;
      memcpy(&id, &out.id.data[int(i * 4)], 4);
      const uint32_t hash = id * 2654435761u;
      for (int c = 0; c < 3; c++) {
        ids.data[int(i * 4 + c)] = id ? uint8_t(64 + ((hash >> (c * 8)) & 0xbf)) : 0;
        uint16_t h;
        memcpy(&h, &out.normal.data[int(i * 8 + c * 2)], 2);
        normals.data[int(i * 4 + c)] = uint8_t(std::lround((reference::halfToFloat(h) * 0.5 + 0.5) * 255.0));
      }
    }
    char path[512];
    snprintf(path, sizeof(path), "%s/render_ids.ppm", dir);
    writePpm(path, ids);
    snprintf(path, sizeof(path), "%s/render_normals.ppm", dir);
    writePpm(path, normals);
  }

  const Scene scene = traceable(w);
  const double3 forward = w.camera.world.direction(double3(0, 0, -1));
  int ids[5] = {0, 0, 0, 0, 0}, faces[5] = {0, 0, 0, 0, 0};
  int background = 0, wrongIds = 0;
  double worstDepth = -1.0, worstRelative = 0.0, worstShift = 0.0, worstNormal = 0.0;
  for (uint32_t y = 2; y < kSize - 2; y += 5) {
    for (uint32_t x = 2; x < kSize - 2; x += 5) {
      const Ray ray = pixelRay(w.camera, kSize, kSize, x + 0.5, y + 0.5);
      const Hit hit = trace(scene, ray);
      if (!interior(scene, w.camera, x, y, hit)) {
        continue;
      }
      uint32_t expected;
      if (hit.triangle == -1) {
        expected = 0;
        background++;
        CHECK(depthAt(x, y) == 0.0 && normalAt(x, y, 0) == 0.0 && normalAt(x, y, 1) == 0.0 &&
              normalAt(x, y, 2) == 0.0);
      }
      else if (hit.triangle == -2) {
        expected = kSphere;
      }
      else {
        const WorldTriangle &tri = scene.triangles[hit.triangle];
        expected = w.objects[tri.object].id;
        /* The depth along the view direction. Rasterizers snap vertices to 1/256 pixel (D3D12's 8
         * subpixel bits), which moves a face by up to about 1/512 pixel: the depth is allowed that shift
         * along its gradient, and 1e-5 relative beyond it. */
        auto depthThrough = [&](double px, double py) {
          const Ray through = pixelRay(w.camera, kSize, kSize, px, py);
          return intersect(through, tri) * through.direction.dot(forward);
        };
        const double depth = hit.t * ray.direction.dot(forward);
        const double gx = (depthThrough(x + 0.6, y + 0.5) - depthThrough(x + 0.4, y + 0.5)) * 5.0;
        const double gy = (depthThrough(x + 0.5, y + 0.6) - depthThrough(x + 0.5, y + 0.4)) * 5.0;
        const double gradient = std::sqrt(gx * gx + gy * gy);
        const double error = std::fabs(depthAt(x, y) - depth);
        const double beyond = (error - gradient / 256.0) / depth;
        if (beyond > 1e-5 && beyond > worstDepth) {
          printf("  pixel (%u, %u): depth %.7f, expected %.7f, gradient %.4f a pixel\n", x, y, depthAt(x, y), depth,
                 gradient);
        }
        worstDepth = beyond > worstDepth ? beyond : worstDepth;
        worstRelative = error / depth > worstRelative ? error / depth : worstRelative;
        worstShift = error / gradient > worstShift ? error / gradient : worstShift;
        /* The face's exact normal. */
        for (int c = 0; c < 3; c++) {
          const double d = std::fabs(normalAt(x, y, c) - tri.normal[c]);
          worstNormal = d > worstNormal ? d : worstNormal;
        }
        faces[expected]++;
      }
      if (idAt(x, y) != expected) {
        if (wrongIds++ < 5) {
          printf("  pixel (%u, %u): id %u, expected %u\n", x, y, idAt(x, y), expected);
        }
      }
      if (expected != 0) {
        ids[expected]++;
      }
    }
  }
  printf("prepass: ids tested: plane %d, box %d, sphere %d, metal box %d, background %d; wrong %d\n", ids[1], ids[2],
         ids[3], ids[4], background, wrongIds);
  printf("prepass: depth worst %.2e relative (%.2e beyond a 1/256 pixel shift; as a shift, %.5f pixel); normal "
         "worst %.2e; over %d face pixels\n",
         worstRelative, worstDepth, worstShift, worstNormal, faces[1] + faces[2] + faces[4]);
  CHECK(ids[1] >= 30 && ids[2] >= 30 && ids[3] >= 30 && ids[4] >= 30 && background >= 30);
  CHECK(wrongIds == 0);
  CHECK(worstDepth <= 1e-5);
  CHECK(worstNormal <= 1e-3);
}

/* ---- The shadowed sun. ---- */

constexpr uint32_t kPole = 5;
/* The texels around a point that must all agree for it to be deep in shadow or in light: the filter
 * reaches 2, the bias moves the shadow's edge by about 3 more, and one is spare. */
constexpr double kDeepTexels = 6.0;

/* The main scene with the sun shadowed, and a tall box to the left of the view whose shadow falls into it. */
RenderWorld makeShadowScene()
{
  RenderWorld w = makeScene();
  w.lights.sun.shadowed = true;
  w.objects.append(object(kPole, 2, Mat4d::translation(double3(-7, 0, 4)) * Mat4d::scaling(double3(0.5, 0.5, 4)),
                          float3(0.6f, 0.6f, 0.6f), 0.0f, 0.5f));
  return w;
}

/* What a ray towards the sun from @p from meets first: an object's index, the sphere (-2), or nothing (-1). */
int occluder(const Scene &s, const double3 &from, const double3 &toward)
{
  const Ray ray{from, toward};
  double nearest = INFINITY;
  int which = -1;
  for (int i = 0; i < int(s.triangles.size()); i++) {
    const double t = intersect(ray, s.triangles[i]);
    if (t < nearest) {
      nearest = t;
      which = s.triangles[i].object;
    }
  }
  const double t = sphereDistance(ray, s.sphereCentre, s.sphereRadius);
  if (t > 0.0 && t < nearest) {
    which = -2;
  }
  return which;
}

/* Whether @p q lies on the face of triangle @p face's object with its normal. */
bool onFace(const Scene &s, const WorldTriangle &face, const double3 &q)
{
  constexpr double kLift = 1e-4;
  const Ray down{q + face.normal * kLift, face.normal * -1.0};
  double nearest = INFINITY;
  int hit = -1;
  for (int i = 0; i < int(s.triangles.size()); i++) {
    const double t = intersect(down, s.triangles[i]);
    if (t < nearest) {
      nearest = t;
      hit = i;
    }
  }
  return hit >= 0 && nearest < 2.0 * kLift && s.triangles[hit].object == face.object &&
         s.triangles[hit].normal.dot(face.normal) > 1.0 - 1e-12;
}

void testShadow(Renderer &r)
{
  reference::Lut lut;
  if (!readLut(r, &lut)) {
    return;
  }
  const RenderWorld w = makeShadowScene();
  RenderCache cache(r.device());
  FrameSettings settings;
  settings.width = settings.height = kSize;
  settings.exposure = float(kExposure);
  settings.toneMap = ToneMap::Reinhard;
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, settings, &out), "rendering")) {
    return;
  }
  if (const char *dir = getenv("FORGEDCC_TEST_OUT")) {
    char path[512];
    snprintf(path, sizeof(path), "%s/render_shadow.ppm", dir);
    writePpm(path, out.display);
  }

  /* The renderer used shadow.h's fit, and the pole is outside the view. */
  const ViewMatrices v = viewMatrices(w.camera, kSize, kSize);
  const ShadowView fit = fitShadow(w, v, settings.shadowMapSize);
  CHECK(out.shadow.valid && fit.valid && out.shadow.texelWorld == fit.texelWorld);
  const int pole = int(w.objects.size()) - 1;
  CHECK(!boundsInView(v, worldBounds(w.findMesh(w.objects[pole].mesh)->bounds, w.objects[pole].world)));
  if (!out.shadow.valid) {
    return;
  }
  printf("shadow: a texel is %.4f across, the depth spans %.2f\n", fit.texelWorld, fit.depthSpan);

  const Scene scene = traceable(w);
  const double3 eye = w.camera.world.point(double3(0, 0, 0));
  const double3 toward = double3(-0.35, -0.5, 1.0) / std::sqrt(0.35 * 0.35 + 0.25 + 1.0);
  auto gpuMapped = [&](uint32_t x, uint32_t y, int c) {
    uint16_t h;
    memcpy(&h, &out.toneMapped.data[int((y * kSize + x) * 8 + c * 2)], 2);
    return double(reference::halfToFloat(h));
  };
  int litPlane = 0, lit = 0, shadowed = 0, byPole = 0, away = 0;
  double worstLitPlane = 0.0, worst = 0.0;
  for (uint32_t y = 2; y < kSize - 2; y += 5) {
    for (uint32_t x = 2; x < kSize - 2; x += 5) {
      const Ray ray = pixelRay(w.camera, kSize, kSize, x + 0.5, y + 0.5);
      const Hit hit = trace(scene, ray);
      if (hit.triangle < 0 || !interior(scene, w.camera, x, y, hit)) {
        continue;
      }
      const WorldTriangle &tri = scene.triangles[hit.triangle];
      const double3 p = ray.origin + ray.direction * hit.t;
      const double NoL = tri.normal.dot(toward);
      double visibility = 0.0;
      if (NoL > 0.0) {
        /* Deep: every point of the face within reach, seen from the sun, agrees. */
        const double reach = kDeepTexels * fit.texelWorld / NoL;
        const double3 t1 = (tri.b - tri.a) / std::sqrt((tri.b - tri.a).dot(tri.b - tri.a));
        const double3 t2 = tri.normal.cross(t1);
        int blocked = 0, open = 0;
        bool onTheFace = true;
        for (int j = -2; j <= 2 && onTheFace; j++) {
          for (int i = -2; i <= 2 && onTheFace; i++) {
            const double3 q = p + t1 * (reach * i / 2.0) + t2 * (reach * j / 2.0);
            onTheFace = onFace(scene, tri, q);
            (occluder(scene, q + tri.normal * 1e-6, toward) == -1 ? open : blocked)++;
          }
        }
        if (!onTheFace || (blocked > 0 && open > 0)) {
          continue;
        }
        visibility = open > 0 ? 1.0 : 0.0;
        if (visibility == 0.0) {
          shadowed++;
          byPole += occluder(scene, p + tri.normal * 1e-6, toward) == pole;
        }
        else {
          lit++;
        }
      }
      else {
        away++; /* faces turned from the sun get none of it either way */
      }
      const RenderObject &o = w.objects[tri.object];
      const double3 expected =
          reference::reinhard(reference::shade(w.lights, lut, o.material, p, tri.normal, eye, visibility), kExposure);
      for (int c = 0; c < 3; c++) {
        const double e = std::fabs(gpuMapped(x, y, c) - expected[c]);
        if (e > 1e-3 && e > worst) {
          printf("  pixel (%u, %u) object %u, sun %.0f, channel %d: GPU %.5f, C++ %.5f\n", x, y, o.id, visibility, c,
                 gpuMapped(x, y, c), expected[c]);
        }
        worst = e > worst ? e : worst;
        if (o.id == 1 && visibility == 1.0) {
          worstLitPlane = e > worstLitPlane ? e : worstLitPlane;
        }
      }
      litPlane += o.id == 1 && visibility == 1.0;
    }
  }
  printf("shadow: pixels deep in light %d (plane %d), in shadow %d (from the pole %d), facing away %d\n", lit, litPlane,
         shadowed, byPole, away);
  printf("shadow: worst %.2e; lit plane %.2e\n", worst, worstLitPlane);
  CHECK(litPlane >= 30 && shadowed >= 30 && byPole >= 30);
  CHECK(worst <= 2e-3);
  CHECK(worstLitPlane <= 1e-3); /* no acne */
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
  const bool hardware = argc > 2 && strcmp(argv[2], "hardware") == 0;
  if (!checkOk(gpu::loadLibraries(), "loading the GPU DLLs")) {
    return 1;
  }
  gpu::Device dev;
  const Status s = dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp, gpu::processDiskCache());
  if (hardware && (!s.ok() || dev.adapter().type == WGPUAdapterType_CPU)) {
    printf("no hardware adapter: %s\n", s.ok() ? dev.adapter().toString().c_str() : s.message());
    return 77;
  }
  if (!checkOk(s, "the device")) {
    return 1;
  }
  printf("%s on %s\n", which, dev.adapter().toString().c_str());
  {
    Renderer r(dev);
    if (!checkOk(r.init(), "the renderer")) {
      return 1;
    }
    if (strcmp(which, "lut") == 0) {
      testLut(r);
    }
    else if (strcmp(which, "main") == 0) {
      testMain(r);
    }
    else if (strcmp(which, "prepass") == 0) {
      testPrepass(r);
    }
    else if (strcmp(which, "shadow") == 0) {
      testShadow(r);
    }
    else if (!runIblCase(which, r) && !runPostCase(which, r) && !runRulesCase(which, r) &&
             !runCastRulesCase(which, r) && !runProgramCase(which, r) && !runFrameCase(which, r) &&
             !runAoCase(which, r) && !runFaceCase(which, r) && !runLinesCase(which, r) && !runCubeCase(which, r) &&
             !runCubeDrawsCase(which, r) &&
             !runAverageCase(which, r, hardware) && !runAreaCase(which, r) &&
             !runSoftCase(which, r, hardware) && !runTransparentCase(which, r) && !runSkyCase(which, r, hardware) &&
             !runScatterCase(which, r, hardware) && !runCachedCase(which, hardware)) {
      printf("usage: forgedcc_render_tests lut|main|prepass|shadow|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s|%s [warp|hardware]\n",
             kIblCases, kPostCases, kRulesCases, kCastRulesCases, kProgramCases, kFrameCases, kAoCases, kFaceCases,
             kLinesCases, kCubeCases, kCubeDrawsCases, kAverageCases, kAreaCases, kSoftCases, kTransparentCases,
             kSkyCases, kScatterCases, kCachedCases);
      return 1;
    }
  }
  checkOk(dev.takeErrors(), "uncaptured errors");
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
