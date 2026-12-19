/* Lights with a size, and spots: what must hold without a reference picture (stage 6b of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Tests"). test_area.cc has the others.
 *
 * - area_switch: what changes in a highlight where a disc's number of sides does, at roughness 0.15 and 0.3.
 * - area_odd: a point inside a sphere, on it, in a panel's plane, behind it and on the panel: finite, and as expected.
 * - area_version: only a frame with a sized light or a spot draws with the sized programs, and a sized light of no
 *   intensity changes no byte.
 * - spot_edge: the cone's edge within a pixel, and shadows inside it through a cube fitted to the cone. */
#include "test_area.h"

#include "harness.h"

#include "forgedcc/render/testing/meshes.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace rtest::area {

using namespace forgedcc::render;

void testSwitch(Renderer &r)
{
  constexpr uint32_t kImage = 256;
  const struct {
    float below, above;
  } steps[] = {{0.1499f, 0.1501f}, {0.2999f, 0.3001f}};
  for (int shape = 1; shape < 3; shape++) {
    for (double NoV : {0.9, 0.4}) {
      for (const auto &step : steps) {
        const double side = std::sqrt(1.0 - NoV * NoV);
        const double3 eye = double3(0, -side, NoV) * 4.0, at = double3(0, side, NoV) * 2.5;
        FrameOutputs out[2];
        for (int k = 0; k < 2; k++) {
          RenderWorld w = dark(eye, double3(0, 0, 0), 0.7);
          w.lights.points.append(shape == 1 ? panel(LightShape::Disc, at, double3(0, 0, 0), 0.4, 0.4, 1.0f)
                                            : sphere(at, 0.4, 1.0f));
          w.meshes.append(testing::makePlane(1, 50, 50));
          w.objects.append(finished(1, 1, Mat4d(), Metal, k == 0 ? step.below : step.above));
          if (!draw(r, w, kImage, &out[k])) {
            return;
          }
        }
        double sums[2] = {}, worst = 0.0, most = 0.0;
        for (uint32_t y = 0; y < kImage; y++) {
          for (uint32_t x = 0; x < kImage; x++) {
            const double a = halfAt(out[0].radiance, x, y, 0), b = halfAt(out[1].radiance, x, y, 0);
            sums[0] += a;
            sums[1] += b;
            most = std::fmax(most, a);
            worst = std::fmax(worst, std::fabs(a - b));
          }
        }
        printf("%s, NoV %.1f, across roughness %.2f: energy changes by %.4f%%, a pixel by at most %.3f%% of the "
               "highlight's brightest\n",
               shape == 1 ? "disc" : "sphere", NoV, double(step.below + step.above) / 2,
               100 * (sums[1] / sums[0] - 1.0), 100 * worst / most);
        CHECK(most > 0.2);
        CHECK(std::fabs(sums[1] / sums[0] - 1.0) <= 0.005);
        CHECK(worst <= 0.03 * most);
      }
    }
  }
}

void testOdd(Renderer &r)
{
  constexpr uint32_t kImage = 33;
  struct Case {
    const char *name;
    PointLight light;
    /* The diffuse light at the floor's middle over the radiance, or one of the values below. */
    double share;
  };
  /* Some light; and any amount, since the point lies where a step in the light is and rounding picks the side: right in
   * front of a panel standing on the floor the share is a half, and in the panel's plane it is nothing. */
  constexpr double kSome = -1.0, kAny = -2.0;
  const double3 o(0, 0, 0);
  const auto rectangle = [](const double3 &at, const double3 &target) {
    return panel(LightShape::Rectangle, at, target, 0.5, 0.5, 1.0f);
  };
  const Case cases[] = {
      {"a panel shining away", rectangle(double3(0, 0, 1), double3(0, 0, 3)), 0.0},
      {"a disc shining away", panel(LightShape::Disc, double3(0, 0, 1), double3(0, 0, 3), 0.5, 0.5, 1.0f), 0.0},
      {"a panel in the floor, up", rectangle(o, double3(0, 0, 1)), 0.0},
      {"a panel in the floor, down", rectangle(o, double3(0, 0, -1)), 0.0},
      {"a panel standing on the point, its plane through it", rectangle(o, double3(1, 0, 0)), kAny},
      {"a panel beside the point, half under the floor", rectangle(double3(0.3, 0.2, 0), double3(0, 0.2, 0)), kSome},
      {"a sphere around the point, its centre on it", sphere(o, 0.5, 1.0f), kAny},
      {"a sphere around the point", sphere(double3(0.1, 0, 0.2), 0.5, 1.0f), kSome},
      {"a sphere touching the point", sphere(double3(0, 0, 0.5), 0.5, 1.0f), 1.0},
      {"a sphere under the floor", sphere(double3(0, 0, -1), 0.5, 1.0f), 0.0}};
  for (const Case &c : cases) {
    for (float roughness : {0.0f, 0.5f, 1.0f}) {
      double of[2] = {};
      for (Finish f : {Black, White}) {
        RenderWorld w = dark(double3(0, 0, 2), o, 0.5);
        w.lights.points.append(c.light);
        w.meshes.append(testing::makePlane(1, 50, 50));
        w.objects.append(finished(1, 1, Mat4d(), f, roughness));
        FrameOutputs out;
        if (!draw(r, w, kImage, &out)) {
          return;
        }
        of[f] = halfAt(out.radiance, kImage / 2, kImage / 2, 0);
        bool finite = true;
        for (uint32_t i = 0; i < kImage * kImage; i++) {
          const double v = halfAt(out.radiance, i % kImage, i / kImage, 0);
          finite = finite && std::isfinite(v) && v >= 0.0 && v <= 1.1;
        }
        CHECK(finite);
      }
      /* 1 − F at normal incidence is 0.96; a wide light's mean direction is the normal. */
      const double share = (of[White] - of[Black]) / 0.96;
      printf("%s, roughness %.1f: diffuse share %.4f, highlight %.4f\n", c.name, double(roughness), share, of[Black]);
      if (c.share == 0.0) {
        CHECK(of[White] == 0.0);
      }
      else if (c.share > 0.0) {
        CHECK(std::fabs(share - c.share) <= 0.02);
      }
      else if (c.share == kSome) {
        CHECK(share > 0.01 && share <= 1.01);
      }
    }
  }
}

void testVersion(Renderer &r)
{
  constexpr uint32_t kImage = 128;
  auto world = [](const PointLight *extra) {
    RenderWorld w = makeScene();
    if (extra != nullptr) {
      w.lights.points.append(*extra);
    }
    return w;
  };
  const PointLight lit = panel(LightShape::Rectangle, double3(0, 0, 4), double3(0, 0, 0), 0.5, 0.5, 1.0f);
  PointLight off = lit, spot;
  off.intensity = 0.0f;
  spot.position = double3(0, 0, 4);
  spot.spotAngle = 0.8f;
  FrameOutputs none, dim, sized, cone;
  if (!draw(r, world(nullptr), kImage, &none)) {
    return;
  }
  CHECK(r.version() == ProgramVersion::Plain);
  if (!draw(r, world(&off), kImage, &dim)) {
    return;
  }
  CHECK(r.version() == ProgramVersion::Plain);
  if (!draw(r, world(&lit), kImage, &sized)) {
    return;
  }
  CHECK(r.version() == ProgramVersion::Sized);
  if (!draw(r, world(&spot), kImage, &cone)) {
    return;
  }
  CHECK(r.version() == ProgramVersion::Sized);
  auto same = [](const forgedcc::gpu::Readback &a, const forgedcc::gpu::Readback &b) {
    return a.data.size() == b.data.size() && a.data.size() > 0 && memcmp(a.data.data(), b.data.data(), a.data.size()) == 0;
  };
  CHECK(same(none.radiance, dim.radiance));
  CHECK(!same(none.radiance, sized.radiance) && !same(none.radiance, cone.radiance));
}

void testSpotEdge(Renderer &r)
{
  constexpr uint32_t kImage = 512;
  for (double tilt : {0.0, 0.5}) {
    for (double angle : {0.3, 0.8, 1.6}) {
      for (int shadowed = 0; shadowed < 2; shadowed++) {
        const double3 at(0.2, 0.1, 3.0), axis(std::sin(tilt), 0, -std::cos(tilt));
        PointLight l;
        l.position = at;
        l.intensity = 9.0f;
        l.direction = narrow(axis);
        l.spotAngle = float(angle);
        l.spotBlend = 0.0f;
        l.shadowed = shadowed == 1;
        const double3 middle = at + axis * (at[2] / -axis[2]);
        const double reach = 3.0 * (std::tan(tilt + angle / 2) - std::tan(tilt));
        RenderWorld w = dark(double3(middle[0], middle[1], 10.0), double3(middle[0], middle[1], 0.0),
                             2.0 * std::atan(reach * 1.2 / 10.0));
        w.lights.points.append(l);
        w.meshes.append(testing::makePlane(1, 40, 40));
        w.objects.append(finished(1, 1, Mat4d(), White, 1.0f));
        if (shadowed == 1) {
          /* A box on the cone's axis, small enough to leave the cone's edge lit. */
          w.meshes.append(testing::makeBox(2, float3(0.05f, 0.05f, 0.05f)));
          w.objects.append(finished(2, 2, Mat4d::translation(at + axis), White, 1.0f));
        }
        FrameOutputs out;
        char label[48];
        snprintf(label, sizeof(label), "spot_edge_%g_%g_%d", tilt, angle, shadowed);
        if (!draw(r, w, kImage, &out, label)) {
          return;
        }
        const double least = std::cos(angle / 2);
        auto inside = [&](double x, double y) { return unit(onFloor(w, kImage, x, y) - at).dot(axis) > least; };
        const Scene scene = traceable(w);
        int in = 0, outside = 0, wrong = 0, edge = 0, shade = 0, litInShade = 0;
        for (uint32_t y = 2; y + 2 < kImage; y++) {
          for (uint32_t x = 2; x + 2 < kImage; x++) {
            /* A pixel is judged when the floor a pixel around it is all inside the cone, or all outside. */
            const bool within = inside(x + 0.5, y + 0.5);
            bool all = true;
            for (int k = 0; k < 4; k++) {
              all = all && inside(x + (k & 1 ? 1.5 : -0.5), y + (k & 2 ? 1.5 : -0.5)) == within;
            }
            if (!all) {
              edge++;
              continue;
            }
            const double v = halfAt(out.radiance, x, y, 0);
            if (shadowed == 1 && trace(scene, pixelRay(w.camera, kImage, kImage, x + 0.5, y + 0.5)).triangle >= 2) {
              continue; /* the box itself */
            }
            if (shadowed == 1 && within) {
              /* The box hides a disc of 0.05 around the cone's axis at a distance of 1, and nothing beyond 0.1. */
              const double3 d = onFloor(w, kImage, x + 0.5, y + 0.5) - at, off = d - axis * d.dot(axis);
              const double wide = std::sqrt(off.dot(off)) / d.dot(axis);
              if (wide < 0.035) {
                shade++;
                litInShade += v > 0.0;
              }
              if (wide < 0.12) {
                continue;
              }
            }
            (within ? in : outside)++;
            wrong += within ? !(v > 0.0) : v != 0.0;
          }
        }
        const double k = out.cubes.size() > 0 && out.cubes[0].valid ? out.cubes[0].k : 0.0;
        printf("tilt %.1f, cone %.1f%s: %d pixels in, %d out, %d on the edge, %d wrong; in the shadow %d, lit %d; "
               "cube's k %.3f\n",
               tilt, angle, shadowed ? ", shadowed" : "", in, outside, edge, wrong, shade, litInShade, k);
        CHECK(in >= 1000 && outside >= 1000 && edge >= 100 && wrong == 0);
        if (shadowed == 1) {
          CHECK(shade >= 5 && litInShade == 0);
          /* The floor surrounds the light, so without the cone the cube would have the world's axes and k = 1. */
          CHECK(std::fabs(k - std::fmax(1.0, 0.98 / std::tan(angle / 2))) < 1e-3);
        }
      }
    }
  }
}

} // namespace rtest::area
