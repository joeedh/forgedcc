/* Soft shadows: what must hold without an integral (see
 * docs/renderer/shadows.md). test_soft.cc has the others.
 *
 * - soft_rules: a repeated call writes 0 bytes and encodes nothing; what a moved light writes, and how many maps and
 *   cubes a frame draws when only some lights have a size.
 * - soft_switch: one frame, then samples, then one frame again: each as a fresh renderer state draws it, no bundle
 *   encoded twice; and a light moved, resized or switched off between calls leaves nothing stale.
 * - soft_same: samples without a soft light run none of the new passes, whatever else the lights are.
 * - soft_data: the data outputs with 16 samples are a single frame's.
 * - soft_sun: the width of the sun's penumbra, against its angle.
 * - soft_odd: lights of any size and brightness, at 2 to 16 samples: finite, not negative.
 * - soft_again: two processes give the same bytes. */
#include "test_soft.h"

#include "harness.h"
#include "test_area.h"

#include "forgedcc/render/testing/meshes.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#  define NOMINMAX
#endif
#include <windows.h>

namespace rtest::soft {

using namespace forgedcc;
using namespace forgedcc::render;

namespace {

constexpr uint32_t kFrame = 128;

bool same(const gpu::Readback &a, const gpu::Readback &b)
{
  return a.data.size() > 0 && a.data.size() == b.data.size() && memcmp(a.data.data(), b.data.data(), a.data.size()) == 0;
}

bool render(Renderer &r, RenderCache &cache, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out)
{
  return checkOk(r.render(cache, w, s, out), "rendering");
}

std::string passes(const FrameOutputs &out)
{
  std::string s;
  for (const char *p : out.passes) {
    s += (s.empty() ? "" : " ") + std::string(p);
  }
  return s;
}

/* scene.h's scene with a panel, a disc, a sphere and a point light that cast, and a sun with an angle. */
RenderWorld lit()
{
  RenderWorld w = makeScene();
  w.lights.points.clear();
  w.lights.points.append(area::panel(LightShape::Rectangle, double3(2, -2, 3), double3(0, 0, 0), 0.5, 0.4, 4.0f));
  PointLight p;
  p.position = double3(-2, -1, 3);
  p.intensity = 5.0f;
  w.lights.points.append(p);
  w.lights.points.append(area::panel(LightShape::Disc, double3(-2, 2, 3), double3(0, 0, 0), 0.4, 0.4, 4.0f));
  w.lights.points.append(area::sphere(double3(1, 2, 2.5), 0.3, 4.0f));
  for (PointLight &l : w.lights.points) {
    l.shadowed = true;
  }
  w.lights.sun.shadowed = true;
  w.lights.sun.angle = 0.05f;
  return w;
}

FrameSettings settings(uint32_t samples)
{
  FrameSettings fs;
  fs.width = fs.height = kFrame;
  fs.samples = 1;
  fs.accumulate = samples;
  /* Every sample draws the maps, and most cases only compare pictures with each other. */
  fs.shadowMapSize = 512;
  fs.sunShadowSplit = SunShadowSplit::Never;
  fs.pointShadowSize = 128;
  return fs;
}

void testRules(Renderer &r)
{
  RenderWorld w = lit();
  constexpr uint32_t kSamples = 8;
  const FrameSettings fs = settings(kSamples);
  RenderCache cache(r.device());
  FrameOutputs first, again, moved, back;
  if (!render(r, cache, w, fs, &first) || !render(r, cache, w, fs, &again)) {
    return;
  }
  printf("rules: passes %s; maps and cubes %u, lights that cast %u\n", passes(first).c_str(), first.counts.shadowMaps,
         first.counts.shadowedLights);
  printf("rules: first %llu bytes, %u bundles; again %llu bytes, %u bundles\n",
         (unsigned long long)first.counts.bytesUploaded, first.counts.bundlesEncoded,
         (unsigned long long)again.counts.bytesUploaded, again.counts.bundlesEncoded);
  CHECK(passes(first) == "sun_shadow local_shadows main average average_ratio combine tone_map");
  /* The sun in every sample, the point light once, the three with a size in every sample. */
  CHECK(first.counts.shadowedLights == 4 && first.counts.shadowMaps == kSamples + 1 + 3 * kSamples);
  CHECK(again.counts.bytesUploaded == 0 && again.counts.bundlesEncoded == 0 && same(first.display, again.display));
  const double3 old = w.lights.points[0].position;
  w.lights.points[0].position = old + double3(0.2, 0, 0);
  if (!render(r, cache, w, fs, &moved)) {
    return;
  }
  printf("rules: a moved panel writes %llu bytes, %u bundles\n", (unsigned long long)moved.counts.bytesUploaded,
         moved.counts.bundlesEncoded);
  CHECK(moved.counts.bytesUploaded == kSamples * (sizeof(GpuView) + 6 * sizeof(GpuCast)) && moved.counts.bundlesEncoded == 0);
  CHECK(!same(moved.display, first.display));
  w.lights.points[0].position = old;
  if (render(r, cache, w, fs, &back)) {
    CHECK(same(back.display, first.display));
  }
}

void testSwitch(Renderer &r)
{
  RenderCache cache(r.device());
  RenderWorld w = lit();
  const uint32_t counts[] = {1, 4, 1, 4, 3, 1};
  int step = 0;
  uint32_t bundles[6] = {};
  auto check = [&](const char *what, uint32_t samples) {
    FrameOutputs kept, fresh;
    RenderCache other(r.device());
    if (!render(r, cache, w, settings(samples), &kept) || !render(r, other, w, settings(samples), &fresh)) {
      return 0u;
    }
    const bool equal = same(kept.display, fresh.display) && same(kept.toneMapped, fresh.toneMapped);
    printf("switch: %s, %u sample%s: same as a fresh cache's %d, %u bundles encoded\n", what, samples,
           samples > 1 ? "s" : "", equal, kept.counts.bundlesEncoded);
    CHECK(equal);
    return kept.counts.bundlesEncoded;
  };
  for (uint32_t n : counts) {
    bundles[step++] = check("as it is", n);
  }
  CHECK(bundles[0] > 0 && bundles[1] > 0 && bundles[2] == 0 && bundles[3] == 0 && bundles[4] == 0 && bundles[5] == 0);
  w.lights.points[0].position = w.lights.points[0].position + double3(0.3, 0, 0);
  check("a panel moved", 4);
  w.lights.points[2].right = w.lights.points[2].right * 1.5f;
  check("a disc widened", 4);
  w.lights.points[0].intensity = 0.0f;
  check("the panel off", 4);
  check("the panel off", 1);
  w.lights.points[0].intensity = 4.0f;
  w.lights.points[3].shadowed = false;
  check("the panel on, the sphere without shadows", 4);
  w.lights.sun.angle = 0.0f;
  check("the sun sharp", 4);
  for (PointLight &l : w.lights.points) {
    l.shadowed = l.shape == LightShape::Point;
  }
  check("no light with a size casts", 4);
  check("no light with a size casts", 1);
}

void testSame(Renderer &r)
{
  RenderWorld w = lit();
  w.lights.sun.angle = 0.0f;
  for (PointLight &l : w.lights.points) {
    l.shadowed = l.shape == LightShape::Point;
  }
  FrameSettings fs = settings(16);
  fs.outputs.radianceSum = true;
  RenderCache cache(r.device());
  FrameOutputs without, angle, one, oneSharp;
  if (!render(r, cache, w, fs, &without)) {
    return;
  }
  printf("same: passes %s, %u maps\n", passes(without).c_str(), without.counts.shadowMaps);
  CHECK(passes(without) == "sun_shadow local_shadows main average tone_map" && without.counts.shadowMaps == 2);
  /* A single frame reads neither the angle nor the points. */
  if (!render(r, cache, w, settings(1), &oneSharp)) {
    return;
  }
  w.lights.sun.angle = 0.1f;
  if (!render(r, cache, w, settings(1), &one) || !render(r, cache, w, fs, &angle)) {
    return;
  }
  CHECK(same(one.display, oneSharp.display));
  CHECK(angle.counts.shadowMaps == 16 + 1 && !same(angle.radianceSum, without.radianceSum));
}

void testData(Renderer &r)
{
  const RenderWorld w = lit();
  FrameSettings fs = settings(1);
  fs.ao.on = true;
  fs.outline.on = fs.cavity.on = true;
  fs.backFaces = true;
  OutputSet &o = fs.outputs;
  o.depth = o.normal = o.id = o.face = o.backMask = o.ao = o.factor = o.sunMap = true;
  RenderCache cache(r.device());
  FrameOutputs single, many;
  if (!render(r, cache, w, fs, &single)) {
    return;
  }
  fs.accumulate = 16;
  if (!render(r, cache, w, fs, &many)) {
    return;
  }
  const bool equal[8] = {same(single.depth, many.depth),       same(single.normal, many.normal),
                         same(single.id, many.id),             same(single.face, many.face),
                         same(single.backMask, many.backMask), same(single.ao, many.ao),
                         same(single.factor, many.factor),     same(single.sunMap, many.sunMap)};
  printf("data: depth %d, normals %d, ids %d, faces %d, back faces %d, AO %d, factor %d, the sun's map %d; passes %s\n",
         equal[0], equal[1], equal[2], equal[3], equal[4], equal[5], equal[6], equal[7], passes(many).c_str());
  for (bool e : equal) {
    CHECK(e);
  }
  CHECK(!same(single.display, many.display));
}

/* A block's straight edge, 2 m over a floor, under a sun from straight above: the share of the sun that a point sees
 * runs from 0 to 1 over 2 h tan(angle / 2), as a disc's area does. */
void testSun(Renderer &r)
{
  constexpr uint32_t kWide = 256;
  constexpr double kHeight = 2.0, kView = 0.8;
  for (float angle : {0.02f, 0.08f, 0.17f}) {
    {
      constexpr uint32_t samples = 64;
      RenderWorld w = area::dark(double3(0, 0, 1.9), double3(0, 0, 0), 0.5);
      w.camera.projection = Projection::Orthographic;
      w.camera.orthoHeight = kView;
      w.camera.world = lookAt(double3(0, 0, 1.9), double3(0, 0, 0), double3(0, 1, 0));
      w.camera.nearClip = 0.1;
      w.camera.farClip = 10.0;
      w.lights.sun.direction = float3(0, 0, -1);
      w.lights.sun.intensity = 1.0f;
      w.lights.sun.shadowed = true;
      w.lights.sun.angle = angle;
      w.meshes.append(testing::makePlane(1, 0.6f, 0.6f));
      w.meshes.append(testing::makeBox(2, float3(2.0f, 2.0f, 0.05f)));
      w.objects.append(object(1, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 1.0f));
      /* Its lower side at 2 m, its edge over x = 0, its body to the left. */
      w.objects.append(object(2, 2, Mat4d::translation(double3(-2.0, 0, kHeight + 0.05)), float3(0.5f, 0.5f, 0.5f), 0.0f, 1.0f));
      FrameSettings fs = settings(samples);
      fs.width = fs.height = kWide;
      fs.shadowMapSize = 2048;
      fs.outputs.radianceSum = true;
      RenderCache cache(r.device());
      FrameOutputs out;
      if (!render(r, cache, w, fs, &out)) {
        return;
      }
      /* The edge's height is the slab's lower side, 2 m, for light from the left, and its top for light from the
       * right: within 2.5%. */
      const double half = kHeight * std::tan(0.5 * angle);
      auto at = [&](uint32_t x, uint32_t y) {
        float v;
        memcpy(&v, &out.radianceSum.data[int((y * kWide + x) * 16)], 4);
        return double(v);
      };
      const double full = at(kWide - 3, kWide / 2);
      double sum = 0.0, worst = 0.0, from = 0.0, to = 0.0;
      int points = 0;
      const double pixel = kView / kWide;
      for (uint32_t x = 2; x + 2 < kWide; x++) {
        const double p = (x + 0.5) * pixel - 0.5 * kView, u = std::fmax(-1.0, std::fmin(1.0, p / half));
        const double share = 0.5 + (u * std::sqrt(1.0 - u * u) + std::asin(u)) / 3.14159265358979323846;
        double got = 0.0;
        for (uint32_t y = 100; y < 156; y += 5) {
          got += at(x, y) / full / 12.0;
        }
        from = got < 0.1 ? p : from;
        to = got < 0.9 ? p : to;
        if (std::fabs(p) < 1.5 * half) {
          points++;
          sum += (got - share) * (got - share);
          worst = std::fmax(worst, std::fabs(got - share));
        }
      }
      /* From 10% to 90% of a disc's area takes 0.687 of its width on either side. */
      const double width = to - from, expected = 2.0 * 0.6870 * half;
      const double rms = std::sqrt(sum / points);
      printf("sun: angle %.2f, %u samples: 10%% to 90%% in %.4f m, by geometry %.4f; rms %.4f, worst %.3f over %d pixels\n",
             double(angle), samples, width, expected, rms, worst, points);
      /* The map's filter is 2 texels wide to either side, and a pixel is 3 mm. */
      const double texel = out.shadow.texelWorld;
      CHECK(full > 0.0 && points >= 10);
      CHECK(std::fabs(width - expected) <= 0.1 * expected + 2.0 * texel + pixel);
      if (angle > 0.05f) {
        CHECK(rms <= 0.03);
      }
    }
  }
}

void testOdd(Renderer &r)
{
  int bad = 0, seen = 0, which = 0;
  float most = 0.0f;
  for (uint32_t samples : {2u, 3u, 16u}) {
    for (double size : {1e-6, 1e-3, 0.5, 20.0}) {
      for (int shape = 1; shape <= 3; shape++) {
        for (float strength : {1e-6f, 1.0f, 1e6f}) {
          /* A third of them: every pair of a size, a shape, a strength and a count is among them. */
          const int k = which++;
          if ((k + k / 3 + k / 9 + k / 36) % 3 != 0) {
            continue;
          }
          RenderWorld w = makeScene();
          w.lights.points.clear();
          const double3 at(0.4, -0.3, 1.2);
          /* The intensity is the light's candela; its radiance grows as it shrinks. */
          const float radiance = float(double(strength) / (3.0 * size * size));
          w.lights.points.append(shape == 3 ? area::sphere(at, size, radiance)
                                            : area::panel(LightShape(shape), at, double3(0, 0, 0), size, size, radiance));
          w.lights.points.append(area::sphere(double3(0, 0, 0.0), 0.3, strength)); /* through the floor */
          for (PointLight &l : w.lights.points) {
            l.shadowed = true;
          }
          for (RenderObject &o : w.objects) {
            o.material.roughness = samples == 3 ? 0.0f : 0.3f;
          }
          FrameSettings fs = settings(samples);
          fs.width = fs.height = 32;
          fs.outputs.radianceMean = true;
          RenderCache cache(r.device());
          FrameOutputs out;
          if (!render(r, cache, w, fs, &out)) {
            return;
          }
          for (uint32_t i = 0; i < 32 * 32 * 3; i++) {
            const double v = halfAt(out.radianceMean, (i / 3) % 32, i / 96, int(i % 3));
            const double shown = halfAt(out.toneMapped, (i / 3) % 32, i / 96, int(i % 3));
            bad += !(std::isfinite(v) && v >= 0.0 && std::isfinite(shown) && shown >= 0.0);
            most = std::fmax(most, float(v));
            seen++;
          }
        }
      }
    }
  }
  printf("odd: %d values, %d not finite or negative, the largest %g\n", seen, bad, double(most));
  CHECK(bad == 0 && most > 1000.0f);
}

/* FNV-1a over the bytes of a call with every kind of soft light, AO and lines. */
uint64_t hashOfCall(Renderer &r)
{
  FrameSettings fs = settings(16);
  fs.ao.on = fs.outline.on = true;
  fs.outputs.radianceMean = true;
  RenderCache cache(r.device());
  FrameOutputs out;
  if (!render(r, cache, lit(), fs, &out)) {
    return 0;
  }
  uint64_t h = 0xcbf29ce484222325ull;
  for (const gpu::Readback *b : {&out.display, &out.toneMapped, &out.radianceMean}) {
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
  const std::string command = std::string("\"\"") + exe + "\" soft_hash " + (hardware ? "hardware" : "warp") + "\"";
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
  if (strcmp(which, "soft_rules") == 0) {
    testRules(r);
  }
  else if (strcmp(which, "soft_switch") == 0) {
    testSwitch(r);
  }
  else if (strcmp(which, "soft_same") == 0) {
    testSame(r);
  }
  else if (strcmp(which, "soft_data") == 0) {
    testData(r);
  }
  else if (strcmp(which, "soft_sun") == 0) {
    testSun(r);
  }
  else if (strcmp(which, "soft_odd") == 0) {
    testOdd(r);
  }
  else if (strcmp(which, "soft_again") == 0) {
    testAgain(r, hardware);
  }
  else if (strcmp(which, "soft_hash") == 0) {
    printf("hash %016llx\n", (unsigned long long)hashOfCall(r));
  }
  else {
    return false;
  }
  return true;
}

} // namespace rtest::soft
