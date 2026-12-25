#include "checks.h"

#include "reference.h"
#include "worlds.h"

#include "forgedcc/render/gather/sampling.h"

#include <cstdio>
#include <functional>
#include <string>

namespace forgedcc::render::gather {

namespace {

/** A closed box whose faces glow with 1 and reflect a: every point gets pi / (1 - a). */
bool glowingBoxes(int threads)
{
  bool right = true;
  printf("\nA closed box that glows with 1 and reflects a: each point against pi / (1 - a)\n");
  printf("| a | aimed rays | mean | median error | 95%% below | worst |\n|---|---|---|---|---|---|\n");
  for (const float a : {0.0f, 0.5f, 0.8f}) {
    const RenderWorld world = glowingBox(a);
    for (const int aimed : {8, 0}) {
      GatherSettings s;
      s.aimed = aimed;
      s.threads = threads;
      Gathered g;
      LightGatherer gatherer;
      if (!gatherer.gather(world, s, 512, 512, &g).ok()) {
        return false;
      }
      const double exact = kPi / (1.0 - double(a));
      Errors errors;
      double sum = 0.0;
      for (int i = 0; i < int(g.points.size()); i++) {
        if (g.points[i].triangle >= 0) {
          sum += g.light[i][0];
          errors.add(std::fabs(g.light[i][0] / exact - 1.0));
        }
      }
      errors.sort();
      const double whole = sum / double(errors.all.size()) / exact;
      right = right && errors.all.size() == g.points.size() && std::fabs(whole - 1.0) < 0.01;
      printf("| %.1f | %d | %.4f of it | %.2f%% | %.2f%% | %.2f%% |\n", double(a), aimed, whole, 100 * errors.at(0.5),
             100 * errors.at(0.95), 100 * errors.at(1.0));
    }
  }
  return right;
}

struct Setting {
  const char *name;
  std::function<void(GatherSettings &)> change;
};
/* What is compared; the first is the default. */
const Setting kSettings[] = {
    {"default", [](GatherSettings &) {}},
    {"nothing aimed", [](GatherSettings &s) { s.aimed = 0; }},
    {"all lamps", [](GatherSettings &s) { s.oneLamp = false; }},
    {"no blur", [](GatherSettings &s) { s.blur = 0; }},
    {"blur 7 x 7", [](GatherSettings &s) { s.blur = 3; }},
    {"256 paths", [](GatherSettings &s) { s.pathsPerCell = 256; }},
    {"512 paths", [](GatherSettings &s) { s.pathsPerCell = 512; }},
    {"tiny cells", [](GatherSettings &s) { s.cellPixels = 1.0; }},
    {"small cells", [](GatherSettings &s) { s.cellPixels = 8.0; }},
    {"256 rays", [](GatherSettings &s) { s.rays = 256; }},
    {"tiny cells no blur 256", [](GatherSettings &s) { s.cellPixels = 1.0; s.rays = 256; s.blur = 0; }},
    {"height 1/32", [](GatherSettings &s) { s.wallHeight = 1.0 / 32.0; }},
    {"height 1/8", [](GatherSettings &s) { s.wallHeight = 1.0 / 8.0; }},
    {"height 1/4", [](GatherSettings &s) { s.wallHeight = 1.0 / 4.0; }},
};

void room(const char *name, const std::function<RenderWorld()> &make, int paths, int every, int threads,
          const std::string &settings)
{
  const RenderWorld world = make();
  const Traced traced(world);
  LightGatherer gatherer;
  Gathered g;
  GatherSettings s;
  s.threads = threads;
  if (!gatherer.gather(world, s, 512, 384, &g).ok()) {
    printf("%s: not gathered\n", name);
    return;
  }
  const Reference reference(traced.scene(), g, every, paths, true, threads);
  for (const Setting &setting : kSettings) {
    if (("," + settings + ",").find("," + std::string(setting.name) + ",") == std::string::npos) {
      continue;
    }
    s = GatherSettings();
    s.threads = threads;
    setting.change(s);
    if (!gatherer.gather(world, s, 512, 384, &g).ok()) {
      continue;
    }
    const Judged j = reference.judge(g);
    double all = 0.0;
    for (int i = 0; i < int(g.points.size()); i++) {
      all += lightAt(g, i) / double(g.points.size());
    }
    printf("| %s | %s | %.1f%%, %.1f%% | %.2f%%, %.1f%% | %.3f | %.1f%%, %.1f%% | %.2f | %.0f | %.4f |\n", name, setting.name, 100 * j.median,
           100 * j.most, 100 * j.ofMeanMost, 100 * j.ofMeanWorst, j.whole, 100 * j.noiseMedian, 100 * j.noiseMost, double(g.counts.rays()) * 1e-6,
           g.times.gather * 1000.0, all);
  }
  fflush(stdout);
}

} // namespace

bool runChecks(int threads, const std::string &part, const std::string &settings, double share, int every)
{
  const bool right = part.empty() ? glowingBoxes(threads) : true;
  printf("\nRooms at 512 x 384 against long path tracing. Errors as shares of all light at the point: median, 95%% below\n");
  printf("| Room | Setting | Error | As a share of the mean light: 95%% below, worst | Gathered light in all, of the reference's | The reference's own noise | Million rays | ms |\n"
         "|---|---|---|---|---|---|---|---|\n");
  const struct {
    const char *name;
    int paths;
    std::function<RenderWorld()> make;
  } rooms[] = {
      {"Window, sky", 16384, [] { return emptyRoom(RoomLight::Sky); }},
      {"Window, sky and sun", 16384, [] { return emptyRoom(RoomLight::SkyAndSun); }},
      {"Closed, lamp", 4096, [] { return emptyRoom(RoomLight::Lamp); }},
      {"Closed, panel 1.2 m", 8192, [] { return emptyRoom(RoomLight::Panel, 1.2); }},
      {"Closed, panel 0.6 m", 8192, [] { return emptyRoom(RoomLight::Panel, 0.6); }},
      {"Closed, panel 0.3 m", 8192, [] { return emptyRoom(RoomLight::Panel, 0.3); }},
      {"Closed, panel 0.1 m", 8192, [] { return emptyRoom(RoomLight::Panel, 0.1); }},
      {"Closed, hanging panel 1.2 m", 8192, [] { return emptyRoom(RoomLight::Panel, 1.2, 0.01); }},
      {"Closed, hanging panel 0.6 m", 8192, [] { return emptyRoom(RoomLight::Panel, 0.6, 0.01); }},
      {"Closed, hanging panel 0.3 m", 8192, [] { return emptyRoom(RoomLight::Panel, 0.3, 0.01); }},
      {"Closed, hanging panel 0.1 m", 8192, [] { return emptyRoom(RoomLight::Panel, 0.1, 0.01); }},
      {"Above, wall 5 cm, gap 1 cm", 4096, [] { return roomsFromAbove(0.05, 0.01); }},
      {"Above, wall 5 cm, gap 3 cm", 4096, [] { return roomsFromAbove(0.05, 0.03); }},
      {"Outdoors, wall 5 cm, gap 1 cm", 4096, [] { return darkRoomOutdoors(0.05, 0.01); }},
      {"Outdoors, wall 5 cm, gap 3 cm", 4096, [] { return darkRoomOutdoors(0.05, 0.03); }},
      {"House, 30,000", 8192, [] { return furnishedHouse(30000); }},
      {"Closed, eight lamps", 4096, [] { return manyLamps(); }},
      {"House, 30,000, six lamps", 4096, [] { return furnishedHouse(30000, HouseLight::SunAndSixLamps); }},
  };
  for (const auto &r : rooms) {
    if (std::string(r.name).find(part) != std::string::npos) {
      room(r.name, r.make, int(r.paths * share), every, threads, settings);
    }
  }
  return right;
}

} // namespace forgedcc::render::gather
