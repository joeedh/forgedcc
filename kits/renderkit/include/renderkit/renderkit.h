#pragma once

/** \file
 * The kit `render`: neutral material, light and camera blocks (forgedcc's C3,
 * docs/plans/2026-12-03-c3-neutral-blocks.md).
 *
 * It needs only coredcc, so any host can load it: forgedcc reads its blocks into its renderer, and an
 * Unreal host would map them to its own types. Nothing here may include forgedcc or UberTopo headers
 * (a test scans for it).
 *
 * A host loads it with `rt.kits().add(renderkit::kit())`, and adds the collections to its root struct
 * with `addRootMembers` before registering the root.
 */

#include "coredcc/api/struct.h"
#include "coredcc/base/kit.h"
#include "coredcc/lib/block_io.h"
#include "coredcc/lib/library.h"

namespace renderkit {

inline constexpr const char *kKitId = "render";
inline constexpr const char *kClient = "render";

inline constexpr const char *kMaterialType = "render.Material";
inline constexpr const char *kMaterialStruct = "render.Material";
inline constexpr const char *kNewMaterialCommand = "render.material.new";
inline constexpr const char *kMaterialSlotType = "render.MaterialSlot";
inline constexpr const char *kMaterialSlotStruct = "render.MaterialSlot";
inline constexpr const char *kAssignMaterialCommand = "render.material.assign";

/**
 * A material's values: the metallic-roughness core that glTF, Unreal and forgedcc's renderer share.
 * Colors are linear. Emission is luminance in nits: `emission * emissionStrength`.
 */
struct Material {
  float baseColor[3] = {0.8f, 0.8f, 0.8f};
  /** 0 to 1. */
  float metallic = 0.0f;
  /** 0 to 1, perceptual. */
  float roughness = 0.5f;
  float emission[3] = {1.0f, 1.0f, 1.0f};
  /** Nits, 0 and up. Emission is off at 0. */
  float emissionStrength = 0.0f;

  /** Entries a file had that this build doesn't know: kept and written back. */
  litestl::util::Vector<coredcc::BlockEntry> unread;
};

/**
 * An attachment on an object, or on object data: the material it is drawn with. The reference is OptStrong, so it
 * reads empty while the material is deleted and comes back with an undo. One material per slot until per-face
 * materials (the plan's §3.4).
 */
struct MaterialSlot {
  coredcc::RefCell material{coredcc::RefKind::OptStrong};
};

/** The kit's manifest. */
coredcc::KitDef kit();

/** Adds `materials` (by name) to a host's root struct. Call before registering the root. */
void addRootMembers(coredcc::ApiStruct &root);

/** The material of a Live block of type render.Material, or null for any other block. */
const Material *materialOf(const coredcc::Library &lib, coredcc::BlockHandle h);

/**
 * The material block an object is drawn with: its own slot's, else its data block's (`data` may be null), else a
 * null handle, which means the host's default. A slot whose material was deleted counts as empty.
 */
coredcc::BlockHandle assignedMaterial(const coredcc::Library &lib, coredcc::BlockHandle object,
                                      coredcc::BlockHandle data);

} // namespace renderkit
