#pragma once

/* The materials of tests/data/scene_materials_v1.coredcc, saved before subsurface scattering changed the material
 * and the Principled node (docs/plans/2026-12-21-subsurface-scattering.md, stage 0). */

#include "forgedcc/host/host.h"

#include "coredcc/base/status.h"

namespace materials_v1 {

/**
 * Makes the saved document's scene in @p h, through commands:
 * - `floor`, an UberTopo box of 8 with its top at z = 0, without a material;
 * - `fixed`, a box of 1 with the material `Fixed`: every member other than its default, emission included;
 * - `net`, a box of 1 with the material `Net`, whose network mixes two Principled nodes by a Value node's 0.3: the
 *   first with its base color from an RGB node, metallic 0.2 and roughness 0.35, the second a metal of roughness 0.3;
 * - `Cam`, a camera at (4, -6, 3.5) looking at (0, 0, 0.5).
 * It has no lights, so a render draws it under the settings' lights.
 */
coredcc::Status makeScene(forgedcc::Host &h);

/** The materials' values as their blocks hold them, and the network's nodes, for the text beside the saved file. */
litestl::util::string describe(forgedcc::Host &h);

} // namespace materials_v1
