#pragma once

/** \file
 * The extractor (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The shape", 2): fills a render world from a
 * document on the JS thread.
 * - Objects: the scene's members that the last evaluation found Ok, not hidden, whose data is a Live block with coredcc's
 *   RenderGeometry. Each is drawn with its `dataWorld()` and the material the kit `render` assigns it (its own slot's,
 *   else its data's, else the default; C3, docs/plans/2026-12-03-c3-neutral-blocks.md §3.4).
 * - Materials by name (docs/materials.md): a mesh whose triangles have names is in parts, and an object that uses it has a
 *   material for each (materials.h). A name that no triangle has changes nothing in the world.
 * - Meshes: one per data block, read through RenderGeometry (read_mesh.h), and made again only when the block's version of
 *   it changes. The mesh's id is the block's handle, so objects that share data share the mesh. A block that can't be read
 *   leaves its objects out, with a warning in each extract until its version changes.
 * - Averaged normals: an object can ask for them with a limit (the kit `render`'s SmoothNormals), and its block's meshes are
 *   averaged as they are read (smooth_normals.h). The smallest limit of the drawn objects that share a block counts, 0 for an
 *   object without one, with a warning when they differ. Another limit makes the meshes again.
 * - Copies: a block that gives a list of them (coredcc's RenderInstances) becomes placements, which its objects draw beside
 *   their mesh or instead of it (instances.h).
 * - UV sets: a mesh has those its objects' materials read, so the materials come first. One asked for that it lacks makes
 *   the mesh again.
 * - Ids: each object keeps the id it was first given, from 1, for the life of the extractor; ids are not reused.
 *   The source of a RenderObject is its object's handle (`computeHash()`).
 * - Camera and lights are left as they are: the caller sets them (C3 gives them blocks).
 */

#include "forgedcc/render/extract/instances.h"
#include "forgedcc/render/extract/read_mesh.h"
#include "forgedcc/render/network/compile.h"
#include "forgedcc/render/world.h"

#include "coredcc/api/context.h"
#include "coredcc/lib/block.h"
#include "coredcc/props/ref.h"

#include "litestl/util/map.h"

#include <memory>
#include <span>

namespace forgedcc::render::extract {

/** What one extract() did. */
struct ExtractCounts {
  uint32_t objects = 0;
  /** Meshes made again this time, those that lists have copies of too, and lists. */
  uint32_t meshesBuilt = 0;
  uint32_t listsBuilt = 0;
  /** Objects left out: hidden, failed, with data that has no geometry or whose geometry can't be read, or over the limit of
   * copies (lights and cameras aren't counted). */
  uint32_t objectsSkipped = 0;
  /** Objects whose data is a light or a camera of the kit `render`: not drawn, and not skipped. */
  uint32_t lights = 0;
  uint32_t cameras = 0;
  /** Faces left out of the meshes made this time. */
  uint32_t facesSkipped = 0;
  /** Faces drawn without a number this time, since theirs is past kMaxFaceNumber. */
  uint32_t facesUnnumbered = 0;
  /** Shading networks drawn this time: unchanged, refilled with new values, and compiled to new text
   * (network::NetworkUpdate). */
  uint32_t networksKept = 0;
  uint32_t networksRefilled = 0;
  uint32_t networksCompiled = 0;
  /** What was drawn other than as the document says, for a person to read: a material value out of its range, an object
   * whose geometry can't be read. */
  litestl::util::Vector<litestl::util::string> warnings;
};

struct ExtractOptions {
  /**
   * The camera's exposure, `1 / (1.2 · 2^EV100)` (the C3 plan's §3.2). Lights are multiplied by it here; a
   * material's emission in nits goes to the world's RenderShading, which the GPU applies (C4 §6).
   */
  float exposure = 1.0f;
};

/** The exposure scale of an EV100: `1 / (1.2 · 2^ev100)`. */
float exposureScale(double ev100);

class Extractor {
public:
  Extractor() = default;
  Extractor(const Extractor &) = delete;
  Extractor &operator=(const Extractor &) = delete;

  /**
   * Evaluates the Context's scene and brings @p world's meshes and objects up to date with it. The camera and
   * lights are left alone. FailedPrecondition without a scene.
   */
  coredcc::Status extract(coredcc::Context &ctx, RenderWorld *world, ExtractCounts *counts,
                          const ExtractOptions &options = ExtractOptions());

  /** The object that id @p id was given to; a null handle for none. */
  coredcc::BlockHandle objectOf(uint32_t id) const;

  /** The data block whose mesh was drawn for id @p id in the last extract; a null handle for none, also for an object that has
   * only copies. */
  coredcc::BlockHandle dataOf(uint32_t id) const;

  /** A pointer to face @p number of @p data; null for none, and once the data's version isn't the one last extracted. */
  coredcc::StableRef faceRef(const coredcc::Library &lib, coredcc::BlockHandle data, uint32_t number) const;

  /** The key of copy @p place of a list of copies, as the last extract read it: @p list is RenderPlacements::id, and the place
   * is RenderPlacements::places'. Null when there is no such copy. */
  coredcc::Hash128 copyKey(uint64_t list, uint32_t place) const
  {
    return instances_.keyOf(list, place);
  }

  /** The block that gives the list of copies @p list (RenderPlacements::id), from the last extract. */
  coredcc::BlockHandle copyBlock(uint64_t list) const
  {
    return instances_.blockOf(list);
  }

  /** The objects that the last extract left out because their geometry can't be read, or for the limit of copies. */
  const litestl::util::Vector<coredcc::BlockHandle> &unreadable() const
  {
    return unreadable_;
  }

  /** A shading network's last compile, and the extract that last drew it. */
  struct KeptEntry {
    network::KeptNetwork kept;
    uint64_t lastUsed = 0;
  };

private:
  struct MeshEntry {
    /* The block's version that was read, or that couldn't be. */
    double read = 0.0;
    /* Null for a mesh without material names. They and its parts belong to the version that was read. Beside `read`,
     * since both are looked at for every mesh in every extract. */
    std::shared_ptr<const NamedMesh> named;
    /* Why it couldn't be read. After an extract, the world then has no such mesh. */
    bool failed = false;
    litestl::util::string failure;
    /* The mesh's UV sets, each with the warnings to report when the set is asked for. Every extract reports them,
     * including extracts that did not build the mesh. */
    struct UvSet {
      litestl::util::string name;
      litestl::util::Vector<litestl::util::string> warnings;
    };
    litestl::util::Vector<UvSet> uvSets;
    /* The block's active UV set when it was read: the set "" holds its UVs. Its version doesn't move when this
     * changes, so each extract compares. */
    litestl::util::string active;
    /* The limit for averaged normals that it was read with. The block's version doesn't move with it either. */
    float smooth = 0.0f;
  };
  /* An object to draw, and what the first pass found of it. */
  struct Drawn {
    size_t index = 0;
    RenderMaterial material;
    /* Its data block, or the object itself when it gives its own geometry (a script's object type). Null for an object that
     * has only copies. */
    coredcc::BlockHandle source;
    /* What is asked of its mesh, in extract()'s list. */
    int asked = -1;
    /* What its mesh's names mean on it, in extract()'s list; -1 for a mesh without names, which has `material`. */
    int meaning = -1;
    /* Without names, whether its slot or its data's has pairs: they do nothing, which is worth a warning. */
    bool pairs = false;
    /* Its copies, or null, and what the names of their list mean on it, in extract()'s list. */
    BlockInstances *list = nullptr;
    int copies = -1;
  };
  /* What the drawn objects ask of one mesh, UV sets for their shaders and averaged normals, and its version now. */
  struct Asked {
    /* Its material names, or null. */
    std::shared_ptr<const NamedMesh> named;
    /* Where the rest about its names is in extract()'s list, or -1. */
    int naming = -1;
    litestl::util::Vector<litestl::util::string> names;
    /* The object to name in a warning about them, and the first one drawn with the mesh, for a script's error.
     * Handles, not names: there is one of these for each mesh, in every extract. */
    coredcc::BlockHandle object, first;
    double version = 0.0;
    SharedLimit limit;
  };
  /* What only a mesh with names has, apart from Asked: most meshes have none. */
  struct Naming {
    /* Whether its parts are known too: not before this version is read. */
    bool partsKnown = false;
    /* What the names mean on its objects: all of them, and the one for the objects without a slot, or -1. */
    litestl::util::Vector<int> meanings;
    int shared = -1;
  };
  /* A mesh whose names couldn't be asked, and the objects that aren't drawn for it. */
  struct NamesFailed {
    litestl::util::string message;
    litestl::util::Vector<coredcc::BlockHandle> objects;
  };
  /* Where each mesh is in the world's list, by id, during an extract. */
  using MeshPlaces = litestl::util::Map<uint64_t, int>;
  /* False when the block can't be read, and the world's mesh of it is then an old one, for extract() to drop. An error is
   * one that isn't the block's. */
  coredcc::Result<bool> buildMesh(coredcc::Context &ctx, coredcc::BlockHandle data, const Asked &asked, RenderWorld *world,
                                  MeshPlaces *places, ExtractCounts *counts);
  /* Fills in the names of @p source, at @p version, for a mesh asked for the first time in an extract. What the block failed
   * with goes to @p failure; an error is one that isn't the block's. */
  coredcc::Status askNames(coredcc::Context &ctx, coredcc::BlockHandle source, coredcc::BlockHandle object, double version,
                           Asked *asked, coredcc::Status *failure) const;
  void warnUvSets(const MeshEntry &entry, const Asked &asked, ExtractCounts *counts) const;
  void warnNamesFailed(const coredcc::Library &lib, const NamesFailed &failed, ExtractCounts *counts) const;
  /* Says which objects share a block but not a limit for averaged normals. */
  static void warnLimits(const coredcc::Library &lib, std::span<const Asked> asked, std::span<const Drawn> drawn,
                         std::span<const coredcc::BlockHandle> handles, ExtractCounts *counts);
  void warnUnreadable(const coredcc::Library &lib, std::span<const coredcc::BlockHandle> objects, const MeshEntry &entry,
                      ExtractCounts *counts) const;

  litestl::util::Vector<coredcc::BlockHandle> unreadable_;
  Instances instances_;
  /* By the data block's handle (computeHash()). */
  litestl::util::Map<uint64_t, MeshEntry> meshes_;
  /* By the object's handle; and back. */
  litestl::util::Map<uint64_t, uint32_t> ids_;
  litestl::util::Map<uint32_t, uint64_t> objects_;
  /* By id: the data block's handle, as of the last extract. */
  litestl::util::Map<uint32_t, uint64_t> data_;
  uint32_t nextId_ = 1;
  /* The last version given to any mesh. One count for all, since a mesh whose objects were all hidden comes back under
   * its old id, and the cut view may still hold what it made of it (docs/debugging.md, "A cut shows"). */
  uint64_t lastVersion_ = 0;
  /* By the network's handle; dropped when an extract doesn't draw it. */
  litestl::util::Map<uint64_t, KeptEntry> networks_;
  uint64_t extracts_ = 0;
};

} // namespace forgedcc::render::extract
