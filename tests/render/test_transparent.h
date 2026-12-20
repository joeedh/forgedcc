#pragma once

/* The transparent background and the radiance read back for an `.hdr` file (test_transparent.cc, stage 6d of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md), run by forgedcc_render_tests. */

#include "forgedcc/render/renderer.h"

namespace rtest {

/** The cases, for the usage line. transparent_hash is no test: it prints a hash to compare two builds by. */
constexpr const char *kTransparentCases =
    "transparent_edge|transparent_paths|transparent_lines|transparent_none|hdr_mean|hdr_file|transparent_hash";

/** Runs case @p which; false if it isn't one of these. */
bool runTransparentCase(const char *which, forgedcc::render::Renderer &r);

} // namespace rtest
