#pragma once

/** \file
 * The lists of copies that a document's blocks give (coredcc's RenderInstances, docs/render-instances.md there), as the
 * render world has them (docs/renderer/copies.md):
 * - a list becomes one RenderPlacements, which all objects with the block share;
 * - a prototype becomes a RenderMesh, one for each block type, prototype key and choice of UV sets and limit for averaged
 *   normals. Lists of several blocks share it. Its parts are by material number.
 * An unchanged list is only asked for its version. When a material asks for another UV set, or its objects for another limit, the
 * placements get other meshes and stay as they are otherwise.
 */

#include "forgedcc/render/extract/read_mesh.h"
#include "forgedcc/render/extract/smooth_normals.h"
#include "forgedcc/render/placements.h"
#include "forgedcc/render/world.h"

#include "coredcc/api/context.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/instance_buffers.h"

#include "litestl/util/map.h"

#include <memory>

namespace forgedcc::render::extract {

struct ExtractCounts;
class FrameMaterials;
struct NamedMaterials;

/** Set in the ids of prototypes' meshes. Other meshes have the handle of a block as their id, and the cut view's have bit 63. */
inline constexpr uint64_t kPrototypeMeshBit = uint64_t(1) << 62;

/** A prototype's mesh with some UV sets. */
struct PrototypeMesh {
  /** The world's mesh; 0 for one without triangles and for one that can't be read. */
  uint64_t id = 0;
  Bounds3f bounds;
  PrototypeFacts facts;
  /** The UV sets it was asked for, and whether it lacks one of them. */
  litestl::util::Vector<litestl::util::string> sets;
  bool lacksUvs = false;
  bool failed = false;
  litestl::util::string failure;

  uint32_t parts() const
  {
    return facts.numbers.size() < 2 ? 1 : uint32_t(facts.numbers.size());
  }
};

/** What is kept of one block's list. */
struct BlockInstances {
  coredcc::InstanceBuffers buffers;

  /** Of the list as last read: which prototypes have copies, in the order of the first, and the names of its materials that
   * these can be drawn with, each as a part. The part -1 is always there, for triangles without a name. */
  litestl::util::Vector<int> used;
  NamedMesh names;
  double read = 0.0;

  /** Whether the rest is up to date with the list, and whether the world has placements of it. */
  bool built = false;
  bool inWorld = false;
  /** The UV sets that the meshes have, with the active one's name then, and the number of this choice, `smooth` included. */
  int choice = -1;
  litestl::util::Vector<litestl::util::string> sets;
  litestl::util::string active;
  /** The limit for averaged normals that they were made with. */
  float smooth = 0.0f;
  /** By prototype, null for one without copies; and what each group was made of. */
  litestl::util::Vector<std::shared_ptr<const PrototypeMesh>> meshes;
  litestl::util::Vector<GroupSource> groups;
  /** The names that are really drawn, each once as a part of `drawn`. */
  NamedMesh drawn;
  bool lacksUvs = false;
  /** Copies left out because their mesh can't be read, how many meshes that is, and why the first can't. */
  uint32_t copiesFailed = 0;
  int meshesFailed = 0;
  litestl::util::string failure;
  /** Why no placements could be made, though the list itself is right. */
  coredcc::Status unplaceable;

  /** The extracts that last asked for it and last built it. The rest is of the extract that asked: the UV sets that are asked
   * for, the objects, and with what number of copies the list would go over the limit, or 0. */
  uint64_t asked = 0;
  uint64_t placed = 0;
  litestl::util::Vector<litestl::util::string> askedSets;
  litestl::util::Vector<coredcc::BlockHandle> objects;
  uint64_t tooMany = 0;
  SharedLimit limit;
  /** The warnings about UV sets that were given. */
  litestl::util::Vector<litestl::util::string> uvsTold;

  /** Whether there are copies to draw, or none in a list that is right. */
  bool drawable() const
  {
    return buffers.valid() && unplaceable.ok() && !(groups.size() == 0 && meshesFailed > 0);
  }
};

/** All lists of an extractor. One extract is: begin(), ask() for each object with copies, then for each that is drawn build()
 * and place(), then warn() and end(). */
class Instances {
public:
  /** Starts extract @p extract. If @p world isn't as end() left it, what belongs to lists is taken out and made again. */
  void begin(uint64_t extract, RenderWorld *world);

  /** The block that has @p object's copies, if any: its data block @p data or the object itself (coredcc's instanceOwner). */
  static coredcc::BlockHandle ownerOf(const coredcc::Library &lib, coredcc::BlockHandle object, coredcc::BlockHandle data);

  /**
   * The list of @p block, up to date, and noted as @p object's. A list that is wrong isn't an error: `buffers` then has none,
   * and says why. With `tooMany` set the object can't be drawn. @p smooth is the object's limit for averaged normals. No error
   * may be pending in the runtime.
   */
  coredcc::Result<BlockInstances *> ask(coredcc::Context &ctx, coredcc::BlockHandle block, coredcc::BlockHandle object,
                                        float smooth);

  /** Makes the world's placements of @p list and their meshes with the UV sets `askedSets`, where something changed. @p version
   * is the extractor's last version. False if there is nothing to draw because of a fault, for warn() to tell. */
  coredcc::Result<bool> build(coredcc::Context &ctx, BlockInstances *list, RenderWorld *world, uint64_t *version,
                              ExtractCounts *counts);

  /**
   * Fills in @p m's last members, once: `partMaterials` is for RenderObject::placementMaterials. It is -1 when all is drawn
   * with one material, unless @p ownMesh: then the object's material is that of its own mesh. @p object is named in warnings
   * about UV sets.
   */
  void place(const coredcc::Library &lib, FrameMaterials &materials, NamedMaterials *m, BlockInstances *list, bool ownMesh,
             coredcc::BlockHandle object, RenderWorld *world, ExtractCounts *counts);

  /** Says which objects aren't drawn, or not whole, and why. */
  void warn(const coredcc::Library &lib, ExtractCounts *counts) const;

  /** Drops the lists that no object has any more, and from the world what isn't drawn. */
  void end(RenderWorld *world);

  /** The key that copy @p place of the list has, from the last extract: @p list is RenderPlacements::id. Null when there is no
   * such copy. */
  coredcc::Hash128 keyOf(uint64_t list, uint32_t place) const;
  /** The block that gives the list, from the last extract. A null handle when there is no such list. */
  coredcc::BlockHandle blockOf(uint64_t list) const;

private:
  struct MeshKey {
    const void *table = nullptr;
    coredcc::Hash128 key;
    int choice = 0;
    bool operator==(const MeshKey &) const = default;
    uint64_t computeHash() const;
  };
  /* How many meshes or placements the world has of lists, and their ids together: another extractor's differ. */
  struct Tally {
    uint64_t count = 0, ids = 0;
    bool operator==(const Tally &) const = default;
    void add(uint64_t id)
    {
      count++;
      ids ^= id;
    }
  };

  static void readNames(BlockInstances *list);
  int choiceOf(const litestl::util::Vector<litestl::util::string> &sets, const litestl::util::string &active, float smooth);
  coredcc::Result<std::shared_ptr<const PrototypeMesh>> meshOf(coredcc::Context &ctx, const BlockInstances &list, int prototype,
                                                               RenderWorld *world, uint64_t *version, ExtractCounts *counts);
  void forget(BlockInstances *list);
  void warnUvs(const coredcc::Library &lib, FrameMaterials &materials, const NamedMaterials &m, BlockInstances *list,
               coredcc::BlockHandle object, ExtractCounts *counts) const;

  /* By the block's handle. */
  litestl::util::Map<uint64_t, std::shared_ptr<BlockInstances>> lists_;
  litestl::util::Map<MeshKey, std::shared_ptr<PrototypeMesh>> meshes_;
  /* The choices of a limit and UV sets that were asked for, with the active set's name in place of "". */
  litestl::util::Map<litestl::util::string, int> choices_;
  uint64_t extract_ = 0;
  /* The copies of this extract's lists. */
  uint64_t copies_ = 0;
  /* A list let go of a mesh, so some may have no list. */
  bool released_ = false;
  Tally worldMeshes_, worldPlacements_;
};

} // namespace forgedcc::render::extract
