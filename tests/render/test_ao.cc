/* render_ao_* (stage 3a of docs/plans/2026-12-17-renderer-pipeline-implementation.md): ambient occlusion.
 * - ao_plane: an open plane is 1, within 0.02, seen in perspective and orthographic, with the automatic radius; the
 *   texels within 8 of the picture's edge are recorded, not checked.
 * - ao_corner: a floor meeting a wall at a right angle, against cosine-weighted rays cast in C++, within 0.08, more
 *   than 3 texels from any edge, where the radius around the point is on the screen.
 * - ao_direct: the sun (shadowed), a point light and emission draw the same bytes with AO on as off, with no
 *   environment; the frame warns that AO can't show.
 * - ao_rod: a rod 3 pixels wide on a floor, against the rays, within 0.022 (thin parts are the design's known
 *   limit); the occlusion drawn, summed, is 0.5 to 1.5 times the rays'.
 * - ao_settings: a bad ao.radius or ao.strength is refused with AO off too; good ones with AO off draw today's bytes.
 * With FORGEDCC_RENDER_OUT set, ao_corner writes the test scene with AO off and on, to look at. */
#include "test_frame.h"

#include "harness.h"
#include "scene.h"
#include "solids.h"

#include "forgedcc/render/cache.h"
#include "forgedcc/render/output/files.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

using namespace forgedcc;
using namespace forgedcc::render;
using namespace rtest::solids;

namespace rtest {

namespace {

constexpr uint32_t kW = 192, kH = 144;
constexpr uint32_t kAoW = (kW + 1) / 2, kAoH = (kH + 1) / 2;
constexpr double kPi = 3.14159265358979323846;
/* The automatic radius's share of the drawn objects' diagonal. */
constexpr double kAoRadiusShare = 0.05;
/* ao_rod's bounds. The largest error measured on both adapters was 0.0179, while no occlusion at all would give
 * 0.0255, so the bound stays under that. The share of the rays' occlusion drawn was 1.05 on WARP and 1.01 on the
 * RTX 5050. */
constexpr double kRodTolerance = 0.022;
constexpr double kRodShareMin = 0.5, kRodShareMax = 1.5;
/* ao_plane's texels this near the picture's edge are recorded, not checked. */
constexpr uint32_t kEdge = 8;

/* Channel @p c (0 AO, 1 its depth) of texel (@p x, @p y) of the AO readback. */
float aoTexel(const gpu::Readback &b, uint32_t x, uint32_t y, int c)
{
  float v;
  memcpy(&v, b.data.data() + (size_t(y) * b.width + x) * 8 + size_t(c) * 4, 4);
  return v;
}

/* A world lit only by a white environment of radiance 1, with @p mesh drawn white, rough and not metal. */
RenderWorld environmentOnly(const RenderMesh &mesh)
{
  RenderWorld w;
  w.meshes.append(mesh);
  w.objects.append(object(1, mesh.id, Mat4d(), float3(0.8f, 0.8f, 0.8f), 0.0f, 0.9f));
  w.lights.sun.intensity = 0.0f;
  w.lights.environment.color = float3(1.0f, 1.0f, 1.0f);
  return w;
}

bool drawAo(Renderer &r, RenderCache &cache, const RenderWorld &w, float radius, FrameOutputs *out)
{
  FrameSettings fs;
  fs.width = kW;
  fs.height = kH;
  fs.ao.on = true;
  fs.ao.radius = radius;
  fs.outputs.ao = true;
  const bool ok = checkOk(r.render(cache, w, fs, out), "a frame with AO");
  return ok && out->ao.width == kAoW && out->ao.height == kAoH && out->ao.data.size() == size_t(kAoW) * kAoH * 8;
}

/* A box, as for the slab test. */
struct Box {
  double3 lo, hi;
};

/* The distance along @p ray to the nearest of @p boxes, or infinity. */
double hitBoxes(const Ray &ray, const std::vector<Box> &boxes)
{
  double best = INFINITY;
  for (const Box &b : boxes) {
    double t0 = 1e-9, t1 = INFINITY;
    for (int a = 0; a < 3; a++) {
      const double inv = 1.0 / ray.direction[a];
      double ta = (b.lo[a] - ray.origin[a]) * inv, tb = (b.hi[a] - ray.origin[a]) * inv;
      if (ta > tb) {
        std::swap(ta, tb);
      }
      t0 = std::max(t0, ta);
      t1 = std::min(t1, tb);
    }
    if (t0 <= t1) {
      best = std::min(best, t0);
    }
  }
  return best;
}

/*
 * AO at @p p on a floor facing +z, from cosine-weighted rays (48 × 48, stratified): one minus the mean of the
 * falloff GTAO uses, 1 − (l / R)² for a hit at distance l < R. And in @p hard, one minus the share of rays that hit
 * within R, for the record.
 */
double castAo(const double3 &p, const std::vector<Box> &occluders, double radius, double *hard)
{
  constexpr int kSide = 48;
  double occluded = 0.0, within = 0.0;
  for (int i = 0; i < kSide; i++) {
    for (int j = 0; j < kSide; j++) {
      const double u = (i + 0.5) / kSide, phi = 2.0 * kPi * (j + 0.5) / kSide, s = std::sqrt(u);
      const Ray ray{p, double3(s * std::cos(phi), s * std::sin(phi), std::sqrt(1.0 - u))};
      const double l = hitBoxes(ray, occluders);
      if (l < radius) {
        occluded += 1.0 - (l / radius) * (l / radius);
        within += 1.0;
      }
    }
  }
  *hard = 1.0 - within / (kSide * kSide);
  return 1.0 - occluded / (kSide * kSide);
}

/* For each AO texel: 1 where the ray through its pixel meets the floor (z = 0) before any of @p occluders, else 0;
 * the floor's point in @p at. */
std::vector<char> floorTexels(const RenderCamera &cam, const std::vector<Box> &occluders, std::vector<double3> *at)
{
  std::vector<char> floor(size_t(kAoW) * kAoH, 0);
  at->assign(floor.size(), double3());
  for (uint32_t y = 0; y < kAoH; y++) {
    for (uint32_t x = 0; x < kAoW; x++) {
      const Ray ray = pixelRay(cam, kW, kH, 2.0 * x + 0.5, 2.0 * y + 0.5);
      const double t = ray.direction[2] < 0 ? -ray.origin[2] / ray.direction[2] : INFINITY;
      const double3 p = ray.origin + ray.direction * t;
      const bool onFloor = std::isfinite(t) && std::fabs(p[0]) < 4.0 && p[1] > -4.0 && p[1] < 8.0 &&
                           t < hitBoxes(ray, occluders);
      floor[y * kAoW + x] = onFloor ? 1 : 0;
      (*at)[y * kAoW + x] = p;
    }
  }
  return floor;
}

/* Whether every texel within @p margin of (x, y) is on the floor, and inside the texture. */
bool awayFromEdges(const std::vector<char> &floor, uint32_t x, uint32_t y, int margin)
{
  if (int(x) < margin || int(y) < margin || int(x) + margin >= int(kAoW) || int(y) + margin >= int(kAoH)) {
    return false;
  }
  for (int dy = -margin; dy <= margin; dy++) {
    for (int dx = -margin; dx <= margin; dx++) {
      if (!floor[(y + dy) * kAoW + x + dx]) {
        return false;
      }
    }
  }
  return true;
}

struct Errors {
  double worst = 0.0, sum = 0.0, worstHard = 0.0;
  /* The darkest texel compared, as drawn and as cast. */
  double darkestGot = 1.0, darkestExpected = 1.0;
  /* The occlusion (1 - AO) summed over the texels compared, as drawn and as cast. */
  double occludedGot = 0.0, occludedExpected = 0.0;
  int count = 0;
};

/* AO on the floor against castAo, away from edges, in the view from @p eye to @p target. */
Errors compareFloor(Renderer &r, RenderCache &cache, RenderWorld &w, const std::vector<Box> &occluders, double radius,
                    const double3 &eye, const double3 &target, double maxX, FrameOutputs *out)
{
  Errors e;
  w.camera.world = lookAt(eye, target, double3(0, 0, 1));
  w.camera.fovY = 0.8;
  if (!drawAo(r, cache, w, float(radius), out)) {
    CHECK(false);
    return e;
  }
  std::vector<double3> at;
  const std::vector<char> floor = floorTexels(w.camera, occluders, &at);
  for (uint32_t y = 0; y < kAoH; y++) {
    for (uint32_t x = 0; x < kAoW; x++) {
      if (!awayFromEdges(floor, x, y, 3) || std::fabs(at[y * kAoW + x][0]) > maxX) {
        continue;
      }
      double hard;
      const double expected = castAo(at[y * kAoW + x], occluders, radius, &hard);
      const double got = aoTexel(out->ao, x, y, 0), d = std::fabs(got - expected);
      e.worst = std::max(e.worst, d);
      e.worstHard = std::max(e.worstHard, std::fabs(got - hard));
      e.sum += d;
      e.darkestGot = std::min(e.darkestGot, got);
      e.darkestExpected = std::min(e.darkestExpected, expected);
      e.occludedGot += 1.0 - got;
      e.occludedExpected += 1.0 - expected;
      e.count++;
    }
  }
  return e;
}

void testPlane(Renderer &r)
{
  RenderCache cache(r.device());
  /* Large enough that its edges are out of view: texels beside an edge are compared in ao_corner. */
  RenderWorld w =
      environmentOnly(meshOf(1, {{{-100, -100, 0}, {100, -100, 0}, {100, 100, 0}, {-100, 100, 0}}}, {0, 0, -1}));
  const double diagonal = std::sqrt(200.0 * 200.0 * 2.0);
  for (int ortho = 0; ortho < 2; ortho++) {
    w.camera.world = lookAt(double3(0, -6, 4), double3(0, 0, 0), double3(0, 0, 1));
    w.camera.projection = ortho ? Projection::Orthographic : Projection::Perspective;
    w.camera.orthoHeight = 6.0;
    FrameOutputs out;
    if (!drawAo(r, cache, w, 0.0f, &out)) {
      CHECK(false);
      return;
    }
    /* Texels within 8 of the picture's edge are recorded apart: many of their samples fall off the screen. */
    double worst = 0.0, border = 0.0;
    int drawn = 0;
    for (uint32_t y = 0; y < kAoH; y++) {
      for (uint32_t x = 0; x < kAoW; x++) {
        if (aoTexel(out.ao, x, y, 1) > 0.0f) {
          const double e = std::fabs(1.0 - aoTexel(out.ao, x, y, 0));
          const bool inside = x >= kEdge && y >= kEdge && x + kEdge < kAoW && y + kEdge < kAoH;
          (inside ? worst : border) = std::max(inside ? worst : border, e);
          drawn++;
        }
      }
    }
    printf("open plane, %s: radius %.4f (5%% of the diagonal is %.4f); %d texels, the largest error %.4f, %.4f near the "
           "picture's edge\n",
           ortho ? "orthographic" : "perspective", double(out.aoRadius), kAoRadiusShare * diagonal, drawn, worst,
           border);
    CHECK(std::fabs(out.aoRadius - kAoRadiusShare * diagonal) < 1e-3 && drawn > 1000 && worst <= 0.02);
    bool passes = false;
    for (const char *p : out.passes) {
      passes = passes || strcmp(p, "ao_blur") == 0;
    }
    CHECK(passes);
  }
}

void testCorner(Renderer &r)
{
  RenderCache cache(r.device());
  const std::vector<Polygon> floorAndWall = {{{-4, -4, 0}, {4, -4, 0}, {4, 8, 0}, {-4, 8, 0}},
                                             {{-4, 0, 0}, {4, 0, 0}, {4, 0, 3}, {-4, 0, 3}}};
  /* The wall faces +y; the floor in front of it is the part that's compared. */
  RenderWorld w = environmentOnly(meshOf(1, floorAndWall, {0, -1, -1}));
  const std::vector<Box> wall = {{double3(-4, -0.001, 0), double3(4, 0.0, 3)}};
  FrameOutputs out;
  const Errors e = compareFloor(r, cache, w, wall, 1.0, double3(0, 4, 2.5), double3(0, 0.8, 0), 1.2, &out);
  printf("corner: %d texels compared; the largest error %.4f, the mean %.4f (against hits within the radius: the "
         "largest %.4f)\n",
         e.count, e.worst, e.count ? e.sum / e.count : 0.0, e.worstHard);
  CHECK(e.count > 500 && e.worst <= 0.08);

  if (const char *keep = getenv("FORGEDCC_RENDER_OUT")) {
    RenderWorld scene = makeScene();
    scene.lights.environment.color = float3(0.6f, 0.65f, 0.75f);
    scene.lights.sun.shadowed = true;
    for (int on = 0; on < 2; on++) {
      FrameSettings fs;
      fs.width = 640;
      fs.height = 480;
      fs.ao.on = on == 1;
      FrameOutputs shown;
      if (checkOk(r.render(cache, scene, fs, &shown), "the scene to look at")) {
        const std::string path = std::string(keep) + (on ? "/render-ao-on.png" : "/render-ao-off.png");
        checkOk(output::writeDisplay(path.c_str(), shown.display), "its PNG");
      }
    }
  }
}

void testDirect(Renderer &r)
{
  RenderCache cache(r.device());
  RenderWorld w = makeScene();
  w.lights.sun.shadowed = true;
  w.lights.environment.intensity = 0.0f;
  w.objects[1].material.emission = float3(0.5f, 0.2f, 0.1f);
  FrameOutputs off, on;
  FrameSettings fs;
  fs.width = kW;
  fs.height = kH;
  if (!checkOk(r.render(cache, w, fs, &off), "AO off")) {
    return;
  }
  fs.ao.on = true;
  if (!checkOk(r.render(cache, w, fs, &on), "AO on")) {
    return;
  }
  const bool same = off.display.data.size() == on.display.data.size() &&
                    memcmp(off.display.data.data(), on.display.data.data(), off.display.data.size()) == 0 &&
                    off.toneMapped.data.size() == on.toneMapped.data.size() &&
                    memcmp(off.toneMapped.data.data(), on.toneMapped.data.data(), off.toneMapped.data.size()) == 0;
  bool warned = false;
  for (const auto &p : on.problems) {
    warned = warned || strstr(p.c_str(), "environment light is too weak") != nullptr;
  }
  printf("sun, point light and emission with no environment: AO on draws %s bytes; passes:", same ? "the same" : "other");
  for (const char *p : on.passes) {
    printf(" %s", p);
  }
  printf("; warned: %s\n", warned ? "yes" : "no");
  CHECK(same && warned && off.problems.size() == 0);
}

void testRod(Renderer &r)
{
  RenderCache cache(r.device());
  /* 0.1 wide, about 3 pixels from here; 1.5 high. */
  const double a = 0.05, h = 1.5;
  const std::vector<Polygon> floor = {{{-4, -4, 0}, {4, -4, 0}, {4, 8, 0}, {-4, 8, 0}}};
  RenderWorld w = environmentOnly(meshOf(1, floor, {0, 0, -1}));
  w.meshes.append(meshOf(2, box({a, a, h / 2}), {0, 0, 0}));
  w.objects.append(object(2, 2, Mat4d::translation(double3(0, 0, h / 2)), float3(0.8f, 0.8f, 0.8f), 0.0f, 0.9f));
  const std::vector<Box> rod = {{double3(-a, -a, 0), double3(a, a, h)}};
  FrameOutputs out;
  const Errors e = compareFloor(r, cache, w, rod, 0.5, double3(0, -5, 3), double3(0, 0, 0.5), 4.0, &out);
  const double share = e.occludedExpected > 0.0 ? e.occludedGot / e.occludedExpected : 0.0;
  printf("rod 3 pixels wide: %d texels compared; the largest error %.4f, the mean %.4f; the darkest %.4f, cast %.4f; "
         "%.2f of the cast occlusion drawn\n",
         e.count, e.worst, e.count ? e.sum / e.count : 0.0, e.darkestGot, e.darkestExpected, share);
  CHECK(e.count > 500 && e.worst <= kRodTolerance);
  /* It occludes, and about as much as the rays: none would leave the share 0. */
  CHECK(share >= kRodShareMin && share <= kRodShareMax);
}

void testSettings(Renderer &r)
{
  RenderCache cache(r.device());
  const RenderWorld w = makeScene();
  FrameSettings fs;
  fs.width = kW;
  fs.height = kH;
  FrameOutputs plain, set, refused;
  if (!checkOk(r.render(cache, w, fs, &plain), "default settings")) {
    return;
  }
  /* Off, with values of its own: the same picture. */
  fs.ao.radius = 3.0f;
  fs.ao.strength = 0.5f;
  if (!checkOk(r.render(cache, w, fs, &set), "AO off with a radius and strength")) {
    return;
  }
  const bool same = plain.display.data.size() == set.display.data.size() &&
                    memcmp(plain.display.data.data(), set.display.data.data(), plain.display.data.size()) == 0;
  printf("AO off with a radius of 3 and a strength of 0.5: %s bytes\n", same ? "the same" : "other");
  CHECK(same && set.aoRadius == 0.0f);
  /* Off, with bad values: refused all the same. */
  fs.ao.strength = 2.0f;
  const coredcc::Status strong = r.render(cache, w, fs, &refused);
  fs.ao.strength = 1.0f;
  fs.ao.radius = std::numeric_limits<float>::quiet_NaN();
  const coredcc::Status nan = r.render(cache, w, fs, &refused);
  fs.ao.radius = -1.0f;
  const coredcc::Status negative = r.render(cache, w, fs, &refused);
  printf("AO off, strength 2: %s\nAO off, radius NaN: %s\nAO off, radius -1: %s\n", strong.message(),
         nan.message(), negative.message());
  CHECK(!strong.ok() && strstr(strong.message(), "ao.strength") != nullptr);
  CHECK(!nan.ok() && strstr(nan.message(), "ao.radius") != nullptr);
  CHECK(!negative.ok() && strstr(negative.message(), "ao.radius") != nullptr);
}

} // namespace

bool runAoCase(const char *which, Renderer &r)
{
  if (strcmp(which, "ao_plane") == 0) {
    testPlane(r);
  }
  else if (strcmp(which, "ao_corner") == 0) {
    testCorner(r);
  }
  else if (strcmp(which, "ao_direct") == 0) {
    testDirect(r);
  }
  else if (strcmp(which, "ao_rod") == 0) {
    testRod(r);
  }
  else if (strcmp(which, "ao_settings") == 0) {
    testSettings(r);
  }
  else {
    return false;
  }
  return true;
}

} // namespace rtest
