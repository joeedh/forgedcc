#pragma once

/** \file
 * The scene's lights and camera from the kit `render` (C3, docs/plans/2026-12-03-c3-neutral-blocks.md §3.7):
 * read from the last evaluation, which Extractor::extract made.
 */
#include "forgedcc/render/extract/extract.h"

namespace forgedcc::render::extract {

/** What the scene's lights give the render world. */
struct SceneLights {
  /** Visible lights were found: the scene's lights are used, under `lightsFrom` "auto". */
  bool any = false;
  /** Pre-exposed by `exposure`. No sun: intensity 0 and no shadow. No environment: black. */
  RenderLights lights;
  /** The environment's image, to read: empty for its constant color. */
  litestl::util::string environmentImage;
  /** Kit lights that were left out, or drawn otherwise, for a person to read. */
  litestl::util::Vector<litestl::util::string> warnings;
};

/**
 * The visible scene members whose data is a `render.Light`, as render lights multiplied by @p exposure: the
 * brightest sun (others reported), the first kMaxPointLights point lights in scene order (the rest reported),
 * the first environment (others reported). A sun shines along its object's −z; a point is at its object's
 * origin. Needs an evaluated scene (Extractor::extract).
 */
coredcc::Status extractLights(coredcc::Context &ctx, float exposure, SceneLights *out);

} // namespace forgedcc::render::extract
