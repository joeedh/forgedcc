#pragma once

/** \file
 * The scene's camera from the kit `render` (C3, docs/plans/2026-12-03-c3-neutral-blocks.md §3.7): the object its
 * `render.SceneView` names, read from the last evaluation.
 */
#include "forgedcc/render/world.h"

#include "coredcc/api/context.h"
#include "coredcc/base/status.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

namespace forgedcc::render::extract {

struct SceneCamera {
  /** The scene has a camera that can be used; `camera` and `ev100` are its. */
  bool found = false;
  RenderCamera camera;
  /** The camera's exposure. */
  double ev100 = 15.0;
  /** Why the scene's camera is named but can't be used, as "the scene's camera 'Cam' isn't in the scene"; empty
   * when it can be, or when none is named. The caller says what it did instead. */
  litestl::util::string unusable;
  /** The camera's values drawn otherwise. For a person to read. */
  litestl::util::Vector<litestl::util::string> warnings;
};

/**
 * The scene's camera, if it is set, Live, a member of the scene and holding a `render.Camera`: its frame from the
 * object's world position and rotation (no scale), its values clamped to their ranges. Hidden doesn't matter. A
 * near clip at or beyond the far clip is reported, and C2's defaults are used for both. Needs an evaluated scene.
 */
coredcc::Status extractCamera(coredcc::Context &ctx, SceneCamera *out);

} // namespace forgedcc::render::extract
