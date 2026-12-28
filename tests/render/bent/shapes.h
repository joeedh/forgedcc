#pragma once

/** \file
 * Meshes whose lines are hard to draw right: twisted, bent and smoothed ones, whose triangles are narrow, lie at small
 * angles to each other or have normals that lean away from them, and small steps that must keep their lines.
 */

#include "forgedcc/render/world.h"

namespace bentTests {

/** A post 1 by 1 by 4, cut into 32 bands along its length and @p across on each side, and twisted by 90 degrees. Each
 * of its bent faces is two flat triangles, with a face number each. */
forgedcc::render::RenderMesh twistedPost(uint64_t id, int across);

/** A cube cut into @p count by @p count on each side and pushed out to a ball of radius 1.2, as flat triangles. */
forgedcc::render::RenderMesh cubeBall(uint64_t id, int count);

/** A sphere of radius 1, @p around by @p up faces, with the sphere's own normals: they lean away from the triangles. */
forgedcc::render::RenderMesh smoothSphere(uint64_t id, int around, int up);

/** Rolling ground, 100 by 100 and at most @p height high, with smooth normals and one face number. */
forgedcc::render::RenderMesh hills(uint64_t id, double height);

/** Three slabs whose middle is 0.002 and 0.02 higher and 0.05 lower than their rim. */
forgedcc::render::RenderMesh steppedSlabs(uint64_t id);

/** A box from @p lo to @p hi, a face number for each side. */
forgedcc::render::RenderMesh boxBetween(uint64_t id, const forgedcc::render::double3 &lo, const forgedcc::render::double3 &hi);

} // namespace bentTests
