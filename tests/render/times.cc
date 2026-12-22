/* C2 step 10 (docs/plans/2026-12-01-c2-offscreen-pbr.md): how long forgedcc::render takes. Reported, not judged.
 *
 *   forgedcc_render_times <boxes> [warp|hardware] [size] [--cores N] [--repeat N] [--back-faces] [--ao]
 *                         [--faces] [--outline] [--cavity] [--sharpen] [--preset inspect|studio] [--part]
 *                         [--line-width W] [--png PATH] [--lights N] [--samples N] [--point-shadow-size N]
 *                         [--accumulate N] [--light-kind point|spot|sphere|rectangle|disc] [--sky]
 *                         [--cut] [--scatter]
 *
 * One process for each count, so the first frame is cold: the renderer, its pipelines, the lookup table and the
 * environment's cubes are made in it. Boxes of 0.8 stand on a square grid of step 1. The camera is fixed (framed
 * on the grid once), so moving one box inside its cell changes nothing else. Three frames, each `size` square
 * (1024 by default), with the picture and the ids read back but no files written:
 *   1. cold;  2. nothing changed;  3. after moving one box, through the datapath (an undoable edit).
 * `--repeat N` then draws the unchanged frame N more times and prints the best and the median of its render and
 * total times. `--cores N` runs the process on the first N cores, so that other work on the machine disturbs it
 * less (docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Rules for every stage"). `--back-faces` draws
 * with back faces marked (stage 2b), and `--ao` with ambient occlusion on, at the automatic radius (stage 3a).
 * Stage 3b: `--faces`, `--outline`, `--cavity` and `--sharpen` turn those on, and `--preset` applies a preset after the
 * other settings. `--part` draws the design's 200 mm part (doc_solids.h) instead of the boxes, from the prototype's
 * camera, the box count then ignored. `--line-width W` sets outline.width and cavity.width. `--png PATH` writes the
 * picture of one more unchanged frame at the end. `--lights N` adds N point lights of the kit `render` over the grid,
 * which then light the scene alone, each casting shadows from stage 4b on; `--samples` and `--point-shadow-size` set
 * those settings, and `--accumulate` the samples averaged (stage 5). `--light-kind` makes the lights spots, spheres of
 * 0.2, or panels of 0.6 across that shine down (stage 6b). `--sky` turns on shadows from the environment (stage 7), and
 * at the end the process prints its peak memory. `--cut` cuts all the boxes at the end (docs/plans/2026-12-19-cut-view.md):
 * for the first time, with the plane at 20 other heights, and the last of them 20 times again. `--scatter` gives every
 * box a material that scatters (red's distance 0.05, about 5 pixels at 1024Â²) and turns scattering on. */
#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/view.h"

#include "doc_solids.h"

#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/props/value.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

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
#  include <psapi.h>
#endif
#include <vector>

using namespace forgedcc;

namespace {

void print(const char *what, const RenderResult &r)
{
  printf("%-10s total %8.1f ms  (start %6.1f, extract %7.1f, render %8.1f)  drawn %5d  written %5d  meshes %4d  "
         "bundles %d  uploaded %9.0f B  casters drawn %d in %d maps\n",
         what, r.totalMs, r.startMs, r.extractMs, r.renderMs, r.objectsDrawn, r.objectsWritten, r.meshesBuilt,
         r.bundlesEncoded, r.bytesUploaded, int(r.castersDrawn), int(r.shadowMaps));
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
  int cores = 0, repeat = 0, lights = 0, samples = 0, pointShadowSize = 0, accumulate = 1;
  std::string lightKind = "point";
  bool backFaces = false, ao = false, faces = false, outline = false, cavity = false, sharpen = false, part = false, sky = false,
       cut = false, scatter = false;
  const char *preset = nullptr, *png = nullptr;
  double lineWidth = 1.0;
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
    else if (strcmp(argv[i], "--faces") == 0) {
      faces = true;
    }
    else if (strcmp(argv[i], "--outline") == 0) {
      outline = true;
    }
    else if (strcmp(argv[i], "--cavity") == 0) {
      cavity = true;
    }
    else if (strcmp(argv[i], "--sharpen") == 0) {
      sharpen = true;
    }
    else if (strcmp(argv[i], "--sky") == 0) {
      sky = true;
    }
    else if (strcmp(argv[i], "--cut") == 0) {
      cut = true;
    }
    else if (strcmp(argv[i], "--scatter") == 0) {
      scatter = true;
    }
    else if (strcmp(argv[i], "--part") == 0) {
      part = true;
    }
    else if (strcmp(argv[i], "--preset") == 0 && i + 1 < argc) {
      preset = argv[++i];
    }
    else if (strcmp(argv[i], "--line-width") == 0 && i + 1 < argc) {
      lineWidth = atof(argv[++i]);
    }
    else if (strcmp(argv[i], "--samples") == 0 && i + 1 < argc) {
      samples = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--point-shadow-size") == 0 && i + 1 < argc) {
      pointShadowSize = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--accumulate") == 0 && i + 1 < argc) {
      accumulate = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--lights") == 0 && i + 1 < argc) {
      lights = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--light-kind") == 0 && i + 1 < argc) {
      lightKind = argv[++i];
    }
    else if (strcmp(argv[i], "--png") == 0 && i + 1 < argc) {
      png = argv[++i];
    }
    else if (count < 3) {
      positional[count++] = argv[i];
    }
  }
  if (count < 1 || atoi(positional[0]) < 1 || cores < 0 || cores > 63 || repeat < 0 || lights < 0 || lights > 16) {
    printf("usage: forgedcc_render_times <boxes> [warp|hardware] [size] [--cores N] [--repeat N] [--back-faces] [--ao] "
           "[--faces] [--outline] [--cavity] [--sharpen] [--preset inspect|studio] [--part] [--line-width W] [--png PATH] "
           "[--lights N] [--samples N] [--point-shadow-size N] [--accumulate N] [--light-kind "
           "point|spot|sphere|rectangle|disc] [--sky] [--cut] [--scatter]\n");
    return 1;
  }
  const int boxes = part ? 1 : atoi(positional[0]);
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
    const coredcc::Status s = part ? rtest::docsolids::addPrism(host, "part", rtest::docsolids::designPart())
                                   : addBoxAt(host, name, 0.8, double(i % side), double(i / side), 0.0);
    if (!s.ok()) {
      printf("adding %s: %s\n", name, s.toString().c_str());
      return 1;
    }
  }
  /* Scattering: radius (1, 0.2, 0.1) times 0.63 makes red's d = â„“ / 4Ï€ 0.05. */
  if (scatter) {
    coredcc::Status s =
        coredcc::invoke(host.context(), "render.material.new(name='Skin' baseColor=(0.85, 0.6, 0.5) subsurface=0.8 "
                                        "subsurfaceScale=0.63)")
            .status();
    for (int i = 0; s.ok() && i < boxes; i++) {
      char assign[160];
      snprintf(assign, sizeof(assign), "render.material.assign(target='scene.objects[%d]' material='materials[\"Skin\"]')", i);
      s = coredcc::invoke(host.context(), assign).status();
    }
    if (!s.ok()) {
      printf("the scattering material: %s\n", s.toString().c_str());
      return 1;
    }
  }
  /* Lights on a 4 Ã— 4 grid over the boxes, 2.5 above them. */
  for (int i = 0; i < lights; i++) {
    char make[160];
    const bool panel = lightKind == "rectangle" || lightKind == "disc";
    snprintf(make, sizeof(make), "render.light.newObject(name='Light%d' kind='%s' location=(%g, %g, 2.5))", i,
             panel ? "area" : lightKind == "spot" ? "spot" : "point",
             (0.5 + double(i % 4)) * side / 4.0, (0.5 + double(i / 4)) * ((boxes - 1) / side + 1) / 4.0);
    const coredcc::Status s = coredcc::invoke(host.context(), make).status();
    if (!s.ok()) {
      printf("adding a light: %s\n", s.toString().c_str());
      return 1;
    }
    const std::string light = "lights[\"Light" + std::to_string(i) + "\"].";
    auto set = [&](const char *member, const coredcc::PropValue &v) {
      const coredcc::Status done = coredcc::setValueUndo(host.context(), (light + member).c_str(), v);
      if (!done.ok()) {
        printf("%s%s: %s\n", light.c_str(), member, done.toString().c_str());
      }
    };
    if (panel) {
      set("width", coredcc::PropValue::ofFloat(0.6));
      set("height", coredcc::PropValue::ofFloat(0.6));
      set("shape", coredcc::PropValue::ofEnum(lightKind == "disc" ? 1 : 0));
    }
    else if (lightKind == "sphere") {
      set("radius", coredcc::PropValue::ofFloat(0.2));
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
  settings.faces = faces;
  settings.outline.on = outline;
  settings.cavity.on = cavity;
  settings.sharpen.on = sharpen;
  settings.outline.width = settings.cavity.width = lineWidth;
  if (samples > 0) {
    settings.samples = samples;
  }
  if (pointShadowSize > 0) {
    settings.pointShadowSize = pointShadowSize;
  }
  settings.accumulate = accumulate;
  settings.environmentShadows = sky;
  settings.scatter.on = scatter;
  settings.lookFrom(eye[0], eye[1], eye[2], (grid.min[0] + grid.max[0]) * 0.5, (grid.min[1] + grid.max[1]) * 0.5,
                    (grid.min[2] + grid.max[2]) * 0.5);
  settings.nearClip = camera.nearClip;
  settings.farClip = camera.farClip;
  if (part) {
    /* The pressure test's prototype's camera. */
    settings.lookFrom(-190.0, -330.0, 330.0, 0.0, 0.0, 12.0);
    settings.fovY = 0.42;
    settings.nearClip = 10.0;
    settings.farClip = 2000.0;
  }
  if (preset != nullptr) {
    const coredcc::Status s = settings.usePreset(preset);
    if (!s.ok()) {
      printf("%s\n", s.message());
      return 1;
    }
  }

  RenderResult cold = renderDocument(host, settings);
  if (!cold.status.ok()) {
    printf("render: %s\n", cold.status.toString().c_str());
    return 1;
  }
  printf("%s at %dx%d on %s; adding took %.1f ms; passes:", part ? "the design's part" : (std::to_string(boxes) + " boxes").c_str(),
         size, size, cold.adapter.c_str(), addMs);
  for (int i = 0; i < int(cold.passList.size()); i++) {
    printf(" %s", cold.passList[i].c_str());
  }
  printf("\n");
  print("cold", cold);
  RenderResult same = renderDocument(host, settings);
  print("unchanged", same);
  for (int i = 0; i < int(same.warningList.size()); i++) {
    printf("warning: %s\n", same.warningList[i].c_str());
  }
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
  if (cut) {
    std::vector<double> cuts[2], renders[2], totals[2];
    auto at = [&](double height) {
      const coredcc::Status set = settings.cutAt("top", height);
      return set.ok() ? renderDocument(host, settings) : RenderResult();
    };
    const RenderResult first = at(0.4);
    print("first cut", first);
    for (int k = 0; k < 2; k++) {
      for (int i = 0; i < 20; i++) {
        const RenderResult r = at(k == 0 ? 0.41 + 0.01 * i : 0.6);
        cuts[k].push_back(r.cutMs), renders[k].push_back(r.renderMs), totals[k].push_back(r.totalMs);
        if (k == 1 && i == 1) {
          print("again", r);
        }
      }
    }
    printf("the first cut: %.2f ms of it cutting, %d objects cut\n", first.cutMs, int(first.cutAreas().size()));
    for (int k = 0; k < 2; k++) {
      printf("%s: medians: cutting %.2f, render %.2f, total %.2f ms\n", k == 0 ? "the plane moved" : "the same again",
             median(cuts[k]), median(renders[k]), median(totals[k]));
    }
    settings.cut.on = false;
  }
  if (png != nullptr) {
    settings.displayPath = png;
    const RenderResult picture = renderDocument(host, settings);
    printf("%s: %s\n", png, picture.status.ok() ? "written" : picture.status.message());
  }
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS memory = {};
  if (K32GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory))) {
    printf("peak memory: %.0f MB committed\n", double(memory.PeakPagefileUsage) / (1 << 20));
  }
#endif
  const bool ok = same.status.ok() && after.status.ok() && after.objectsWritten == 1 && same.objectsWritten == 0;
  if (!ok) {
    printf("unexpected: the unchanged frame wrote %d objects, the moved one %d\n", same.objectsWritten,
           after.objectsWritten);
  }
  return ok ? 0 : 1;
}
