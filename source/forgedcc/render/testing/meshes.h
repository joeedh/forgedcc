#pragma once

/** \file
 * Procedural meshes for the renderer's tests (C2 step 2, docs/plans/2026-12-01-c2-offscreen-pbr.md).
 * Each is centred on its origin, wound counter-clockwise seen from outside, with bounds computed,
 * at version 1. The world is z up (world.h).
 */

#include "forgedcc/render/world.h"

namespace forgedcc::render::testing {

/** A box of the given half extents: 24 vertices (4 a face, so the normals are flat), 12 triangles. */
RenderMesh makeBox(uint64_t id, const float3 &halfSize);

/**
 * A UV sphere around z, with smooth normals (the position over the radius): one vertex at each
 * pole, @p segments (at least 3) around and @p rings (at least 2) from pole to pole.
 */
RenderMesh makeUvSphere(uint64_t id, float radius, int segments, int rings);

/** A plane at z = 0 facing +z, from −half to +half in x and y: 4 vertices, 2 triangles. */
RenderMesh makePlane(uint64_t id, float halfX, float halfY);

} // namespace forgedcc::render::testing
