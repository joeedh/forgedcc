#pragma once

/* What forgedcc_scene_tests' files share: test_scene.cc has main and the checks. The stage 3b cases are in
 * test_scene_inspect.cc, stage 3c's in test_scene_compare.cc, stage 4b's in test_scene_shadows.cc, stage 6a's in
 * test_scene_lights.cc, stage 6b's there and in test_scene_area.cc, stage 6d's in test_scene_hdr.cc, stage 7's in
 * test_scene_sky.cc, and those of bounced light in test_scene_bounced.cc. */

#include "forgedcc/host/host.h"

#include "coredcc/base/status.h"

namespace sceneTests {

/** Counts a failure when @p s isn't ok, printing @p what; returns s.ok(). */
bool checkOk(const coredcc::Status &s, const char *what);
/** Counts a failure when @p ok is false, printing @p what; returns @p ok. */
bool check(bool ok, const char *what);

/** Sets whether @p object casts shadows, by its command (test_scene_shadows.cc); counts a failure if it fails. */
bool setCastShadows(forgedcc::Host &h, const char *object, bool casts);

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
/** scene_sun_split (test_scene_shadows.cc): the setting sunShadowSplit. */
void testSunSplit();
/** scene_lights_v1 and scene_lights_v2 (test_scene_lights.cc, stages 6a and 6b). */
void testLightsV1();
void testLightsV2();
/** scene_materials_v1 (test_scene_lights.cc): materials and a network saved before subsurface scattering. */
void testMaterialsV1();
/** scene_area_* (test_scene_area.cc, stage 6b). */
void testAreaUnits();
void testAreaScale();
void testAreaLeftOut();
void testAreaSoft();
/** scene_hdr and scene_transparent (test_scene_hdr.cc, stage 6d). */
void testHdr();
void testTransparent();
/** scene_sky (test_scene_sky.cc, stage 7). */
void testSky();
/** scene_bounced and scene_bounced_large (test_scene_bounced.cc). */
void testBounced();
void testBouncedLarge();

} // namespace sceneTests
