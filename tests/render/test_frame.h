#pragma once

/* The frame as a list of passes on the GPU (stage 1 of docs/plans/2026-12-17-renderer-pipeline-implementation.md),
 * run by forgedcc_render_tests: outputs kept apart, a frame without the picture, and the target pool. */

#include "forgedcc/render/renderer.h"

namespace rtest {

/** The cases, for the usage line. */
constexpr const char *kFrameCases = "outputs_kept|picture_off|pool|back_faces|mirrored";

/** Runs case @p which; false if it isn't one of these. */
bool runFrameCase(const char *which, forgedcc::render::Renderer &r);

/** AO's cases (test_ao.cc, stage 3a). */
constexpr const char *kAoCases = "ao_plane|ao_corner|ao_direct|ao_rod|ao_settings";

/** Runs AO's case @p which; false if it isn't one. */
bool runAoCase(const char *which, forgedcc::render::Renderer &r);

/** Lines', sharpening's and the plain tone map's cases (test_lines.cc, stage 3b). */
constexpr const char *kLinesCases = "lines_outline|lines_smooth|lines_cavity|lines_sharpen|lines_width|post_plain";

/** Runs a lines case @p which; false if it isn't one. */
bool runLinesCase(const char *which, forgedcc::render::Renderer &r);

/** Face numbers' cases (test_faces.cc, stage 3b). */
constexpr const char *kFaceCases = "faces_prepass";

/** Runs a face case @p which; false if it isn't one. */
bool runFaceCase(const char *which, forgedcc::render::Renderer &r);

/** The back faces marked (test_back_faces.cc, stage 2b), and mirrored objects; false if @p which is neither case. */
bool runBackFaceCase(const char *which, forgedcc::render::Renderer &r);

} // namespace rtest
