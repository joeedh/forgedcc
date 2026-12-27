/* How long a frame of the cut view takes with many copies, on render worlds made by hand. Reported, not judged
 * (docs/building.md, "Renderer: pictures and times").
 *
 *   forgedcc_cut_copies_times <what> <count> [warp|hardware] [--repeat N] [--no-objects] [--picture FILE]
 *
 * <what> is `forest`, that many trees in a square, cut along its middle; `boxes`, cut level, so that the plane goes through
 * every one; `spheres`, of 1,024 triangles, each turned another way and cut level, so that no two have a piece in common; or
 * `poles`, a power line with that many poles (power_line.h), cut along a row of poles. At 512 x 512 with a shadowed sun, as one object with copies and as an object for each copy:
 *   uncut         nothing changed since the last frame
 *   same cut      the cut and the picture, nothing changed
 *   moving plane  the plane moved a little before each
 *   in turn       a cut frame after an uncut one, and an uncut frame after a cut one
 *   first cut     with nothing kept from another cut; the uncut world is on the GPU
 * Of the cut frames it also prints what SceneCut::apply took. Prints the best and the median. */
#include "power_line.h"

#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/render/cut.h"
#include "forgedcc/render/output/files.h"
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

struct Times {
  std::vector<double> ms;
  void print(const char *what, const char *kind) const
  {
    std::vector<double> v = ms;
    std::sort(v.begin(), v.end());
    if (!v.empty()) {
      printf("%-24s %-8s best %8.2f  median %8.2f ms of %zu\n", what, kind, v[0], v[v.size() / 2], v.size());
    }
  }
};

struct Scene {
  CopyModel model;
  RenderWorld ground;
  RenderCutSettings cut;
};

/* Trees of two copies: a trunk and a crown, turned and scaled, 3 apart. */
Scene forest(int count)
{
  Scene s;
  s.model.addMesh(testing::makeBox(1000, float3(0.12f, 0.12f, 1.0f)), {material(float3(0.3f, 0.2f, 0.1f), 0.0f, 0.9f)});
  s.model.addMesh(testing::makeUvSphere(1001, 1.0f, 16, 8), {material(float3(0.1f, 0.4f, 0.12f), 0.0f, 0.8f)});
  const int across = int(std::ceil(std::sqrt(count / 2.0)));
  for (int i = 0; i < count; i++) {
    const int tree = i / 2;
    const double size = 0.8 + 0.4 * std::fmod(tree * 0.618, 1.0);
    const Mat4d at = Mat4d::translation(double3(3.0 * (tree % across) + std::fmod(tree * 0.377, 1.0),
                                                3.0 * (tree / across) + std::fmod(tree * 0.719, 1.0), 0)) *
                     Mat4d::rotation(double3(0, 0, 1), 0.7 * tree) * Mat4d::scaling(double3(size, size, size));
    s.model.add(i % 2, at * Mat4d::translation(double3(0, 0, i % 2 == 0 ? 1.0 : 2.6)) *
                           Mat4d::scaling(i % 2 == 0 ? double3(1, 1, 1) : double3(1, 1, 1.3)));
  }
  Bounds3d all;
  all.add(double3(-1, -1, 0));
  all.add(double3(3.0 * across, 3.0 * across, 4));
  s.ground.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
  frameAll(&s.ground.camera, all, 512, 512, double3(kFrameFrom[0], kFrameFrom[1], kFrameFrom[2]));
  s.cut.point = double3(0, 1.5 * across + 0.5, 0);
  s.cut.normal = double3(0, -1, 0);
  return s;
}

/* Boxes, or spheres that are turned. */
Scene inGrid(int count, bool spheres)
{
  Scene s;
  s.model.addMesh(spheres ? testing::makeUvSphere(1000, 0.4f, 32, 17) : testing::makeBox(1000, float3(0.4f, 0.4f, 0.4f)),
                  {material(float3(0.2f, 0.8f, 0.4f), 0.0f, 0.5f)});
  const int across = int(std::ceil(std::sqrt(double(count))));
  for (int i = 0; i < count; i++) {
    const Mat4d turn = spheres ? Mat4d::rotation(double3(std::sin(i * 1.7), std::cos(i * 2.3), 0.5), 0.61 * i) : Mat4d();
    s.model.add(0, Mat4d::translation(double3(i % across, i / across, 0.4)) * turn);
  }
  Bounds3d grid;
  grid.add(double3(-0.4, -0.4, 0.0));
  grid.add(double3(across, across, 0.8));
  s.ground.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
  frameAll(&s.ground.camera, grid, 512, 512, double3(kFrameFrom[0], kFrameFrom[1], kFrameFrom[2]));
  s.cut.point = double3(0, 0, 0.5);
  s.cut.normal = double3(0, 0, 1);
  return s;
}

Scene poles(int count)
{
  Scene s;
  s.model = powerLine(count, false).model;
  s.ground = powerLineWorld(count, true, 512, 512);
  /* Through the pole in the middle, along its row. */
  const Bounds3d all = s.ground.bounds();
  s.cut.point = (all.min + all.max) * 0.5;
  double nearest = 1e30;
  for (const CopyModel::Copy &c : s.model.copies) {
    const double y = c.at.at(1, 3);
    if (std::fabs(y - (all.min[1] + all.max[1]) * 0.5) < nearest) {
      nearest = std::fabs(y - (all.min[1] + all.max[1]) * 0.5);
      s.cut.point[1] = y;
    }
  }
  s.cut.normal = double3(0, -1, 0);
  return s;
}

} // namespace

int main(int argc, char **argv)
{
  int repeat = 15, count = 0;
  bool objects = true;
  const char *picture = nullptr;
  const char *positional[3] = {"", "0", "warp"};
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--repeat") == 0 && i + 1 < argc) {
      repeat = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--picture") == 0 && i + 1 < argc) {
      picture = argv[++i];
    }
    else if (strcmp(argv[i], "--no-objects") == 0) {
      objects = false;
    }
    else if (count < 3) {
      positional[count++] = argv[i];
    }
  }
  const std::string what = positional[0];
  const int many = atoi(positional[1]);
  if ((what != "forest" && what != "boxes" && what != "spheres" && what != "poles") || many < 2 || repeat < 1) {
    printf("usage: forgedcc_cut_copies_times forest|boxes|spheres|poles <count> [warp|hardware] [--repeat N] "
           "[--no-objects] [--picture FILE]\n");
    return 1;
  }
  const bool hardware = strcmp(positional[2], "hardware") == 0;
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
  const Scene scene = what == "forest" ? forest(many) : what == "poles" ? poles(many) : inGrid(many, what == "spheres");
  printf("%s %d: %zu copies of %zu meshes on %s\n", what.c_str(), many, scene.model.copies.size(), scene.model.meshes.size(),
         dev.adapter().toString().c_str());
  FrameSettings settings;
  settings.width = settings.height = 512;
  FrameOutputs out;
  bool ok = true;
  for (int k = 0; k < (objects ? 2 : 1); k++) {
    const char *const kind = k == 0 ? "copies" : "objects";
    RenderWorld w = scene.ground;
    k == 0 ? addCopies(&w, scene.model, 2, Mat4d()) : addObjects(&w, scene.model, 3, Mat4d());
    w.lights.sun.shadowed = true;
    RenderCache cache(dev);
    RenderCutSettings cs = scene.cut;
    cs.on = true;
    Times uncut, same, sameApply, moving, movingApply, after, back, first, firstApply;
    const auto plain = [&] {
      const Clock::time_point start = Clock::now();
      ok = ok && rtest::checkOk(r.render(cache, w, settings, &out), "rendering");
      return since(start);
    };
    const auto cutFrame = [&](SceneCut &cut, Times *all, Times *applying) {
      const Clock::time_point start = Clock::now();
      ok = ok && rtest::checkOk(cut.apply(cs, &w), "cutting");
      const double applied = since(start);
      ok = ok && rtest::checkOk(r.render(cache, w, settings, &out), "rendering");
      cut.restore(&w);
      if (all != nullptr) {
        all->ms.push_back(since(start));
        applying->ms.push_back(applied);
      }
    };
    SceneCut cut;
    Times ignored;
    for (int i = 0; ok && (i == 0 || out.counts.programsPending > 0); i++) {
      plain();
    }
    for (int i = 0; ok && (i == 0 || out.counts.programsPending > 0); i++) {
      cutFrame(cut, nullptr, nullptr);
    }
    uint32_t pieces = uint32_t(cut.result.copies.size());
    double area = 0.0;
    for (const render::cut::CutObject &o : cut.result.objects) {
      pieces += o.mesh != 0;
      area += o.area;
    }
    printf("%-8s %u cut, %.6g of cut faces, %u objects drawn in %u lists\n", kind, pieces, area, out.counts.objectsDrawn,
           out.counts.lists);
    if (picture != nullptr && k == 0) {
      ok = ok && rtest::checkOk(render::output::writeDisplay(picture, out.display, false), "the picture");
    }
    plain();
    for (int i = 0; ok && i < repeat; i++) {
      uncut.ms.push_back(plain());
    }
    cutFrame(cut, nullptr, nullptr);
    for (int i = 0; ok && i < repeat; i++) {
      cutFrame(cut, &same, &sameApply);
    }
    for (int i = 0; ok && i < repeat; i++) {
      cs.point = scene.cut.point + scene.cut.normal * (1e-3 * (i + 1));
      cutFrame(cut, &moving, &movingApply);
    }
    cs.point = scene.cut.point;
    cutFrame(cut, nullptr, nullptr);
    for (int i = 0; ok && i < repeat; i++) {
      back.ms.push_back(plain());
      cutFrame(cut, &after, &ignored);
    }
    for (int i = 0; ok && i < (repeat + 2) / 3; i++) {
      plain();
      SceneCut fresh;
      cutFrame(fresh, &first, &firstApply);
    }
    uncut.print("uncut", kind);
    same.print("same cut", kind);
    sameApply.print("  of which cutting", kind);
    moving.print("moving plane", kind);
    movingApply.print("  of which cutting", kind);
    after.print("in turn, cut", kind);
    back.print("in turn, uncut", kind);
    first.print("first cut", kind);
    firstApply.print("  of which cutting", kind);
  }
  ok = ok && rtest::checkOk(dev.takeErrors(), "uncaptured errors");
  return ok ? 0 : 1;
}
