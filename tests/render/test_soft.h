#pragma once

/* Soft shadows of lights with a size, and of a sun with an angle, in accumulated frames (test_soft.cc and
 * test_soft_rules.cc, docs/renderer/shadows.md), run by
 * forgedcc_render_tests. */

#include "forgedcc/render/renderer.h"

namespace rtest {

/** The cases, for the usage line. soft_hash is soft_again's other process. */
constexpr const char *kSoftCases = "soft_panel|soft_low|soft_contact|soft_fit|soft_many|soft_near|soft_spot|soft_leak|"
                                   "soft_rules|soft_switch|soft_same|soft_data|soft_sun|soft_odd|soft_again|soft_hash";

/** Runs case @p which on the adapter of @p hardware; false if it isn't one of these. */
bool runSoftCase(const char *which, forgedcc::render::Renderer &r, bool hardware);

namespace soft {

using forgedcc::render::FrameOutputs;
using forgedcc::render::Renderer;
using forgedcc::render::RenderWorld;

/** Draws @p w with @p samples accumulated and the mean radiance read back: through radianceMean with soft shadows, or
 * null bytes without. @p cubeSize is pointShadowSize: every sample draws a cube for every soft light. With FORGEDCC_TEST_OUT and a @p label, writes the picture too. */
bool draw(Renderer &r, const RenderWorld &w, uint32_t size, uint32_t samples, FrameOutputs *out,
          const char *label = nullptr, uint32_t cubeSize = 512);

/* test_soft_rules.cc's cases. */
bool runRules(const char *which, Renderer &r, bool hardware);

} // namespace soft

} // namespace rtest
