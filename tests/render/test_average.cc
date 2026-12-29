/* Accumulated frames on WARP or the hardware adapter (see
 * docs/renderer/frame.md).
 * - average_exact: 7 samples summed on the GPU against each drawn alone with its shift (firstSample) and summed in
 *   C++, within 1e-5 relative.
 * - average_one: accumulate 1 is byte for byte a frame without the setting, also right after a call with 16.
 * - average_rules: a repeated call with 16 samples writes 0 bytes and encodes nothing; one moved object writes 176.
 * - average_data: ids, depth, normals, face numbers, the back-face mask, AO, the lines' factor and sample 0's radiance
 *   with 16 samples are those of a single frame.
 * - average_edge: a slanted edge between white and black at 64 samples against its pixels' true coverage.
 * - average_wide: a picture wider and higher than 2048 pixels, drawn again and again, stays the same, also with one
 *   sample and at new sizes. A driver put a clear color over tiles past pixel 2048 (docs/debugging.md, "Black tiles").
 * - average_again: two processes give the same bytes. */
#include "test_average.h"

#include "forgedcc/render/testing/meshes.h"
#include "harness.h"
#include "scene.h"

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

using namespace forgedcc;
using namespace forgedcc::render;

namespace rtest {

namespace {

constexpr uint32_t kFrame = 128;

bool same(const gpu::Readback &a, const gpu::Readback &b)
{
  return a.data.size() > 0 && a.data.size() == b.data.size() && memcmp(a.data.data(), b.data.data(), a.data.size()) == 0;
}

bool draw(Renderer &r, RenderCache &cache, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out)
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

float floatAt(const gpu::Readback &b, size_t i)
{
  float v;
  memcpy(&v, &b.data[int(i * 4)], 4);
  return v;
}

/* AO on, at a fixed radius, so a moved object changes no view record. */
FrameSettings aoSettings()
{
  FrameSettings fs;
  fs.width = fs.height = kFrame;
  fs.ao.on = true;
  fs.ao.radius = 0.4f;
  return fs;
}

void testExact(Renderer &r)
{
  const RenderWorld w = makeScene();
  FrameSettings base = aoSettings();
  base.samples = 1;
  constexpr uint32_t kSamples = 7;
  const size_t texels = size_t(kFrame) * kFrame;
  std::vector<double> sum(texels * 4, 0.0);
  RenderCache cache(r.device());
  for (uint32_t i = 0; i < kSamples; i++) {
    FrameSettings fs = base;
    fs.firstSample = i;
    fs.outputs.radiance = true;
    FrameOutputs out;
    if (!draw(r, cache, w, fs, &out) || out.radiance.data.size() != texels * 8) {
      CHECK(!"a sample's radiance");
      return;
    }
    for (size_t t = 0; t < texels; t++) {
      for (int c = 0; c < 4; c++) {
        sum[t * 4 + c] += halfAt(out.radiance, uint32_t(t % kFrame), uint32_t(t / kFrame), c);
      }
    }
  }
  FrameSettings fs = base;
  fs.accumulate = kSamples;
  fs.outputs.radianceSum = true;
  FrameOutputs out;
  if (!draw(r, cache, w, fs, &out) || out.radianceSum.data.size() != texels * 16) {
    CHECK(!"the sum of the samples' radiance");
    return;
  }
  double worst = 0.0;
  for (size_t i = 0; i < texels * 4; i++) {
    const double e = std::fabs(double(floatAt(out.radianceSum, i)) - sum[i]) / std::fmax(std::fabs(sum[i]), 1e-3);
    worst = std::fmax(worst, e);
  }
  printf("exact: %u samples, passes %s; the GPU's sums against C++'s: worst %.2e relative\n", out.samples,
         passes(out).c_str(), worst);
  CHECK(out.samples == kSamples && worst <= 1e-5);
  CHECK(passes(out).find("average") != std::string::npos);
}

void testOne(Renderer &r)
{
  const RenderWorld w = makeScene();
  FrameSettings plain;
  plain.width = plain.height = kFrame;
  plain.outputs.id = plain.outputs.depth = true;
  RenderCache fresh(r.device());
  FrameOutputs before;
  if (!draw(r, fresh, w, plain, &before)) {
    return;
  }
  RenderCache cache(r.device());
  FrameOutputs one, many, after;
  FrameSettings fs = plain;
  fs.accumulate = 1;
  if (!draw(r, cache, w, fs, &one)) {
    return;
  }
  fs.accumulate = 16;
  if (!draw(r, cache, w, fs, &many)) {
    return;
  }
  fs.accumulate = 1;
  if (!draw(r, cache, w, fs, &after)) {
    return;
  }
  auto all = [&](const FrameOutputs &a) {
    return same(a.display, before.display) && same(a.toneMapped, before.toneMapped) && same(a.id, before.id) &&
           same(a.depth, before.depth);
  };
  printf("one: alone %d, after 16 samples %d; 16 samples differ %d; passes %s\n", all(one), all(after),
         !same(many.display, before.display), passes(after).c_str());
  CHECK(all(one) && all(after) && one.samples == 1 && after.samples == 1 && many.samples == 16);
  CHECK(!same(many.display, before.display) && passes(after) == passes(before));
}

void print(const char *what, const FrameCounts &c)
{
  printf("rules: %s: written %u objects, %llu bytes; %u bundles encoded; %u objects drawn, %u lists culled\n", what,
         c.objectsWritten, (unsigned long long)c.bytesUploaded, c.bundlesEncoded, c.objectsDrawn, c.listsCulled);
}

void testRules(Renderer &r)
{
  RenderWorld w = makeScene();
  FrameSettings fs = aoSettings();
  fs.accumulate = 16;
  RenderCache cache(r.device());
  FrameOutputs first, second, moved;
  if (!draw(r, cache, w, fs, &first) || !draw(r, cache, w, fs, &second)) {
    return;
  }
  print("first", first.counts);
  print("again", second.counts);
  CHECK(first.counts.bytesUploaded >= 16 * sizeof(GpuView));
  CHECK(second.counts.bytesUploaded == 0 && second.counts.bundlesEncoded == 0 && second.counts.objectsWritten == 0);
  CHECK(second.counts.objectsDrawn == first.counts.objectsDrawn && second.counts.listsCulled == first.counts.listsCulled);
  CHECK(same(second.display, first.display));
  for (RenderObject &o : w.objects) {
    if (o.id == 2) {
      o.world = Mat4d::translation(double3(0.3, 0.2, 0.0)) * o.world;
    }
  }
  if (!draw(r, cache, w, fs, &moved)) {
    return;
  }
  print("moved", moved.counts);
  CHECK(moved.counts.objectsWritten == 1 && moved.counts.bytesUploaded == sizeof(GpuObject) &&
        moved.counts.bundlesEncoded == 0);
  RenderCache fresh(r.device());
  FrameOutputs anew;
  if (draw(r, fresh, w, fs, &anew)) {
    CHECK(same(moved.display, anew.display) && same(moved.toneMapped, anew.toneMapped));
  }
}

/* The warning about a slow call, with the limit at nothing: it comes from 4 samples on, and never for fewer, whose
 * time may be all compiling. How fast the machine is doesn't matter. */
void slowWarning(Renderer &r)
{
  const RenderWorld w = makeScene();
  RenderCache cache(r.device());
  const double was = r.tuning.slowCallSeconds;
  for (double limit : {0.0, 1e9}) {
    r.tuning.slowCallSeconds = limit;
    for (uint32_t n : {1u, 3u, 4u, 12u}) {
      FrameSettings fs = aoSettings();
      fs.accumulate = n;
      FrameOutputs out;
      bool warned = false;
      CHECK(draw(r, cache, w, fs, &out));
      for (const auto &p : out.problems) {
        warned = warned || strstr(p.c_str(), "Accumulating") != nullptr;
      }
      CHECK(warned == (limit == 0.0 && n >= 4));
    }
  }
  r.tuning.slowCallSeconds = was;
}

void testData(Renderer &r)
{
  const RenderWorld w = makeScene();
  FrameSettings fs = aoSettings();
  fs.samples = 1;
  fs.outline.on = fs.cavity.on = true;
  fs.backFaces = true;
  OutputSet &o = fs.outputs;
  o.depth = o.normal = o.id = o.face = o.backMask = o.ao = o.factor = o.radiance = true;
  RenderCache cache(r.device());
  FrameOutputs single, many;
  if (!draw(r, cache, w, fs, &single)) {
    return;
  }
  fs.accumulate = 16;
  if (!draw(r, cache, w, fs, &many)) {
    return;
  }
  const bool equal[8] = {same(single.depth, many.depth),       same(single.normal, many.normal),
                         same(single.id, many.id),             same(single.face, many.face),
                         same(single.backMask, many.backMask), same(single.ao, many.ao),
                         same(single.factor, many.factor),     same(single.radiance, many.radiance)};
  printf("data: depth %d, normals %d, ids %d, faces %d, back faces %d, AO %d, factor %d, radiance %d; passes %s\n",
         equal[0], equal[1], equal[2], equal[3], equal[4], equal[5], equal[6], equal[7], passes(many).c_str());
  for (bool e : equal) {
    CHECK(e);
  }
  CHECK(passes(many).find("average_lines") != std::string::npos);
  CHECK(!same(single.display, many.display));
}

/* A white emissive plane in the dark, its edge through the middle of the picture at 20° from vertical, seen from
 * above by an orthographic camera. Pixels whose coverage, by 32 × 32 rays, is strictly between 0 and 1 are the
 * edge's; the plain tone map shows the coverage itself. */
void testEdge(Renderer &r)
{
  constexpr double kAngle = 20.0 * 3.14159265358979323846 / 180.0;
  constexpr uint32_t kEdgeSize = 64;
  RenderWorld w;
  w.meshes.append(testing::makePlane(1, 10.0f, 10.0f));
  RenderObject plane = object(1, 1, Mat4d::rotation(double3(0, 0, 1), kAngle) * Mat4d::translation(double3(10, 0, 0)),
                              float3(0.0f, 0.0f, 0.0f), 0.0f, 1.0f);
  plane.material.emission = float3(1.0f, 1.0f, 1.0f);
  w.objects.append(plane);
  w.lights.sun.intensity = 0.0f;
  w.lights.environment.intensity = 0.0f;
  w.camera.projection = Projection::Orthographic;
  w.camera.orthoHeight = 4.0;
  w.camera.world = lookAt(double3(0, 0, 10), double3(0, 0, 0), double3(0, 1, 0));
  w.camera.nearClip = 1.0;
  w.camera.farClip = 100.0;
  /* The true coverage: the rays that meet the plane inside its square. */
  Mat4d toPlane;
  w.objects[0].world.inverted(&toPlane);
  std::vector<double> coverage(size_t(kEdgeSize) * kEdgeSize);
  for (uint32_t y = 0; y < kEdgeSize; y++) {
    for (uint32_t x = 0; x < kEdgeSize; x++) {
      constexpr int kRays = 32;
      int in = 0;
      for (int v = 0; v < kRays; v++) {
        for (int u = 0; u < kRays; u++) {
          const Ray ray = pixelRay(w.camera, kEdgeSize, kEdgeSize, x + (u + 0.5) / kRays, y + (v + 0.5) / kRays);
          const double t = -ray.origin[2] / ray.direction[2];
          const double3 p = ray.origin + ray.direction * t;
          const double3 q = toPlane.point(p);
          in += std::fabs(q[0]) <= 10.0 && std::fabs(q[1]) <= 10.0;
        }
      }
      coverage[size_t(y) * kEdgeSize + x] = double(in) / (kRays * kRays);
    }
  }
  double errors[2] = {0.0, 0.0}, worst[2] = {0.0, 0.0}, flat = 0.0;
  int edge = 0;
  for (int k = 0; k < 2; k++) {
    RenderCache cache(r.device());
    FrameSettings fs;
    fs.width = fs.height = kEdgeSize;
    fs.samples = 1;
    fs.toneMap = ToneMap::Plain;
    fs.accumulate = k == 0 ? 1 : 64;
    FrameOutputs out;
    if (!draw(r, cache, w, fs, &out)) {
      return;
    }
    edge = 0;
    for (uint32_t y = 0; y < kEdgeSize; y++) {
      for (uint32_t x = 0; x < kEdgeSize; x++) {
        const double c = coverage[size_t(y) * kEdgeSize + x], shown = halfAt(out.toneMapped, x, y, 0);
        if (c > 0.0 && c < 1.0) {
          edge++;
          errors[k] += std::fabs(shown - c);
          worst[k] = std::fmax(worst[k], std::fabs(shown - c));
        }
        else if (k == 1) {
          flat = std::fmax(flat, std::fabs(shown - c));
        }
      }
    }
    errors[k] /= double(edge);
  }
  printf("edge: %d pixels on the edge; off by %.4f on average and %.4f at worst with 1 sample, %.4f and %.4f with 64; "
         "the others by %.4f\n",
         edge, errors[0], worst[0], errors[1], worst[1], flat);
  CHECK(edge >= 64);
  CHECK(errors[1] <= 0.03 && worst[1] <= 0.08 && errors[0] > 0.15);
  CHECK(flat <= 1e-3);
}

/* The wrong tiles are in other places each time, so a picture that has them differs from another of the same scene. */
void testWide(Renderer &r, bool hardware)
{
  const RenderWorld w = makeScene();
  RenderCache cache(r.device());
  struct Case {
    const char *what;
    uint32_t height, accumulate;
    bool newSizes; /* each pair of pictures has a height of its own, so the pool makes textures for the first one */
  };
  const Case cases[] = {{"2 samples", 780, 2, false},
                        {"2 samples", 2100, 2, false},
                        {"1 sample", 2100, 1, false},
                        {"2 samples, new sizes", 2100, 2, true}};
  const int pairs = hardware ? 6 : 1; /* WARP never had the fault, and takes longer */
  for (const Case &c : cases) {
    if (!hardware && &c != cases) {
      break;
    }
    FrameSettings fs;
    fs.width = 2100;
    fs.samples = 1;
    fs.accumulate = c.accumulate;
    FrameOutputs first;
    int differ = 0;
    for (int i = 0; i < pairs; i++) {
      fs.height = c.height + (c.newSizes ? uint32_t(i) : 0);
      FrameOutputs again;
      if (((i == 0 || c.newSizes) && !draw(r, cache, w, fs, &first)) || !draw(r, cache, w, fs, &again)) {
        return;
      }
      differ += !same(again.display, first.display) || !same(again.toneMapped, first.toneMapped);
    }
    printf("wide: 2100 x %u, %s: %d of %d pictures differ\n", c.height, c.what, differ, pairs);
    CHECK(differ == 0);
  }
}

/* FNV-1a over the bytes of a call with AO, lines and 16 samples: what average_again compares across processes. */
uint64_t hashOfCall(Renderer &r)
{
  const RenderWorld w = makeScene();
  FrameSettings fs = aoSettings();
  fs.outline.on = fs.cavity.on = true;
  fs.accumulate = 16;
  fs.outputs.toneMapped = fs.outputs.radianceSum = true;
  RenderCache cache(r.device());
  FrameOutputs out;
  if (!draw(r, cache, w, fs, &out)) {
    return 0;
  }
  uint64_t h = 0xcbf29ce484222325ull;
  for (const gpu::Readback *b : {&out.display, &out.toneMapped, &out.radianceSum}) {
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
  const std::string command = std::string("\"\"") + exe + "\" average_hash " + (hardware ? "hardware" : "warp") + "\"";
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

bool runAverageCase(const char *which, Renderer &r, bool hardware)
{
  if (strcmp(which, "average_exact") == 0) {
    testExact(r);
  }
  else if (strcmp(which, "average_one") == 0) {
    testOne(r);
  }
  else if (strcmp(which, "average_rules") == 0) {
    testRules(r);
    slowWarning(r);
  }
  else if (strcmp(which, "average_data") == 0) {
    testData(r);
  }
  else if (strcmp(which, "average_edge") == 0) {
    testEdge(r);
  }
  else if (strcmp(which, "average_wide") == 0) {
    testWide(r, hardware);
  }
  else if (strcmp(which, "average_again") == 0) {
    testAgain(r, hardware);
  }
  else if (strcmp(which, "average_hash") == 0) {
    printf("hash %016llx\n", (unsigned long long)hashOfCall(r));
  }
  else {
    return false;
  }
  return true;
}

} // namespace rtest
