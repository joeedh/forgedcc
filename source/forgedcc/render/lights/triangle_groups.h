#pragma once

/** \file
 * The boxes around a mesh's triangles, 64 at a time in the mesh's own order, for finding the surface nearest a camera
 * without a look at each triangle (docs/renderer/shadows.md, "The sun"). No GPU.
 */

#include "forgedcc/render/world.h"

#include "litestl/util/map.h"
#include "litestl/util/vector.h"

namespace forgedcc::render {

/** The triangles of a group. A mesh's last group can have fewer. */
constexpr uint32_t kTriangleGroup = 64;

struct TriangleGroup {
  /** In the mesh's space. */
  Bounds3f box;
  /** The lowest and the highest vertex that its triangles use. */
  uint32_t lowest = 0, highest = 0;
};

/**
 * The groups of the meshes that were asked for, each kept until its mesh changes or is forgotten. One document's: a mesh
 * is told by its id and version alone. A RenderCache has one.
 */
class TriangleGroups {
public:
  /**
   * The groups of @p m, one for every 64 triangles: valid until the next call. A mesh one version newer than the kept
   * groups, with as many triangles and its changed ranges given, gets new boxes only where they reach.
   */
  const litestl::util::Vector<TriangleGroup> &of(const RenderMesh &m);
  void forget(uint64_t mesh);
  void clear();
  /** The boxes made since this was, for tests. */
  uint64_t made() const
  {
    return made_;
  }

private:
  struct Kept {
    uint64_t version = 0;
    uint32_t triangles = 0;
    litestl::util::Vector<TriangleGroup> groups;
  };

  void make(const RenderMesh &m, uint32_t group, TriangleGroup *out);

  litestl::util::Map<uint64_t, Kept> kept_;
  uint64_t made_ = 0;
};

} // namespace forgedcc::render
