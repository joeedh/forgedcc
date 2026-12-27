#pragma once

/** \file
 * The boxes that the maps of parallel light are fitted to, those of the sun and of the environment (shadow.h,
 * lights/sun_maps.h). Going through the world costs more than a fit, so it is done once for all the maps of a frame and all
 * its samples. No GPU.
 *
 * **Make it again for each frame.** It points into the world, and doesn't notice an edit, a move or another camera.
 */

#include "forgedcc/render/view.h"

#include "litestl/util/vector.h"

#include <cmath>

namespace forgedcc::render {

/** What a visible object draws: its mesh, or a clump of copies. One without triangles is left out. */
struct FitBox {
  /** Relative to the camera's origin. */
  Bounds3d box;
  const RenderMesh *mesh = nullptr;
  /** In RenderWorld::objects. */
  uint32_t object = 0;
  bool clump = false;
  bool casts = false;
  /** Whether it receives shadows in the one map: boundsInView. The slices of a split map ask for a little more. */
  bool inView = false;
};

struct FitBoxes {
  litestl::util::Vector<FitBox> boxes;
  /** The world bounds of those in view, and the least distance of one along the view direction. */
  Bounds3d receivers;
  double nearestBox = INFINITY;
};

FitBoxes fitBoxesOf(const RenderWorld &world, const ViewMatrices &v);

} // namespace forgedcc::render
