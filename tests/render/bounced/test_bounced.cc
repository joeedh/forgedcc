/* Bounced light in the renderer (docs/plans/2026-12-24-bounced-light.md, section 5, stage 2), on WARP or the hardware adapter.
 *
 *   forgedcc_bounced_tests <case> warp|hardware
 *
 * Every case prints the errors it measured beside their limits. The cases are listed in bounced_cases.h by file. Exits 0 on
 * success, 1 on a failure and 77 without a hardware adapter. */
#include "bounced_cases.h"

#include "forgedcc/gpu/loader.h"

#include <cstring>

using namespace bounced;

int main(int argc, char **argv)
{
  const struct {
    const char *name;
    void (*run)(Bench &);
  } cases[] = {
      {"rooms", testRooms},         {"railings", testRailings},       {"blinds", testBlinds},
      {"walls", testWalls},         {"sizes", testSizes},             {"parts", testParts},
      {"unchanged", testUnchanged}, {"changes", testChanges},         {"documents", testDocuments},
      {"views", testViews},         {"limits", testLimits},           {"accumulated", testAccumulated},
      {"sky", testSky},             {"ao", testAo},                   {"scatter", testScatter},
      {"network", testNetwork},     {"transparent", testTransparent}, {"soft", testSoft},
      {"cut", testCut},             {"share", testShare},
      {"copies", testCopies},       {"copies_centre", testCopiesCentre},
      {"copies_warned", testCopiesWarned},
  };
  const bool hardware = argc == 3 && strcmp(argv[2], "hardware") == 0;
  for (const auto &c : cases) {
    if (argc != 3 || strcmp(argv[1], c.name) != 0) {
      continue;
    }
    if (!rtest::checkOk(gpu::loadLibraries(), "the GPU's libraries")) {
      return 1;
    }
    Bench b;
    if (const int failed = b.start(hardware); failed != 0) {
      return failed;
    }
    c.run(b);
    printf("%s: %s\n", c.name, rtest::failures == 0 ? "passed" : "FAILED");
    return rtest::failures == 0 ? 0 : 1;
  }
  fprintf(stderr, "a case and warp or hardware; the cases are");
  for (const auto &c : cases) {
    fprintf(stderr, " %s", c.name);
  }
  fprintf(stderr, "\n");
  return 2;
}
