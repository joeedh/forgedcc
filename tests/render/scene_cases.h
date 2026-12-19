#pragma once

/* What forgedcc_scene_tests' files share: test_scene.cc has main and the checks; the stage 3b cases are in
 * test_scene_inspect.cc, and stage 3c's in test_scene_compare.cc. */

#include "coredcc/base/status.h"

namespace sceneTests {

/** Counts a failure when @p s isn't ok, printing @p what; returns s.ok(). */
bool checkOk(const coredcc::Status &s, const char *what);
/** Counts a failure when @p ok is false, printing @p what; returns @p ok. */
bool check(bool ok, const char *what);

/** scene_faces and scene_preset (test_scene_inspect.cc). */
void testFaces();
void testPreset();
/** scene_compare_* (test_scene_compare.cc, stage 3c). */
void testCompareMoved();
void testCompareSame();
void testCompareTriangulation();
void testCompareRefused();
void testCompareTolerance();
void testCompareSmallMove();
void testCompareGrazing();
void testCompareEdges();
/** scene_shadows_off (test_scene_shadows.cc, stage 4b). */
void testShadowsOff();

} // namespace sceneTests
