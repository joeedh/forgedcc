/* What the fixes cost: whole frames in turns, and the fit alone on the CPU. */

#include "bench.h"

#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <chrono>
#include <cstdio>

using namespace forgedcc::render;

namespace sun_experiment {

namespace {

using Clock = std::chrono::steady_clock;

double since(Clock::time_point start)
{
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

/* A floor with @p n boxes on it. */
RenderWorld makeBoxes(int n)
{
  RenderWorld w;
  w.meshes.append(testing::makeBox(1, float3(0.4f, 0.4f, 0.4f)));
  int across = 1;
  while (across * across < n) {
    across++;
  }
  for (int i = 0; i < n; i++) {
    RenderObject o;
    o.id = uint32_t(i) + 1;
    o.mesh = 1;
    o.world = Mat4d::translation(double3(i % across, i / across, 0.4));
    w.objects.append(o);
  }
  w.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
  w.camera.world = lookAt(double3(-3, -3, 4), double3(across * 0.4, across * 0.4, 0), double3(0, 0, 1));
  w.camera.fovY = 0.8;
  w.camera.nearClip = 0.1;
  w.camera.farClip = 4000.0;
  return w;
}

} // namespace

void runTimes(Bench &b, int repeat)
{
  std::vector<Mode> modes;
  for (const Mode &m : fixes()) {
    /* The others cost the same as one of these. */
    for (const char *name : {"today, 2048", "today, 8192", "clip boxes, rect", "2 maps", "3 maps", "4 maps", "4 maps of 1024",
                             "4 maps, by triangles", "4 of 2048, even ratios", "4 of 1024, even ratios"}) {
      if (m.name == name) {
        modes.push_back(m);
      }
    }
  }
  Mode quarters = modes.back();
  quarters.name = "quarters of one map of 2048";
  quarters.size = 2048;
  quarters.fit.within = quarters.fit.level = true;
  quarters.fit.coarse = 6.0;
  modes.push_back(quarters);
  quarters.name = "the switch looks, and stays off";
  quarters.fit.coarse = 1e9;
  modes.push_back(quarters);
  Mode none = today(2048);
  none.name = "no shadows";
  modes.insert(modes.begin(), none);
  TileOptions o;
  RenderWorld tile = makeTileWorld(o), boxes = makeBoxes(10000), one = makeBoxes(16);
  placeCamera(&tile, o, View::Bend);
  o.bumpy = true;
  o.spacing = 0.65;
  RenderWorld bumpy = makeTileWorld(o);
  placeCamera(&bumpy, o, View::Bend);
  struct Scene {
    const char *name;
    RenderWorld *world;
  };
  const Scene scenes[] = {{"tile, 2 km", &tile}, {"bumpy tile, 2 km", &bumpy}, {"10,000 boxes", &boxes}, {"16 boxes", &one}};
  for (const Scene &scene : scenes) {
    RenderWorld &w = *scene.world;
    const Mat4d start = w.camera.world;
    std::vector<std::vector<double>> frames(modes.size()), fits(modes.size()), still(modes.size());
    for (int round = -1; round < repeat; round++) {
      for (size_t k = 0; k < modes.size(); k++) {
        const Mode &m = modes[k];
        FrameSettings s = b.settings(m);
        FrameOutputs out;
        w.lights.sun.shadowed = k > 0;
        w.camera.world = Mat4d::translation(double3(0.01 * (round + 2), 0, 0)) * start;
        /* The texture of another mode's map is replaced by the first frame of each turn, which isn't counted. */
        b.draw(w, s, &out);
        for (int i = 0; i < 3; i++) {
          w.camera.world = Mat4d::translation(double3(0.01 * (round + 2), 0.01 * (i + 1), 0)) * start;
          const Clock::time_point t = Clock::now();
          b.draw(w, s, &out);
          if (round >= 0) {
            frames[k].push_back(since(t));
          }
        }
        for (int i = 0; i < 2; i++) {
          const Clock::time_point t = Clock::now();
          b.draw(w, s, &out);
          if (round >= 0) {
            still[k].push_back(since(t));
          }
        }
        const ViewMatrices v = viewMatrices(w.camera, s.width, s.height);
        const Clock::time_point t = Clock::now();
        const ShadowView shadow = fitShadow(w, v, m.size, m.fit);
        if (round >= 0) {
          fits[k].push_back(since(t));
        }
        if (shadow.maps > kMaxSunMaps) {
          printf("impossible\n");
        }
      }
    }
    printf("%s at %dx%d, medians of %d frames in turns, ms\n", scene.name, b.size, b.size, repeat * 3);
    printf("  %-34s %14s %14s %12s %12s\n", "", "camera moves", "nothing moves", "fit on CPU", "map, MB");
    for (size_t k = 0; k < modes.size(); k++) {
      const Mode &m = modes[k];
      const uint32_t tiles = m.fit.within ? 1 : m.fit.maps > 2 ? 4 : m.fit.maps;
      printf("  %-34s %14.2f %14.2f %12.3f %12.0f\n", m.name.c_str(), median(frames[k]), median(still[k]), median(fits[k]),
             k == 0 ? 0.0 : double(m.size) * m.size * 4.0 * tiles / 1048576.0);
    }
    w.camera.world = start;
    fflush(stdout);
  }
}

} // namespace sun_experiment
