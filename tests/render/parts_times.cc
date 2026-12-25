/* How long the renderer takes with several materials in one object, on render worlds made by hand. Reported, not judged
 * (docs/building.md, "Renderer: pictures and times").
 *
 *   forgedcc_parts_times <boxes> [warp|hardware] [size] [--cores N] [--repeat N] [--rounds N]
 *
 * The same boxes are three worlds, each with a cache of its own:
 *   boxes    an object a box, in one material
 *   parts    an object a box, in 6 materials, one a side
 *   objects  an object a side, each in one material
 * All boxes share one mesh, and so do the sides that face the same way, which is the least work that separate objects
 * can be. A round draws every world `repeat` times unchanged, and as often with the camera moved each time, which writes
 * every slot again; both with a shadowed sun and without. It prints the best and the median of each over all rounds. */
#include "forgedcc/gpu/loader.h"
#include "forgedcc/render/renderer.h"
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

using namespace forgedcc;
using namespace forgedcc::render;

namespace {

enum class Kind { Boxes, Parts, Objects };
constexpr Kind kKinds[] = {Kind::Boxes, Kind::Parts, Kind::Objects};
const char *const kNames[] = {"boxes", "parts", "objects"};

RenderMaterial material(int side)
{
  RenderMaterial m;
  m.baseColor = float3(0.2f + 0.1f * float(side), 0.8f - 0.1f * float(side), 0.4f);
  return m;
}

RenderWorld makeWorld(Kind kind, int boxes)
{
  RenderWorld w;
  const RenderMesh box = testing::makeBox(1, float3(0.4f, 0.4f, 0.4f));
  if (kind == Kind::Objects) {
    for (uint32_t side = 0; side < 6; side++) {
      RenderMesh m;
      m.id = side + 1;
      m.version = 1;
      for (uint32_t i = 0; i < 12; i++) {
        m.positions.append(box.positions[int(side * 12 + i)]);
        m.normals.append(box.normals[int(side * 12 + i)]);
      }
      for (uint32_t i = 0; i < 6; i++) {
        m.indices.append(box.indices[int(side * 6 + i)] - side * 4);
      }
      m.computeBounds();
      w.meshes.append(m);
    }
  }
  else {
    w.meshes.append(box);
  }
  if (kind == Kind::Parts) {
    for (uint32_t side = 0; side < 6; side++) {
      w.meshes[0].parts.append({side * 6, 6});
      w.partMaterials.append(material(int(side)));
    }
  }
  const int across = int(std::ceil(std::sqrt(double(boxes))));
  uint32_t id = 1;
  for (int i = 0; i < boxes; i++) {
    for (int side = 0; side < (kind == Kind::Objects ? 6 : 1); side++) {
      RenderObject o;
      o.id = id++;
      o.mesh = uint64_t(side + 1);
      o.world = Mat4d::translation(double3(i % across, i / across, 0.4));
      o.material = material(side);
      o.partMaterials = kind == Kind::Parts ? 0 : -1;
      w.objects.append(o);
    }
  }
  w.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
  return w;
}

double median(std::vector<double> v)
{
  std::sort(v.begin(), v.end());
  const size_t n = v.size();
  return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

} // namespace

int main(int argc, char **argv)
{
  int cores = 0, repeat = 15, rounds = 4, count = 0;
  const char *positional[3] = {nullptr, nullptr, nullptr};
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--cores") == 0 && i + 1 < argc) {
      cores = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--repeat") == 0 && i + 1 < argc) {
      repeat = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--rounds") == 0 && i + 1 < argc) {
      rounds = atoi(argv[++i]);
    }
    else if (count < 3) {
      positional[count++] = argv[i];
    }
  }
  const int boxes = count > 0 ? atoi(positional[0]) : 0, size = positional[2] ? atoi(positional[2]) : 512;
  if (boxes < 1 || repeat < 1 || rounds < 1 || cores < 0 || cores > 63 || size < 1) {
    printf("usage: forgedcc_parts_times <boxes> [warp|hardware] [size] [--cores N] [--repeat N] [--rounds N]\n");
    return 1;
  }
#ifdef _WIN32
  if (cores > 0) {
    SetProcessAffinityMask(GetCurrentProcess(), (DWORD_PTR(1) << cores) - 1);
  }
#endif
  const bool hardware = positional[1] != nullptr && strcmp(positional[1], "hardware") == 0;
  coredcc::Status s = gpu::loadLibraries();
  gpu::Device dev;
  if (s.ok()) {
    s = dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp);
  }
  if (!s.ok()) {
    printf("the device: %s\n", s.message());
    return 1;
  }
  Renderer r(dev);
  s = r.init();
  if (!s.ok()) {
    printf("the renderer: %s\n", s.message());
    return 1;
  }
  printf("%d boxes at %dx%d on %s\n", boxes, size, size, dev.adapter().toString().c_str());

  Bounds3d grid;
  const int across = int(std::ceil(std::sqrt(double(boxes))));
  grid.add(double3(-0.4, -0.4, 0.0));
  grid.add(double3(across - 0.6, (boxes - 1) / across + 0.4, 0.8));
  FrameSettings settings;
  settings.width = settings.height = uint32_t(size);
  constexpr int kWorlds = int(sizeof(kKinds) / sizeof(kKinds[0]));
  RenderWorld worlds[kWorlds];
  std::unique_ptr<RenderCache> caches[kWorlds];
  for (int k = 0; k < kWorlds; k++) {
    worlds[k] = makeWorld(kKinds[k], boxes);
    frameAll(&worlds[k].camera, grid, settings.width, settings.height, double3(kFrameFrom[0], kFrameFrom[1], kFrameFrom[2]));
    caches[k] = std::make_unique<RenderCache>(dev);
  }
  FrameOutputs out;
  /* [the world][with a shadowed sun][with the camera moved] */
  std::vector<double> times[kWorlds][2][2];
  for (int round = 0; round < rounds; round++) {
    for (int shadowed = 0; shadowed < 2; shadowed++) {
      for (int k = 0; k < kWorlds; k++) {
        RenderWorld &w = worlds[k];
        w.lights.sun.shadowed = shadowed == 1;
        const RenderCamera camera = w.camera;
        for (int moved = 0; moved < 2; moved++) {
          for (int i = -1; i < repeat; i++) {
            if (moved == 1) {
              w.camera.world = Mat4d::translation(double3(1e-3 * (i + 2), 0, 0)) * camera.world;
            }
            const auto start = std::chrono::steady_clock::now();
            s = r.render(*caches[k], w, settings, &out);
            const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
            if (!s.ok()) {
              printf("%s: %s\n", kNames[int(kKinds[k])], s.message());
              return 1;
            }
            /* The first of each run may write what the last one left. */
            if (i >= 0) {
              times[k][shadowed][moved].push_back(took.count());
            }
          }
        }
        w.camera = camera;
        if (round == 0) {
          printf("%-8s %s: drawn %u, written %u, %u lists, %u casters in %u groups\n", kNames[int(kKinds[k])],
                 shadowed ? "shadowed sun" : "no shadows  ", out.counts.objectsDrawn, out.counts.objectsWritten,
                 out.counts.lists, out.counts.castersDrawn, out.counts.castGroups);
        }
      }
    }
  }
  for (int moved = 0; moved < 2; moved++) {
    for (int shadowed = 0; shadowed < 2; shadowed++) {
      for (int k = 0; k < kWorlds; k++) {
        const std::vector<double> &t = times[k][shadowed][moved];
        printf("%-9s %-12s %-8s best %8.2f  median %8.2f ms\n", moved ? "moved" : "unchanged",
               shadowed ? "shadowed sun" : "no shadows", kNames[int(kKinds[k])], *std::min_element(t.begin(), t.end()),
               median(t));
      }
    }
  }
  s = dev.takeErrors();
  if (!s.ok()) {
    printf("uncaptured errors: %s\n", s.message());
    return 1;
  }
  return 0;
}
