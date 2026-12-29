/* Lines on bent, twisted and smoothed meshes, and what must keep its lines
 * (docs/plans/2026-12-28-shading-bent-meshes.md, part A). Counts are over all of a shape's views, against judge.h.
 *
 *   forgedcc_bent_tests <case> [warp|hardware]
 *
 * - shapes: a twisted post, a ball made of a cube, a coarse sphere with smooth normals, rolling ground, and small steps,
 *   gaps and boxes that touch. Each has 6 views in perspective and one orthographic.
 * - crests: rolling ground seen from low above it. Limits on the steps behind its crests without a line, by their depth.
 * - far: from an orthographic camera up to 30,000 times the view's height away, the lines are those from nearby.
 * - cavity: without outlines it is the same with and without face numbers read back.
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "judge.h"
#include "shapes.h"

#include "../harness.h"

#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/render/view.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>

using namespace forgedcc;
using namespace forgedcc::render;
using namespace bentTests;
using rtest::checkOk;
using rtest::failures;

namespace {

constexpr uint32_t kPixels = 384;

RenderWorld worldOf(std::initializer_list<RenderMesh> meshes)
{
  RenderWorld w;
  for (const RenderMesh &m : meshes) {
    const uint32_t id = uint32_t(w.objects.size()) + 10;
    w.meshes.append(m);
    w.objects.append(rtest::object(id, m.id, Mat4d(), float3(0.7f, 0.7f, 0.7f), 0.0f, 0.8f));
  }
  return w;
}

RenderWorld smallSteps()
{
  return worldOf({steppedSlabs(1), boxBetween(2, double3(3.4, 0, 0), double3(4.4, 1, 0.5)),
                  boxBetween(3, double3(3.4, 1.02, 0), double3(4.4, 2, 0.5)),
                  boxBetween(4, double3(0.2, 2.3, 0), double3(0.8, 2.9, 1.0))});
}

/* Direction @p i of @p n, spread evenly over the sphere, or over its upper part. */
double3 direction(int i, int n, bool above)
{
  const double z = above ? 0.1 + 0.75 * (i + 0.5) / n : 1.0 - 2.0 * (i + 0.5) / n;
  const double turn = 2.39996 * i + 0.37, r = std::sqrt(1.0 - z * z);
  return double3(r * std::cos(turn), r * std::sin(turn), z);
}

void lookFrom(RenderCamera *c, const double3 &target, const double3 &from, double distance)
{
  c->projection = Projection::Perspective;
  c->world = lookAt(target + from * distance, target, double3(0, 0, 1));
  c->fovY = 0.8;
  c->nearClip = distance * 0.02;
  c->farClip = distance * 4.0;
}

/* The outlines' pixels that are at least half dark; empty on a failure. */
std::vector<uint8_t> linesOf(Renderer &r, RenderCache &cache, const RenderWorld &w, uint32_t size)
{
  FrameSettings fs;
  fs.width = fs.height = size;
  fs.outline.on = true;
  fs.outline.strength = 1.0f;
  fs.outputs.factor = true;
  FrameOutputs out;
  std::vector<uint8_t> dark;
  if (checkOk(r.render(cache, w, fs, &out), "a frame with outlines")) {
    dark.resize(size_t(size) * size);
    for (size_t i = 0; i < dark.size(); i++) {
      uint16_t h;
      memcpy(&h, &out.factor.data[int(i * 2)], 2);
      dark[i] = reference::halfToFloat(h) <= 0.5f ? 1 : 0;
    }
  }
  return dark;
}

Marks judged(Renderer &r, RenderCache &cache, const RenderWorld &w)
{
  const std::vector<uint8_t> lines = linesOf(r, cache, w, kPixels);
  return lines.empty() ? Marks() : Truth(w, kPixels).judge(lines);
}

void say(const char *what, const Marks &m)
{
  printf("%-34s %7d pixels, %5d wrong; steps", what, m.surface, m.wrong);
  for (int i = 0; i < 5; i++) {
    printf(" %d/%d", m.missed[i], m.steps[i]);
  }
  printf(" missed (from 0.05, 0.2, 1, 4 and 16 pixels deep); edges %d/%d missed\n", m.edgesMissed, m.edges);
}

struct Shape {
  const char *name;
  std::function<RenderWorld()> make;
  double3 target;
  double distance;
  bool above;
  /* The most wrong pixels, missed steps of 0.2 to 1 pixel, deeper ones, and missed edges, in all views together. */
  int wrong, small, deep, edges;
};

void testShapes(Renderer &r)
{
  const Shape shapes[] = {
      {"post, 8 across", [] { return worldOf({twistedPost(1, 8)}); }, double3(0, 0, 0), 8, false, 25, 30, 2, 2},
      {"ball", [] { return worldOf({cubeBall(1, 12)}); }, double3(0, 0, 0), 5, false, 30, 3, 2, 0},
      {"coarse sphere", [] { return worldOf({smoothSphere(1, 16, 8)}); }, double3(0, 0, 0), 4, false, 5, 0, 2, 0},
      {"ground", [] { return worldOf({hills(1, 2.0)}); }, double3(0, 0, 0), 130, true, 260, 420, 90, 0},
      {"small steps", smallSteps, double3(2.2, 1.4, 0.3), 8, true, 16, 3, 2, 3},
  };
  for (const Shape &s : shapes) {
    RenderCache cache(r.device());
    RenderWorld w = s.make();
    Marks all;
    for (int i = 0; i < 6; i++) {
      lookFrom(&w.camera, s.target, direction(i, 6, s.above), s.distance);
      all.add(judged(r, cache, w));
    }
    say(s.name, all);
    lookFrom(&w.camera, s.target, direction(3, 6, s.above), s.distance);
    w.camera.projection = Projection::Orthographic;
    w.camera.orthoHeight = 2.0 * std::tan(0.4) * s.distance;
    const Marks flat = judged(r, cache, w);
    say("  orthographic", flat);
    all.add(flat);
    CHECK(all.surface > 100000 && all.wrong <= s.wrong && all.missed[1] <= s.small && all.missedFrom(2) <= s.deep &&
          all.edgesMissed <= s.edges);
  }
}

void testCrests(Renderer &r)
{
  Marks all;
  for (double height : {1.0, 2.0, 4.0}) {
    RenderCache cache(r.device());
    RenderWorld w = worldOf({hills(1, height)});
    for (double up : {8.0, 15.0, 25.0}) {
      const double e = up * 3.14159265358979323846 / 180, a = 0.35 + height;
      lookFrom(&w.camera, double3(0, 0, 0), double3(std::cos(e) * std::cos(a), std::cos(e) * std::sin(a), std::sin(e)), 110);
      all.add(judged(r, cache, w));
    }
  }
  say("crests", all);
  /* 2026-12-28: 715 wrong, and 512, 68, 0 and 1 missed. Without behindCrest() in lines.slang: 423, and 763, 284, 45 and 9. */
  CHECK(all.wrong <= 900 && all.missed[1] <= 620 && all.missed[2] <= 100 && all.missed[3] <= 5 && all.missed[4] <= 5);
}

void testFar(Renderer &r)
{
  const std::pair<const char *, RenderMesh> shapes[] = {
      {"box", boxBetween(1, double3(-1, -0.75, -0.5), double3(1, 0.75, 0.5))},
      {"ball", cubeBall(1, 12)},
      {"coarse sphere", smoothSphere(1, 16, 8)},
  };
  for (const auto &[name, mesh] : shapes) {
    RenderCache cache(r.device());
    RenderWorld w = worldOf({mesh});
    w.camera.projection = Projection::Orthographic;
    w.camera.orthoHeight = 4.0;
    int nearby = 0;
    for (double heights : {3.0, 1000.0, 3300.0, 10000.0, 30000.0}) {
      const double distance = heights * w.camera.orthoHeight;
      const double3 from = double3(1.0, -1.4, 0.9) / std::sqrt(3.77);
      w.camera.world = lookAt(from * distance, double3(0, 0, 0), double3(0, 0, 1));
      w.camera.nearClip = distance - 3.0;
      w.camera.farClip = distance + 3.0;
      int dark = 0;
      for (uint8_t d : linesOf(r, cache, w, 512)) {
        dark += d;
      }
      nearby = nearby == 0 ? dark : nearby;
      printf("%-14s from %6.0f view heights away: %d pixels on lines\n", name, heights, dark);
      CHECK(dark > 300 && std::abs(dark - nearby) <= nearby / 50);
    }
  }
}

void testCavity(Renderer &r)
{
  for (const RenderMesh &mesh : {smoothSphere(1, 16, 8), twistedPost(1, 8)}) {
    RenderCache cache(r.device());
    RenderWorld w = worldOf({mesh});
    lookFrom(&w.camera, double3(0, 0, 0), direction(2, 6, false), 5);
    FrameOutputs out[2];
    for (int faces = 0; faces < 2; faces++) {
      FrameSettings fs;
      fs.width = fs.height = kPixels;
      fs.cavity.on = true;
      fs.outputs.factor = true;
      fs.outputs.face = faces == 1;
      if (!checkOk(r.render(cache, w, fs, &out[faces]), "a frame with cavity")) {
        return;
      }
    }
    int lit = 0;
    for (size_t i = 0; i < size_t(kPixels) * kPixels; i++) {
      uint16_t h;
      memcpy(&h, &out[0].factor.data[int(i * 2)], 2);
      lit += reference::halfToFloat(h) > 1.01f ? 1 : 0;
    }
    const auto &a = out[0].factor.data, &b = out[1].factor.data;
    printf("cavity: %d pixels lighter than 1.01\n", lit);
    CHECK(lit > 1000 && a.size() == b.size() && memcmp(a.data(), b.data(), a.size()) == 0);
  }
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
  const bool hardware = argc > 2 && strcmp(argv[2], "hardware") == 0;
  void (*run)(Renderer &) = nullptr;
  const struct {
    const char *name;
    void (*run)(Renderer &);
  } cases[] = {{"shapes", testShapes}, {"crests", testCrests}, {"far", testFar}, {"cavity", testCavity}};
  for (const auto &c : cases) {
    run = strcmp(which, c.name) == 0 ? c.run : run;
  }
  if (run == nullptr) {
    fprintf(stderr, "unknown case '%s'\n", which);
    return 1;
  }
  gpu::Device device;
  if (!checkOk(gpu::loadLibraries(), "the GPU libraries")) {
    return 1;
  }
  const coredcc::Status s = device.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp, gpu::processDiskCache());
  if (hardware && (!s.ok() || device.adapter().type == WGPUAdapterType_CPU)) {
    printf("no hardware adapter: %s\n", s.ok() ? device.adapter().toString().c_str() : s.message());
    return 77;
  }
  if (!checkOk(s, "the device")) {
    return 1;
  }
  {
    Renderer renderer(device);
    if (checkOk(renderer.init(), "the renderer")) {
      run(renderer);
    }
  }
  checkOk(device.takeErrors(), "uncaptured errors");
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
