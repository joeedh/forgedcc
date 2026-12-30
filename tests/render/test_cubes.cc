/* Point light shadows against rays in C++ (docs/renderer/shadows.md): cube_faces, cube_small, cube_far, cube_graze, cube_above, cube_room.
 *
 * Each case lights a scene by one shadowed point light alone (no sun, no environment) and reads the picture back
 * through Reinhard. A pixel's visibility is the GPU's radiance over the C++ radiance of the same point unshadowed. A
 * point is deep when every ray to the light from a grid of 13 × 13 points around it on its face agrees; only deep
 * points are judged. The grid reaches kDeepTexels of the cube's texels there across the light, and that over NoL
 * along it, where a texel's footprint is that much longer. A point of the grid counts only if nothing lies between it
 * and the centre: else it could be under another object. A point is wrong when its
 * visibility is off by more than 0.1, which one tap of the nine failing already is. */
#include "test_cubes.h"

#include "forgedcc/render/testing/meshes.h"
#include "harness.h"
#include "scene.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace rtest {

using namespace forgedcc::render;
using litestl::util::Vector;

namespace {

/* The filter reaches 2 texels, the normal offset moves an edge by 1.5 over NoL, and there is one spare. */
constexpr double kDeepTexels = 6.0;
constexpr double kWrong = 0.1;

struct Tally {
  int lit = 0, shadowed = 0, wrong = 0, seams = 0;
  int faces[6][2] = {};
  int ribBlocked = 0, ribDark = 0, bright = 0;
  double worst = 0.0;
  /* The lowest angle, in degrees, between the light and a surface at a deep point that was judged. */
  double lowest = 90.0;
};

void add(Tally *t, const Tally &h)
{
  t->lit += h.lit;
  t->shadowed += h.shadowed;
  t->wrong += h.wrong;
  t->seams += h.seams;
  t->ribBlocked += h.ribBlocked;
  t->ribDark += h.ribDark;
  t->bright += h.bright;
  t->worst = std::fmax(t->worst, h.worst);
  t->lowest = std::fmin(t->lowest, h.lowest);
  for (int f = 0; f < 6; f++) {
    t->faces[f][0] += h.faces[f][0];
    t->faces[f][1] += h.faces[f][1];
  }
}

/* The first wrong pixels a thread found, in its rows' order, to be printed in the picture's. */
struct Wrongs {
  struct Line {
    uint32_t x, y;
    char text[256];
  };
  Line lines[8];
  int count = 0;
};

/* Whether something lies between @p from and @p light. */
bool blocked(const Scene &s, const double3 &from, const double3 &light, int *by = nullptr)
{
  const double3 d = light - from;
  const double len = std::sqrt(d.dot(d));
  const Ray ray{from, d / len};
  for (const ObjectBox &box : s.boxes) {
    if (!reaches(s, box, ray, len)) {
      continue;
    }
    for (int i = box.first; i < box.first + box.count; i++) {
      if (intersect(ray, s.triangles[i]) < len * (1.0 - 1e-9)) {
        if (by != nullptr) {
          *by = s.triangles[i].object;
        }
        return true;
      }
    }
  }
  return false;
}

/* Whether the segment from @p a to @p b meets a triangle from either side. */
bool crosses(const Scene &s, const double3 &a, const double3 &b)
{
  const double3 d = b - a;
  const double len = std::sqrt(d.dot(d));
  if (len == 0.0) {
    return false;
  }
  const Ray there{a, d / len}, back{b, d / -len};
  for (const ObjectBox &box : s.boxes) {
    if (!reaches(s, box, there, len)) {
      continue;
    }
    for (int i = box.first; i < box.first + box.count; i++) {
      if (intersect(there, s.triangles[i]) < len || intersect(back, s.triangles[i]) < len) {
        return true;
      }
    }
  }
  return false;
}

/* Whether @p q lies on triangle @p face's object, on a face with its normal. */
bool onFace(const Scene &s, const WorldTriangle &face, const double3 &q, double lift)
{
  const Ray down{q + face.normal * lift, face.normal * -1.0};
  double nearest = INFINITY;
  int hit = -1;
  /* Only a hit nearer than 2 lifts counts, and every triangle nearer than that is in a box the ray reaches by then. */
  for (const ObjectBox &box : s.boxes) {
    if (!reaches(s, box, down, 2.0 * lift)) {
      continue;
    }
    for (int i = box.first; i < box.first + box.count; i++) {
      const double t = intersect(down, s.triangles[i]);
      if (t < nearest) {
        nearest = t;
        hit = i;
      }
    }
  }
  return hit >= 0 && nearest < 2.0 * lift && s.triangles[hit].object == face.object &&
         s.triangles[hit].normal.dot(face.normal) > 1.0 - 1e-9;
}

/* The cube face WebGPU looks up in direction @p d, and whether @p d is within 3% of the face's edge. */
int faceOf(const double3 &d, bool *seam)
{
  const double a[3] = {std::fabs(d[0]), std::fabs(d[1]), std::fabs(d[2])};
  const int major = a[0] >= a[1] && a[0] >= a[2] ? 0 : (a[1] >= a[2] ? 1 : 2);
  const double second = std::fmax(a[(major + 1) % 3], a[(major + 2) % 3]);
  *seam = second > 0.97 * a[major];
  return major * 2 + (d[major] > 0 ? 0 : 1);
}

struct Run {
  RenderWorld world;
  double exposure = 1.0;
  uint32_t size = 512;
  /* An object whose shadow must be there (an index into world.objects), or -1. */
  int rib = -1;
};

/* A grey, rough object. */
RenderObject grey(uint32_t id, uint64_t mesh, const Mat4d &world)
{
  return object(id, mesh, world, float3(0.7f, 0.7f, 0.7f), 0.0f, 0.9f);
}

/* A world lit by one shadowed point light at @p light of intensity @p intensity, seen from @p eye. */
RenderWorld litBy(const double3 &light, float intensity, const double3 &eye, const double3 &target, double fovY,
                  double near, double far)
{
  RenderWorld w;
  w.lights.sun.intensity = 0.0f;
  w.lights.sun.shadowed = false;
  w.lights.environment.intensity = 0.0f;
  PointLight p;
  p.position = light;
  p.intensity = intensity;
  p.shadowed = true;
  p.name = "Lamp";
  w.lights.points.append(p);
  const double3 view = target - eye;
  const double3 up = std::fabs(view[2]) > 0.95 * std::sqrt(view.dot(view)) ? double3(0, 1, 0) : double3(0, 0, 1);
  w.camera.world = lookAt(eye, target, up);
  w.camera.fovY = fovY;
  w.camera.nearClip = near;
  w.camera.farClip = far;
  return w;
}

/* Every fifth pixel is judged, in both directions. */
constexpr uint32_t kStep = 5;

void runOne(Renderer &r, const reference::Lut &lut, const Run &run, const char *label, Tally *t)
{
  const RenderWorld &w = run.world;
  RenderCache cache(r.device());
  FrameSettings settings;
  settings.width = settings.height = kSize;
  settings.samples = 1;
  settings.exposure = float(run.exposure);
  settings.toneMap = ToneMap::Reinhard;
  settings.pointShadowSize = run.size;
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, settings, &out), "rendering")) {
    return;
  }
  if (const char *dir = getenv("FORGEDCC_TEST_OUT")) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, label);
    writePpm(path, out.display);
  }
  CHECK(out.counts.shadowedLights == 1 && out.cubes.size() == 1 && out.cubes[0].valid);
  if (out.cubes.size() != 1 || !out.cubes[0].valid) {
    return;
  }
  const CubeShadow &cube = out.cubes[0];
  const double3 light = w.lights.points[0].position;
  const Scene scene = traceable(w);
  const double3 eye = w.camera.world.point(double3(0, 0, 0));
  /* Two threads judge every other row each. A tally's sums and extremes don't depend on the order. */
  auto judgeRows = [&](uint32_t part, Tally &here, Wrongs &wrongs) {
    for (uint32_t y = 1 + kStep * part; y < kSize - 1; y += 2 * kStep) {
      for (uint32_t x = 1; x < kSize - 1; x += kStep) {
        const Ray ray = pixelRay(w.camera, kSize, kSize, x + 0.5, y + 0.5);
        const Hit hit = trace(scene, ray);
        if (hit.triangle < 0 || !interior(scene, w.camera, x, y, hit)) {
          continue;
        }
        const WorldTriangle &tri = scene.triangles[hit.triangle];
        const double3 p = ray.origin + ray.direction * hit.t;
        const double3 toLight = light - p;
        const double NoL = tri.normal.dot(toLight) / std::sqrt(toLight.dot(toLight));
        if (NoL <= 0.0) {
          continue;
        }
        const double texel = cube.texelWorld(p, run.size);
        const double lift = 1e-3 * texel;
        const RenderObject &o = w.objects[tri.object];
        const double3 unshadowed = reference::shade(w.lights, lut, o.material, p, tri.normal, eye, 0.0);
        const double gpu = halfAt(out.toneMapped, x, y, 0);
        const double visibility = gpu / (1.0 - gpu) / run.exposure / unshadowed[0];
        /* Near the light, Reinhard is too close to 1 for its inverse to tell 1 from 0.8 in half floats. */
        if (reference::reinhard(unshadowed, run.exposure)[0] > 0.95) {
          here.bright++;
          continue;
        }

        if (run.rib >= 0) {
          int by = -1;
          if (blocked(scene, p + tri.normal * lift, light, &by) && by == run.rib) {
            here.ribBlocked++;
            here.ribDark += visibility < 0.5;
          }
        }
        /* t1 along the light's direction on the surface, t2 across it. */
        const double3 along = toLight - tri.normal * tri.normal.dot(toLight);
        const double3 t1 = along.dot(along) > 1e-12 * toLight.dot(toLight)
                               ? along / std::sqrt(along.dot(along))
                               : (tri.b - tri.a) / std::sqrt((tri.b - tri.a).dot(tri.b - tri.a));
        const double3 t2 = tri.normal.cross(t1);
        const double reachAlong = kDeepTexels * texel / NoL, reachAcross = kDeepTexels * texel;
        /* A grid that leaves the face, or whose points disagree, isn't judged: stop as soon as it does. */
        int closed = 0, open = 0;
        bool onTheFace = true;
        for (int j = -6; j <= 6 && onTheFace && !(closed > 0 && open > 0); j++) {
          for (int i = -6; i <= 6 && onTheFace && !(closed > 0 && open > 0); i++) {
            const double3 q = p + t1 * (reachAlong * i / 6.0) + t2 * (reachAcross * j / 6.0);
            onTheFace = onFace(scene, tri, q, lift) && !crosses(scene, p + tri.normal * lift, q + tri.normal * lift);
            (blocked(scene, q + tri.normal * lift, light) ? closed : open)++;
          }
        }
        if (!onTheFace || (closed > 0 && open > 0)) {
          continue;
        }
        const double expected = open > 0 ? 1.0 : 0.0;
        const double e = std::fabs(visibility - expected);
        bool seam = false;
        const int face = faceOf(cube.toCube(p - light), &seam);
        (expected == 1.0 ? here.lit : here.shadowed)++;
        here.faces[face][expected == 1.0 ? 0 : 1]++;
        here.seams += seam;
        here.lowest = std::fmin(here.lowest, std::asin(NoL) * 180.0 / 3.141592653589793);
        here.worst = std::fmax(here.worst, e);
        if (e > kWrong) {
          if (wrongs.count < 8) {
            Wrongs::Line &line = wrongs.lines[wrongs.count++];
            line.x = x;
            line.y = y;
            snprintf(line.text, sizeof(line.text),
                     "  %s: pixel (%u, %u) at (%.6g, %.6g, %.6g), object %u, %.2f° above it, face %d: "
                     "visibility %.3f, expected %.0f\n",
                     label, x, y, p[0], p[1], p[2], o.id, std::asin(NoL) * 180.0 / 3.141592653589793, face,
                     visibility, expected);
          }
          here.wrong++;
        }
      }
    }
  };
  Tally parts[2];
  Wrongs wrongs[2];
  std::thread second([&] { judgeRows(1, parts[1], wrongs[1]); });
  judgeRows(0, parts[0], wrongs[0]);
  second.join();
  Tally here;
  add(&here, parts[0]);
  add(&here, parts[1]);
  /* The first 8 in the picture's order are among each thread's first 8. */
  const Wrongs &w0 = wrongs[0], &w1 = wrongs[1];
  for (int k = 0, a = 0, b = 0; k < 8 && (a < w0.count || b < w1.count); k++) {
    const bool first = b == w1.count || (a < w0.count && (w0.lines[a].y != w1.lines[b].y
                                                              ? w0.lines[a].y < w1.lines[b].y
                                                              : w0.lines[a].x < w1.lines[b].x));
    fputs(first ? w0.lines[a++].text : w1.lines[b++].text, stdout);
  }
  printf("%s: %s cube, k %.4g, %u² faces: deep in light %d, in shadow %d, on seams %d, wrong %d, worst %.3f, "
         "lowest %.2f°, too bright to judge %d",
         label, cube.fitted ? "fitted" : "world's", cube.k, run.size, here.lit, here.shadowed, here.seams, here.wrong,
         here.worst, here.lowest, here.bright);
  if (run.rib >= 0) {
    printf("; the rib's shadow: %d of %d pixels dark", here.ribDark, here.ribBlocked);
  }
  printf("\n");
  add(t, here);
}

/* ---- The 20 mm part: a plate with a 0.3 mm rib 2 mm tall and a 0.5 mm step, in units of @p unit metres. ---- */

Run smallPart(double distance, double unit, double plate = 10.0)
{
  const double mm = 0.001 / unit;
  const double3 toward = double3(std::cos(0.61), 0.2, std::sin(0.61)) / std::sqrt(1.04);
  const double3 light = double3(0, 0, 2 * mm) + toward * (distance / unit);
  const double d2 = (distance / unit) * (distance / unit);
  Run run;
  run.world = litBy(light, float(2.0 * d2), double3(0, -25 * mm, 45 * mm), double3(-1 * mm, 0, 2 * mm), 0.5, 5 * mm,
                    200000 * mm);
  RenderWorld &w = run.world;
  w.meshes.append(testing::makeBox(1, float3(float(plate * mm), float(plate * mm), float(1 * mm))));
  w.meshes.append(testing::makeBox(2, float3(float(0.15 * mm), float(6 * mm), float(1 * mm))));
  w.meshes.append(testing::makeBox(4, float3(float(3 * mm), float(6 * mm), float(0.25 * mm))));
  w.objects.append(grey(1, 1, Mat4d::translation(double3(0, 0, 1 * mm))));
  w.objects.append(grey(2, 2, Mat4d::translation(double3(-3 * mm, 0, 3 * mm))));
  w.objects.append(grey(4, 4, Mat4d::translation(double3(5 * mm, 0, 2.25 * mm))));
  run.rib = 1;
  return run;
}

void testSmall(Renderer &r, const reference::Lut &lut)
{
  Tally t;
  for (double unit : {1.0, 0.001}) {
    for (double distance : {0.05, 0.3, 2.0}) {
      char label[64];
      snprintf(label, sizeof(label), "cube_small_%gm_in_%s", distance, unit == 1.0 ? "m" : "mm");
      Tally one;
      runOne(r, lut, smallPart(distance, unit), label, &one);
      CHECK(one.lit >= 30 && one.shadowed >= 30);
      CHECK(one.ribBlocked >= 20 && one.ribDark >= one.ribBlocked / 3);
      t.wrong += one.wrong;
    }
  }
  CHECK(t.wrong == 0);
}

void testFar(Renderer &r, const reference::Lut &lut)
{
  Tally t;
  for (double unit : {1.0, 0.001}) {
    char label[64];
    snprintf(label, sizeof(label), "cube_far_in_%s", unit == 1.0 ? "m" : "mm");
    /* On a plate of 60 mm: with texels of 0.39 mm, the 20 mm one has no point deep in light or shadow. k is at its
     * limit either way, and the rib's shadow isn't expected. */
    Run run = smallPart(100.0, unit, 30.0);
    run.rib = -1;
    runOne(r, lut, run, label, &t);
  }
  CHECK(t.lit >= 60);
  CHECK(t.wrong == 0);
}

/* ---- Grazing light: a light 0.1 above a floor, and along a box's side; a low wall shadows the floor at 14° to 3°. */

void testGraze(Renderer &r, const reference::Lut &lut)
{
  Tally t;
  for (uint32_t size : {512u, 2048u}) {
    for (double side : {0.05, 0.35}) {
      for (int view = 0; view < 2; view++) {
        const double3 light(0.5 + side, 0, 0.1);
        const double3 eye = view == 0 ? double3(0.3, 0.2, 9.0) : double3(3.0, 1.2, 0.6);
        const double3 target = view == 0 ? double3(0.3, 0.2, 0.0) : double3(0.5, 2.5, 0.5);
        Run run;
        run.world = litBy(light, 10.0f, eye, target, view == 0 ? 1.4 : 0.9, 0.05, 100.0);
        run.world.meshes.append(testing::makePlane(1, 20, 20));
        run.world.meshes.append(testing::makeBox(2, float3(0.5f, 0.5f, 0.5f)));
        run.world.meshes.append(testing::makeBox(4, float3(3.0f, 0.05f, 0.04f)));
        run.world.objects.append(grey(1, 1, Mat4d()));
        run.world.objects.append(grey(2, 2, Mat4d::translation(double3(0, 2.5, 0.5))));
        run.world.objects.append(grey(4, 4, Mat4d::translation(double3(light[0], -0.35, 0.04))));
        run.exposure = 2.0;
        run.size = size;
        char label[64];
        snprintf(label, sizeof(label), "cube_graze_%u_side%g_%s", size, side, view == 0 ? "floor" : "box");
        runOne(r, lut, run, label, &t);
      }
    }
  }
  printf("cube_graze: lowest angle judged %.2f°\n", t.lowest);
  CHECK(t.lit >= 100 && t.shadowed >= 100);
  CHECK(t.lowest < 1.5);
  CHECK(t.wrong == 0);
}

/* ---- A light straight above and straight below a part: the cube's Z is vertical. ---- */

void testAbove(Renderer &r, const reference::Lut &lut)
{
  Tally t;
  for (int below = 0; below < 2; below++) {
    const double s = below ? -1.0 : 1.0;
    Run run;
    run.world = litBy(double3(0, 0, s * 3.0 + (below ? 1.0 : 0.0)), 9.0f, double3(2.0, -3.0, below ? -2.0 : 3.0),
                      double3(0, 0, below ? 0.9 : 0.1), 0.8, 0.05, 100.0);
    RenderWorld &w = run.world;
    w.meshes.append(testing::makeBox(1, float3(1.0f, 1.0f, 0.05f)));
    w.meshes.append(testing::makeBox(2, float3(0.2f, 0.2f, 0.2f)));
    w.objects.append(grey(1, 1, Mat4d::translation(double3(0, 0, below ? 0.95 : 0.05))));
    w.objects.append(grey(2, 2, Mat4d::translation(double3(0.1, 0, below ? 0.4 : 0.6))));
    char label[64];
    snprintf(label, sizeof(label), "cube_above_%s", below ? "below" : "above");
    Tally one;
    runOne(r, lut, run, label, &one);
    CHECK(one.lit >= 30 && one.shadowed >= 30);
    t.wrong += one.wrong;
  }
  CHECK(t.wrong == 0);
}

/* ---- Rooms of planes facing in: half sizes @p hx, @p hy, floor at 0 and ceiling at @p h. ---- */

void addRoom(RenderWorld &w, double hx, double hy, double h, uint32_t firstId)
{
  const double pi = 3.141592653589793;
  w.meshes.append(testing::makePlane(firstId, float(hx), float(hy)));
  w.meshes.append(testing::makePlane(firstId + 1, float(hx), float(h / 2)));
  w.meshes.append(testing::makePlane(firstId + 2, float(h / 2), float(hy)));
  w.objects.append(grey(firstId, firstId, Mat4d()));
  w.objects.append(grey(firstId + 1, firstId, Mat4d::translation(double3(0, 0, h)) * Mat4d::rotation(double3(1, 0, 0), pi)));
  w.objects.append(grey(firstId + 2, firstId + 1,
                        Mat4d::translation(double3(0, hy, h / 2)) * Mat4d::rotation(double3(1, 0, 0), pi / 2)));
  w.objects.append(grey(firstId + 3, firstId + 1,
                        Mat4d::translation(double3(0, -hy, h / 2)) * Mat4d::rotation(double3(1, 0, 0), -pi / 2)));
  w.objects.append(grey(firstId + 4, firstId + 2,
                        Mat4d::translation(double3(hx, 0, h / 2)) * Mat4d::rotation(double3(0, 1, 0), -pi / 2)));
  w.objects.append(grey(firstId + 5, firstId + 2,
                        Mat4d::translation(double3(-hx, 0, h / 2)) * Mat4d::rotation(double3(0, 1, 0), pi / 2)));
}

void testFaces(Renderer &r, const reference::Lut &lut)
{
  Tally t;
  const double3 light(0.3, 0.2, 0.1);
  const double3 axes[3] = {double3(1, 0, 0), double3(0, 1, 0), double3(0, 0, 1)};
  for (int f = 0; f < 6; f++) {
    const double3 a = axes[f / 2] * (f % 2 ? -1.0 : 1.0);
    const double3 b = axes[(f / 2 + 1) % 3], c = axes[(f / 2 + 2) % 3];
    Run run;
    run.world = litBy(light, 16.0f, light - a * 1.2 + b * 1.0 + c * 0.7, light + a * 4.0, 1.7, 0.05, 100.0);
    RenderWorld &w = run.world;
    addRoom(w, 4.0, 4.0, 8.0, 10);
    for (RenderObject &o : w.objects) {
      o.world = Mat4d::translation(double3(0, 0, -4.0)) * o.world;
    }
    w.meshes.append(testing::makeBox(1, float3(0.3f, 0.3f, 0.3f)));
    for (int k = 0; k < 6; k++) {
      const double3 at = light + axes[k / 2] * (k % 2 ? -1.5 : 1.5) + axes[(k / 2 + 1) % 3] * 0.2;
      w.objects.append(grey(uint32_t(20 + k), 1, Mat4d::translation(at)));
    }
    char label[64];
    snprintf(label, sizeof(label), "cube_faces_%d", f);
    runOne(r, lut, run, label, &t);
  }
  for (int f = 0; f < 6; f++) {
    printf("cube_faces: face %d, deep in light %d, in shadow %d\n", f, t.faces[f][0], t.faces[f][1]);
    CHECK(t.faces[f][0] >= 30 && t.faces[f][1] >= 30);
  }
  CHECK(t.seams >= 10);
  CHECK(t.wrong == 0);
}

void testRoom(Renderer &r, const reference::Lut &lut)
{
  Tally t;
  for (double unit : {1.0, 0.001}) {
    for (double lightZ : {1.5, 2.98}) {
      for (int view = 0; view < (unit == 1.0 ? 2 : 1); view++) {
        const double u = 1.0 / unit;
        const double3 eye = view == 0 ? double3(-2.7, -2.7, 2.6) : double3(2.7, 2.6, 1.2);
        const double3 target = view == 0 ? double3(0.5, 0.5, 0.5) : double3(-0.5, -1.0, 1.0);
        Run run;
        run.world = litBy(double3(0, 0, lightZ) * u, float(9.0 * u * u), eye * u, target * u, 1.3, 0.05 * u, 100 * u);
        RenderWorld &w = run.world;
        addRoom(w, 3 * u, 3 * u, 3 * u, 10);
        w.meshes.append(testing::makeBox(1, float3(0.6f, 0.4f, 0.05f) * float(u)));
        w.meshes.append(testing::makeBox(2, float3(0.03f, 0.03f, 0.35f) * float(u)));
        w.meshes.append(testing::makeBox(4, float3(0.3f, 0.5f, 0.9f) * float(u)));
        w.objects.append(grey(1, 1, Mat4d::translation(double3(0.4, 0.3, 0.75) * u)));
        for (int k = 0; k < 4; k++) {
          const double3 leg(0.4 + (k & 1 ? 0.55 : -0.55), 0.3 + (k & 2 ? 0.35 : -0.35), 0.35);
          w.objects.append(grey(uint32_t(30 + k), 2, Mat4d::translation(leg * u)));
        }
        w.objects.append(grey(4, 4, Mat4d::translation(double3(2.2, -1.5, 0.9) * u)));
        char label[64];
        snprintf(label, sizeof(label), "cube_room_%s_light%g_view%d", unit == 1.0 ? "m" : "mm", lightZ, view);
        runOne(r, lut, run, label, &t);
      }
    }
  }
  CHECK(t.lit >= 200 && t.shadowed >= 100);
  CHECK(t.wrong == 0);
}

} // namespace

bool runCubeCase(const char *which, Renderer &r)
{
  void (*run)(Renderer &, const reference::Lut &) = nullptr;
  if (strcmp(which, "cube_faces") == 0) {
    run = testFaces;
  }
  else if (strcmp(which, "cube_small") == 0) {
    run = testSmall;
  }
  else if (strcmp(which, "cube_far") == 0) {
    run = testFar;
  }
  else if (strcmp(which, "cube_graze") == 0) {
    run = testGraze;
  }
  else if (strcmp(which, "cube_above") == 0) {
    run = testAbove;
  }
  else if (strcmp(which, "cube_room") == 0) {
    run = testRoom;
  }
  if (run == nullptr) {
    return false;
  }
  reference::Lut lut;
  if (readLut(r, &lut)) {
    run(r, lut);
  }
  return true;
}

} // namespace rtest
