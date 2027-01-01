#pragma once

/** \file
 * Makes RenderPlacements (world.h) from a list of copies (docs/renderer/copies.md). No GPU.
 *
 * - **Groups:** copies go in the same group when they have the same mesh, the same material of their own, and are
 *   either all mirrored or all unmirrored. Groups are ordered by where each first appears in the list.
 * - **Clumps:** a group's copies are sorted along a space-filling curve (Morton's, 10 bits an axis over the whole
 *   list's box) and cut into runs of at most kMaxClumpCopies. A run also ends where the next copy is
 *   further from one of its others than a quarter of the whole list's longest side, by the middles of their boxes and
 *   along an axis: otherwise two copies at the two ends of a list would be one caster as large as the scene.
 */

#include "forgedcc/render/world.h"

#include <span>

namespace forgedcc::render {

/** A mesh that a list has copies of. */
struct CopiedMesh {
  /** Stands for the mesh from version to version: coredcc's prototype key, hashed to 64 bits. */
  uint64_t key = 0;
  /** A RenderMesh's id. 0 leaves its copies out. */
  uint64_t mesh = 0;
  /** RenderMesh::bounds. Without any, its copies are left out. */
  Bounds3f bounds;
  /** How many materials it is drawn with: one for each part of its mesh, or 1. */
  uint32_t materials = 1;
};

/** What makePlacements() reads: coredcc's InstanceList has the same arrays. */
struct CopyList {
  /** For each copy three rows of four, from its mesh's space to the list's, relative to `origin`. */
  std::span<const float> transforms;
  /** For each copy its row of `kinds`. */
  std::span<const int32_t> meshes;
  /** Empty, or for each copy the number of a material of its own, -1 for none. Only told apart here. */
  std::span<const int32_t> materials;
  std::span<const CopiedMesh> kinds;
  double3 origin{0.0, 0.0, 0.0};
};

/** What a group was made of. */
struct GroupSource {
  /** The row of CopyList::kinds, and the copies' own material or -1. */
  int32_t kind = 0;
  int32_t material = -1;
};

/**
 * Fills @p out's rows, places, groups, clumps and origin; its id and versions are the caller's. @p sources, if given, gets for
 * each group what it was made of, so that the caller can fill in the materials, which come in the groups' order. It
 * fails, with @p out empty, for arrays that don't agree and for numbers that aren't finite.
 */
coredcc::Status makePlacements(const CopyList &list, RenderPlacements *out,
                               litestl::util::Vector<GroupSource> *sources = nullptr);

/** The transform of a copy from its mesh's space to its clump's centre. @p rows: its 12 numbers of RenderPlacements::rows. */
Mat4d copyMatrix(const float *rows);

/** Sets @p clump's `box` and `smallest` for the copies that @p list has for it now, of a mesh with the box @p mesh, which
 * isn't empty. */
void fitClump(const RenderPlacements &list, const Bounds3f &mesh, RenderPlacements::Clump *clump);

} // namespace forgedcc::render
