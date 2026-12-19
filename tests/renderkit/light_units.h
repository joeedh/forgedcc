#pragma once

/* The light block's units (stage 6a of docs/plans/2026-12-17-renderer-pipeline-implementation.md), in a bare
 * Runtime: test_light_units.cc. */

namespace renderkitTests {

/** renderkit_light_v1: the document saved before stage 6a, read into the members for each light's kind. */
void testLightV1();
/** renderkit_light_alias: `intensity` read, written and undone for each kind, and watchers of either name. */
void testLightAlias();

} // namespace renderkitTests
