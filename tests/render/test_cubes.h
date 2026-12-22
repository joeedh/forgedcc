#pragma once

/* Point light shadows on the GPU (test_cubes.cc, stage 4b of docs/plans/2026-12-17-renderer-pipeline-implementation.md),
 * run by forgedcc_render_tests. */

#include "forgedcc/render/renderer.h"

namespace rtest {

/** The cases, for the usage line. */
constexpr const char *kCubeCases = "cube_faces|cube_small|cube_far|cube_graze|cube_above|cube_room";

/** Runs case @p which; false if it isn't one of these. */
bool runCubeCase(const char *which, forgedcc::render::Renderer &r);

/** What the cube faces draw (test_cube_draws.cc). */
constexpr const char *kCubeDrawsCases = "cube_draws";
bool runCubeDrawsCase(const char *which, forgedcc::render::Renderer &r);

} // namespace rtest
