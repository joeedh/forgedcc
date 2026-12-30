/* Soft shadows against integration in C++ (area_reference.h; see
 * docs/renderer/shadows.md).
 *
 * A pixel's error is the mean radiance's difference from the integral over the light, blocked by the scene's boxes,
 * as a share of the light that would be there without a shadow. That is what experiment 2's table holds, and a test's
 * limit is 1.3 times its value for the surface and the samples.
 * - soft_panel: a floor behind a post, lit by a 2 × 2 m panel; matt (32 samples) and metal (64) at two roughnesses, three with
 *   the low post.
 * - soft_low: the same panel low over the floor, 16 samples for the plastic and 64 for the metal, whose errors are largest.
 * - soft_contact: a cube hanging under a panel: its sides lit, the ground dark beneath it.
 * - soft_fit: a small part under a panel whose points lie on both sides of 1.5 r, the cubes fitted and plain (claim 6).
 * - soft_many: a blocked and an open panel over a dull metal floor and a glossy plastic one (claim 7).
 * - soft_near: a panel 1 cm over a floor: no dark pixel around it.
 * - soft_spot: a spot with a radius: the cone's edge and the shadow in it.
 * - soft_leak: walls turned away from the light's centre that still see part of it, where one sample leaks. */
#include "test_soft.h"

#include "area_reference.h"
#include "harness.h"
#include "test_area.h"

#include "forgedcc/render/testing/meshes.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <vector>

namespace rtest {

using namespace forgedcc::render;
using area::dark;
using area::panel;

namespace soft {

bool draw(Renderer &r, const RenderWorld &w, uint32_t size, uint32_t samples, FrameOutputs *out, const char *label,
          uint32_t cubeSize)
{
  RenderCache cache(r.device());
  FrameSettings s;
  s.width = s.height = size;
  s.samples = 1;
  s.accumulate = samples;
  s.toneMap = ToneMap::Plain;
  s.pointShadowSize = cubeSize;
  bool mean = false;
  for (const PointLight &p : w.lights.points) {
    mean = mean || (samples > 1 && p.soft());
  }
  (mean ? s.outputs.radianceMean : samples > 1 ? s.outputs.radianceSum : s.outputs.radiance) = true;
  if (!checkOk(r.render(cache, w, s, out), "rendering")) {
    return false;
  }
  if (!mean && samples == 1) {
    out->radianceMean = out->radiance;
  }
  const char *dir = getenv("FORGEDCC_TEST_OUT");
  if (dir != nullptr && label != nullptr) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, label);
    writePpm(path, out->display);
  }
  return out->radianceMean.data.size() + out->radianceSum.data.size() > 0;
}

} // namespace soft

namespace {

constexpr uint32_t kImage = 128;

/* A scene of a floor (object 1) and boxes, which the reference knows as area::Box. */
struct Boxes {
  RenderWorld world;
  std::vector<area::Box> boxes;

  void floor(float half)
  {
    world.meshes.append(testing::makePlane(1, half, half));
    world.objects.append(object(1, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.5f));
  }
  void box(const double3 &centre, const double3 &half)
  {
    const uint32_t id = uint32_t(world.objects.size()) + 10; /* not scene.h's kSphere */
    world.meshes.append(testing::makeBox(id, float3(float(half[0]), float(half[1]), float(half[2]))));
    const Mat4d at = Mat4d::translation(centre);
    world.objects.append(object(id, id, at, float3(0.5f, 0.5f, 0.5f), 0.0f, 0.5f));
    area::Box b;
    at.inverted(&b.toBox);
    b.half = half;
    boxes.push_back(b);
  }
  void light(const PointLight &l)
  {
    world.lights.points.append(l);
    world.lights.points.last().shadowed = true;
  }
  void surface(float color, float metallic, float roughness)
  {
    for (RenderObject &o : world.objects) {
      o.material.baseColor = float3(color, color, color);
      o.material.metallic = metallic;
      o.material.roughness = roughness;
    }
  }
};

struct Errors {
  double sum = 0.0, signedSum = 0.0, worst = 0.0;
  /* The same without the error that the formula has in an open light: against the open picture, darkened as the
   * integral is. And the open picture's own. */
  double shadowSum = 0.0, shadowWorst = 0.0, openSum = 0.0;
  int points = 0, partly = 0, dark = 0;
  /* The most light, as a share, where the integral has none. */
  double leak = 0.0;

  double rms() const
  {
    return points > 0 ? std::sqrt(sum / points) : 0.0;
  }
  double shadowRms() const
  {
    return points > 0 ? std::sqrt(shadowSum / points) : 0.0;
  }
  void add(const Errors &o)
  {
    sum += o.sum;
    signedSum += o.signedSum;
    worst = std::fmax(worst, o.worst);
    shadowSum += o.shadowSum;
    shadowWorst = std::fmax(shadowWorst, o.shadowWorst);
    openSum += o.openSum;
    points += o.points;
    partly += o.partly;
    dark += o.dark;
    leak = std::fmax(leak, o.leak);
  }
};

/* The integrals of a case, by where, towards what light and how rough: a case draws the same points with other finishes and
 * other sample counts. runSoftCase() empties it, since the boxes aren't in the key. */
std::map<std::array<double, 11>, area::Reflected> integrals;
/* Seconds of a case that went into the integrals and the pictures. */
double integrating = 0.0, drawing = 0.0;

double now()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/* The light at @p point with and without the boxes: what @p material of a gray color reflects. */
void truth(const Boxes &s, const double3 &point, const double3 &n, const RenderMaterial &material, double *seen,
           double *whole)
{
  const double3 eye = s.world.camera.world.point(double3(0, 0, 0));
  *seen = *whole = 0.0;
  for (const PointLight &l : s.world.lights.points) {
    const std::array<double, 11> key = {point[0], point[1], point[2], n[0], n[1], n[2], l.position[0], l.position[1],
                                        l.position[2], eye[2], material.roughness};
    auto at = integrals.find(key);
    if (at == integrals.end()) {
      const double start = now();
      at = integrals.emplace(key, area::integrate(l, point, n, eye, material.roughness, 24, 1024, s.boxes)).first;
      integrating += now() - start;
    }
    const area::Reflected &r = at->second;
    const int k = material.metallic > 0.5f ? 1 : 0;
    const double albedo = material.metallic > 0.5f ? 0.0 : material.baseColor[0];
    const double f0 = material.metallic > 0.5f ? material.baseColor[0] : 1.0;
    *seen += l.intensity * (albedo * r.seenDiffuse + f0 * r.seenHighlight[k]);
    *whole += l.intensity * (albedo * r.diffuse + f0 * r.highlight[k]);
  }
}

/* A picture of @p s, and one in which its lights cast no shadow, at no more than @p openSamples. With fewer than the first,
 * the two look at other places in a pixel, and "the shadow's alone" also holds what the light differs between them. */
struct Pictures {
  FrameOutputs out, open;

  bool draw(Renderer &r, const Boxes &s, uint32_t samples, const char *label = nullptr, uint32_t cubeSize = 512,
            uint32_t openSamples = 8)
  {
    RenderWorld without = s.world;
    for (PointLight &l : without.lights.points) {
      l.shadowed = false;
    }
    const double start = now();
    const bool ok = soft::draw(r, s.world, kImage, samples, &out, label, cubeSize) &&
                    soft::draw(r, without, kImage, std::min(samples, openSamples), &open);
    drawing += now() - start;
    return ok;
  }
  /* The open picture's radiance: a sum, unlike the other's. */
  double openAt(uint32_t x, uint32_t y) const
  {
    if (open.radianceSum.data.size() == 0) {
      return halfAt(open.radianceMean, x, y, 0);
    }
    float v;
    memcpy(&v, &open.radianceSum.data[int((y * kImage + x) * 16)], 4);
    return double(v) / open.samples;
  }
};

/* Whether the pixel's corners and a pixel around it see what its centre sees: the same face. */
bool onOneFace(const Scene &scene, const RenderCamera &camera, uint32_t x, uint32_t y, const Hit &centre)
{
  for (int k = 0; k < 4; k++) {
    const Hit o = trace(scene, pixelRay(camera, kImage, kImage, x + (k & 1 ? 1.5 : -0.5), y + (k & 2 ? 1.5 : -0.5)));
    if (o.triangle < 0 || scene.triangles[o.triangle].object != scene.triangles[centre.triangle].object ||
        scene.triangles[o.triangle].normal.dot(scene.triangles[centre.triangle].normal) < 0.999) {
      return false;
    }
  }
  return true;
}

/* The picture against the integral, the mean over 2 × 2 points of a pixel, at every @p step-th pixel that lies on one
 * face. @p judged picks the points by position and normal; points that would get less than @p least of the brightest
 * one's light are left out, since the error is a share of it. */
template <typename Judged>
Errors compare(const Boxes &s, const Pictures &drawn, uint32_t step, double least, Judged judged)
{
  struct Point {
    uint32_t x, y;
    double seen, whole;
  };
  std::vector<Point> points;
  double most = 0.0;
  const Scene scene = traceable(s.world);
  const RenderCamera &camera = s.world.camera;
  for (uint32_t y = step / 2; y < kImage; y += step) {
    for (uint32_t x = step / 2; x < kImage; x += step) {
      const Ray ray = pixelRay(camera, kImage, kImage, x + 0.5, y + 0.5);
      const Hit h = trace(scene, ray);
      if (h.triangle < 0 || !onOneFace(scene, camera, x, y, h)) {
        continue;
      }
      const WorldTriangle &t = scene.triangles[h.triangle];
      const double3 middle = ray.origin + ray.direction * h.t;
      if (!judged(middle, t.normal)) {
        continue;
      }
      Point p{x, y, 0.0, 0.0};
      for (int k = 0; k < 4; k++) {
        const Ray sub = pixelRay(camera, kImage, kImage, x + (k & 1 ? 0.75 : 0.25), y + (k & 2 ? 0.75 : 0.25));
        const double far = (middle - sub.origin).dot(t.normal) / sub.direction.dot(t.normal);
        double seen, whole;
        truth(s, sub.origin + sub.direction * far, t.normal, s.world.objects[t.object].material, &seen, &whole);
        p.seen += 0.25 * seen;
        p.whole += 0.25 * whole;
      }
      most = std::fmax(most, p.whole);
      points.push_back(p);
    }
  }
  Errors e;
  for (const Point &p : points) {
    if (!(p.whole > least * most)) {
      continue;
    }
    const double got = halfAt(drawn.out.radianceMean, p.x, p.y, 0), open = drawn.openAt(p.x, p.y);
    const double error = (got - p.seen) / p.whole, shadow = (got - open * (p.seen / p.whole)) / p.whole;
    e.points++;
    e.partly += p.seen > 0.02 * p.whole && p.seen < 0.98 * p.whole;
    if (p.seen < 1e-4 * p.whole) {
      e.dark++;
      e.leak = std::fmax(e.leak, error);
    }
    e.sum += error * error;
    e.signedSum += error;
    e.worst = std::fmax(e.worst, std::fabs(error));
    e.shadowSum += shadow * shadow;
    e.shadowWorst = std::fmax(e.shadowWorst, std::fabs(shadow));
    e.openSum += (open / p.whole - 1.0) * (open / p.whole - 1.0);
  }
  return e;
}

void report(const char *what, const Errors &e)
{
  const double n = e.points > 0 ? e.points : 1;
  printf("%s: rms %.4f, worst %.3f, mean %+.4f; the shadow's alone %.4f, worst %.3f; open %.4f; %d points, %d in half "
         "shadow, %d dark (at most %.4f left)\n",
         what, e.rms(), e.worst, e.signedSum / n, e.shadowRms(), e.shadowWorst, std::sqrt(e.openSum / n), e.points,
         e.partly, e.dark, e.leak);
}

/* Surfaces of experiment 2's table, with its error at 64 samples. Its third, a dark plastic, is left out: light adds up, and
 * the shader is one for all, so its picture is a weighted sum of these two, one nearly all diffuse and one all highlight. */
struct Finish {
  const char *name;
  float color, metallic;
  double error;
};
const Finish kFinishes[] = {{"plastic", 0.5f, 0.0f, 0.052}, {"metal", 1.0f, 1.0f, 0.068}};
constexpr double kMargin = 1.3;

/* A 2 × 2 m panel across from the camera, a post in front of it, and the floor between, which reflects both. */
Boxes post()
{
  Boxes s;
  s.world = dark(double3(0.3, -4.0, 1.8), double3(0, 0.2, 0), 0.5);
  s.floor(8.0f);
  s.box(double3(0, 1.2, 1.0), double3(0.15, 0.15, 1.0));
  s.light(panel(LightShape::Rectangle, double3(0, 3.0, 1.6), double3(0, 0, 0.4), 1.0, 1.0, 3.0f));
  return s;
}

/* The same seen and lit from higher up, where the formula itself is exact enough to be judged with the shadow. */
Boxes highPost()
{
  Boxes s;
  s.world = dark(double3(0.3, -3.2, 3.6), double3(0, 0.1, 0), 0.5);
  s.floor(8.0f);
  s.box(double3(0, 1.1, 1.2), double3(0.15, 0.15, 1.2));
  s.light(panel(LightShape::Rectangle, double3(0, 2.6, 3.0), double3(0, 0, 0.2), 1.0, 1.0, 3.0f));
  return s;
}

/* The panel 0.35 m over the floor, with a low block beside its middle. */
Boxes low()
{
  Boxes s;
  s.world = dark(double3(0.0, -4.0, 2.5), double3(0, 0, 0), 0.7);
  s.floor(8.0f);
  s.box(double3(0.2, -0.1, 0.1), double3(0.25, 0.2, 0.1));
  s.light(panel(LightShape::Rectangle, double3(0, 0, 0.6), double3(0, 0, 0), 1.0, 1.0, 3.0f));
  return s;
}

const std::vector<float> kRoughnesses = {0.05f, 0.2f, 0.55f};

/* @p whole also judges the error with the formula's own in it, not just the shadow's. */
void surfaces(Renderer &r, const char *what, Boxes (*make)(), uint32_t samples, double times, bool whole = true,
              bool plastic = true, const std::vector<float> &roughnesses = kRoughnesses, bool metal = true)
{
  for (const Finish &f : kFinishes) {
    if (f.metallic < 0.5f ? !plastic : !metal) {
      continue;
    }
    Errors all;
    for (float rough : roughnesses) {
      Boxes s = make();
      s.surface(f.color, f.metallic, rough);
      Pictures out;
      char label[96];
      snprintf(label, sizeof(label), "%s_%s_%g_%u", what, f.name, double(rough), samples);
      if (!out.draw(r, s, samples, label, 256)) {
        return;
      }
      /* Near the reflection's place, so that a share of next to nothing doesn't count. */
      const Errors e = compare(s, out, 7, 0.05, [](const double3 &p, const double3 &n) {
        return n[2] > 0.9 && p[2] < 0.01 && std::fabs(p[0]) < 1.2 && std::fabs(p[1]) < 1.2;
      });
      char line[128];
      snprintf(line, sizeof(line), "%s, %s, roughness %.2f, %u samples", what, f.name, double(rough), samples);
      report(line, e);
      all.add(e);
    }
    char line[128];
    snprintf(line, sizeof(line), "%s, %s, all, %u samples", what, f.name, samples);
    report(line, all);
    CHECK(all.points >= 150 && all.partly >= 10);
    CHECK(all.shadowRms() <= kMargin * f.error * times);
    CHECK(!whole || all.rms() <= kMargin * f.error * times);
  }
}

void testContact(Renderer &r)
{
  Boxes s;
  s.world = dark(double3(1.6, -3.0, 0.75), double3(0, 0, 0.35), 0.5);
  s.floor(6.0f);
  s.box(double3(0, 0, 0.6), double3(0.4, 0.4, 0.4));
  s.light(panel(LightShape::Rectangle, double3(0, 0, 2.2), double3(0, 0, 0), 1.0, 1.0, 3.0f));
  s.surface(0.5f, 0.0f, 0.5f);
  Pictures out;
  if (!out.draw(r, s, 64, "contact")) {
    return;
  }
  const Errors sides = compare(s, out, 3, 0.05, [](const double3 &, const double3 &n) { return std::fabs(n[2]) < 0.1; });
  const Errors under = compare(s, out, 3, 0.05, [](const double3 &p, const double3 &n) {
    return n[2] > 0.9 && p[2] < 0.01 && std::fabs(p[0]) < 0.15 && std::fabs(p[1]) < 0.15;
  });
  const Errors ground = compare(s, out, 3, 0.05, [](const double3 &p, const double3 &n) { return n[2] > 0.9 && p[2] < 0.01; });
  report("the cube's sides", sides);
  report("the ground under it", under);
  report("the ground", ground);
  CHECK(sides.points >= 100 && under.points >= 10 && ground.points >= 200 && ground.partly >= 50);
  CHECK(sides.rms() <= kMargin * 0.052 && ground.rms() <= kMargin * 0.052);
  CHECK(under.dark >= 5 && under.leak <= 0.02);
}

void testFit(Renderer &r)
{
  Boxes s;
  s.world = dark(double3(0.5, -0.9, 0.7), double3(0, 0, 0.05), 0.45);
  s.floor(0.35f);
  s.box(double3(0.05, 0, 0.1), double3(0.06, 0.06, 0.1));
  s.box(double3(-0.15, 0.05, 0.04), double3(0.03, 0.08, 0.04));
  /* The casters' half diagonal is 0.5: the panel's points lie 0.5 to 0.95 from their middle. */
  s.light(panel(LightShape::Rectangle, double3(0.4, 0.25, 0.62), double3(0, 0, 0.1), 0.35, 0.35, 3.0f));
  s.surface(0.5f, 0.0f, 0.5f);
  Bounds3d casters;
  for (const RenderObject &o : s.world.objects) {
    const Bounds3d b = worldBounds(s.world.findMesh(o.mesh)->bounds, o.world);
    casters.add(b.min);
    casters.add(b.max);
  }
  int fitted = 0;
  for (uint32_t i = 0; i < 32; i++) {
    fitted += fitCube(lightPlace(s.world.lights.points[0], 0, i).position, casters).fitted;
  }
  printf("of 32 points %d get a fitted cube\n", fitted);
  CHECK(fitted >= 5 && fitted <= 27);
  for (bool fit : {true, false}) {
    r.tuning.fitCubes = fit;
    Pictures out;
    const bool drawn = out.draw(r, s, 32, fit ? "fit_on" : "fit_off");
    r.tuning.fitCubes = true;
    if (!drawn) {
      return;
    }
    const Errors e = compare(s, out, 3, 0.05, [](const double3 &, const double3 &) { return true; });
    report(fit ? "each sample its own fit" : "plain cubes", e);
    CHECK(e.points >= 500 && e.partly >= 100 && e.rms() <= kMargin * 0.052);
  }
}

void testMany(Renderer &r)
{
  /* The metal, which reflects both. How a plastic adds up is soft_panel's. */
  for (const Finish &f : {kFinishes[1]}) {
    Errors all;
    for (float rough : {0.5f}) {
      Boxes s = highPost();
      /* An open panel beside the blocked one; both are reflected in the same floor. */
      s.light(panel(LightShape::Rectangle, double3(1.9, 2.3, 2.8), double3(0.3, 0, 0.2), 0.7, 0.7, 4.0f));
      s.surface(f.color, f.metallic, rough);
      Pictures out;
      if (!out.draw(r, s, 32, "many", 256)) {
        return;
      }
      const Errors e = compare(s, out, 4, 0.05, [](const double3 &p, const double3 &n) {
        return n[2] > 0.9 && p[2] < 0.01 && std::fabs(p[0]) < 1.2 && std::fabs(p[1]) < 1.2;
      });
      char line[96];
      snprintf(line, sizeof(line), "two panels, %s, roughness %.1f", f.name, double(rough));
      report(line, e);
      all.add(e);
    }
    char line[96];
    snprintf(line, sizeof(line), "two panels, %s, all", f.name);
    report(line, all);
    CHECK(all.points >= 300 && all.partly >= 100);
    CHECK(all.rms() <= kMargin * f.error && all.shadowRms() <= kMargin * f.error);
  }
}

void testNear(Renderer &r)
{
  for (uint32_t samples : {2u, 16u, 64u}) {
    Boxes s;
    s.world = dark(double3(0.0, -1.2, 1.2), double3(0, 0, 0), 0.6);
    s.floor(3.0f);
    /* A block that touches the panel's front edge, higher than it. */
    s.box(double3(0, -0.225, 0.05), double3(0.08, 0.02, 0.05));
    s.light(panel(LightShape::Rectangle, double3(0, 0, 0.01), double3(0, 0, 0), 0.2, 0.2, 3.0f));
    s.surface(0.5f, 0.0f, 0.5f);
    Pictures out;
    /* So near the panel the light changes much within a pixel: both pictures need the same samples. */
    if (!out.draw(r, s, samples, samples == 64 ? "near" : nullptr, 512, samples)) {
      return;
    }
    const Errors e = compare(s, out, 3, 0.02, [](const double3 &, const double3 &n) { return n[2] > 0.9; });
    /* Any lit pixel of the floor that is black, or under half its light. */
    int black = 0, bad = 0, dim = 0, lit = 0;
    const Scene scene = traceable(s.world);
    for (uint32_t y = 0; y < kImage; y++) {
      for (uint32_t x = 0; x < kImage; x++) {
        const double3 p = area::onFloor(s.world, kImage, x + 0.5, y + 0.5);
        const double v = halfAt(out.out.radianceMean, x, y, 0);
        bad += !(v >= 0.0 && v < 4.0);
        if (std::fabs(p[0]) > 0.6 || std::fabs(p[1]) > 0.6) {
          continue;
        }
        double seen, whole;
        const Hit h = trace(scene, pixelRay(s.world.camera, kImage, kImage, x + 0.5, y + 0.5));
        if ((x + y) % 11 == 0 && h.triangle >= 0 && h.triangle < 2 && onOneFace(scene, s.world.camera, x, y, h)) {
          truth(s, p, double3(0, 0, 1), s.world.objects[0].material, &seen, &whole);
          lit += seen > 1e-3;
          black += seen > 1e-3 && v <= 0.0;
          dim += seen > 1e-3 && v < 0.5 * seen;
        }
      }
    }
    char line[64];
    snprintf(line, sizeof(line), "a panel 1 cm over the floor, %u samples", samples);
    report(line, e);
    printf("  %d lit pixels looked at: %d black, %d under half; %d of all not finite or out of range\n", lit, black, dim, bad);
    CHECK(bad == 0 && lit >= 250);
    /* Without the limit on the distance to a sample's point, 16 samples are off by 0.0175 here, with it by 0.006. */
    CHECK(samples != 16 || e.shadowRms() <= 0.01);
    if (samples >= 64) {
      /* The formula's own error is up to 0.4 at these grazing angles, in an open light too (area_light). */
      CHECK(black == 0 && dim == 0 && e.shadowRms() <= kMargin * 0.082);
    }
  }
}

void testSpot(Renderer &r)
{
  /* A spot with a radius over a box: inside 80% of its cone nothing fades, so the sphere's integral holds. */
  for (double angle : {0.5, 1.2}) {
    Boxes s;
    s.world = dark(double3(0, -3.5, 3.0), double3(0, 0, 0), 0.5);
    s.floor(6.0f);
    s.box(double3(0.1, 0, 0.5), double3(0.12, 0.12, 0.12));
    PointLight l = area::sphere(double3(0, 0, 3.0), 0.25, 30.0f);
    l.spotAngle = float(angle);
    l.spotBlend = 0.1f;
    l.direction = float3(0, 0, -1);
    s.light(l);
    s.surface(0.5f, 0.0f, 0.5f);
    Pictures out;
    if (!out.draw(r, s, 32, angle < 1.0 ? "spot_narrow" : "spot_wide")) {
      return;
    }
    const double reach = 3.0 * std::tan(0.8 * angle / 2), past = 3.0 * std::tan(angle / 2) + 0.01;
    const Errors in = compare(s, out, 3, 0.05, [&](const double3 &p, const double3 &n) {
      return n[2] > 0.9 && p[2] < 0.01 && std::hypot(p[0], p[1]) < reach;
    });
    double most = 0.0;
    const Scene scene = traceable(s.world);
    for (uint32_t i = 0; i < kImage * kImage; i++) {
      const double3 p = area::onFloor(s.world, kImage, i % kImage + 0.5, i / kImage + 0.5);
      if (std::hypot(p[0], p[1]) <= past + 0.05) {
        continue;
      }
      const Hit h = trace(scene, pixelRay(s.world.camera, kImage, kImage, i % kImage + 0.5, i / kImage + 0.5));
      if (h.triangle >= 0 && h.triangle < 2 && onOneFace(scene, s.world.camera, i % kImage, i / kImage, h)) {
        most = std::fmax(most, std::fabs(halfAt(out.out.radianceMean, i % kImage, i / kImage, 0)));
      }
    }
    char line[64];
    snprintf(line, sizeof(line), "a spot of %.1f radians, radius 0.25", angle);
    report(line, in);
    printf("  k %.2f; the most light outside the cone %.2g\n", out.out.cubes[0].k, most);
    CHECK(in.points >= 60 && in.partly >= 20 && in.rms() <= kMargin * 0.052);
    CHECK(most == 0.0);
  }
}

void testLeak(Renderer &r)
{
  /* The panel's middle is below the top of the block (object 2), so the top faces away from it, but the panel's upper
   * half shines over it. A wall between them blocks nearly all of that light. */
  Boxes s;
  s.world = dark(double3(0.0, -2.5, 3.0), double3(0, 0, 0.9), 0.5);
  s.floor(6.0f);
  s.box(double3(0, 0, 0.5), double3(0.5, 0.5, 0.5));
  s.box(double3(0.9, 0, 0.9), double3(0.05, 1.5, 0.9));
  s.light(panel(LightShape::Rectangle, double3(2.0, 0, 0.9), double3(0, 0, 0.9), 0.8, 0.8, 3.0f));
  s.surface(0.5f, 0.0f, 0.5f);
  double leak[3] = {};
  const uint32_t counts[3] = {1, 4, 16};
  for (int i = 0; i < 3; i++) {
    Pictures out;
    if (!out.draw(r, s, counts[i], i == 0 ? "leak_1" : i == 2 ? "leak_16" : nullptr, 256)) {
      return;
    }
    const Errors e = compare(s, out, 3, 0.02, [](const double3 &p, const double3 &n) { return n[2] > 0.9 && p[2] > 0.99; });
    char line[64];
    snprintf(line, sizeof(line), "a top turned away from the centre, %u sample%s", counts[i], i > 0 ? "s" : "");
    report(line, e);
    CHECK(e.points >= 50 && e.dark >= 20);
    leak[i] = e.leak;
  }
  CHECK(leak[0] > 0.5);
  CHECK(leak[2] <= 0.05 && leak[2] < leak[1]);
}

} // namespace

bool runSoftCase(const char *which, Renderer &r, bool hardware)
{
  integrals.clear();
  integrating = drawing = 0.0;
  if (strcmp(which, "soft_panel") == 0) {
    surfaces(r, "behind a post", highPost, 32, 1.0, true, true, {0.05f, 0.55f}, false);
    surfaces(r, "behind a post", highPost, 64, 1.0, true, false, {0.05f, 0.55f});
    surfaces(r, "behind a post, seen from low", post, 64, 1.0, false, false);
  }
  else if (strcmp(which, "soft_low") == 0) {
    surfaces(r, "panel low over the floor", low, 64, 0.082 / 0.052, false, false);
    surfaces(r, "panel low over the floor", low, 16, 0.142 / 0.052, false, true, kRoughnesses, false);
  }
  else if (strcmp(which, "soft_contact") == 0) {
    testContact(r);
  }
  else if (strcmp(which, "soft_fit") == 0) {
    testFit(r);
  }
  else if (strcmp(which, "soft_many") == 0) {
    testMany(r);
  }
  else if (strcmp(which, "soft_near") == 0) {
    testNear(r);
  }
  else if (strcmp(which, "soft_spot") == 0) {
    testSpot(r);
  }
  else if (strcmp(which, "soft_leak") == 0) {
    testLeak(r);
  }
  else {
    return soft::runRules(which, r, hardware);
  }
  printf("  pictures %.1f s, %d integrals %.1f s\n", drawing, int(integrals.size()), integrating);
  return true;
}

} // namespace rtest
