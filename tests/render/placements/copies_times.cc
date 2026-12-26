/* How long the renderer takes with many copies, on render worlds made by hand. Reported, not judged
 * (docs/building.md, "Renderer: pictures and times").
 *
 *   forgedcc_copies_times <what> <count> [warp|hardware] [--repeat N] [--rounds N] [--no-objects]
 *
 * <what> is `boxes`, that many boxes in a square, or `poles`, a power line with that many poles in parts, or `whole`,
 * one whose poles are one mesh in three materials (power_line.h). At 512 x 512, each world as one object with copies
 * and as an object for each copy, with a cache of its own, in turns:
 *   unchanged, moved   `repeat` frames a round of each, the second with the camera moved each time
 *   changed            one copy or pole moved, from making the placements to the picture (objects: the picture alone)
 *   first              the first picture with a new cache, from making the placements; the programs are ready
 *   placements         making the placements alone
 * All with a shadowed sun and without. It prints the best and the median of each over all rounds. */
#include "copies.h"
#include "power_line.h"

#include "forgedcc/gpu/loader.h"
#include "forgedcc/render/testing/meshes.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

using namespace forgedcc;
using namespace copies;

namespace {

using Clock = std::chrono::steady_clock;
double since(const Clock::time_point &start)
{
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

constexpr uint32_t kCopies = 2, kObjects = 3;

struct Scene {
  std::string what;
  int count = 0;
  bool power = false;
  PowerLine line; /* its model is every kind's */
  uint64_t nextMesh = 1000000;

  /* Moves one pole, or one box. */
  void change(int step)
  {
    if (power) {
      movePole(&line, count / 2, 0.01 * (step + 1), nextMesh);
      nextMesh += 6;
    }
    else {
      CopyModel::Copy &c = line.model.copies[line.model.copies.size() / 2];
      c.at = Mat4d::translation(double3(0, 0, step % 2 == 0 ? 0.01 : -0.01)) * c.at;
    }
  }
};

Scene makeScene(const std::string &what, int count)
{
  Scene s;
  s.what = what;
  s.count = count;
  s.power = what != "boxes";
  if (s.power) {
    s.line = powerLine(count, what == "whole");
    return s;
  }
  CopyModel &m = s.line.model;
  m.addMesh(testing::makeBox(1000, float3(0.4f, 0.4f, 0.4f)), {material(float3(0.2f, 0.8f, 0.4f), 0.0f, 0.5f)});
  const int across = int(std::ceil(std::sqrt(double(count))));
  for (int i = 0; i < count; i++) {
    m.add(0, Mat4d::translation(double3(i % across, i / across, 0.4)));
  }
  return s;
}

/* The world with nothing on it yet. */
RenderWorld emptyWorld(const Scene &s, uint32_t size)
{
  if (s.power) {
    return powerLineWorld(s.count, true, size, size);
  }
  RenderWorld w;
  w.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
  Bounds3d grid;
  const int across = int(std::ceil(std::sqrt(double(s.count))));
  grid.add(double3(-0.4, -0.4, 0.0));
  grid.add(double3(across - 0.6, (s.count - 1) / across + 0.4, 0.8));
  frameAll(&w.camera, grid, size, size, double3(kFrameFrom[0], kFrameFrom[1], kFrameFrom[2]));
  return w;
}

struct Times {
  std::vector<double> ms;
  void print(const char *what, bool shadowed, const char *kind) const
  {
    if (ms.empty()) {
      return;
    }
    std::vector<double> v = ms;
    std::sort(v.begin(), v.end());
    printf("%-10s %-12s %-8s best %8.2f  median %8.2f ms of %zu\n", what, shadowed ? "shadowed sun" : "no shadows", kind,
           v[0], v[v.size() / 2], v.size());
  }
};

/* What the caller of the renderer keeps between frames: the list as coredcc gives it. */
struct List {
  std::vector<float> rows;
  std::vector<int32_t> meshes;
  std::vector<CopiedMesh> kinds;
  explicit List(const CopyModel &m)
  {
    for (size_t i = 0; i < m.meshes.size(); i++) {
      kinds.push_back({m.meshes[i].id, m.meshes[i].id, m.meshes[i].bounds, uint32_t(m.materials[i].size())});
    }
    for (const CopyModel::Copy &c : m.copies) {
      for (int k = 0; k < 12; k++) {
        rows.push_back(float(c.at.at(k / 4, k % 4)));
      }
      meshes.push_back(c.mesh);
    }
  }
};

} // namespace

int main(int argc, char **argv)
{
  int repeat = 15, rounds = 4, count = 0;
  bool objects = true;
  const char *positional[3] = {nullptr, nullptr, nullptr};
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--repeat") == 0 && i + 1 < argc) {
      repeat = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--rounds") == 0 && i + 1 < argc) {
      rounds = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--no-objects") == 0) {
      objects = false;
    }
    else if (count < 3) {
      positional[count++] = argv[i];
    }
  }
  const std::string what = positional[0] != nullptr ? positional[0] : "";
  const int many = positional[1] != nullptr ? atoi(positional[1]) : 0;
  if ((what != "boxes" && what != "poles" && what != "whole") || many < 2 || repeat < 1 || rounds < 1) {
    printf("usage: forgedcc_copies_times boxes|poles|whole <count> [warp|hardware] [--repeat N] [--rounds N] "
           "[--no-objects]\n");
    return 1;
  }
  const bool hardware = positional[2] != nullptr && strcmp(positional[2], "hardware") == 0;
  if (!rtest::checkOk(gpu::loadLibraries(), "loading the GPU DLLs")) {
    return 1;
  }
  gpu::Device dev;
  if (!rtest::checkOk(dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp), "the device")) {
    return 1;
  }
  Renderer r(dev);
  if (!rtest::checkOk(r.init(), "the renderer")) {
    return 1;
  }
  FrameSettings settings;
  settings.width = settings.height = 512;
  Scene scene = makeScene(what, many);
  printf("%s %d: %zu copies of %zu meshes on %s\n", what.c_str(), many, scene.line.model.copies.size(),
         scene.line.model.meshes.size(), dev.adapter().toString().c_str());

  const char *const names[2] = {"copies", "objects"};
  const int kinds = objects ? 2 : 1;
  RenderWorld worlds[2];
  std::unique_ptr<RenderCache> caches[2];
  for (int k = 0; k < kinds; k++) {
    worlds[k] = emptyWorld(scene, 512);
    k == 0 ? addCopies(&worlds[k], scene.line.model, kCopies, Mat4d()) :
             addObjects(&worlds[k], scene.line.model, kObjects, Mat4d());
    caches[k] = std::make_unique<RenderCache>(dev);
  }
  enum { Unchanged, Moved, Changed, First, kEvents };
  const char *const events[kEvents] = {"unchanged", "moved", "changed", "first"};
  Times times[kEvents][2][2], placements;
  FrameOutputs out;
  bool ok = true;
  const auto render = [&](RenderCache &cache, const RenderWorld &w) {
    const Clock::time_point start = Clock::now();
    ok = ok && rtest::checkOk(r.render(cache, w, settings, &out), "rendering");
    return since(start);
  };
  int step = 0;
  for (int round = 0; round < rounds && ok; round++) {
    for (int shadowed = 0; shadowed < 2 && ok; shadowed++) {
      for (int k = 0; k < kinds; k++) {
        RenderWorld &w = worlds[k];
        w.lights.sun.shadowed = shadowed == 1;
        render(*caches[k], w); /* it may write what the last run left */
        if (round == 0) {
          printf("%-8s %s: %u objects in %u lists, %u casters in %u groups\n", names[k],
                 shadowed ? "shadowed sun" : "no shadows  ", out.counts.objectsDrawn, out.counts.lists,
                 out.counts.castersDrawn, out.counts.castGroups);
        }
        for (int i = 0; i < repeat; i++) {
          times[Unchanged][shadowed][k].ms.push_back(render(*caches[k], w));
        }
        const RenderCamera camera = w.camera;
        for (int i = 0; i < repeat; i++) {
          w.camera.world = Mat4d::translation(double3(1e-3 * (i + 1), 0, 0)) * camera.world;
          times[Moved][shadowed][k].ms.push_back(render(*caches[k], w));
        }
        w.camera = camera;
        render(*caches[k], w);
      }
      const int changes = (std::max)(1, repeat / 3);
      for (int i = 0; i < changes; i++) {
        const size_t had = scene.line.model.meshes.size();
        scene.change(step++);
        for (int k = 0; k < kinds; k++) {
          RenderWorld &w = worlds[k];
          for (size_t m = had; m < scene.line.model.meshes.size(); m++) {
            w.meshes.append(scene.line.model.meshes[m]);
          }
          if (k == 1) {
            for (size_t c = 0; c < scene.line.model.copies.size(); c++) {
              RenderObject &o = w.objects[int(c) + (scene.power ? 1 : 0)];
              o.world = scene.line.model.copies[c].at;
              o.mesh = scene.line.model.meshes[size_t(scene.line.model.copies[c].mesh)].id;
            }
            times[Changed][shadowed][k].ms.push_back(render(*caches[k], w));
            continue;
          }
          const List list(scene.line.model);
          /* A new wire has the material that the other wires have, and the groups come in another order. */
          litestl::util::Vector<GroupSource> sources;
          RenderPlacements &p = w.placements[0];
          const Clock::time_point start = Clock::now();
          ok = ok && rtest::checkOk(makePlacements({list.rows, list.meshes, {}, list.kinds}, &p, &sources), "placements");
          const double made = since(start);
          p.version++;
          w.partMaterials.clear();
          for (const GroupSource &g : sources) {
            for (const RenderMaterial &m : scene.line.model.materials[size_t(g.kind)]) {
              w.partMaterials.append(m);
            }
          }
          placements.ms.push_back(made);
          times[Changed][shadowed][k].ms.push_back(made + render(*caches[k], w));
          RenderCache fresh(dev);
          times[First][shadowed][k].ms.push_back(made + render(fresh, w));
        }
        if (objects) {
          RenderCache fresh(dev);
          times[First][shadowed][1].ms.push_back(render(fresh, worlds[1]));
        }
      }
    }
  }
  for (int e = 0; e < kEvents; e++) {
    for (int shadowed = 0; shadowed < 2; shadowed++) {
      for (int k = 0; k < kinds; k++) {
        times[e][shadowed][k].print(events[e], shadowed == 1, names[k]);
      }
    }
  }
  placements.print("placements", false, "");
  ok = ok && rtest::checkOk(dev.takeErrors(), "uncaptured errors");
  return ok ? 0 : 1;
}
