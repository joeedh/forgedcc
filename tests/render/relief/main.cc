/* Relief from normal maps and from heights on the GPU (docs/plans/2026-12-26-normal-and-height-maps.md).
 *
 *   forgedcc_relief_tests <case> [warp|hardware]
 *
 * - box, blend, flat, through, notes: the Normal Map node (test_normal_map.cc).
 * - lit, odd, mixed: light on a surface whose Normal is linked (test_light.cc).
 * - same, soft, sky, bounced: whole frames (test_frames.cc).
 * - angles: how far apart a Bump node reads its Height (test_bump_step.cc).
 * - heights, waves, streaks: the Bump node against slopes that are known (test_bump.cc).
 * - stack, finite, bump_notes, growth: the Bump node with other nodes (test_bump_stack.cc).
 * - lost, distant, polished: a surface made rougher by relief smaller than a pixel (test_distance.cc).
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "cases.h"
#include "../cases.h"
#include "../node_gpu.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"

#include <cstdio>
#include <cstring>

using namespace forgedcc;

int main(int argc, char **argv)
{
  const bool hardware = rtest::wantsHardware(argc, argv);
  int failures = 0;
  const int result = rtest::runSceneCases(argc, argv, failures, [&](const char *which) {
    for (int (*run)(const char *, bool) : {runNormalMapCase, runReliefLightCase, runReliefFrameCase, runBumpStepCase, runBumpCase,
                                           runBumpStackCase, runDistanceCase}) {
      const int failed = run(which, hardware);
      if (failed >= 0) {
        failures = failed;
        return true;
      }
    }
    fprintf(stderr, "unknown case '%s'\n", which);
    return false;
  });
  rtest::nodeGpu.reset();
  return result;
}
