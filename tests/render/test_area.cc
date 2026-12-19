/* Lights with a size against numerical integration (area_reference.h; stage 6b of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Tests"). The other cases are in test_area_rules.cc.
 *
 * - area_light: a rectangle, a disc and a sphere reflected in a floor, 5 roughnesses, 3 angles. Diffuse light and
 *   highlights are told apart by drawing the floor three times: black, white, and as a white metal.
 * - area_small: lights of 1 mm match a point light of the same candela straight ahead.
 * - area_sides: the four sides of a cube under a panel are lit, with the panel's shadows on. */
#include "test_area.h"

#include "area_reference.h"
#include "harness.h"

#include "forgedcc/render/testing/meshes.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace rtest {

using namespace forgedcc::render;

namespace area {

constexpr double kPi = 3.14159265358979323846;

double3 unit(const double3 &v)
{
  return v / std::sqrt(v.dot(v));
}

float3 narrow(const double3 &v)
{
  return float3(float(v[0]), float(v[1]), float(v[2]));
}

RenderObject finished(uint32_t id, uint64_t mesh, const Mat4d &world, Finish finish, float roughness)
{
  const float c = finish == Black ? 0.0f : 1.0f;
  return object(id, mesh, world, float3(c, c, c), finish == Metal ? 1.0f : 0.0f, roughness);
}

RenderWorld dark(const double3 &eye, const double3 &target, double fovY)
{
  RenderWorld w;
  w.lights.sun.intensity = 0.0f;
  w.lights.sun.shadowed = false;
  w.lights.environment.intensity = 0.0f;
  const double3 view = unit(target - eye);
  w.camera.world = lookAt(eye, target, std::fabs(view[2]) > 0.95 ? double3(0, 1, 0) : double3(0, 0, 1));
  w.camera.fovY = fovY;
  w.camera.nearClip = 0.01;
  w.camera.farClip = 1000.0;
  return w;
}

PointLight panel(LightShape shape, const double3 &at, const double3 &target, double x, double y, float radiance)
{
  PointLight l;
  l.shape = shape;
  l.position = at;
  l.intensity = radiance;
  const double3 back = unit(at - target);
  const double3 right = unit((std::fabs(back[2]) < 0.95 ? double3(0, 0, 1) : double3(0, 1, 0)).cross(back));
  l.right = narrow(right * x);
  l.up = narrow(back.cross(right) * y);
  return l;
}

PointLight sphere(const double3 &at, double radius, float radiance)
{
  PointLight l;
  l.shape = LightShape::Sphere;
  l.position = at;
  l.radius = float(radius);
  l.intensity = radiance;
  return l;
}

bool draw(Renderer &r, const RenderWorld &w, uint32_t size, FrameOutputs *out, const char *label)
{
  RenderCache cache(r.device());
  FrameSettings s;
  s.width = s.height = size;
  s.samples = 1;
  s.outputs.radiance = true;
  if (!checkOk(r.render(cache, w, s, out), "rendering")) {
    return false;
  }
  const char *dir = getenv("FORGEDCC_TEST_OUT");
  if (dir != nullptr && label != nullptr) {
    char path[512];
    snprintf(path, sizeof(path), "%s/%s.ppm", dir, label);
    writePpm(path, out->display);
  }
  return out->radiance.data.size() == size_t(size) * size * 8;
}

double3 onFloor(const RenderWorld &w, uint32_t size, double x, double y)
{
  const Ray ray = pixelRay(w.camera, size, size, x, y);
  return ray.origin - ray.direction * (ray.origin[2] / ray.direction[2]);
}

namespace {

/* Experiment 1's worst errors for these roughnesses, at F0 0.04 and 1, as a share of a fully lit highlight. */
struct Rough {
  double roughness, dielectric, metal;
};
const Rough kRough[] = {
    {0.05, 0.006, 0.004}, {0.10, 0.033, 0.060}, {0.30, 0.105, 0.269}, {0.50, 0.214, 0.284}, {1.00, 0.314, 0.006}};

void testLight(Renderer &r)
{
  constexpr uint32_t kImage = 64;
  constexpr float kRadiance = 100.0f;
  const char *shapes[] = {"rectangle", "disc", "sphere"};
  double worstDiffuse[2] = {}, worstHighlight[2][5] = {};
  int lit = 0, unlit = 0, behind = 0, points = 0;
  for (int shape = 0; shape < 3; shape++) {
    for (double NoV : {0.9, 0.5, 0.2}) {
      const double side = std::sqrt(1.0 - NoV * NoV);
      const double3 eye = double3(0, -side, NoV) * 4.0, at = double3(0, side, NoV) * 2.5;
      for (int k = 0; k < 5; k++) {
        /* At the mirror direction, tilted, so that it covers part of what the picture reflects. */
        const double3 target(0.6, -0.4, 0.2);
        const PointLight light = shape == 0   ? panel(LightShape::Rectangle, at, target, 0.45, 0.35, kRadiance)
                                 : shape == 1 ? panel(LightShape::Disc, at, target, 0.4, 0.4, kRadiance)
                                              : sphere(at, 0.4, kRadiance);
        FrameOutputs out[3];
        RenderWorld w;
        for (Finish f : {Black, White, Metal}) {
          w = dark(eye, double3(0, 0, 0), 0.22);
          w.lights.points.append(light);
          w.meshes.append(testing::makePlane(1, 50, 50));
          w.objects.append(finished(1, 1, Mat4d(), f, float(kRough[k].roughness)));
          if (!draw(r, w, kImage, &out[f])) {
            return;
          }
        }
        const double limits[2] = {kRough[k].dielectric + 0.02, kRough[k].metal + 0.02};
        for (uint32_t y = 8; y < kImage; y += 16) {
          for (uint32_t x = 8; x < kImage; x += 16) {
            const double3 p = onFloor(w, kImage, x + 0.5, y + 0.5);
            const Reflected truth = integrate(light, p, double3(0, 0, 1), eye, kRough[k].roughness);
            const double black = halfAt(out[Black].radiance, x, y, 0) / kRadiance;
            const double diffuse = halfAt(out[White].radiance, x, y, 0) / kRadiance - black;
            const double metal = halfAt(out[Metal].radiance, x, y, 0) / kRadiance;
            /* The far floor sees the back of the tilted panels: no light at all. */
            if (truth.diffuse == 0.0) {
              behind++;
              CHECK(black == 0.0 && diffuse == 0.0 && metal == 0.0);
              continue;
            }
            /* The two pictures are half floats, so their difference is uncertain by one step of the larger. */
            const double step = std::ldexp(1.0, std::ilogb((black + diffuse) * kRadiance) - 10) / kRadiance;
            const double off = std::fmax(0.0, std::fabs(diffuse - truth.diffuse) - step) / truth.diffuse;
            const double high[2] = {std::fabs(black - truth.highlight[0]) / truth.full[0],
                                    std::fabs(metal - truth.highlight[1]) / truth.full[1]};
            /* The pixel's own NoV; the picture's is the middle's. */
            const double here = unit(eye - p)[2];
            const bool steep = here >= 0.4;
            worstDiffuse[steep ? 0 : 1] = std::fmax(worstDiffuse[steep ? 0 : 1], off);
            for (int m = 0; m < 2; m++) {
              worstHighlight[m][k] = std::fmax(worstHighlight[m][k], high[m]);
            }
            points++;
            (truth.highlight[1] > 0.5 * truth.full[1] ? lit : unlit)++;
            if (!(off <= (steep ? 0.02 : 0.07)) || !(high[0] <= limits[0]) || !(high[1] <= limits[1])) {
              printf("%s, NoV %.3f, roughness %.2f, pixel (%u, %u): diffuse %.5f, expected %.5f; highlights off by "
                     "%.4f (limit %.3f) and %.4f (%.3f)\n",
                     shapes[shape], here, kRough[k].roughness, x, y, diffuse, truth.diffuse, high[0], limits[0], high[1],
                     limits[1]);
              CHECK(!"a light with a size against integration");
            }
          }
        }
      }
    }
  }
  printf("area_light: %d points, the highlight more than half lit at %d; %d more behind the panel\n", points, lit, behind);
  printf("diffuse: worst %.3f%% at NoV of 0.4 and above, %.3f%% below\n", 100 * worstDiffuse[0], 100 * worstDiffuse[1]);
  for (int k = 0; k < 5; k++) {
    printf("highlight at roughness %.2f: worst %.4f (F0 0.04, limit %.3f), %.4f (metal, limit %.3f)\n",
           kRough[k].roughness, worstHighlight[0][k], kRough[k].dielectric + 0.02, worstHighlight[1][k],
           kRough[k].metal + 0.02);
  }
  CHECK(lit >= 60 && unlit >= 60);
}

void testSmallLights(Renderer &r)
{
  constexpr uint32_t kImage = 33; /* its middle pixel looks at the origin */
  const char *shapes[] = {"rectangle", "disc", "sphere"};
  const double mm = 0.001, candela = 10.0;
  for (double distance : {0.5, 2.0, 10.0}) {
    /* Straight ahead of the panel; the floor sees it at 0, 45 and 75 degrees. */
    for (double angle : {0.0, kPi / 4, kPi * 5 / 12}) {
      const double3 at = double3(std::sin(angle), 0, std::cos(angle)) * distance;
      for (int shape = 0; shape < 3; shape++) {
        const double area = shape == 0 ? mm * mm : kPi * 0.25 * mm * mm;
        PointLight light = shape == 2 ? sphere(at, 0.5 * mm, 1.0f)
                                      : panel(LightShape(shape + 1), at, double3(0, 0, 0), 0.5 * mm, 0.5 * mm, 1.0f);
        light.intensity = float(candela / area);
        PointLight point;
        point.position = at;
        point.intensity = float(candela);
        double diffuse[2], highlight[2];
        for (int sized = 0; sized < 2; sized++) {
          double of[2] = {};
          for (Finish f : {Black, White}) {
            RenderWorld w = dark(double3(0.4, -2.0, 1.6), double3(0, 0, 0), 0.02);
            w.lights.points.append(sized ? light : point);
            w.meshes.append(testing::makePlane(1, 50, 50));
            w.objects.append(finished(1, 1, Mat4d(), f, 0.9f));
            FrameOutputs out;
            if (!draw(r, w, kImage, &out)) {
              return;
            }
            of[f] = halfAt(out.radiance, kImage / 2, kImage / 2, 0);
          }
          diffuse[sized] = of[White] - of[Black];
          highlight[sized] = of[Black];
        }
        const double error = std::fabs(diffuse[1] / diffuse[0] - 1.0);
        printf("%s of 1 mm, %g m away at %.0f degrees: diffuse %.6g, a point's %.6g, off by %.3f%%; highlight off by "
               "%.1f%%\n",
               shapes[shape], distance, angle * 180 / kPi, diffuse[1], diffuse[0], 100 * error,
               100 * std::fabs(highlight[1] / highlight[0] - 1.0));
        CHECK(error <= 0.01);
      }
    }
  }
}

void testSides(Renderer &r)
{
  constexpr uint32_t kImage = 128;
  PointLight light = panel(LightShape::Rectangle, double3(0, 0, 2.6), double3(0, 0, 0), 1.0, 1.0, 10.0f);
  light.shadowed = true;
  const double3 normals[4] = {double3(1, 0, 0), double3(-1, 0, 0), double3(0, 1, 0), double3(0, -1, 0)};
  double worst = 0.0;
  for (int side = 0; side < 4; side++) {
    const double3 n = normals[side], centre = n * 0.5 + double3(0, 0, 0.5);
    const double3 eye = centre + n * 3.0 + double3(0, 0, 0.4);
    FrameOutputs out[2];
    RenderWorld w;
    for (Finish f : {Black, White}) {
      w = dark(eye, centre, 0.4);
      w.lights.points.append(light);
      w.meshes.append(testing::makeBox(1, float3(0.5f, 0.5f, 0.5f)));
      w.meshes.append(testing::makePlane(2, 4, 4));
      w.objects.append(finished(1, 1, Mat4d::translation(double3(0, 0, 0.5)), f, 1.0f));
      w.objects.append(finished(2, 2, Mat4d(), f, 1.0f));
      char label[32];
      snprintf(label, sizeof(label), "area_sides_%d", side);
      if (!draw(r, w, kImage, &out[f], f == White ? label : nullptr)) {
        return;
      }
    }
    CHECK(out[White].counts.shadowedLights == 1);
    int seen = 0;
    double least = 1e30;
    for (uint32_t y = 4; y < kImage; y += 12) {
      for (uint32_t x = 4; x < kImage; x += 12) {
        const Ray ray = pixelRay(w.camera, kImage, kImage, x + 0.5, y + 0.5);
        const double3 p = ray.origin + ray.direction * ((0.5 - ray.origin.dot(n)) / ray.direction.dot(n));
        const double across = std::fabs(n[0] != 0.0 ? p[1] : p[0]);
        if (across > 0.49 || p[2] < 0.01 || p[2] > 0.99) {
          continue;
        }
        const double gpu = halfAt(out[White].radiance, x, y, 0) - halfAt(out[Black].radiance, x, y, 0);
        const double truth = 10.0 * integrate(light, p, n, eye, 1.0, 96, 16).diffuse;
        const double error = std::fabs(gpu / truth - 1.0);
        worst = std::fmax(worst, error);
        least = std::fmin(least, gpu);
        seen++;
        if (!(error <= 0.02)) {
          printf("side %d at (%.3f, %.3f, %.3f): %.4f, expected %.4f\n", side, p[0], p[1], p[2], gpu, truth);
          CHECK(!"a side within 2% of integration");
        }
      }
    }
    printf("side %d: %d points, the darkest %.4f\n", side, seen, least);
    CHECK(seen >= 20 && least > 0.0);
  }
  printf("area_sides: worst error %.3f%%\n", 100 * worst);
}

} // namespace

} // namespace area

bool runAreaCase(const char *which, Renderer &r)
{
  const struct {
    const char *name;
    void (*run)(Renderer &);
  } cases[] = {{"area_light", area::testLight},   {"area_small", area::testSmallLights}, {"area_sides", area::testSides},
               {"area_switch", area::testSwitch}, {"area_odd", area::testOdd},           {"area_version", area::testVersion},
               {"spot_edge", area::testSpotEdge}};
  for (const auto &c : cases) {
    if (strcmp(which, c.name) == 0) {
      c.run(r);
      return true;
    }
  }
  return false;
}

} // namespace rtest
