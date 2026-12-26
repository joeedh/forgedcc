#pragma once

/** \file
 * The points that a camera sees, and the first rays from them.
 */

#include "forgedcc/render/gather/gather.h"
#include "forgedcc/render/gather/scene.h"

namespace forgedcc::render::gather {

/** Where a first ray ended. */
struct Hit {
  float3 position{0.0f, 0.0f, 0.0f};
  /** -1 when it left the scene. */
  int32_t triangle = -1;
  bool back = false;
  /** As in SurfaceHit. */
  int32_t copy = -1;
};

/** The normal of the side that was hit. */
inline double3 normalAt(const Scene &scene, const Hit &hit)
{
  const double3 n = scene.normal(hit.triangle, hit.copy);
  return hit.back ? n * -1.0 : n;
}

/** Fills `width` to `points`, for a picture of @p width by @p height pixels. */
void findPoints(const Scene &scene, const GatherSettings &settings, uint32_t width, uint32_t height, Gathered *out);

/** Sends each point's rays. `raw` gets the light of the environment and the glowing surfaces that they meet, and
 * @p hits, `rays` for each point, where they ended. */
void castFirst(const Scene &scene, const GatherSettings &settings, Gathered *out, litestl::util::Vector<Hit> *hits);

} // namespace forgedcc::render::gather
