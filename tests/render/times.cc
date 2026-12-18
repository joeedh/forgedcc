/* C2 step 10 (docs/plans/2026-12-01-c2-offscreen-pbr.md): how long forgedcc::render takes. Reported, not judged.
 *
 *   forgedcc_render_times <boxes> [warp|hardware] [size] [--cores N] [--repeat N] [--back-faces] [--ao]
 *
 * One process for each count, so the first frame is cold: the renderer, its pipelines, the lookup table and the
 * environment's cubes are made in it. Boxes of 0.8 stand on a square grid of step 1. The camera is fixed (framed
 * on the grid once), so moving one box inside its cell changes nothing else. Three frames, each `size` square
 * (1024 by default), with the picture and the ids read back but no files written:
 *   1. cold;  2. nothing changed;  3. after moving one box, through the datapath (an undoable edit).
 * `--repeat N` then draws the unchanged frame N more times and prints the best and the median of its render and
 * total times. `--cores N` runs the process on the first N cores, so that other work on the machine disturbs it
 * less (docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Rules for every stage"). `--back-faces` draws
 * with back faces marked (stage 2b), and `--ao` with ambient occlusion on, at the automatic radius (stage 3a). */
#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/view.h"

#include "coredcc/command/set_property.h"
#include "coredcc/props/value.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#  include <crtdbg.h>
#  include <stdlib.h>
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif
#include <vector>

using namespace forgedcc;

namespace {

void print(const char *what, const RenderResult &r)
{
  printf("%-10s total %8.1f ms  (start %6.1f, extract %7.1f, render %8.1f)  drawn %5d  written %5d  meshes %4d  "
         "bundles %d  uploaded %9.0f B\n",
         what, r.totalMs, r.startMs, r.extractMs, r.renderMs, r.objectsDrawn, r.objectsWritten, r.meshesBuilt,
         r.bundlesEncoded, r.bytesUploaded);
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
  /* The options first, then the positional arguments. */
  int cores = 0, repeat = 0;
  bool backFaces = false, ao = false;
  const char *positional[3] = {nullptr, nullptr, nullptr};
  int count = 0;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--cores") == 0 && i + 1 < argc) {
      cores = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--repeat") == 0 && i + 1 < argc) {
      repeat = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--back-faces") == 0) {
      backFaces = true;
    }
    else if (strcmp(argv[i], "--ao") == 0) {
      ao = true;
    }
    else if (count < 3) {
      positional[count++] = argv[i];
    }
  }
  if (count < 1 || atoi(positional[0]) < 1 || cores < 0 || cores > 63 || repeat < 0) {
    printf("usage: forgedcc_render_times <boxes> [warp|hardware] [size] [--cores N] [--repeat N] [--back-faces] [--ao]\n");
    return 1;
  }
  const int boxes = atoi(positional[0]);
  const int size = positional[2] ? atoi(positional[2]) : 1024;
#ifdef _WIN32
  _putenv_s("FORGEDCC_ADAPTER", positional[1] ? positional[1] : "warp");
  if (cores > 0) {
    SetProcessAffinityMask(GetCurrentProcess(), (DWORD_PTR(1) << cores) - 1);
  }
#endif

  const auto start = std::chrono::steady_clock::now();
  Host host;
  const int side = int(std::ceil(std::sqrt(double(boxes))));
  for (int i = 0; i < boxes; i++) {
    char name[32];
    snprintf(name, sizeof(name), "box%d", i);
    const coredcc::Status s = addBoxAt(host, name, 0.8, double(i % side), double(i / side), 0.0);
    if (!s.ok()) {
      printf("adding %s: %s\n", name, s.toString().c_str());
      return 1;
    }
  }
  const double addMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

  render::Bounds3d grid;
  grid.add(render::double3(0.0, 0.0, 0.0));
  grid.add(render::double3(side - 0.2, (boxes - 1) / side + 0.8, 0.8));
  render::RenderCamera camera;
  render::frameAll(&camera, grid, uint32_t(size), uint32_t(size),
                   render::double3(render::kFrameFrom[0], render::kFrameFrom[1], render::kFrameFrom[2]));
  const render::double3 eye = camera.world.point(render::double3(0.0, 0.0, 0.0));

  RenderSettings settings;
  settings.width = settings.height = size;
  settings.ids = true;
  settings.backFaces = backFaces ? "marked" : "hidden";
  settings.ao.on = ao;
  settings.lookFrom(eye[0], eye[1], eye[2], (grid.min[0] + grid.max[0]) * 0.5, (grid.min[1] + grid.max[1]) * 0.5,
                    (grid.min[2] + grid.max[2]) * 0.5);
  settings.nearClip = camera.nearClip;
  settings.farClip = camera.farClip;

  RenderResult cold = renderDocument(host, settings);
  if (!cold.status.ok()) {
    printf("render: %s\n", cold.status.toString().c_str());
    return 1;
  }
  printf("%d boxes at %dx%d on %s; adding them took %.1f ms\n", boxes, size, size, cold.adapter.c_str(), addMs);
  print("cold", cold);
  RenderResult same = renderDocument(host, settings);
  print("unchanged", same);
  if (repeat > 0) {
    std::vector<double> render, total;
    for (int i = 0; i < repeat; i++) {
      RenderResult again = renderDocument(host, settings);
      if (!again.status.ok()) {
        printf("render: %s\n", again.status.toString().c_str());
        return 1;
      }
      render.push_back(again.renderMs);
      total.push_back(again.totalMs);
    }
    printf("unchanged, %d times: render best %.2f median %.2f ms; total best %.2f median %.2f ms\n", repeat,
           *std::min_element(render.begin(), render.end()), median(render),
           *std::min_element(total.begin(), total.end()), median(total));
  }

  /* The middle box, moved by 0.05 inside its cell. */
  const int moved = boxes / 2;
  char path[96];
  snprintf(path, sizeof(path), "scene.objects[%d].transform.location", moved);
  const coredcc::Status s = coredcc::setValueUndo(
      host.context(), path, coredcc::PropValue::ofVec3(double(moved % side) + 0.05, double(moved / side), 0.0));
  if (!s.ok()) {
    printf("moving %s: %s\n", path, s.toString().c_str());
    return 1;
  }
  RenderResult after = renderDocument(host, settings);
  print("moved one", after);
  const bool ok = same.status.ok() && after.status.ok() && after.objectsWritten == 1 && same.objectsWritten == 0;
  if (!ok) {
    printf("unexpected: the unchanged frame wrote %d objects, the moved one %d\n", same.objectsWritten,
           after.objectsWritten);
  }
  return ok ? 0 : 1;
}
