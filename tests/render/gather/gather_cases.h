#pragma once

/** \file
 * What the gathered light tests share: checks that print what they measured, and the cases' table.
 */

#include "maker.h"
#include "reference.h"
#include "worlds.h"

#include <cmath>
#include <cstdio>

namespace forgedcc::render::gather {

inline int failures = 0;

inline void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

/** Prints a measured error beside its limit. The check fails when the error exceeds the limit. */
inline void within(const char *what, double error, double limit)
{
  const bool ok = error <= limit;
  printf("%s%s: %.4g%% (limit %.4g%%)\n", ok ? "" : "FAILED: ", what, 100.0 * error, 100.0 * limit);
  failures += ok ? 0 : 1;
}

/** Gathers with the default settings unless others are given; an error ends the test. */
inline Gathered gathered(const RenderWorld &world, uint32_t width, uint32_t height, const GatherSettings &settings = {})
{
  Gathered g;
  LightGatherer gatherer;
  const coredcc::Status s = gatherer.gather(world, settings, width, height, &g);
  if (!s.ok()) {
    printf("FAILED: %s\n", s.toString().c_str());
    failures++;
  }
  return g;
}

/* test_known.cc: light that is known. */
void testBox();
void testPlane();
void testLamps();
void testPicture();
void testExposure();
/* test_rooms.cc: rooms, against long path tracing. */
void testWindows();
void testPanels();
void testHanging();
void testSmallPanels();
void testSizedLamps();
void testUnits();
void testHouse();
void testLongRooms();
/* test_walls.cc: walls between light and dark. */
void testWalls();
void testGap();
/* test_objects.cc: objects that count in some ways and not in others. */
void testHidden();
void testParts();
void testShadowless();
void testMirrored();
void testOpen();
void testSphere();
/* test_kept.cc: what is kept, what is refused, and the same bytes with every number of threads. */
void testKept();
void testThreads();
void testLimits();

} // namespace forgedcc::render::gather
