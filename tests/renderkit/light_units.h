#pragma once

/* The light block's units and sizes (stages 6a and 6b of docs/plans/2026-12-17-renderer-pipeline-implementation.md),
 * in a bare Runtime: test_light_units.cc and test_light_area.cc. */

#include "bare.h"

#include <memory>
#include <span>
#include <string>
#include <vector>

namespace renderkitTests {

/** renderkit_light_v1: the document saved before stage 6a, read into the members for each light's kind. */
void testLightV1();
/** renderkit_light_alias: `intensity` read, written and undone for each kind, and watchers of either name. */
void testLightAlias();
/** renderkit_light_v2: the document saved before stage 6b keeps its values, and its lights have no size. */
void testLightV2();
/** renderkit_light_area: an area light's two brightness members, `brightnessIn` and its undo, and `intensity`. */
void testLightArea();

/* What the two files share. */
bool readFile(const char *path, std::vector<uint8_t> *out);
/** A bare Runtime with @p bytes loaded; null, counting a failure, if they don't load cleanly. */
std::unique_ptr<Bare> loaded(std::span<const uint8_t> bytes, const char *what);
litestl::util::Vector<uint8_t> saved(Bare &b);
renderkit::Light *lightNamed(Bare &b, const char *name);
std::string path(const char *light, const char *member);
/** A new light called `L` of @p kind, and an undoable write of one of its members. */
bool newLight(Bare &b, const char *kind);
bool set(Bare &b, const char *member, const PropValue &v);

} // namespace renderkitTests
