/* Stage 0 of docs/plans/2026-12-24-bounced-light.md: how long gathered light takes. Reported, not judged. Run by hand;
 * not a test.
 *
 *   forgedcc_gather_times [times] [--scene PART] [--runs N] [--sizes 512,768] [--threads 1,8] [--draft1 no|also|only]
 *                         [--cell-pixels N] [--picture PREFIX]
 *   forgedcc_gather_times checks
 *
 * It gathers on the CPU, for render worlds made here in C++ (worlds.h), as section 3 of the plan has it (gather.h).
 * `--scene` takes the scene of that name, or else those whose name has PART in it. For each scene, size, number of threads and setting it prints
 * the median of N runs (5 by default) of the whole and of each part, and the least whole. The tree is timed apart, as
 * it is built once for a scene, and isn't in the whole. "Other work" is what the machine's other programs kept busy
 * meanwhile, in cores. The hash is that of the light, so it must be the same for every run and number of threads;
 * the program says so if it isn't, and exits 1. `--picture` writes each scene as PREFIX<scene>.ppm instead: its lit
 * surfaces at 512 x 512, with a point at every pixel. `checks` compares the light with what is known and with path tracing. */
#include "checks.h"
#include "gather.h"
#include "worlds.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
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

using namespace forgedcc::render;
using namespace forgedcc::render::gather;

namespace {

double now()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/** Seconds of processor time since the start: all programs', and this one's. */
struct Busy {
  double all = 0.0, own = 0.0, clock = now();
  Busy()
  {
#ifdef _WIN32
    const auto seconds = [](const FILETIME &t) {
      return 1e-7 * double(uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime);
    };
    FILETIME idle, kernel, user, created, ended;
    GetSystemTimes(&idle, &kernel, &user);
    all = seconds(kernel) + seconds(user) - seconds(idle);
    GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user);
    own = seconds(kernel) + seconds(user);
#endif
  }
};

double median(std::vector<double> v)
{
  std::sort(v.begin(), v.end());
  return v.empty() ? 0.0 : v[v.size() / 2];
}

struct Options {
  std::string scene, picture;
  int runs = 5;
  std::vector<int> sizes{512, 768}, threads{1, 8};
  bool now = true, draft1 = true;
  double cellPixels = 0.0;
};

bool same = true;

void measure(const Scene &scene, const GatherSettings &settings, int size, int runs, const char *setting, uint64_t *hash)
{
  std::vector<GatherTimes> all;
  Gathered g;
  const Busy before;
  for (int i = 0; i < runs; i++) {
    gather::gather(scene, settings, uint32_t(size), uint32_t(size), &g);
    all.push_back(g.times);
    const uint64_t h = g.hash();
    if (*hash != 0 && *hash != h) {
      same = false;
      printf("NOT THE SAME LIGHT\n");
    }
    *hash = h;
  }
  const Busy after;
  const auto of = [&](double GatherTimes::*part) {
    std::vector<double> v;
    for (const GatherTimes &t : all) {
      v.push_back(t.*part * 1000.0);
    }
    return v;
  };
  const std::vector<double> whole = of(&GatherTimes::total);
  const double total = median(whole);
  printf("| %s | %d | %d | %.0f | %.0f | %.1f | %.0f | %.0f | %.0f | %.0f | %.0f | %.1f | %.2f | %.0f | %.1f | %016llx |\n", setting,
         size, settings.threads, total, *std::min_element(whole.begin(), whole.end()), median(of(&GatherTimes::camera)),
         median(of(&GatherTimes::first)), median(of(&GatherTimes::sort)), median(of(&GatherTimes::walls)),
         median(of(&GatherTimes::paths)), median(of(&GatherTimes::sum)), median(of(&GatherTimes::blur)),
         double(g.counts.rays()) * 1e-6, total * 1e6 / double(g.counts.rays()),
         ((after.all - before.all) - (after.own - before.own)) / (after.clock - before.clock),
         static_cast<unsigned long long>(*hash));
  if (settings.threads == 8) {
    const GatherCounts &c = g.counts;
    printf("<!-- %lld points, %lld hits, %lld cells, %lld groups (at most %lld in a cell), %lld paths; million rays: %.3f first, "
           "%.3f wall, %.3f path -->\n",
           (long long)c.points, (long long)c.hits, (long long)c.cells, (long long)c.groups, (long long)c.mostGroups,
           (long long)c.paths, c.firstRays * 1e-6, c.wallRays * 1e-6, c.pathRays * 1e-6);
  }
  fflush(stdout);
}

void timeScene(const char *name, const RenderWorld &world, const Options &o)
{
  Scene scene;
  printf("\n**%s:** %u triangles, %d objects.", name, drawnTriangles(world), int(world.objects.size()));
  for (const int threads : o.threads) {
    std::vector<double> built;
    for (int i = 0; i < o.runs; i++) {
      const double start = now();
      if (!scene.build(world, threads).ok()) {
        printf(" Not built.\n");
        same = false;
        return;
      }
      built.push_back((now() - start) * 1000.0);
    }
    printf(" Tree with %d thread%s: %.0f ms.", threads, threads == 1 ? "" : "s", median(built));
  }
  printf("\n\n| Setting | Size | Threads | Whole, ms | Least | Camera | First rays | Sorting | Walls | Paths | Adding | Blur | "
         "Million rays | ns a ray | Other work, cores | Hash |\n|%s\n",
         "---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---|");
  for (int draft = 0; draft < 2; draft++) {
    if (!(draft == 0 ? o.now : o.draft1)) {
      continue;
    }
    for (const int size : o.sizes) {
      uint64_t hash = 0;
      for (const int threads : o.threads) {
        GatherSettings s = draft == 0 ? GatherSettings() : GatherSettings::draft1();
        s.threads = threads;
        s.cellPixels = o.cellPixels > 0.0 ? o.cellPixels : s.cellPixels;
        measure(scene, s, size, o.runs, draft == 0 ? "default" : "draft 1", &hash);
      }
    }
  }
}

void draw(const std::string &path, const Scene &scene)
{
  GatherSettings s;
  s.step = 1;
  Gathered g;
  gather::gather(scene, s, 512, 512, &g);
  FILE *f = fopen(path.c_str(), "wb");
  if (f == nullptr) {
    printf("Can't write %s\n", path.c_str());
    return;
  }
  fprintf(f, "P6 %u %u 255\n", g.width, g.height);
  for (int i = 0; i < int(g.points.size()); i++) {
    double3 color(0.5, 0.6, 0.8);
    if (g.points[i].triangle >= 0) {
      const Surface &surface = scene.surface(g.points[i].triangle);
      const double3 direct = directAt(scene, g.points[i]);
      for (int c = 0; c < 3; c++) {
        color[c] = (direct[c] + double(g.light[i][c])) * double(surface.reflects[c]) / 3.14159 + double(surface.glows[c]);
      }
    }
    for (int c = 0; c < 3; c++) {
      fputc(int(255.0 * std::pow(1.0 - std::exp(-1.5 * color[c]), 1.0 / 2.2)), f);
    }
  }
  fclose(f);
}

std::vector<int> numbers(const char *text)
{
  std::vector<int> v;
  for (const char *p = text; p != nullptr; p = strchr(p, ',') != nullptr ? strchr(p, ',') + 1 : nullptr) {
    v.push_back(atoi(p));
  }
  return v;
}

} // namespace

int main(int argc, char **argv)
{
  Options o;
  bool checks = false;
  for (int i = 1; i < argc; i++) {
    const std::string a = argv[i];
    const char *value = i + 1 < argc ? argv[i + 1] : "";
    if (a == "times" || a == "checks") {
      checks = a == "checks";
      continue;
    }
    i++;
    if (a == "--scene") {
      o.scene = value;
    }
    else if (a == "--runs") {
      o.runs = (std::max)(1, atoi(value));
    }
    else if (a == "--sizes") {
      o.sizes = numbers(value);
    }
    else if (a == "--threads") {
      o.threads = numbers(value);
    }
    else if (a == "--draft1") {
      o.now = strcmp(value, "only") != 0;
      o.draft1 = strcmp(value, "no") != 0;
    }
    else if (a == "--picture") {
      o.picture = value;
    }
    else if (a == "--cell-pixels") {
      o.cellPixels = atof(value);
    }
    else {
      fprintf(stderr, "unknown: %s (see the top of times.cc)\n", a.c_str());
      return 2;
    }
  }
  if (checks) {
    return runChecks(8) ? 0 : 1;
  }
  const struct {
    const char *name;
    std::function<RenderWorld()> make;
  } scenes[] = {
      {"room", [] { return emptyRoom(RoomLight::SkyAndSun); }},
      {"house 30k", [] { return furnishedHouse(30000); }},
      {"house 500k", [] { return furnishedHouse(500000); }},
      {"house 2M", [] { return furnishedHouse(2000000); }},
      {"boxes outside", [] { return thousandBoxes(); }},
      {"panel room", [] { return emptyRoom(RoomLight::Panel); }},
      {"lamps: house 500k with six lamps", [] { return furnishedHouse(500000, HouseLight::SunAndSixLamps); }},
      {"glow: house 500k with a glowing panel for the lamp", [] { return furnishedHouse(500000, HouseLight::Panel); }},
  };
  bool whole = false;
  for (const auto &s : scenes) {
    whole = whole || s.name == o.scene;
  }
  for (const auto &s : scenes) {
    if (whole ? s.name == o.scene : std::string(s.name).find(o.scene) != std::string::npos) {
      if (o.picture.empty()) {
        timeScene(s.name, s.make(), o);
        continue;
      }
      const RenderWorld world = s.make();
      Scene scene;
      if (scene.build(world, 8).ok()) {
        std::string name = s.name;
        draw(o.picture + name.substr(0, name.find(':')) + ".ppm", scene);
      }
    }
  }
  printf("\nThe same light with every number of threads: %s\n", same ? "yes" : "NO");
  return same ? 0 : 1;
}
