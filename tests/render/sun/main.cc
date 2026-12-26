/** \file
 * The experiment on the sun's shadows over a large object, run by hand
 * (docs/plans/2026-12-26-sun-shadows-on-large-objects.md):
 *
 *   forgedcc_experiment_sun <cause|fixes|moving|poles|samples|sky|times|pictures> [warp|hardware] [folder] [--repeat N]
 *
 * and for the pressure test `switch` (with --only TEXT and --split), `grid`, `flight`, `borders`, `odd` and `many`.
 *
 * It isn't a test: it prints tables, and with a folder writes pictures there.
 */

#include "scenes.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace sun_experiment {

void runPictures(Bench &b, const std::string &folder)
{
  const Mode best = fitted("fixed", forgedcc::render::ClipTo::Boxes, true, 4, 0.0f, true);
  for (const char *name : {"bend", "poles", "above"}) {
    TileOptions o;
    o.poles = name[0] == 'p';
    Ground g;
    b.prepare(o, name[0] == 'a' ? View::Down : View::Bend, false, &g);
    const std::string base = folder + "/" + name;
    b.picture(base + "_before.png", g, today(2048));
    b.picture(base + "_after.png", g, best);
    b.picture(base + "_one_map.png", g, fitted("one", forgedcc::render::ClipTo::Boxes, true, 1, 0.0f, true));
    b.picture(base + "_rays.png", g, g.seen.truth);
  }
}

} // namespace sun_experiment

int main(int argc, char **argv)
{
  using namespace sun_experiment;
  std::string command, folder, only;
  bool split = false;
  bool hardware = false;
  int repeat = 7;
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--repeat") == 0 && i + 1 < argc) {
      repeat = atoi(argv[++i]);
    }
    else if (strcmp(argv[i], "--only") == 0 && i + 1 < argc) {
      only = argv[++i];
    }
    else if (strcmp(argv[i], "--split") == 0) {
      split = true;
    }
    else if (strcmp(argv[i], "warp") == 0 || strcmp(argv[i], "hardware") == 0) {
      hardware = argv[i][0] == 'h';
    }
    else if (command.empty()) {
      command = argv[i];
    }
    else {
      folder = argv[i];
    }
  }
  Bench b;
  if (!b.init(hardware)) {
    return 1;
  }
  if (command == "cause") {
    runCause(b, folder);
  }
  else if (command == "fixes") {
    runFixes(b, folder);
  }
  else if (command == "moving") {
    runMoving(b);
  }
  else if (command == "poles") {
    runPoles(b, folder);
  }
  else if (command == "samples") {
    runSamples(b);
  }
  else if (command == "sky") {
    runSky(b);
  }
  else if (command == "times") {
    runTimes(b, repeat);
  }
  else if (command == "switch") {
    runSwitch(b, folder, only, split);
  }
  else if (command == "grid") {
    runGrid(b);
  }
  else if (command == "flight") {
    runFlight(b);
  }
  else if (command == "borders") {
    runBorders(b);
  }
  else if (command == "odd") {
    runEdge(b);
  }
  else if (command == "many") {
    runMany(b, repeat);
  }
  else if (command == "pictures" && !folder.empty()) {
    runPictures(b, folder);
  }
  else {
    printf("usage: forgedcc_experiment_sun <cause|fixes|moving|poles|samples|sky|times|pictures> [warp|hardware] [folder] "
           "[--repeat N]\n");
    return 1;
  }
  const coredcc::Status s = b.device().takeErrors();
  if (!s.ok()) {
    printf("uncaptured errors: %s\n", s.message());
    return 1;
  }
  return 0;
}
