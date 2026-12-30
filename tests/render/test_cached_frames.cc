/* The same pictures from three devices: filling a disk cache, with it full, and with some files of each kind damaged.
 * Every output must be the same bytes, and with the cache full nothing may be compiled or stored
 * (docs/plans/2026-12-23-renderer-startup.md). */
#include "test_cached_frames.h"

#include "forgedcc/gpu/disk_cache.h"
#include "harness.h"
#include "scene.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace forgedcc;
using namespace forgedcc::render;
namespace fs = std::filesystem;

namespace rtest {

namespace {

constexpr const char *kFolder = "cached_frames";

const char *const kProgram = R"(import mesh_interface;

Lit litAt(FragmentIn i, Shading shading)
{
    float4 a = materialValues[objects[i.slot].id.y];
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = a.rgb;
    s.metallic = 0.2;
    s.roughness = a.a;
    s.emission = float3(0.0);
    s.subsurface = 0.0;
    s.scatterDistance = float3(1e-6);
    return litBy(s, reachingAt(i, shading), shading);
}
)";

struct Output {
  std::string name;
  std::vector<uint8_t> bytes;
};

void add(std::vector<Output> *out, const std::string &frame, const FrameOutputs &f)
{
  const std::pair<const char *, const gpu::Readback *> all[] = {
      {"tone mapped", &f.toneMapped}, {"display", &f.display}, {"depth", &f.depth},  {"normal", &f.normal},
      {"id", &f.id},                  {"face", &f.face},       {"factor", &f.factor}, {"ao", &f.ao},
      {"sun map", &f.sunMap},         {"hdr", &f.hdr}};
  for (const auto &[name, b] : all) {
    if (b->data.size() > 0) {
      out->push_back({frame + ", " + name, {b->data.data(), b->data.data() + b->data.size()}});
    }
  }
}

/* One frame with every pass of a single picture, one accumulated with soft shadows under an image. */
void draw(gpu::Device &dev, Renderer &r, std::vector<Output> *out)
{
  RenderCache cache(dev);
  const auto render = [&](const char *name, const RenderWorld &w, const FrameSettings &s) {
    FrameOutputs f;
    CHECK(checkOk(r.render(cache, w, s, &f), name));
    for (const auto &p : f.problems) {
      printf("%s: %s\n", name, p.c_str());
      CHECK(false);
    }
    add(out, name, f);
  };
  RenderWorld w = makeScene();
  FrameSettings s;
  s.environmentSize = 128;
  s.specularSize = 32;
  s.width = s.height = 256;
  w.lights.sun.shadowed = true;
  for (int i = 0; i < int(w.lights.points.size()); i++) {
    w.lights.points[i].shadowed = true;
  }
  RenderShader sh;
  sh.source = kProgram;
  for (float v : {0.3f, 0.5f, 0.7f, 0.4f}) {
    sh.values.append(v);
  }
  w.shaders.append(sh);
  w.objects[1].material.shader = 0;
  s.ao.on = s.outline.on = s.cavity.on = true;
  s.outputs.depth = s.outputs.normal = s.outputs.id = s.outputs.face = s.outputs.factor = s.outputs.ao = true;
  s.outputs.sunMap = s.outputs.hdr = true;
  render("one picture", w, s);

  w = makeScene();
  w.lights.sun.shadowed = true;
  PointLight panel;
  panel.shape = LightShape::Rectangle;
  panel.position = double3(-2.5, -2.0, 3.0);
  panel.right = float3(0.6f, 0.0f, 0.0f);
  panel.up = float3(0.0f, 0.42f, 0.42f);
  panel.intensity = 6.0f;
  panel.shadowed = true;
  w.lights.points.append(panel);
  Environment &e = w.lights.environment;
  e.kind = EnvironmentKind::Image;
  e.width = 32;
  e.height = 16;
  for (int i = 0; i < 32 * 16 * 3; i++) {
    e.image.append(0.1f + 0.4f * float(i * 7919 % 101) / 101.0f);
  }
  w.objects[0].material.subsurface = 0.5f;
  FrameSettings a;
  a.environmentSize = 128;
  a.specularSize = 32;
  a.width = a.height = 256;
  a.accumulate = 4;
  a.environmentShadows = true;
  a.outputs.hdr = true;
  render("accumulated", w, a);
}

struct Run {
  std::vector<Output> outputs;
  uint32_t compiled = 0, fromCache = 0;
  uint64_t stores = 0;
};

bool run(const char *what, bool hardware, gpu::DiskCache *cache, Run *out)
{
  const auto start = std::chrono::steady_clock::now();
  const uint64_t stores = cache != nullptr ? cache->stores() : 0;
  {
    gpu::Device dev;
    if (!checkOk(dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp, cache), what)) {
      return false;
    }
    {
      Renderer r(dev);
      if (!checkOk(r.init(), what)) {
        return false;
      }
      draw(dev, r, &out->outputs);
      out->compiled = r.compiler().compiled();
      out->fromCache = r.compiler().fromCache();
    }
    CHECK(checkOk(dev.takeErrors(), what));
  }
  out->stores = cache != nullptr ? cache->stores() - stores : 0;
  printf("%s: %.2f s, %u programs compiled, %u from the cache, %d values stored\n", what,
         std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), out->compiled,
         out->fromCache, int(out->stores));
  return true;
}

void same(const char *what, const Run &a, const Run &b)
{
  CHECK(a.outputs.size() == b.outputs.size());
  for (size_t i = 0; i < a.outputs.size() && i < b.outputs.size(); i++) {
    if (a.outputs[i].bytes != b.outputs[i].bytes) {
      printf("%s: %s differs\n", what, a.outputs[i].name.c_str());
      CHECK(false);
    }
  }
}

void testCachedFrames(bool hardware)
{
  std::error_code ec;
  fs::remove_all(kFolder, ec);
  /* The first run compiles everything itself, so its pictures are those without a cache. */
  Run filling, full, damaged;
  {
    gpu::DiskCache cache(kFolder);
    if (!run("filling", hardware, &cache, &filling)) {
      CHECK(false);
      return;
    }
  }
  CHECK(filling.outputs.size() == 13);
  CHECK(filling.compiled > 10 && filling.stores > filling.compiled);
  {
    gpu::DiskCache cache(kFolder);
    CHECK(run("full", hardware, &cache, &full));
  }
  same("full", filling, full);
  CHECK(full.compiled == 0 && full.stores == 0 && full.fromCache == filling.compiled + filling.fromCache);
  /* A byte changed in the middle of the smallest program, file of Dawn's and cube (gpu::CacheKind, after the header's
   * magic), which take the least time to make again; making them all would take as long as the first run. */
  int files[4] = {};
  std::string smallest[4];
  uintmax_t sizes[4] = {};
  for (const fs::directory_entry &e : fs::directory_iterator(kFolder)) {
    std::ifstream f(e.path(), std::ios::binary);
    uint32_t kind = 0;
    f.seekg(8);
    f.read(reinterpret_cast<char *>(&kind), sizeof(kind));
    if (f && kind >= 1 && kind <= 3 && (smallest[kind].empty() || e.file_size() < sizes[kind])) {
      smallest[kind] = e.path().string();
      sizes[kind] = e.file_size();
    }
  }
  for (int kind = 1; kind <= 3; kind++) {
    if (smallest[kind].empty()) {
      continue;
    }
    std::fstream f(smallest[kind], std::ios::binary | std::ios::in | std::ios::out);
    const std::streamoff at = std::streamoff(sizes[kind] / 2);
    f.seekg(at);
    const int c = f.get();
    f.seekp(at);
    f.put(char(c ^ 0x10));
    files[kind]++;
  }
  printf("damaged: %d programs, %d of Dawn's, %d cubes\n", files[1], files[2], files[3]);
  CHECK(files[1] == 1 && files[2] == 1 && (hardware || files[3] == 1));
  {
    gpu::DiskCache cache(kFolder);
    CHECK(run("damaged", hardware, &cache, &damaged));
    same("damaged", filling, damaged);
    /* Dawn may not ask for its own: how many pipelines it stores varies by a few with its threads. */
    CHECK(damaged.compiled == 1 && damaged.stores >= 1 + uint64_t(files[3]));
  }
}

/* CLAUDENOTE: an experiment: where a warm process's time goes (first draws against later ones). */
void frameTimes(bool hardware)
{
  using Clock = std::chrono::steady_clock;
  const auto since = [](Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); };
  for (int round = 0; round < 3; round++) {
    gpu::DiskCache cache("frame_times");
    auto t = Clock::now();
    gpu::Device dev;
    CHECK(checkOk(dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp, &cache), "device"));
    printf("round %d: device %.2f s", round, since(t));
    t = Clock::now();
    Renderer r(dev);
    CHECK(checkOk(r.init(), "renderer"));
    printf(", renderer %.2f s", since(t));
    for (int k = 0; k < 3; k++) {
      std::vector<Output> out;
      t = Clock::now();
      draw(dev, r, &out);
      printf(", both frames %.2f s", since(t));
    }
    printf("\n");
    fflush(stdout);
  }
}

} // namespace

bool runCachedCase(const char *which, bool hardware)
{
  if (strcmp(which, "frame_times") == 0) {
    frameTimes(hardware);
    return true;
  }
  if (strcmp(which, "cached_frames") != 0) {
    return false;
  }
  testCachedFrames(hardware);
  return true;
}

} // namespace rtest
