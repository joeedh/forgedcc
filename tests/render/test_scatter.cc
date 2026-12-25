/* Subsurface scattering's passes, on WARP or the hardware adapter (stage 2 of
 * docs/plans/2026-12-21-subsurface-scattering.md, "Testing"). The scenes are planes under a sun straight above an
 * orthographic camera, so a surface's tangent plane is the picture's and the blur is a convolution in pixels.
 * - scatter_off: scattering off, or on with nothing that scatters, changes no byte of the radiance, and the passes
 *   don't run.
 * - scatter_even: an evenly lit plane is within 1% of the same plane unscattered, with w 1 and 0.5, the base color
 *   after the blur, MSAA and 16 samples, soft shadows, and shadows from the environment.
 * - scatter_edge: across a shadow's edge, each column's mean is the unscattered light convolved with Burley's profile
 *   (the profile integrated over each pixel, in C++), within 3% of the lit side; with w 1 and 0.5, MSAA, 16 samples
 *   and a sun with a size (soft shadows).
 * - scatter_thin: radii (d, 1 µm, 1 µm): green and blue stay unblurred, red follows the edge, and no pixel is NaN.
 * - scatter_touching: a white plane against a black one, another object: no light crosses between them.
 * - scatter_folded: one object of two slabs, a lit one 5 d above a shaded one, meeting on the picture: no light
 *   passes from one to the other.
 * - scatter_rim: a plane's slanted edge on a transparent background, with MSAA and 16 samples: the partly covered
 *   pixels are no brighter than unscattered, and their alpha is the same.
 * - scatter_data: depth, normals and ids are the same bytes with scattering on.
 * - scatter_again: drawn again unchanged, a frame encodes no bundle and uploads nothing; counts.scatterObjects.
 * - scatter_small: distances under half a pixel give the warning.
 * - scatter_parts: one object in three materials, of which only the smallest part scatters: its light is blurred within
 *   the part, within 3% of the reference, and the other parts' bytes are the unscattered ones; the warning counts the
 *   object once.
 * - scatter_parts_failed: the first part's program fails, so it is drawn with the fixed material and doesn't scatter,
 *   and the part after it does; with a program that works the picture is the one that fixed materials give. (A frame
 *   waits for its programs, so none is drawn while one is still being compiled.) */
#include "test_scatter.h"

#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"
#include "harness.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace forgedcc;
using namespace forgedcc::render;

namespace rtest {

namespace {

constexpr uint32_t kSize = 128;
constexpr double kHeight = 4.0; /* the orthographic view's height: a pixel is kHeight / kSize */
constexpr double kPi = 3.14159265358979323846;

struct Look {
  float subsurface = 1.0f;
  float3 distance{0.15f, 0.15f, 0.15f};
  float3 color{0.8f, 0.8f, 0.8f};
  bool shadowed = false; /* a box behind the camera shades x < 0 */
};

RenderWorld flatWorld(const Look &look)
{
  RenderWorld w;
  w.meshes.append(testing::makePlane(1, 10.0f, 10.0f));
  w.meshes.append(testing::makeBox(2, float3(5.0f, 10.0f, 0.5f)));
  RenderObject plane = object(1, 1, Mat4d(), look.color, 0.0f, 1.0f);
  plane.material.subsurface = look.subsurface;
  plane.material.scatterDistance = look.distance;
  w.objects.append(plane);
  if (look.shadowed) {
    w.objects.append(object(2, 2, Mat4d::translation(double3(-5, 0, 13)), float3(0.5f, 0.5f, 0.5f), 0.0f, 1.0f));
  }
  w.lights.sun.direction = float3(0.0f, 0.0f, -1.0f);
  w.lights.sun.intensity = 3.0f;
  w.lights.environment.intensity = 0.0f;
  w.camera.projection = Projection::Orthographic;
  w.camera.orthoHeight = kHeight;
  w.camera.world = lookAt(double3(0, 0, 10), double3(0, 0, 0), double3(0, 1, 0));
  w.camera.nearClip = 1.0;
  w.camera.farClip = 100.0;
  return w;
}

FrameSettings settingsFor(bool on, uint32_t accumulate = 1, uint32_t samples = 4)
{
  FrameSettings s;
  s.width = s.height = kSize;
  s.toneMap = ToneMap::Plain;
  s.samples = samples;
  s.accumulate = accumulate;
  s.outputs.hdr = true;
  s.scatter.on = on;
  return s;
}

bool draw(Renderer &r, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out)
{
  RenderCache cache(r.device());
  return checkOk(r.render(cache, w, s, out), "rendering");
}

double hdrAt(const FrameOutputs &out, uint32_t x, uint32_t y, int c)
{
  if (out.hdr.bytesPerTexel == 8) {
    return halfAt(out.hdr, x, y, c) * out.hdrScale;
  }
  float v;
  memcpy(&v, out.hdr.data.data() + (size_t(y) * out.hdr.width + x) * 16 + c * 4, 4);
  return double(v) * out.hdrScale;
}

/* Each column's mean over the rows, channel @p c. */
std::vector<double> columns(const FrameOutputs &out, int c)
{
  std::vector<double> m(kSize, 0.0);
  for (uint32_t y = 0; y < kSize; y++) {
    for (uint32_t x = 0; x < kSize; x++) {
      m[x] += hdrAt(out, x, y, c) / kSize;
    }
  }
  return m;
}

bool anyNan(const FrameOutputs &out)
{
  for (uint32_t y = 0; y < kSize; y++) {
    for (uint32_t x = 0; x < kSize; x++) {
      for (int c = 0; c < 4; c++) {
        if (!std::isfinite(hdrAt(out, x, y, c))) {
          return true;
        }
      }
    }
  }
  return false;
}

double burley(double r, double d)
{
  return (std::exp(-r / d) + std::exp(-r / (3.0 * d))) / (8.0 * kPi * d * r);
}

/* Burley's profile with distance @p d pixels, integrated over each pixel and summed down the columns: the 1D kernel
 * a column's mean is convolved with, normalized to 1. Index k is the offset k − half. */
std::vector<double> kernel(double d, int half)
{
  constexpr int kSub = 8;
  std::vector<double> k(size_t(2 * half + 1), 0.0);
  double total = 0.0;
  for (int dx = -half; dx <= half; dx++) {
    for (int dy = -half; dy <= half; dy++) {
      double sum = 0.0;
      for (int i = 0; i < kSub * kSub; i++) {
        const double x = dx + (i % kSub + 0.5) / kSub - 0.5, y = dy + (i / kSub + 0.5) / kSub - 0.5;
        sum += burley(std::sqrt(x * x + y * y), d);
      }
      k[size_t(dx + half)] += sum / (kSub * kSub);
    }
  }
  for (double v : k) {
    total += v;
  }
  for (double &v : k) {
    v /= total;
  }
  return k;
}

/* What the scattered picture's column means should be: specular S, unscattered diffuse (1 − w) D, and the rest
 * convolved with the kernel; D beyond the picture is its last column's. */
std::vector<double> expected(const std::vector<double> &off, const std::vector<double> &specular, double w, double d)
{
  const int half = 100;
  const std::vector<double> k = kernel(d, half);
  std::vector<double> e(kSize);
  for (int x = 0; x < int(kSize); x++) {
    double blurred = 0.0;
    for (int j = -half; j <= half; j++) {
      const int at = std::min(std::max(x + j, 0), int(kSize) - 1);
      blurred += k[size_t(j + half)] * (off[size_t(at)] - specular[size_t(at)]);
    }
    const double diffuse = off[size_t(x)] - specular[size_t(x)];
    e[size_t(x)] = specular[size_t(x)] + (1.0 - w) * diffuse + w * blurred;
  }
  return e;
}

void testOff(Renderer &r)
{
  Look plain;
  plain.subsurface = 0.0f;
  Look scattering;
  for (int which = 0; which < 2; which++) {
    /* 0: a scattering material with scattering off; 1: on, with nothing that scatters. */
    FrameOutputs a, b;
    if (!draw(r, flatWorld(plain), settingsFor(false), &a) ||
        !draw(r, flatWorld(which == 0 ? scattering : plain), settingsFor(which == 1), &b)) {
      return;
    }
    check(a.hdr.data.size() == b.hdr.data.size() &&
              memcmp(a.hdr.data.data(), b.hdr.data.data(), a.hdr.data.size()) == 0,
          which == 0 ? "off: the same bytes as w = 0" : "on, nothing scatters: the same bytes as off", __LINE__);
    check(b.counts.scatterObjects == 0, "nothing drawn again", __LINE__);
  }
}

void testEven(Renderer &r, bool hardware)
{
  struct Case {
    const char *name;
    float w;
    bool colorAfter;
    uint32_t accumulate, samples;
    bool environment;
    float sunAngle;
  };
  const Case cases[] = {{"w 1", 1.0f, false, 1, 4, false, 0.0f},
                        {"w 0.5", 0.5f, false, 1, 4, false, 0.0f},
                        {"color after", 1.0f, true, 1, 4, false, 0.0f},
                        {"one sample", 1.0f, false, 1, 1, false, 0.0f},
                        {"16 samples", 1.0f, false, 16, 4, false, 0.0f},
                        {"soft shadows", 1.0f, false, 16, 4, false, 0.05f},
                        {"environment shadows", 1.0f, false, 16, 4, true, 0.0f}};
  for (const Case &c : cases) {
    Look look;
    look.subsurface = c.w;
    RenderWorld w = flatWorld(look);
    w.lights.sun.angle = c.sunAngle;
    if (c.sunAngle > 0.0f) {
      /* A caster whose shadow falls off the picture, so the sun's soft shadows are drawn. */
      w.objects.append(object(2, 2, Mat4d::translation(double3(8, 0, 13)), float3(0.5f, 0.5f, 0.5f), 0.0f, 1.0f));
    }
    if (c.environment) {
      w.lights.environment.color = float3(0.3f, 0.3f, 0.3f);
      w.lights.environment.intensity = 1.0f;
    }
    FrameSettings on = settingsFor(true, c.accumulate, c.samples), off = settingsFor(false, c.accumulate, c.samples);
    on.scatter.colorAfter = c.colorAfter;
    on.environmentShadows = off.environmentShadows = c.environment;
    FrameOutputs a, b;
    if (!draw(r, w, off, &a) || !draw(r, w, on, &b)) {
      return;
    }
    double worst = 0.0;
    for (uint32_t y = 0; y < kSize; y++) {
      for (uint32_t x = 0; x < kSize; x++) {
        for (int ch = 0; ch < 3; ch++) {
          const double ref = hdrAt(a, x, y, ch);
          worst = std::fmax(worst, std::fabs(hdrAt(b, x, y, ch) - ref) / std::fmax(ref, 1e-3));
        }
      }
    }
    printf("even, %s (%s): worst %.4f\n", c.name, hardware ? "hardware" : "warp", worst);
    check(worst <= 0.01, c.name, __LINE__);
    check(b.counts.scatterObjects == 1, "the plane drawn again", __LINE__);
  }
}

/* The edge in the columns' means against the reference; returns false if it couldn't draw. @p channel is checked;
 * the others are checked unblurred when @p thin. */
bool edgeCase(Renderer &r, const char *name, float w, uint32_t accumulate, uint32_t samples, float sunAngle,
              const float3 &distance, int channel, bool thin)
{
  Look look;
  look.subsurface = w;
  look.distance = distance;
  look.shadowed = true;
  Look dark = look;
  dark.color = float3(0.0f, 0.0f, 0.0f);
  RenderWorld lit = flatWorld(look), specularOnly = flatWorld(dark);
  lit.lights.sun.angle = specularOnly.lights.sun.angle = sunAngle;
  FrameOutputs off, spec, on;
  if (!draw(r, lit, settingsFor(false, accumulate, samples), &off) ||
      !draw(r, specularOnly, settingsFor(false, accumulate, samples), &spec) ||
      !draw(r, lit, settingsFor(true, accumulate, samples), &on)) {
    return false;
  }
  check(!anyNan(on), "no NaN", __LINE__);
  const std::vector<double> o = columns(off, channel), s = columns(spec, channel), g = columns(on, channel);
  const double litLevel = o[kSize - 8], shadeLevel = o[8];
  check(shadeLevel < 0.3 * litLevel, "the box shades the left half", __LINE__);
  const std::vector<double> e = expected(o, s, w, distance[channel] / (kHeight / kSize));
  double worst = 0.0;
  for (uint32_t x = 34; x < 94; x++) {
    worst = std::fmax(worst, std::fabs(g[x] - e[x]) / litLevel);
  }
  /* How far the light reaches into the shade: unscattered, against scattered. */
  printf("edge, %s: worst %.4f of the lit side; column 56: off %.4f, on %.4f, expected %.4f\n", name, worst, o[56],
         g[56], e[56]);
  check(worst <= 0.03, name, __LINE__);
  check(g[56] > o[56] + 0.02 * litLevel, "light reaches into the shade", __LINE__);
  if (thin) {
    for (int c = 0; c < 3; c++) {
      if (c == channel) {
        continue;
      }
      const std::vector<double> oc = columns(off, c), gc = columns(on, c);
      double far = 0.0;
      for (uint32_t x = 0; x < kSize; x++) {
        far = std::fmax(far, std::fabs(gc[x] - oc[x]) / litLevel);
      }
      printf("edge, %s: channel %d unblurred to %.4f\n", name, c, far);
      check(far <= 0.01, "a channel under half a pixel is left unblurred", __LINE__);
    }
  }
  return true;
}

void testEdge(Renderer &r)
{
  const float3 d(0.15f, 0.15f, 0.15f);
  edgeCase(r, "w 1", 1.0f, 1, 4, 0.0f, d, 0, false) && edgeCase(r, "w 0.5", 0.5f, 1, 4, 0.0f, d, 0, false) &&
      edgeCase(r, "one sample", 1.0f, 1, 1, 0.0f, d, 1, false) &&
      edgeCase(r, "16 samples", 1.0f, 16, 4, 0.0f, d, 2, false) &&
      edgeCase(r, "16 samples, soft shadows", 1.0f, 16, 4, 0.05f, d, 0, false);
}

void testThin(Renderer &r)
{
  edgeCase(r, "radii (d, 1 um, 1 um)", 1.0f, 1, 4, 0.0f, float3(0.15f, 1e-6f, 1e-6f), 0, true);
}

void testTouching(Renderer &r)
{
  RenderWorld w = flatWorld(Look());
  w.objects.clear();
  w.meshes.append(testing::makePlane(3, 2.0f, 10.0f));
  for (int side = 0; side < 2; side++) {
    RenderObject o = object(uint32_t(side + 1), 3, Mat4d::translation(double3(side == 0 ? -2 : 2, 0, 0)),
                            side == 0 ? float3(0.0f, 0.0f, 0.0f) : float3(0.8f, 0.8f, 0.8f), 0.0f, 1.0f);
    o.material.subsurface = 1.0f;
    o.material.scatterDistance = float3(0.15f, 0.15f, 0.15f);
    w.objects.append(o);
  }
  FrameOutputs off, on;
  if (!draw(r, w, settingsFor(false), &off) || !draw(r, w, settingsFor(true), &on)) {
    return;
  }
  const std::vector<double> o = columns(off, 0), g = columns(on, 0);
  double worst = 0.0;
  for (uint32_t x = 4; x < kSize - 4; x++) {
    if (x >= 62 && x <= 65) {
      continue; /* the seam's pixels hold both */
    }
    worst = std::fmax(worst, std::fabs(g[x] - o[x]) / o[kSize - 8]);
  }
  printf("touching: worst %.4f of the white side\n", worst);
  check(worst <= 0.02, "no light crosses between objects", __LINE__);
  check(on.counts.scatterObjects == 2, "both drawn again", __LINE__);
}

void testFolded(Renderer &r)
{
  /* Mesh 3: a slab over x < 0 at z = 0.75 (5 d), and one over x > 0 at z = 0; the box shades x > 0. */
  RenderMesh folded = testing::makePlane(3, 5.0f, 10.0f);
  const RenderMesh lower = testing::makePlane(3, 5.0f, 10.0f);
  for (int v = 0; v < int(folded.positions.size()); v += 3) {
    folded.positions[v] -= 5.0f;
    folded.positions[v + 2] = 0.75f;
  }
  const uint32_t base = uint32_t(folded.positions.size() / 3);
  for (int v = 0; v < int(lower.positions.size()); v += 3) {
    folded.positions.append(lower.positions[v] + 5.0f);
    folded.positions.append(lower.positions[v + 1]);
    folded.positions.append(lower.positions[v + 2]);
    for (int k = 0; k < 3; k++) {
      folded.normals.append(lower.normals[v + k]);
    }
  }
  for (uint32_t i : lower.indices) {
    folded.indices.append(base + i);
  }
  folded.computeBounds();
  RenderWorld w = flatWorld(Look());
  w.meshes.append(folded);
  w.objects[0].mesh = 3;
  w.objects.append(object(2, 2, Mat4d::translation(double3(5, 0, 13)), float3(0.5f, 0.5f, 0.5f), 0.0f, 1.0f));
  FrameOutputs off, on;
  if (!draw(r, w, settingsFor(false), &off) || !draw(r, w, settingsFor(true), &on)) {
    return;
  }
  const std::vector<double> o = columns(off, 0), g = columns(on, 0);
  const double litLevel = o[8];
  double gained = 0.0;
  for (uint32_t x = 66; x < 110; x++) {
    gained = std::fmax(gained, (g[x] - o[x]) / litLevel);
  }
  printf("folded: lit %.4f, shaded %.4f, the shaded slab gains at most %.4f of the lit one\n", litLevel, o[100],
         gained);
  check(o[100] < 0.3 * litLevel, "the lower slab is shaded", __LINE__);
  check(gained <= 0.02, "no light passes between the slabs", __LINE__);
}

void testRim(Renderer &r)
{
  constexpr double kAngle = 20.0 * kPi / 180.0;
  RenderWorld w = flatWorld(Look());
  w.objects[0].world = Mat4d::rotation(double3(0, 0, 1), kAngle) * Mat4d::translation(double3(10, 0, 0));
  for (uint32_t n : {1u, 16u}) {
    FrameSettings off = settingsFor(false, n), on = settingsFor(true, n);
    off.transparent = on.transparent = true;
    off.outputs.toneMapped = on.outputs.toneMapped = true;
    FrameOutputs a, b;
    if (!draw(r, w, off, &a) || !draw(r, w, on, &b)) {
      return;
    }
    int edge = 0;
    double brighter = 0.0, alpha = 0.0;
    for (uint32_t y = 0; y < kSize; y++) {
      for (uint32_t x = 0; x < kSize; x++) {
        const double ca = halfAt(a.toneMapped, x, y, 3), cb = halfAt(b.toneMapped, x, y, 3);
        alpha = std::fmax(alpha, std::fabs(ca - cb));
        if (ca <= 0.0 || ca >= 1.0) {
          continue;
        }
        edge++;
        for (int c = 0; c < 3; c++) {
          brighter = std::fmax(brighter, halfAt(b.toneMapped, x, y, c) - halfAt(a.toneMapped, x, y, c) * 1.02);
        }
      }
    }
    printf("rim, %u sample%s: %d edge pixels, at most %.4f brighter, alpha off by %.5f\n", n, n > 1 ? "s" : "", edge,
           brighter, alpha);
    check(edge > 20, "the edge is partly covered", __LINE__);
    check(brighter <= 0.005, "the rim is no brighter", __LINE__);
    check(alpha <= 1e-3, "alpha is the same", __LINE__);
  }
}

void testData(Renderer &r)
{
  Look look;
  look.shadowed = true;
  const RenderWorld w = flatWorld(look);
  FrameSettings off = settingsFor(false), on = settingsFor(true);
  for (FrameSettings *s : {&off, &on}) {
    s->outputs.depth = s->outputs.normal = s->outputs.id = true;
  }
  FrameOutputs a, b;
  if (!draw(r, w, off, &a) || !draw(r, w, on, &b)) {
    return;
  }
  const gpu::Readback *pairs[3][2] = {{&a.depth, &b.depth}, {&a.normal, &b.normal}, {&a.id, &b.id}};
  for (auto &p : pairs) {
    check(p[0]->data.size() > 0 && p[0]->data.size() == p[1]->data.size() &&
              memcmp(p[0]->data.data(), p[1]->data.data(), p[0]->data.size()) == 0,
          "a data output is the same bytes", __LINE__);
  }
}

void testAgain(Renderer &r)
{
  Look look;
  look.shadowed = true;
  const RenderWorld w = flatWorld(look);
  RenderCache cache(r.device());
  for (uint32_t n : {1u, 16u}) {
    FrameOutputs first, second;
    if (!checkOk(r.render(cache, w, settingsFor(true, n), &first), "rendering") ||
        !checkOk(r.render(cache, w, settingsFor(true, n), &second), "rendering again")) {
      return;
    }
    printf("again, %u: bundles %u then %u, bytes %llu then %llu\n", n, first.counts.bundlesEncoded,
           second.counts.bundlesEncoded, (unsigned long long)first.counts.bytesUploaded,
           (unsigned long long)second.counts.bytesUploaded);
    check(first.counts.scatterObjects == 1, "the plane drawn again", __LINE__);
    check(second.counts.bundlesEncoded == 0, "no bundle encoded again", __LINE__);
    check(second.counts.bytesUploaded == 0, "nothing uploaded again", __LINE__);
    check(second.hdr.data.size() == first.hdr.data.size() &&
              memcmp(second.hdr.data.data(), first.hdr.data.data(), first.hdr.data.size()) == 0,
          "the same picture", __LINE__);
  }
}

void testSmall(Renderer &r)
{
  Look look;
  look.distance = float3(1e-4f, 1e-4f, 1e-4f);
  FrameOutputs out;
  if (!draw(r, flatWorld(look), settingsFor(true), &out)) {
    return;
  }
  bool warned = false;
  for (const auto &p : out.problems) {
    warned = warned || strstr(p.c_str(), "half a pixel") != nullptr;
  }
  check(warned, "the warning", __LINE__);
  FrameOutputs fine;
  if (!draw(r, flatWorld(Look()), settingsFor(true), &fine)) {
    return;
  }
  check(fine.problems.size() == 0, "no warning at 4.8 pixels", __LINE__);
}

/* Three strips of one plane, a part each: x from -10 to -1, to 1 and to 10, so the middle one is columns 32 to 95. */
RenderWorld stripsWorld(const RenderMaterial (&materials)[3])
{
  RenderWorld w = flatWorld(Look{0.0f, float3(0.15f, 0.15f, 0.15f), float3(0.8f, 0.8f, 0.8f), true});
  RenderMesh strips;
  strips.id = 3;
  strips.version = 1;
  const float ends[4] = {-10.0f, -1.0f, 1.0f, 10.0f};
  for (int i = 0; i < 3; i++) {
    const uint32_t base = strips.vertexCount();
    for (const float3 &at : {float3(ends[i], -10.0f, 0.0f), float3(ends[i + 1], -10.0f, 0.0f),
                             float3(ends[i + 1], 10.0f, 0.0f), float3(ends[i], 10.0f, 0.0f)})
    {
      for (int c = 0; c < 3; c++) {
        strips.positions.append(at[c]);
      }
      for (float v : {0.0f, 0.0f, 1.0f}) {
        strips.normals.append(v);
      }
    }
    strips.parts.append({uint32_t(strips.indices.size()), 6});
    for (uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) {
      strips.indices.append(base + k);
    }
  }
  strips.computeBounds();
  w.meshes.append(strips);
  w.objects[0].mesh = 3;
  w.objects[0].material = materials[2];
  w.objects[0].partMaterials = 0;
  for (const RenderMaterial &m : materials) {
    w.partMaterials.append(m);
  }
  return w;
}

RenderMaterial stripMaterial(float subsurface, float gray)
{
  RenderMaterial m;
  m.baseColor = float3(gray, gray, gray);
  m.roughness = 1.0f;
  m.subsurface = subsurface;
  m.scatterDistance = float3(0.15f, 0.15f, 0.15f);
  return m;
}

/* The columns' means where only columns @p first to @p last scatter: taps on others are left out, and the rest count
 * for more. */
double expectedWithin(const std::vector<double> &off, const std::vector<double> &specular, const std::vector<double> &k,
                      int x, int first, int last)
{
  const int half = int(k.size() / 2);
  double sum = 0.0, weight = 0.0;
  for (int at = std::max(first, x - half); at <= std::min(last, x + half); at++) {
    const double here = k[size_t(at - x + half)];
    sum += here * (off[size_t(at)] - specular[size_t(at)]);
    weight += here;
  }
  return specular[size_t(x)] + sum / weight;
}

/* Whether column @p x of the two is the same bytes. */
bool sameColumn(const FrameOutputs &a, const FrameOutputs &b, uint32_t x)
{
  for (uint32_t y = 0; y < kSize; y++) {
    for (int c = 0; c < 3; c++) {
      if (hdrAt(a, x, y, c) != hdrAt(b, x, y, c)) {
        return false;
      }
    }
  }
  return true;
}

/* How far columns 36 to 91 of @p on are from the reference for the middle strip alone, of the lit side's level. */
double middleStripOff(Renderer &r, const FrameOutputs &off, const FrameOutputs &on)
{
  FrameOutputs dark;
  if (!draw(r, stripsWorld({stripMaterial(0, 0), stripMaterial(0, 0), stripMaterial(0, 0)}), settingsFor(false), &dark)) {
    return INFINITY;
  }
  const std::vector<double> o = columns(off, 0), s = columns(dark, 0), g = columns(on, 0);
  const std::vector<double> k = kernel(0.15 / (kHeight / kSize), 100);
  double worst = 0.0;
  for (int x = 32; x < 96; x++) {
    worst = std::fmax(worst, std::fabs(g[size_t(x)] - expectedWithin(o, s, k, x, 32, 95)) / o[90]);
  }
  printf("strips: worst %.4f of the lit side; column 56: off %.4f, on %.4f\n", worst, o[56], g[56]);
  check(g[56] > o[56] + 0.02 * o[90], "light reaches into the shade", __LINE__);
  return worst;
}

void testParts(Renderer &r)
{
  const RenderWorld w = stripsWorld({stripMaterial(0, 0.8f), stripMaterial(1, 0.8f), stripMaterial(0, 0.8f)});
  FrameOutputs off, on;
  if (!checkOk(w.validate(), "the world") || !draw(r, w, settingsFor(false), &off) ||
      !draw(r, w, settingsFor(true), &on)) {
    return;
  }
  check(on.counts.scatterObjects == 1 && on.counts.objectsDrawn == 2, "one object scatters", __LINE__);
  check(middleStripOff(r, off, on) <= 0.03, "the part's light is blurred within it", __LINE__);
  int changed = 0;
  for (uint32_t x = 0; x < kSize; x++) {
    changed += (x < 32 || x > 95) && !sameColumn(off, on, x);
  }
  check(changed == 0, "the other parts are the same bytes", __LINE__);
  /* Two parts under half a pixel: one object in the warning. */
  RenderWorld thin = w;
  for (int i = 0; i < 2; i++) {
    thin.partMaterials[i].subsurface = 1.0f;
    thin.partMaterials[i].scatterDistance = float3(1e-4f, 1e-4f, 1e-4f);
  }
  if (draw(r, thin, settingsFor(true), &on)) {
    check(on.problems.size() == 1 && strstr(on.problems[0].c_str(), "1 object scatters") != nullptr, "the warning",
          __LINE__);
  }
}

const char *kStripText = R"(import mesh_interface;
Lit litAt(FragmentIn i, Shading shading)
{
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = materialValues[objects[i.slot].id.y].rgb;
    s.metallic = 0.0;
    s.roughness = 1.0;
    s.emission = float3(0.0);
    s.subsurface = 1.0;
    s.scatterDistance = float3(0.15);
    return litBy(s, reachingAt(i, shading), shading);
}
)";

void testPartsFailed(Renderer &r)
{
  const RenderWorld fixed = stripsWorld({stripMaterial(1, 0.8f), stripMaterial(1, 0.8f), stripMaterial(0, 0.8f)});
  RenderWorld w = fixed;
  RenderShader network;
  network.source = "import mesh_interface;\nLit litAt(FragmentIn i, Shading shading) { return nothing; }\n";
  network.scatters = true;
  for (float v : {0.8f, 0.8f, 0.8f, 0.0f}) {
    network.values.append(v);
  }
  w.shaders.append(network);
  w.partMaterials[0].shader = 0;
  const FrameSettings s = settingsFor(true);
  FrameOutputs off, failed, ready, reference;
  RenderCache cache(r.device());
  if (!draw(r, w, settingsFor(false), &off) || !checkOk(r.render(cache, w, s, &failed), "rendering")) {
    return;
  }
  check(failed.counts.programsFailed == 1, "the program fails", __LINE__);
  int changed = 0;
  for (uint32_t x = 0; x < 32; x++) {
    changed += !sameColumn(off, failed, x);
  }
  check(changed == 0, "the failed part is unscattered", __LINE__);
  check(middleStripOff(r, off, failed) <= 0.03, "the part after it scatters", __LINE__);
  w.shaders[0].source = kStripText;
  if (!checkOk(r.render(cache, w, s, &ready), "rendering") || !draw(r, fixed, s, &reference)) {
    return;
  }
  changed = 0;
  for (uint32_t x = 0; x < kSize; x++) {
    changed += !sameColumn(reference, ready, x);
  }
  printf("with a program that works, %d columns aren't the fixed materials'\n", changed);
  check(ready.counts.programsFailed == 0 && ready.counts.scatterObjects == 1 && changed == 0,
        "with a program that works, it is the fixed materials' picture", __LINE__);
}

} // namespace

bool runScatterCase(const char *which, Renderer &r, bool hardware)
{
  if (strcmp(which, "scatter_off") == 0) {
    testOff(r);
  }
  else if (strcmp(which, "scatter_even") == 0) {
    testEven(r, hardware);
  }
  else if (strcmp(which, "scatter_edge") == 0) {
    testEdge(r);
  }
  else if (strcmp(which, "scatter_thin") == 0) {
    testThin(r);
  }
  else if (strcmp(which, "scatter_touching") == 0) {
    testTouching(r);
  }
  else if (strcmp(which, "scatter_folded") == 0) {
    testFolded(r);
  }
  else if (strcmp(which, "scatter_rim") == 0) {
    testRim(r);
  }
  else if (strcmp(which, "scatter_data") == 0) {
    testData(r);
  }
  else if (strcmp(which, "scatter_again") == 0) {
    testAgain(r);
  }
  else if (strcmp(which, "scatter_small") == 0) {
    testSmall(r);
  }
  else if (strcmp(which, "scatter_parts") == 0) {
    testParts(r);
  }
  else if (strcmp(which, "scatter_parts_failed") == 0) {
    testPartsFailed(r);
  }
  else {
    return false;
  }
  return true;
}

} // namespace rtest
