/* The rules of shadows from the environment (docs/renderer/shadows.md).
 * - sky_ao: AO darkens the highlight and not the diffuse light with the setting on, both with it off.
 * - sky_soft: a frame with a soft light, or a sun whose own maps are drawn, takes the same light away as one without.
 * - sky_below: light from under a floor reaches nothing that stands on it; an object that casts no shadow darkens
 *   nothing; the same object casting does.
 * - sky_above: an open floor keeps all its light in a sample from straight above, square to it.
 * - sky_surfaces: shading normals turned away from the geometry's, an open sheet from behind, a mirror.
 * - sky_stale: a repeated call writes nothing, and after any change of the environment or the settings a frame is the
 *   one that a new renderer draws.
 * - sky_odd: black, constant and huge environments give finite light from 0 up.
 * - sky_output: one sample ignores the setting; data outputs, alpha and the radiance for an `.hdr` are what they were.
 * - sky_again: the same bytes in another process. */
#include "test_sky.h"

#include "harness.h"
#include "scene.h"

#include "forgedcc/render/testing/meshes.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include <windows.h>

namespace rtest::sky {

using namespace forgedcc;
using namespace forgedcc::render;

namespace {

bool same(const gpu::Readback &a, const gpu::Readback &b)
{
  return a.data.size() > 0 && a.data.size() == b.data.size() && memcmp(a.data.data(), b.data.data(), a.data.size()) == 0;
}

/* Every pixel and channel's largest difference, as a share of @p of. */
template <class F> double worstOver(F &&difference)
{
  double worst = 0.0;
  for (uint32_t k = 0; k < kImage * kImage * 3; k++) {
    worst = std::fmax(worst, std::fabs(difference(k / 3 % kImage, k / 3 / kImage, int(k % 3))));
  }
  return worst;
}

RenderWorld world(const Environment &e)
{
  Blocks b;
  b.floor(3.0f);
  b.box(double3(0, 0, 0.5), double3(0.5, 0.5, 0.5));
  b.box(double3(-1.2, 0.2, 0.2), double3(0.3, 0.6, 0.2));
  b.world.lights.sun.intensity = 0.0f;
  b.world.lights.environment = e;
  b.look(double3(7, -9, 8), double3(0, 0, 0.3), 4.5);
  return b.world;
}

/* Settings with small maps, for pictures that are only compared with each other: every sample draws the maps. */
FrameSettings quick(uint32_t samples, bool on)
{
  FrameSettings s = settings(samples, on);
  s.environmentShadowSize = s.shadowMapSize = 512;
  s.pointShadowSize = 128;
  s.environmentSize = 64;
  s.specularSize = 32;
  return s;
}

void testAo(Renderer &r)
{
  /* [black, grey][setting][AO] */
  FrameOutputs out[2][2][2];
  for (int i = 0; i < 8; i++) {
    RenderWorld w = world(gradient());
    for (RenderObject &o : w.objects) {
      const float c = i & 4 ? kColor : 0.0f;
      o.material.baseColor = float3(c, c, c);
      o.material.roughness = 0.4f;
    }
    FrameSettings s = quick(16, (i & 2) != 0);
    s.ao.on = (i & 1) != 0;
    if (!draw(r, w, s, &out[i >> 2][i >> 1 & 1][i & 1])) {
      return;
    }
  }
  auto at = [&](int grey, int on, int ao) {
    return [&out, grey, on, ao](uint32_t x, uint32_t y, int c) { return radianceAt(out[grey][on][ao], x, y, c); };
  };
  /* A black surface has only the highlight, which the setting leaves alone, AO on or off. */
  const double highlight = std::fmax(
      worstOver([&](uint32_t x, uint32_t y, int c) { return at(0, 1, 0)(x, y, c) - at(0, 0, 0)(x, y, c); }),
      worstOver([&](uint32_t x, uint32_t y, int c) { return at(0, 1, 1)(x, y, c) - at(0, 0, 1)(x, y, c); }));
  /* With the setting, AO takes from a grey surface what it takes from the black one: the highlight's part. */
  const double diffuse = worstOver([&](uint32_t x, uint32_t y, int c) {
    return at(1, 1, 1)(x, y, c) - at(1, 1, 0)(x, y, c) - (at(0, 0, 1)(x, y, c) - at(0, 0, 0)(x, y, c));
  });
  /* Without it, more: and where AO finds nothing in the way, the two are alike. */
  const double both = worstOver([&](uint32_t x, uint32_t y, int c) {
    return at(1, 0, 1)(x, y, c) - at(1, 0, 0)(x, y, c) - (at(0, 0, 1)(x, y, c) - at(0, 0, 0)(x, y, c));
  });
  const double ao = worstOver([&](uint32_t x, uint32_t y, int c) { return at(0, 0, 1)(x, y, c) - at(0, 0, 0)(x, y, c); });
  printf("ao: the setting changes the highlight by %.5f at most; with it AO changes the diffuse light by %.5f, without it "
         "by %.4f; AO changes the highlight by %.4f\n",
         highlight, diffuse, both, ao);
  CHECK(highlight <= 1e-3 && diffuse <= 2e-3 && both > 0.1 && ao > 0.005);
}

void testSoft(Renderer &r)
{
  RenderWorld plain = world(gradient()), lit = plain;
  PointLight ball;
  ball.position = double3(1.5, -1.5, 2.5);
  ball.shape = LightShape::Sphere;
  ball.radius = 0.3f;
  ball.intensity = 6.0f;
  ball.shadowed = true;
  lit.lights.points.append(ball);
  constexpr uint32_t kSamples = 8;
  FrameOutputs a, b;
  if (!draw(r, plain, quick(kSamples, true), &a) || !draw(r, plain, quick(kSamples, false), &b)) {
    return;
  }
  for (bool sized : {false, true}) {
    if (sized) { /* a light with a size but no shadow: the sized version, one target */
      lit.lights.points.last().shadowed = false;
    }
    FrameOutputs c, d;
    if (!draw(r, lit, quick(kSamples, true), &c, sized ? nullptr : "sky_soft") || !draw(r, lit, quick(kSamples, false), &d)) {
      return;
    }
    double most = 0.0;
    const double worst = worstOver([&](uint32_t x, uint32_t y, int k) {
      const double taken = radianceAt(b, x, y, k) - radianceAt(a, x, y, k);
      most = std::fmax(most, taken);
      return radianceAt(d, x, y, k) - radianceAt(c, x, y, k) - taken;
    });
    printf("soft: a light with a size, %s: the setting takes up to %.3f, and the same within %.5f with that light\n",
           sized ? "casting no shadow" : "its shadow soft", most, worst);
    CHECK(most > 0.2 && worst <= 4e-3); /* halves near 2 */
  }
  for (float angle : {0.0f, 0.1f}) {
    RenderWorld sunny = plain;
    sunny.lights.sun.intensity = 2.0f;
    sunny.lights.sun.angle = angle;
    FrameOutputs c, d;
    if (!draw(r, sunny, quick(kSamples, true), &c) || !draw(r, sunny, quick(kSamples, false), &d)) {
      return;
    }
    const double worst = worstOver([&](uint32_t x, uint32_t y, int k) {
      return radianceAt(d, x, y, k) - radianceAt(c, x, y, k) - (radianceAt(b, x, y, k) - radianceAt(a, x, y, k));
    });
    printf("soft: under a sun of %g radians the setting takes the same within %.5f\n", double(angle), worst);
    CHECK(worst <= 4e-3);
  }
}

void testBelow(Renderer &r)
{
  /* Light only from under the horizon. */
  const Environment under = picture(64, [](const double3 &d) {
    const float v = d[2] < 0.0 ? 1.0f : 0.0f;
    return float3(v, v, v);
  });
  Blocks b;
  b.floor(3.0f);
  b.box(double3(0, 0, 0.5), double3(0.5, 0.5, 0.5));
  b.world.lights.sun.intensity = 0.0f;
  b.world.lights.environment = under;
  b.look(double3(7, -9, 4), double3(0, 0, 0.4), 2.5);
  RenderWorld noFloor = b.world;
  noFloor.objects[0].castsShadows = false;
  RenderWorld dark = b.world;
  dark.lights.environment = even(0.0f);
  FrameOutputs on, off, through, none;
  if (!draw(r, b.world, settings(256, true), &on, "sky_below") || !draw(r, b.world, settings(16, false), &off) ||
      !draw(r, noFloor, settings(16, true), &through) || !draw(r, dark, settings(4, true), &none)) {
    return;
  }
  /* The block's sides: what the setting leaves of the diffuse light, against what it was and what comes through a
   * floor that casts no shadow. The highlight has no shadow, so it is taken off by the harmonics. */
  double before = 0.0, left = 0.0, worst = 0.0, passed = 0.0, mean = 0.0;
  int sides = 0;
  const SkyRays sky(under, 1);
  for (uint32_t y = 0; y < kImage; y++) {
    for (uint32_t x = 0; x < kImage; x++) {
      const Ray ray = pixelRay(b.world.camera, kImage, kImage, x + 0.5, y + 0.5);
      double t;
      double3 n;
      const int what = b.hit(ray.origin, ray.direction, &t, &n);
      const double3 p = ray.origin + ray.direction * t;
      if (what != 1 || n[2] != 0.0 || std::fabs(std::fabs(p[0]) + std::fabs(p[1]) - 1.0) < 0.06 || p[2] > 0.94 ||
          p[2] < 0.06) {
        continue;
      }
      const double irradiance = 3.14159265358979323846 / 2.0; /* half a sphere's light on a wall */
      const double scale = 3.14159265358979323846 / kColor;
      const double rest = irradiance - (radianceAt(off, x, y, 0) - radianceAt(on, x, y, 0)) * scale;
      const double open = irradiance - (radianceAt(off, x, y, 0) - radianceAt(through, x, y, 0)) * scale;
      const double truth = b.light(sky, p + n * 1e-6, n, false);
      before += irradiance;
      left += rest;
      passed += open;
      /* As in test_sky.cc, a share of what an open floor gets from a whole even sky. */
      worst = std::fmax(worst, std::fabs(rest - truth) / (2.0 * irradiance));
      mean += (rest - truth) / (2.0 * irradiance);
      sides++;
    }
  }
  const double black = worstOver([&](uint32_t x, uint32_t y, int c) { return radianceAt(none, x, y, c); });
  printf("below: %d pixels of the block's sides keep %.4f of the light from under the floor, %.4f from the rays at "
         "worst and %+.4f on average; %.4f through a floor that casts none; a black sky leaves %g\n",
         sides, left / before, worst, mean / sides, passed / before, black);
  CHECK(sides > 1000 && worst < 0.05 && std::fabs(mean / sides) < 0.01 && passed / before > 0.97 && black == 0.0);
}

void testAbove(Renderer &r)
{
  /* The second sample is from straight above: the casters' slope bias is 0 there, so what is left of the bias has to
   * cover the rounding of the floor's points, which depends on where the camera is. */
  Blocks b;
  b.floor(3.0f);
  b.world.lights.sun.intensity = 0.0f;
  b.world.lights.environment = even(1.0f);
  b.world.camera.projection = Projection::Perspective;
  b.world.camera.fovY = 0.8;
  int specks = 0;
  double lost = 0.0;
  for (const double3 &eye : {double3(1.6, -4.2, 2.4), double3(-3.3, 2.7, 1.3), double3(0.4, -5.1, 6.7), double3(9.1, 7.3, 11.9)}) {
    b.world.camera.world = lookAt(eye, double3(0.1, 0.3, 0.0), double3(0, 0, 1));
    FrameOutputs on, off;
    if (!draw(r, b.world, settings(2, true), &on) || !draw(r, b.world, settings(2, false), &off)) {
      return;
    }
    for (uint32_t i = 0; i < kImage * kImage; i++) {
      const double less = radianceAt(off, i % kImage, i / kImage, 0) - radianceAt(on, i % kImage, i / kImage, 0);
      specks += std::fabs(less) > 0.002;
      lost = std::fmax(lost, std::fabs(less));
    }
  }
  printf("above: %d pixels of an open floor lose light to itself, %.4f at most\n", specks, lost);
  CHECK(specks == 0);
}

void testSurfaces(Renderer &r)
{
  /* A slab whose top's vertex normals lean 60° from its own, over nothing: rays say that the light from under the
   * top's horizon is blocked by the slab itself, and the rest isn't. (A sheet with no thickness lets it through, as
   * it does a sun's.) */
  constexpr double kPi = 3.14159265358979323846;
  RenderWorld w;
  w.meshes.append(testing::makeBox(1, float3(1.0f, 1.0f, 0.2f)));
  const double lean = kPi / 3.0;
  for (int i = 0; i < int(w.meshes[0].normals.size()); i++) {
    w.meshes[0].normals[i] = i % 3 == 0 ? float(std::sin(lean)) : i % 3 == 1 ? 0.0f : float(std::cos(lean));
  }
  w.objects.append(object(1, 1, Mat4d(), float3(kColor, kColor, kColor), 0.0f, 1.0f));
  w.lights.sun.intensity = 0.0f;
  w.lights.environment = even(1.0f);
  w.camera.projection = Projection::Orthographic;
  w.camera.orthoHeight = 1.0;
  w.camera.world = lookAt(double3(0, -2, 5), double3(0, 0, 0), double3(0, 0, 1));
  FrameOutputs on, off;
  /* The samples' own error, worked out without a renderer: 0.016 with 128, 0.004 with 256. */
  if (!draw(r, w, settings(256, true), &on) || !draw(r, w, settings(16, false), &off)) {
    return;
  }
  const double taken = (radianceAt(off, 64, 64, 0) - radianceAt(on, 64, 64, 0)) / kColor; /* over π */
  const double expected = 0.5 * (1.0 - std::cos(lean)); /* of the cosine's integral, the part under the sheet */
  const double spread = worstOver([&](uint32_t x, uint32_t y, int c) {
    return radianceAt(on, x, y, c) - radianceAt(on, 64, 64, c);
  });
  printf("surfaces: normals leaning 60° lose %.4f of their light to their own slab, %.4f by the integral; the picture "
         "is even within %.4f\n",
         taken, expected, spread);
  CHECK(std::fabs(taken - expected) < 0.01 && spread < 0.01);

  /* A mirror has no diffuse light to lose. */
  RenderWorld metal = world(gradient());
  for (RenderObject &o : metal.objects) {
    o.material.metallic = 1.0f;
  }
  if (!draw(r, metal, settings(16, true), &on) || !draw(r, metal, settings(16, false), &off)) {
    return;
  }
  const double mirror = worstOver([&](uint32_t x, uint32_t y, int c) {
    return (radianceAt(on, x, y, c) - radianceAt(off, x, y, c)) / std::fmax(radianceAt(off, x, y, c), 0.01);
  });
  printf("surfaces: the setting changes metal by %.5f of its light at most\n", mirror);
  CHECK(mirror <= 0.001);
}

void testStale(Renderer &r)
{
  RenderCache cache(r.device());
  RenderWorld w = world(gradient());
  FrameSettings s = quick(4, true);
  /* The same picture turned by a quarter. */
  const Environment picture = w.lights.environment;
  Environment turned = picture;
  for (uint32_t i = 0; i < turned.width * turned.height; i++) {
    const uint32_t from = i / turned.width * turned.width + (i + turned.width / 4) % turned.width;
    for (int k = 0; k < 3; k++) {
      turned.image[int(i * 3 + k)] = picture.image[int(from * 3 + k)];
    }
  }
  /* Where the directions change, r would be as stale in a new cache. So a second renderer draws those frames in the reverse
   * order: a change that either one missed makes their pictures differ. */
  FrameOutputs others[4];
  {
    Renderer other(r.device());
    if (!checkOk(other.init(), "a second renderer")) {
      return;
    }
    const Environment constant = even(0.6f);
    const Environment *const skies[4] = {&picture, &turned, &constant, &constant};
    for (int i = 3; i >= 0; i--) {
      RenderWorld one = w;
      one.lights.environment = *skies[i];
      RenderCache fresh(r.device());
      if (!checkOk(other.render(fresh, one, quick(i == 3 ? 6 : 4, true), &others[i]), "a second renderer")) {
        return;
      }
    }
  }
  FrameOutputs out;
  auto step = [&](const char *what, const FrameOutputs *expected = nullptr) {
    FrameOutputs fresh;
    RenderCache other(r.device());
    if (!checkOk(r.render(cache, w, s, &out), what) || (!expected && !checkOk(r.render(other, w, s, &fresh), what))) {
      return;
    }
    const FrameOutputs &right = expected ? *expected : fresh;
    const bool equal = same(out.hdr, right.hdr) && same(out.display, right.display);
    FrameOutputs again;
    const bool drawn = checkOk(r.render(cache, w, s, &again), what);
    printf("stale: %-28s the same as from new: %s; the next call writes %llu bytes and %u bundles\n", what,
           equal ? "yes" : "no", (unsigned long long)again.counts.bytesUploaded, again.counts.bundlesEncoded);
    CHECK(equal && drawn && same(again.display, out.display));
    CHECK(again.counts.bytesUploaded == 0 && again.counts.bundlesEncoded == 0);
  };
  step("a picture", &others[0]);
  const FrameOutputs &now = out;
  const gpu::Readback first = now.hdr;
  w.lights.environment = turned;
  step("turned by a quarter", &others[1]);
  CHECK(!same(first, out.hdr));
  const FrameOutputs once = out;
  w.lights.environment.intensity = 2.0f;
  step("twice as bright");
  const double twice = worstOver([&](uint32_t x, uint32_t y, int c) {
    return radianceAt(out, x, y, c) - 2.0 * radianceAt(once, x, y, c);
  });
  printf("stale: at twice the intensity the light is twice as much within %.5f\n", twice);
  CHECK(twice <= 4e-3);
  w.lights.environment = even(0.6f);
  step("a constant", &others[2]);
  s.accumulate = 6;
  step("more samples", &others[3]);
  w.lights.sun.intensity = 2.0f;
  step("with a sun");
  w.lights.sun.angle = 0.1f;
  step("with a sun of an angle");
  s.environmentShadowSize = 1024;
  step("another map");
  w.objects[1].world = Mat4d::translation(double3(0.4, 0.1, 0.5));
  step("the block moved");
  s.ao.on = true;
  step("with AO");
  const FrameOutputs before = out;
  s.environmentShadows = false;
  step("off");
  s.environmentShadows = true;
  step("on again");
  CHECK(same(before.hdr, out.hdr) && same(before.display, out.display));
}

void testOdd(Renderer &r)
{
  const Environment huge = picture(64, [](const double3 &d) {
    const float v = d.dot(double3(0.3, -0.5, 0.8)) > 0.985 ? 1e30f : 1e-6f;
    return float3(v, 0.0f, 0.2f * v);
  });
  const Environment blue = picture(32, [](const double3 &d) { return float3(0.0f, 0.0f, d[2] > 0.0 ? 3.0f : 0.0f); });
  const Environment black = picture(32, [](const double3 &) { return float3(0.0f, 0.0f, 0.0f); });
  Environment single = even(1.0f);
  single.kind = EnvironmentKind::Image;
  single.width = single.height = 1;
  single.image.append(0.5f);
  single.image.append(0.4f);
  single.image.append(0.3f);
  const Environment skies[6] = {huge, blue, black, even(0.0f), even(5e4f), single};
  const char *const names[6] = {"huge texels", "blue", "black picture", "black", "very bright", "one texel"};
  for (int i = 0; i < 6; i++) {
    for (bool soft : {false, true}) {
      if (soft && i > 1) {
        continue; /* a light beside the sky: with the brightest and one other */
      }
      RenderWorld w = world(skies[i]);
      if (soft) {
        PointLight ball;
        ball.position = double3(1.5, -1.5, 2.5);
        ball.shape = LightShape::Sphere;
        ball.radius = 0.3f;
        ball.intensity = 6.0f;
        ball.shadowed = true;
        w.lights.points.append(ball);
      }
      FrameOutputs out;
      if (!draw(r, w, quick(7, true), &out)) {
        return;
      }
      int bad = 0;
      const double most = worstOver([&](uint32_t x, uint32_t y, int c) {
        const double v = radianceAt(out, x, y, c), shown = halfAt(out.toneMapped, x, y, c);
        bad += !(std::isfinite(v) && v >= 0.0 && std::isfinite(shown) && shown >= 0.0);
        return v;
      });
      printf("odd: %s%s: up to %g, %d values not finite or below 0\n", names[i], soft ? " and a soft light" : "", most, bad);
      CHECK(bad == 0);
    }
  }
  /* Nothing in view. */
  RenderWorld empty = world(gradient());
  empty.objects.clear();
  FrameOutputs out;
  CHECK(draw(r, empty, quick(4, true), &out));
}

void testOutput(Renderer &r)
{
  RenderWorld w = world(gradient());
  FrameSettings s = quick(1, true);
  s.samples = 4;
  s.ao.on = true;
  s.outputs.depth = s.outputs.normal = s.outputs.id = true;
  FrameSettings plain = s;
  plain.environmentShadows = false;
  FrameOutputs a, b, c, d;
  if (!draw(r, w, s, &a) || !draw(r, w, plain, &b)) {
    return;
  }
  CHECK(same(a.display, b.display) && same(a.hdr, b.hdr));
  s.accumulate = plain.accumulate = 16;
  s.transparent = plain.transparent = true;
  if (!draw(r, w, s, &c, "sky_transparent") || !draw(r, w, plain, &d)) {
    return;
  }
  const bool data = same(a.depth, c.depth) && same(a.normal, c.normal) && same(a.id, c.id);
  int alpha = 0;
  double off = 0.0;
  for (uint32_t i = 0; i < kImage * kImage; i++) {
    const uint32_t x = i % kImage, y = i / kImage;
    const double cover = halfAt(c.toneMapped, x, y, 3);
    alpha += cover != halfAt(d.toneMapped, x, y, 3);
    /* The picture is the radiance for the `.hdr`, its share of the pixel divided out; plain tone map, exposure 1. */
    if (cover > 0.01) {
      const double expected = std::fmin(radianceAt(c, x, y, 1) / cover, 1.0);
      off = std::fmax(off, std::fabs(halfAt(c.toneMapped, x, y, 1) - expected));
    }
  }
  printf("output: one sample the same with the setting; data outputs the same: %s; %d pixels with another alpha; the "
         "picture within %.5f of the radiance read back\n",
         data ? "yes" : "no", alpha, off);
  CHECK(data && alpha == 0 && off < 0.002);
}

/* FNV-1a over the bytes of a call with a sun, AO, a soft light and lines. */
uint64_t hashOfCall(Renderer &r)
{
  RenderWorld w = makeScene();
  w.lights.environment = gradient();
  FrameSettings s = quick(16, true);
  s.ao.on = s.outline.on = true;
  FrameOutputs out;
  if (!draw(r, w, s, &out)) {
    return 0;
  }
  uint64_t h = 0xcbf29ce484222325ull;
  for (const gpu::Readback *b : {&out.display, &out.toneMapped, &out.hdr}) {
    for (size_t i = 0; i < b->data.size(); i++) {
      h = (h ^ b->data[int(i)]) * 0x100000001b3ull;
    }
  }
  return h;
}

void testAgain(Renderer &r, bool hardware)
{
  const uint64_t here = hashOfCall(r);
  char exe[MAX_PATH];
  GetModuleFileNameA(nullptr, exe, MAX_PATH);
  const std::string command = std::string("\"\"") + exe + "\" sky_hash " + (hardware ? "hardware" : "warp") + "\"";
  FILE *child = _popen(command.c_str(), "r");
  if (child == nullptr) {
    CHECK(!"starting another process");
    return;
  }
  char line[256];
  unsigned long long there = 0;
  while (fgets(line, sizeof(line), child) != nullptr) {
    sscanf(line, "hash %llx", &there);
  }
  const int exit = _pclose(child);
  printf("again: this process %016llx, another %016llx (exit %d)\n", (unsigned long long)here, there, exit);
  CHECK(here != 0 && exit == 0 && here == there);
}

} // namespace

bool runRules(const char *which, Renderer &r, bool hardware)
{
  if (strcmp(which, "sky_ao") == 0) {
    testAo(r);
  }
  else if (strcmp(which, "sky_soft") == 0) {
    testSoft(r);
  }
  else if (strcmp(which, "sky_below") == 0) {
    testBelow(r);
  }
  else if (strcmp(which, "sky_above") == 0) {
    testAbove(r);
  }
  else if (strcmp(which, "sky_surfaces") == 0) {
    testSurfaces(r);
  }
  else if (strcmp(which, "sky_stale") == 0) {
    testStale(r);
  }
  else if (strcmp(which, "sky_odd") == 0) {
    testOdd(r);
  }
  else if (strcmp(which, "sky_output") == 0) {
    testOutput(r);
  }
  else if (strcmp(which, "sky_again") == 0) {
    testAgain(r, hardware);
  }
  else if (strcmp(which, "sky_hash") == 0) {
    printf("hash %016llx\n", (unsigned long long)hashOfCall(r));
  }
  else {
    return false;
  }
  return true;
}

} // namespace rtest::sky
