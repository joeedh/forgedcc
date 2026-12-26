/* What relief costs in a frame (docs/building.md, "Renderer: pictures and times"). Run by hand:
 *
 *   forgedcc_relief_times <the texture sets' folder> [warp|hardware] [--size N] [--samples N] [--rounds N]
 *
 * One wall fills the picture, in the plain material: without relief, with the set brick's normal map, and with a Bump on its
 * heights, each image by Box projection at blend 0 and 0.2. The wall stands at 45° between two sides of the projection, so
 * blend 0.2 reads the image twice as often. The materials are drawn in turns. */
#include "gallery.h"

#include <memory>

int main(int argc, char **argv)
{
  if (argc < 2) {
    fprintf(stderr, "forgedcc_relief_times <the texture sets' folder> [warp|hardware] [--size N] [--samples N] [--rounds N]\n");
    return 1;
  }
  bool warp = true;
  int size = 512, samples = 1, rounds = 15;
  for (int i = 2; i < argc; i++) {
    int *to = strcmp(argv[i], "--size") == 0 ? &size : strcmp(argv[i], "--samples") == 0 ? &samples : strcmp(argv[i], "--rounds") == 0 ? &rounds : nullptr;
    if (to != nullptr && i + 1 < argc) {
      *to = std::max(atoi(argv[++i]), 1);
    }
    else {
      warp = strcmp(argv[i], "hardware") != 0;
    }
  }
#ifdef _WIN32
  _putenv_s("FORGEDCC_ADAPTER", warp ? "warp" : "hardware");
#endif
  struct Kind {
    const char *name;
    Look look;
  };
  const Kind kinds[] = {{"without relief", {.colors = false}},
                        {"a normal map, blend 0", {.relief = Relief::Map, .colors = false}},
                        {"a normal map, blend 0.2", {.relief = Relief::Map, .blend = 0.2, .colors = false}},
                        {"a bump, blend 0", {.relief = Relief::Heights, .distance = 0.006, .colors = false}},
                        {"a bump, blend 0.2", {.relief = Relief::Heights, .distance = 0.006, .blend = 0.2, .colors = false}}};
  constexpr int kKinds = int(std::size(kinds));
  std::unique_ptr<Gallery> all[kKinds];
  std::vector<double> times[kKinds];
  RenderSettings s;
  s.width = s.height = size;
  s.accumulate = samples;
  s.fovY = 0.5;
  s.lightsFrom = "settings";
  constexpr float kHalf = 0.70710678f;
  s.lookFrom((0.3 + 1.6) * kHalf, (0.3 - 1.6) * kHalf, 0.8, 0.0, 0.0, 0.5);
  for (int round = -1; round < rounds; round++) {
    for (int k = 0; k < kKinds; k++) {
      if (round < 0) {
        all[k] = std::make_unique<Gallery>();
        all[k]->sets = argv[1];
        copiesblock::Shape &wall = all[k]->object("Wall", all[k]->material("brick", kinds[k].look), 0.0);
        copiesblock::addBox(&wall, {-1, 0, -0.5f}, {1, 0.2f, 1.5f});
        for (std::vector<float> *v : {&wall.positions, &wall.normals}) {
          for (size_t i = 0; i < v->size(); i += 3) {
            const float x = (*v)[i], y = (*v)[i + 1];
            (*v)[i] = (x - y) * kHalf, (*v)[i + 1] = (x + y) * kHalf;
          }
        }
      }
      const RenderResult r = renderDocument(all[k]->host, s);
      if (!checkOk(r.status, kinds[k].name)) {
        return 1;
      }
      for (const string &w : r.warningList) {
        printf("warning: %s\n", w.c_str());
      }
      if (round >= 0) {
        times[k].push_back(r.renderMs);
      }
      else if (k == 0) {
        printf("%d x %d, %d samples, %d rounds on %s\n", size, size, samples, rounds, r.adapter.c_str());
      }
    }
  }
  for (int k = 0; k < kKinds; k++) {
    std::sort(times[k].begin(), times[k].end());
    printf("%-24s render best %8.2f, median %8.2f ms\n", kinds[k].name, times[k].front(), times[k][times[k].size() / 2]);
  }
  return failures == 0 ? 0 : 1;
}
