#pragma once

/* The lights of the saved documents in tests/data (docs/plans/2026-12-17-renderer-pipeline-implementation.md): the
 * `_v1` ones written before stage 6a changed the light block, the `_v2` ones before stage 6b did. Only coredcc and the kit `render` are used here, so a bare Runtime can make them too. */

#include "coredcc/api/context.h"
#include "coredcc/base/status.h"

#include "litestl/util/string.h"

namespace lights_v1 {

/**
 * Adds to @p ctx's scene, through commands:
 * - `Sun`, a sun of 50,000 lux at (3, -4, 6) looking at the origin, casting shadows;
 * - `Bulb`, a point of 140 cd at (1.5, -2, 2.5);
 * - `Lamp`, a point of 300 cd at (-2, 1, 2), warm, that doesn't cast shadows;
 * - `Sky`, an environment of 3,000 nits, bluish;
 * - `Studio`, an environment of 1,000 nits with the image path `studio.hdr`. A renderer draws only the first
 *   environment, so it is left out with a warning.
 *
 * Each value is set through `intensity`, as the saved documents' were, or with @p memberNames through the member for
 * the light's kind (illuminance, luminousIntensity, luminance), which stage 6a added.
 */
coredcc::Status addLights(coredcc::Context &ctx, bool memberNames = false);

/**
 * Gives every light of addLights() other values than the defaults in the two members its kind doesn't use, for the
 * `_v2` documents: light n (Sun 1, Bulb 2 and so on) gets illuminance 100 + n, luminousIntensity 200 + n and
 * luminance 300 + n. They change no picture.
 */
coredcc::Status setUnusedMembers(coredcc::Context &ctx);

/** Each light's values as its block holds them, all three members of its strength, one line each, for the text beside a saved document. */
litestl::util::string describe(coredcc::Context &ctx);

/** Saves @p ctx's library to @p path, and describe()'s text to @p path with ".txt" added. */
coredcc::Status save(coredcc::Context &ctx, const char *path, const char *heading);

} // namespace lights_v1
