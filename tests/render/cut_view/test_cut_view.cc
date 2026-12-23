/* The cut view through forgedcc::render (docs/plans/2026-12-19-cut-view.md, stage 2).
 *
 *   forgedcc_cut_view_tests <case> warp|hardware
 *   forgedcc_cut_view_tests pictures <dir> [warp|hardware]
 *
 * What each case does is at its function. Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that
 * has none. */
#include "parts.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"

#include <cstdlib>
#include <cstring>

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const struct {
    const char *name;
    void (*run)();
  } cases[] = {{"settings", cutview::testSettings}, {"result", cutview::testResult}, {"most", cutview::testMost}, {"warnings", cutview::testWarnings},
               {"again", cutview::testAgain},       {"sheet", cutview::testSheet},   {"compare", cutview::testCompare},
               {"whole", cutview::testWhole},       {"rays", cutview::testRays},     {"gaps", cutview::testGaps},
               {"far", cutview::testFar},           {"mirrored", cutview::testMirrored}, {"shadow", cutview::testShadow},
               {"look", cutview::testLook},         {"soft", cutview::testSoft},     {"sky", cutview::testSky},
               {"rooms", cutview::testRooms},       {"rooms_by_point", cutview::testRoomsByPoint},
               {"uvs", cutview::testUvs},           {"hidden_edit", cutview::testHiddenEdit},
               {"linked", cutview::testLinked},     {"linked_places", cutview::testLinkedPlaces},
               {"linked_overlap", cutview::testLinkedOverlap}};
  const bool pictures = argc > 2 && strcmp(argv[1], "pictures") == 0;
  const int at = pictures ? 3 : 2;
  const bool hardware = argc > at && strcmp(argv[at], "hardware") == 0;
  if (hardware) {
    forgedcc::gpu::Device probe;
    if (!cutview::checkOk(forgedcc::gpu::loadLibraries(), "loading the GPU libraries")) {
      return 1;
    }
    if (!probe.init(forgedcc::gpu::AdapterChoice::Hardware).ok()) {
      printf("skipped: no hardware adapter\n");
      return 77;
    }
  }
  _putenv_s("FORGEDCC_ADAPTER", hardware ? "hardware" : "warp");
  bool found = pictures;
  if (pictures) {
    cutview::drawPictures(argv[2]);
  }
  for (const auto &c : cases) {
    if (argc > 1 && strcmp(argv[1], c.name) == 0) {
      found = true;
      c.run();
    }
  }
  if (!found) {
    printf("usage: forgedcc_cut_view_tests <case>|pictures <dir> warp|hardware; the cases:");
    for (const auto &c : cases) {
      printf(" %s", c.name);
    }
    printf("\n");
    return 1;
  }
  printf(cutview::failures == 0 ? "passed\n" : "%d failed\n", cutview::failures);
  return cutview::failures == 0 ? 0 : 1;
}
