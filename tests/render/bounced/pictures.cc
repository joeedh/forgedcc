/* Pictures with and without bounced light, and what a frame costs with it. Run by hand; not a test.
 *
 *   forgedcc_bounced_pictures <folder> <name's end> warp|hardware [name]   writes <folder>/bounced-light-<name><end>.png
 *   forgedcc_bounced_pictures times warp|hardware [rounds]                 the furnished house at 512 x 512 */
#include "bounced_cases.h"

#include "forgedcc/gpu/loader.h"
#include "forgedcc/render/output/files.h"
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace bounced;
using gather::RoomLight;

namespace {

/* A ball of metal on a floor of glossy stone, in a closed room with one lamp, under a sky that can't come in. */
RenderWorld metalInLampRoom()
{
  RenderWorld w = gather::emptyRoom(RoomLight::Lamp);
  RenderMesh ball = testing::makeUvSphere(700, 1.0f, 96, 48);
  w.meshes.append(ball);
  const struct {
    double3 place;
    float metallic, roughness;
    float3 color;
  } balls[] = {{{3.6, 3.4, 0.5}, 1.0f, 0.15f, {0.95f, 0.75f, 0.4f}},
               {{2.4, 3.6, 0.5}, 1.0f, 0.5f, {0.9f, 0.9f, 0.9f}},
               {{4.8, 3.0, 0.5}, 0.0f, 0.2f, {0.6f, 0.1f, 0.08f}}};
  uint32_t id = 700;
  for (const auto &b : balls) {
    RenderObject o;
    o.id = id++;
    o.mesh = 700;
    o.world = Mat4d::translation(b.place) * Mat4d::scaling(double3(0.5, 0.5, 0.5));
    o.material.baseColor = b.color;
    o.material.metallic = b.metallic;
    o.material.roughness = b.roughness;
    w.objects.append(o);
  }
  w.lights.environment.color = float3(0.6f, 0.75f, 1.0f);
  w.lights.environment.intensity = 1.0f;
  w.camera.world = lookAt({2.2, 0.4, 1.6}, {3.6, 3.6, 0.6}, {0.0, 0.0, 1.0});
  return w;
}

/* A glossy floor before a window. */
RenderWorld glossyFloor()
{
  RenderWorld w = gather::emptyRoom(RoomLight::Sky);
  w.objects[0].material.roughness = 0.15f;
  w.objects[0].material.baseColor = float3(0.25f, 0.13f, 0.07f);
  w.camera.world = lookAt({4.6, 4.4, 1.6}, {2.6, 0.3, 0.5}, {0.0, 0.0, 1.0});
  return w;
}

struct Picture {
  const char *name;
  std::function<RenderWorld()> world;
  float exposure;
  bool on;
  uint32_t accumulate;
};

int drawPictures(Bench &b, const char *folder, const char *end, const char *only)
{
  int unused = 0;
  const auto room = [] { return gather::emptyRoom(RoomLight::SkyAndSun); };
  const auto house = [] { return gather::furnishedHouse(20000); };
  const auto cutRoom = [&] { return openedRoom(&unused); };
  const auto bars = [&] { return railings(&unused); };
  const auto slats = [&] { return blinds(&unused); };
  const Picture pictures[] = {
      {"room-without", room, 2.0f, false, 16},
      {"room-with", room, 2.0f, true, 16},
      {"house-without", house, 1.5f, false, 16},
      {"house-with", house, 1.5f, true, 16},
      {"house-with-single-frame", house, 1.5f, true, 1},
      {"metal-lamp-room-without", metalInLampRoom, 1.0f, false, 16},
      {"metal-lamp-room-with", metalInLampRoom, 1.0f, true, 16},
      {"glossy-floor-without", glossyFloor, 2.0f, false, 16},
      {"glossy-floor-with", glossyFloor, 2.0f, true, 16},
      {"cut-room-without", cutRoom, 0.8f, false, 16},
      {"cut-room-with", cutRoom, 0.8f, true, 16},
      {"railings-with", bars, 1.0f, true, 1},
      {"blinds-with", slats, 2.0f, true, 1},
  };
  for (const Picture &p : pictures) {
    if (only != nullptr && strcmp(only, p.name) != 0) {
      continue;
    }
    FrameSettings s;
    s.width = 1024;
    s.height = 768;
    s.exposure = p.exposure;
    s.accumulate = p.accumulate;
    s.pointShadowSize = 2048;
    s.bouncedLight.on = p.on;
    const FrameOutputs f = draw(b, p.world(), s);
    const std::string path = std::string(folder) + "/bounced-light-" + p.name + end + ".png";
    rtest::checkOk(output::writeDisplay(path.c_str(), f.display), path.c_str());
    printf("%s: gathered in %.0f ms\n", path.c_str(), f.counts.gatherMilliseconds);
  }
  return rtest::failures == 0 ? 0 : 1;
}

double median(Vector<double> v)
{
  std::sort(v.data(), v.data() + v.size());
  return v[int(v.size()) / 2];
}

int times(Bench &b, int rounds)
{
  const RenderWorld w = gather::furnishedHouse(100000);
  Vector<double> off, fresh, gathering, unchanged;
  RenderCache cache(b.dev);
  FrameSettings s;
  s.pointShadowSize = 2048;
  const auto timed = [&](bool on) {
    s.bouncedLight.on = on;
    const auto from = std::chrono::steady_clock::now();
    const FrameOutputs f = draw(*b.renderer, cache, w, s);
    if (f.counts.gatherMilliseconds > 0.0) {
      gathering.append(f.counts.gatherMilliseconds);
    }
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
  };
  timed(false);
  timed(true);
  gathering.clear();
  for (int k = 0; k < rounds; k++) {
    off.append(timed(false));
    /* A little to one side, so that the light is gathered again; the scene, and so its tree, is the same. */
    RenderWorld moved = w;
    moved.camera.world.m[12] += 0.001 * (k + 1);
    s.bouncedLight.on = true;
    const auto from = std::chrono::steady_clock::now();
    const FrameOutputs f = draw(*b.renderer, cache, moved, s);
    fresh.append(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count());
    CHECK(f.counts.gatherRays > 0);
    gathering.append(f.counts.gatherMilliseconds);
    timed(true);
    gathering.pop_back();
    unchanged.append(timed(true));
  }
  printf("the house, %u triangles, 512 x 512, %d rounds, median (least): off %.1f (%.1f) ms; gathered new %.1f (%.1f) ms, "
         "of it gathering %.1f (%.1f) ms; unchanged %.1f (%.1f) ms\n",
         gather::drawnTriangles(w), rounds, median(off), *std::min_element(off.begin(), off.end()), median(fresh),
         *std::min_element(fresh.begin(), fresh.end()), median(gathering),
         *std::min_element(gathering.begin(), gathering.end()), median(unchanged),
         *std::min_element(unchanged.begin(), unchanged.end()));
  return rtest::failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv)
{
  const bool timing = argc >= 3 && strcmp(argv[1], "times") == 0;
  const char *adapter = timing ? argv[2] : argc >= 4 ? argv[3] : "";
  if (strcmp(adapter, "warp") != 0 && strcmp(adapter, "hardware") != 0) {
    fprintf(stderr, "<folder> <name's end> warp|hardware [name], or times warp|hardware [rounds]\n");
    return 2;
  }
  Bench b;
  if (!rtest::checkOk(gpu::loadLibraries(), "the GPU's libraries") || b.start(strcmp(adapter, "hardware") == 0) != 0) {
    return 1;
  }
  return timing ? times(b, argc > 3 ? atoi(argv[3]) : 7) : drawPictures(b, argv[1], argv[2], argc > 4 ? argv[4] : nullptr);
}
