/* Bounced light, gathered on the CPU (docs/plans/2026-12-24-bounced-light.md, section 5, stage 1). No GPU.
 *
 *   forgedcc_gather_tests <case>
 *
 * Every case prints the errors it measured beside their limits. The cases are listed in gather_cases.h by file. `long`
 * compares rooms with ten times as many paths and is run by hand; ctest runs the others. Exits 0 on success, 1 on a failure. */
#include "gather_cases.h"

#include <cstring>

using namespace forgedcc::render::gather;

int main(int argc, char **argv)
{
  const struct {
    const char *name;
    void (*run)();
  } cases[] = {
      {"box", testBox},
      {"plane", testPlane},
      {"lamps", testLamps},
      {"picture", testPicture},
      {"exposure", testExposure},
      {"windows", testWindows},
      {"panels", testPanels},
      {"hanging", testHanging},
      {"small_panels", testSmallPanels},
      {"sized", testSizedLamps},
      {"units", testUnits},
      {"house", testHouse},
      {"walls", testWalls},
      {"gap", testGap},
      {"hidden", testHidden},
      {"parts", testParts},
      {"shadowless", testShadowless},
      {"mirrored", testMirrored},
      {"open", testOpen},
      {"sphere", testSphere},
      {"kept", testKept},
      {"threads", testThreads},
      {"limits", testLimits},
      {"long", testLongRooms},
  };
  for (const auto &c : cases) {
    if (argc == 2 && strcmp(argv[1], c.name) == 0) {
      c.run();
      printf("%s: %s\n", c.name, failures == 0 ? "passed" : "FAILED");
      return failures == 0 ? 0 : 1;
    }
  }
  fprintf(stderr, "one case, of:");
  for (const auto &c : cases) {
    fprintf(stderr, " %s", c.name);
  }
  fprintf(stderr, "\n");
  return 2;
}
