#pragma once

/** \file
 * Bounced light with copies against the same scene with an object for each copy. No GPU.
 */

#include "scenes.h"

#include <cstdio>

namespace forgedcc::render::gather {

/** Prints a measured difference @p off beside its @p limit, and records a failure if the difference exceeds the
 * limit. Both are in %. */
inline void within(const char *what, double off, double limit)
{
  const bool ok = off <= limit;
  printf("%s%s: %.4g%% (limit %.4g%%)\n", ok ? "" : "FAILED: ", what, off, limit);
  rtest::failures += ok ? 0 : 1;
}

/** Gathers with a gatherer of its own; an error or a warning in place of light fails the test. */
Gathered lightOf(const RenderWorld &world, uint32_t size, const GatherSettings &settings = GatherSettings());

/** Two gatherings of one picture, in %: by how much the light at a point differs, at the median and for 95% of the points,
 * and all the light. */
struct Off {
  int points = 0, notBoth = 0;
  double median = 0.0, most95 = 0.0, all = 0.0;
};
Off offBetween(const Gathered &a, const Gathered &b);
void print(const char *what, const Off &o);

/* test_rays.cc: ray by ray. */
void testRays();
void testParents();
void testThin();
/* test_light.cc: the light. */
void testLight();
void testForest();
void testPaths();
void testChance();
void testThreads();
/* test_kept.cc: what is kept between calls. */
void testKept();
void testCutPlanes();
/* test_limits.cc: what is refused or left out. */
void testLimits();
void testFlat();

} // namespace forgedcc::render::gather
