#pragma once

/** \file
 * What a triangle reflects and gives off, as gathered light sees it: matt, with one color.
 */

#include "forgedcc/render/world.h"

namespace forgedcc::render::gather {

/** The material that triangle @p triangle of the mesh of object @p object (an index in RenderWorld::objects) is drawn
 * with. Gathered light asks nothing else for a material, so this is the place to change when objects get several. */
const RenderMaterial &materialOfTriangle(const RenderWorld &world, uint32_t object, uint32_t triangle);

struct Surface {
  /** The base color, 0 to 1. */
  float3 reflects{0.0f, 0.0f, 0.0f};
  /** Radiance, with the exposure, as the GPU has it. */
  float3 glows{0.0f, 0.0f, 0.0f};
  /** The mean of `glows`; 0 for most. */
  float glow = 0.0f;
};

/** A material drawn with a shading network counts with its own base color and emission. */
Surface surfaceOf(const RenderWorld &world, const RenderMaterial &material);

} // namespace forgedcc::render::gather
