/* Outlines, cavity, sharpening and the plain tone map (stage 3b of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md), run by forgedcc_render_tests:
 * - lines_outline: a stepped part of 200 mm, from two sides. A pixel is on a line exactly when, within 1 pixel, a ray
 *   in C++ finds another face, object or the background next to it; every change the rays find has a line within 1
 *   pixel. The 0.1 mm step between its two upper faces is found all along.
 * - lines_smooth: a cylinder of 64 facets has lines only at its rims and its silhouette.
 * - lines_cavity: the factor is 1 on flat areas, above 1 on the part's convex edges, below 1 on its concave one.
 * - lines_sharpen: no pixel leaves the range of its 5 taps, the picture changes, and a flat picture doesn't.
 * - lines_width: widths scale with the picture's height, with no cap below the checked range: a width of 8 is a line
 *   of 16 pixels at a height of 1024 and of 32 at 2048, and the cavity marks as many pixels across a convex edge
 *   (review of PR #19).
 * - post_plain: a background of radiance (0.8, 0.05, 0.05) comes back as its sRGB values, within 1 of 255. */
#include "test_frame.h"

#include "harness.h"
#include "scene.h"
#include "solids.h"

#include "reference.h"

#include "forgedcc/render/view.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>

using namespace forgedcc;
using namespace forgedcc::render;

namespace rtest {

namespace {

using solids::facing;
using solids::Polygon;
using solids::V3;

constexpr uint32_t kW = 512, kH = 384;
constexpr double kPi = 3.14159265358979323846;

/* The stepped part's faces. */
enum StepFace { Bottom, TopA, TopB, TopC, RiserAB, RiserBC, EndLow, EndHigh, Front, Back };

/* 200 × 100 mm, its top at 30.1 for x up to 70, 30 up to 140 and 20 beyond: a step of 0.1 mm and one of 10 mm. */
RenderMesh steppedPart(uint64_t id)
{
  const double x[4] = {0.0, 70.0, 140.0, 200.0}, top[3] = {30.1, 30.0, 20.0};
  std::vector<Polygon> p;
  std::vector<int> f;
  auto add = [&](Polygon poly, V3 out, int face) {
    p.push_back(facing(poly, out));
    f.push_back(face);
  };
  add({{0, 0, 0}, {200, 0, 0}, {200, 100, 0}, {0, 100, 0}}, {0, 0, -1}, Bottom);
  for (int i = 0; i < 3; i++) {
    const double z = top[i];
    add({{x[i], 0, z}, {x[i + 1], 0, z}, {x[i + 1], 100, z}, {x[i], 100, z}}, {0, 0, 1}, TopA + i);
    add({{x[i], 0, 0}, {x[i + 1], 0, 0}, {x[i + 1], 0, z}, {x[i], 0, z}}, {0, -1, 0}, Front);
    add({{x[i], 100, 0}, {x[i + 1], 100, 0}, {x[i + 1], 100, z}, {x[i], 100, z}}, {0, 1, 0}, Back);
  }
  add({{70, 0, 30}, {70, 100, 30}, {70, 100, 30.1}, {70, 0, 30.1}}, {1, 0, 0}, RiserAB);
  add({{140, 0, 20}, {140, 100, 20}, {140, 100, 30}, {140, 0, 30}}, {1, 0, 0}, RiserBC);
  add({{0, 0, 0}, {0, 100, 0}, {0, 100, 30.1}, {0, 0, 30.1}}, {-1, 0, 0}, EndLow);
  add({{200, 0, 0}, {200, 100, 0}, {200, 100, 20}, {200, 0, 20}}, {1, 0, 0}, EndHigh);
  return solids::meshOfFaces(id, p, f);
}

/* A cylinder of @p n facets about z, radius 50 and 150 long: faces 0 and 1 its caps, then the facets. */
RenderMesh cylinder(uint64_t id, int n)
{
  std::vector<Polygon> p;
  std::vector<int> f;
  Polygon low, high;
  for (int i = 0; i < n; i++) {
    const double a0 = 2.0 * kPi * i / n, a1 = 2.0 * kPi * (i + 1) / n;
    const V3 b0{50 * std::cos(a0), 50 * std::sin(a0), 0}, b1{50 * std::cos(a1), 50 * std::sin(a1), 0};
    low.push_back(b0);
    high.push_back({b0.x, b0.y, 150});
    p.push_back(facing({b0, b1, {b1.x, b1.y, 150}, {b0.x, b0.y, 150}},
                       {std::cos((a0 + a1) / 2), std::sin((a0 + a1) / 2), 0}));
    f.push_back(2 + i);
  }
  p.push_back(facing(low, {0, 0, -1}));
  f.push_back(0);
  p.push_back(facing(high, {0, 0, 1}));
  f.push_back(1);
  return solids::meshOfFaces(id, p, f);
}

RenderWorld partWorld(const RenderMesh &mesh, double3 eye, double3 target, double fovY)
{
  RenderWorld w;
  w.meshes.append(mesh);
  w.objects.append(object(5, mesh.id, Mat4d(), float3(0.7f, 0.7f, 0.7f), 0.0f, 0.6f));
  w.camera.world = lookAt(eye, target, double3(0, 0, 1));
  w.camera.fovY = fovY;
  w.camera.nearClip = 10.0;
  w.camera.farClip = 5000.0;
  w.lights.sun.intensity = 2.0f;
  w.lights.environment.color = float3(0.3f, 0.3f, 0.3f);
  return w;
}

/* What the rays through each pixel's centre hit: an object and face as one number, or -1 for nothing. `merge` maps
 * a face to another, so that a cylinder's facets count as one. */
struct Traced {
  std::vector<int> what;
  int at(int x, int y) const
  {
    return what[size_t(y) * kW + x];
  }
};

Traced traceAll(const RenderWorld &w, const std::function<int(int)> &merge)
{
  const Scene scene = traceable(w);
  Traced t;
  t.what.resize(size_t(kW) * kH);
  for (uint32_t y = 0; y < kH; y++) {
    for (uint32_t x = 0; x < kW; x++) {
      const Hit h = trace(scene, pixelRay(w.camera, kW, kH, x + 0.5, y + 0.5));
      const WorldTriangle *tri = h.triangle >= 0 ? &scene.triangles[h.triangle] : nullptr;
      t.what[size_t(y) * kW + x] = tri ? tri->object * 1000 + merge(tri->face) : -1;
    }
  }
  return t;
}

/* `r16float`, one channel: 2 bytes a texel. */
float factorAt(const gpu::Readback &f, uint32_t x, uint32_t y)
{
  uint16_t h;
  memcpy(&h, &f.data[int((size_t(y) * f.width + x) * 2)], 2);
  return reference::halfToFloat(h);
}

bool drawLines(Renderer &r, const RenderWorld &w, bool outline, bool cavity, FrameOutputs *out)
{
  RenderCache cache(r.device());
  FrameSettings fs;
  fs.width = kW;
  fs.height = kH;
  fs.outline.on = outline;
  fs.cavity.on = cavity;
  fs.outputs.factor = true;
  return checkOk(r.render(cache, w, fs, out), "a frame with lines") && out->factor.width == kW;
}

/* Whether a pixel within 1 of (x, y) passes @p test. */
bool near(int x, int y, const std::function<bool(int, int)> &test)
{
  for (int dy = -1; dy <= 1; dy++) {
    for (int dx = -1; dx <= 1; dx++) {
      const int px = x + dx, py = y + dy;
      if (px >= 0 && py >= 0 && px < int(kW) && py < int(kH) && test(px, py)) {
        return true;
      }
    }
  }
  return false;
}

/* Compares the lines with the rays: line pixels with no change within 1 pixel, changes with no line within 1 pixel
 * (of either side), and of those, the changes between faces @p a and @p b. */
struct LineCheck {
  int lines = 0, stray = 0, changes = 0, missed = 0, between = 0, betweenMissed = 0;
};

LineCheck compare(const gpu::Readback &factor, const Traced &t, int a = -2, int b = -2)
{
  LineCheck c;
  auto onLine = [&](int x, int y) { return factorAt(factor, x, y) < 0.9f; };
  auto changes = [&](int x, int y) {
    return near(x, y, [&](int px, int py) { return t.at(px, py) != t.at(x, y); });
  };
  for (int y = 0; y < int(kH); y++) {
    for (int x = 0; x < int(kW); x++) {
      if (onLine(x, y)) {
        c.lines++;
        c.stray += near(x, y, changes) ? 0 : 1;
      }
      for (const auto &[dx, dy] : {std::pair{1, 0}, std::pair{0, 1}}) {
        const int qx = x + dx, qy = y + dy;
        if (qx >= int(kW) || qy >= int(kH) || t.at(x, y) == t.at(qx, qy)) {
          continue;
        }
        c.changes++;
        const bool found = near(x, y, onLine) || near(qx, qy, onLine);
        c.missed += found ? 0 : 1;
        const bool pair = (t.at(x, y) == a && t.at(qx, qy) == b) || (t.at(x, y) == b && t.at(qx, qy) == a);
        c.between += pair ? 1 : 0;
        c.betweenMissed += pair && !found ? 1 : 0;
      }
    }
  }
  return c;
}

void testOutline(Renderer &r)
{
  const RenderMesh part = steppedPart(9);
  const double3 target(100, 50, 15);
  const double3 eyes[2] = {double3(-150, -280, 260), double3(350, -260, 240)};
  for (const double3 &eye : eyes) {
    const RenderWorld w = partWorld(part, eye, target, 0.5);
    FrameOutputs out;
    if (!drawLines(r, w, true, false, &out)) {
      return;
    }
    const Traced t = traceAll(w, [](int f) { return f; });
    const LineCheck c = compare(out.factor, t, TopA, TopB);
    printf("from (%g, %g, %g): %d line pixels, %d with no change within 1 pixel; %d changes, %d without a line; the "
           "0.1 mm step: %d changes, %d without a line\n",
           eye[0], eye[1], eye[2], c.lines, c.stray, c.changes, c.missed, c.between, c.betweenMissed);
    CHECK(c.lines > 500 && c.stray == 0 && c.missed == 0 && c.between > 50 && c.betweenMissed == 0);
  }
}

void testSmooth(Renderer &r)
{
  const RenderMesh cyl = cylinder(11, 64);
  const RenderWorld w = partWorld(cyl, double3(260, -300, 260), double3(0, 0, 75), 0.6);
  FrameOutputs out;
  if (!drawLines(r, w, true, false, &out)) {
    return;
  }
  /* The facets as one: what the lines must keep to. */
  const Traced merged = traceAll(w, [](int f) { return f < 2 ? f : 2; });
  const Traced facets = traceAll(w, [](int f) { return f; });
  const LineCheck c = compare(out.factor, merged);
  int facetChanges = 0;
  for (int y = 0; y < int(kH); y++) {
    for (int x = 0; x + 1 < int(kW); x++) {
      facetChanges += facets.at(x, y) != facets.at(x + 1, y) && merged.at(x, y) == merged.at(x + 1, y) ? 1 : 0;
    }
  }
  printf("a cylinder of 64 facets: %d line pixels, %d away from the rims and the silhouette; %d changes there, %d "
         "without a line; %d changes of facet across x\n",
         c.lines, c.stray, c.changes, c.missed, facetChanges);
  CHECK(c.lines > 300 && c.stray == 0 && c.missed == 0 && facetChanges > 500);
}

void testCavity(Renderer &r)
{
  const RenderWorld w = partWorld(steppedPart(9), double3(350, -260, 240), double3(100, 50, 15), 0.5);
  FrameOutputs out;
  if (!drawLines(r, w, false, true, &out)) {
    return;
  }
  const Traced t = traceAll(w, [](int f) { return f; });
  /* Flat: the pixel and all within 2 on one face. Edges: pairs of pixels across them, by the faces either side. */
  int flat = 0, flatWrong = 0, convex = 0, convexLight = 0, concave = 0, concaveDark = 0;
  float worstFlat = 0.0f;
  for (int y = 2; y < int(kH) - 2; y++) {
    for (int x = 2; x < int(kW) - 2; x++) {
      const int here = t.at(x, y);
      if (here < 0) {
        continue;
      }
      bool same = true;
      for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
          same = same && t.at(x + dx, y + dy) == here;
        }
      }
      const float f = factorAt(out.factor, x, y);
      if (same) {
        flat++;
        worstFlat = std::fmax(worstFlat, std::fabs(f - 1.0f));
        flatWrong += std::fabs(f - 1.0f) > 0.01f ? 1 : 0;
      }
      const int right = t.at(x + 1, y) % 1000, face = here % 1000;
      auto across = [&](int a, int b) { return (face == a && right == b) || (face == b && right == a); };
      const float most = std::fmax(f, factorAt(out.factor, x + 1, y)), least = std::fmin(f, factorAt(out.factor, x + 1, y));
      if (across(TopC, EndHigh) || across(TopB, RiserBC) || across(Front, EndHigh)) {
        convex++;
        convexLight += most > 1.1f ? 1 : 0;
      }
      if (across(TopC, RiserBC)) {
        concave++;
        concaveDark += least < 0.9f ? 1 : 0;
      }
    }
  }
  printf("cavity: %d flat pixels, %d off 1 by more than 0.01 (worst %.4f); convex edges %d of %d lighter than 1.1; "
         "the concave edge %d of %d darker than 0.9\n",
         flat, flatWrong, double(worstFlat), convexLight, convex, concaveDark, concave);
  CHECK(flat > 10000 && flatWrong == 0 && convex > 20 && convexLight >= convex * 9 / 10 && concave > 20 &&
        concaveDark >= concave * 9 / 10);
}

void testSharpen(Renderer &r)
{
  auto draw = [&](const RenderWorld &w, bool sharpen, FrameOutputs *out) {
    RenderCache cache(r.device());
    FrameSettings fs;
    fs.width = kW;
    fs.height = kH;
    fs.sharpen.on = sharpen;
    fs.sharpen.strength = 1.0f;
    return checkOk(r.render(cache, w, fs, out), "a frame to sharpen");
  };
  RenderWorld flatWorld = makeScene();
  flatWorld.objects.clear();
  for (const RenderWorld *w : {static_cast<const RenderWorld *>(nullptr), static_cast<const RenderWorld *>(&flatWorld)}) {
    const RenderWorld scene = makeScene();
    const RenderWorld &world = w ? *w : scene;
    FrameOutputs soft, sharp;
    if (!draw(world, false, &soft) || !draw(world, true, &sharp)) {
      return;
    }
    int outside = 0, changed = 0;
    const uint8_t *s = soft.display.data.data(), *d = sharp.display.data.data();
    for (int y = 0; y < int(kH); y++) {
      for (int x = 0; x < int(kW); x++) {
        for (int c = 0; c < 3; c++) {
          auto at = [&](int px, int py) {
            px = px < 0 ? 0 : px >= int(kW) ? int(kW) - 1 : px;
            py = py < 0 ? 0 : py >= int(kH) ? int(kH) - 1 : py;
            return int(s[(size_t(py) * kW + px) * 4 + c]);
          };
          const int taps[5] = {at(x, y), at(x - 1, y), at(x + 1, y), at(x, y - 1), at(x, y + 1)};
          int lo = 255, hi = 0;
          for (int v : taps) {
            lo = v < lo ? v : lo;
            hi = v > hi ? v : hi;
          }
          const int v = d[(size_t(y) * kW + x) * 4 + c];
          outside += v < lo || v > hi ? 1 : 0;
          changed += v != taps[0] ? 1 : 0;
        }
      }
    }
    std::string passes;
    for (const char *p : sharp.passes) {
      passes += std::string(" ") + p;
    }
    printf("%s: %d values outside their taps' range, %d changed; passes%s\n", w ? "a flat picture" : "the test scene",
           outside, changed, passes.c_str());
    CHECK(outside == 0 && (w ? changed == 0 : changed > 1000) && passes.find(" sharpen") != std::string::npos);
  }
}

/* A box turned 45° about z, seen from the front with an orthographic camera 8 high: its two side faces meet at a
 * vertical convex edge in the middle of the picture. Along the middle row: the outline's run in from the left
 * silhouette, and the cavity's band over the edge (factor above 1). */
void testWidth(Renderer &r)
{
  RenderWorld w;
  w.meshes.append(solids::meshOf(21, solids::box({1, 1, 1}), {0, 0, 0}));
  w.objects.append(object(21, 21, Mat4d::rotation(double3(0, 0, 1), kPi / 4), float3(0.7f, 0.7f, 0.7f), 0.0f, 0.6f));
  w.camera.projection = Projection::Orthographic;
  w.camera.orthoHeight = 8.0;
  w.camera.world = lookAt(double3(0, -10, 0), double3(0, 0, 0), double3(0, 0, 1));
  w.camera.nearClip = 1.0;
  w.camera.farClip = 100.0;
  for (uint32_t height : {1024u, 2048u}) {
    const uint32_t width = height / 2;
    const int expect = int(8 * height / 512);
    int outlineRun = 0, cavityBand = 0, cavityFirst = -1, cavityLast = -1;
    for (int pass = 0; pass < 2; pass++) {
      RenderCache cache(r.device());
      FrameSettings fs;
      fs.width = width;
      fs.height = height;
      fs.outline.on = pass == 0;
      fs.cavity.on = pass == 1;
      fs.outline.width = fs.cavity.width = 8.0f;
      fs.outputs.factor = fs.outputs.id = true;
      FrameOutputs out;
      if (!checkOk(r.render(cache, w, fs, &out), "a frame with wide lines")) {
        return;
      }
      const uint32_t y = height / 2;
      auto factor = [&](uint32_t x) {
        uint16_t h;
        memcpy(&h, &out.factor.data[int((size_t(y) * width + x) * 2)], 2);
        return reference::halfToFloat(h);
      };
      auto id = [&](uint32_t x) {
        uint32_t v;
        memcpy(&v, &out.id.data[int((size_t(y) * width + x) * 4)], 4);
        return v;
      };
      uint32_t x = 0;
      while (x < width && id(x) == 0) {
        x++;
      }
      if (pass == 0) {
        for (; x < width && id(x) != 0 && factor(x) < 0.9f; x++) {
          outlineRun++;
        }
      }
      else {
        for (; x < width; x++) {
          if (id(x) != 0 && factor(x) > 1.01f) {
            cavityBand++;
            cavityFirst = cavityFirst < 0 ? int(x) : cavityFirst;
            cavityLast = int(x);
          }
        }
      }
    }
    // A pixel counts when its sample across the edge passes together(), which fails where the two lie about
    // equally far from the edge (a 90° edge: from 0.24 to 0.76 of the width), so the band has a gap.
    printf("height %u: a width of 8 draws an outline %d pixels wide (expected %d); the cavity marks %d pixels "
           "(expected about %d) from x %d to %d\n",
           height, outlineRun, expect, cavityBand, expect, cavityFirst, cavityLast);
    CHECK(outlineRun == expect && std::abs(cavityBand - expect) <= 2);
  }
}

void testPlain(Renderer &r)
{
  RenderWorld w = makeScene();
  w.objects.clear();
  w.lights.environment.color = float3(0.8f, 0.05f, 0.05f);
  w.lights.environment.intensity = 1.0f;
  RenderCache cache(r.device());
  FrameSettings fs;
  fs.width = fs.height = 64;
  fs.toneMap = ToneMap::Plain;
  FrameOutputs out;
  if (!checkOk(r.render(cache, w, fs, &out), "a frame with the plain tone map")) {
    return;
  }
  auto srgb = [](double c) { return 255.0 * (c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055); };
  const double expect[3] = {srgb(0.8), srgb(0.05), srgb(0.05)};
  double worst = 0.0;
  for (size_t i = 0; i + 3 < out.display.data.size(); i += 4) {
    for (int c = 0; c < 3; c++) {
      worst = std::fmax(worst, std::fabs(double(out.display.data[int(i) + c]) - expect[c]));
    }
  }
  printf("plain: radiance (0.8, 0.05, 0.05) shown as (%d, %d, %d), expected (%.1f, %.1f, %.1f); worst %.2f of 255\n",
         out.display.data[0], out.display.data[1], out.display.data[2], expect[0], expect[1], expect[2], worst);
  CHECK(worst <= 1.0);
}

} // namespace

bool runLinesCase(const char *which, Renderer &r)
{
  const struct {
    const char *name;
    void (*run)(Renderer &);
  } cases[] = {{"lines_outline", testOutline}, {"lines_smooth", testSmooth}, {"lines_cavity", testCavity},
               {"lines_sharpen", testSharpen}, {"lines_width", testWidth}, {"post_plain", testPlain}};
  for (const auto &c : cases) {
    if (strcmp(which, c.name) == 0) {
      c.run(r);
      return true;
    }
  }
  return false;
}

} // namespace rtest
