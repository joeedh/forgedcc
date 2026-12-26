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

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"

#include <cstdio>
#include <cstring>

using namespace forgedcc;

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
  const bool hardware = argc > 2 && strcmp(argv[2], "hardware") == 0;
  if (hardware) {
    if (!gpu::loadLibraries().ok()) {
      return 1;
    }
    gpu::Device probe;
    const coredcc::Status s = probe.init(gpu::AdapterChoice::Hardware);
    if (!s.ok() || probe.adapter().type == WGPUAdapterType_CPU) {
      printf("no hardware adapter: %s\n", s.ok() ? probe.adapter().toString().c_str() : s.message());
      return 77;
    }
  }
  for (int (*run)(const char *, bool) : {runNormalMapCase, runReliefLightCase, runReliefFrameCase, runBumpStepCase, runBumpCase, runBumpStackCase,
                                          runDistanceCase}) {
    const int failures = run(which, hardware);
    if (failures >= 0) {
      printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
      return failures == 0 ? 0 : 1;
    }
  }
  fprintf(stderr, "unknown case '%s'\n", which);
  return 1;
}
