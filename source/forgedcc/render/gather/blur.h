#pragma once

/** \file
 * The blur of gathered light, which stops at edges.
 */

#include "forgedcc/render/gather/gather.h"
#include "forgedcc/render/gather/scene.h"

namespace forgedcc::render::gather {

/** Makes `light` from `raw`: along rows, then along columns, outwards from each point to the first edge. */
void blurLight(const Scene &scene, const GatherSettings &settings, Gathered *out);

} // namespace forgedcc::render::gather
