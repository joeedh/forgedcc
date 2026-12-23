#pragma once

/* The renderer's rules (C2 step 8, docs/plans/2026-12-01-c2-offscreen-pbr.md), run by forgedcc_render_tests:
 * what a frame writes and re-encodes after each kind of change, counted. */

#include "forgedcc/render/renderer.h"

namespace rtest {

/** The cases, for the usage line. */
constexpr const char *kRulesCases =
    "rules_unchanged|rules_move|rules_camera|rules_mesh|rules_membership|rules_grow|rules_program|rules_destroy";

/** Runs case @p which; false if it isn't one of these. */
bool runRulesCase(const char *which, forgedcc::render::Renderer &r);

/** The groups of casters' rules (stage 4a, test_rules_cast.cc): every row of shadows.md's event table; and the same with two
 * shadowed point lights (stage 4b). */
constexpr const char *kCastRulesCases = "rules_cast|rules_lights";
bool runCastRulesCase(const char *which, forgedcc::render::Renderer &r);

} // namespace rtest
