#pragma once

/** \file
 * The extractor (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The shape", 2): fills a render world from a
 * document on the JS thread.
 * - Objects: the scene's members that the last evaluation found Ok, not hidden, with Live data a geometry source
 *   handles. Each is drawn with its `dataWorld()` and the material the kit `render` assigns it (its own slot's,
 *   else its data's, else the default; C3, docs/plans/2026-12-03-c3-neutral-blocks.md §3.4).
 * - Meshes: one per data block, made by its geometry source, and made again only when the source's version of
 *   it changes. The mesh's id is the block's handle, so objects that share data share the mesh.
 * - UV sets: a mesh has those its objects' materials read, so the materials come first. One asked for that it lacks makes
 *   the mesh again.
 * - Ids: each object keeps the id it was first given, from 1, for the life of the extractor; ids are not reused.
 *   The source of a RenderObject is its object's handle (`computeHash()`).
 * - Camera and lights are left as they are: the caller sets them (C3 gives them blocks).
 */

#include "forgedcc/render/network/compile.h"
#include "forgedcc/render/world.h"

#include "coredcc/api/context.h"
#include "coredcc/lib/block.h"
#include "coredcc/props/ref.h"

#include "litestl/util/map.h"

#include <span>

namespace forgedcc::render::extract {

/**
 * Meshes for one type of data block. C2 has one, for UberTopo's complex; the render-geometry capability (A3, then
 * UberTopo's B3) replaces it, with this shape.
 */
class GeometrySource {
public:
  virtual ~GeometrySource() = default;
  /** Whether it makes meshes for @p block, a Live block. */
  virtual bool handles(const coredcc::Library &lib, coredcc::BlockHandle block) const = 0;
  /** The version of @p block's geometry: the mesh is made again when it changes. */
  virtual uint64_t version(const coredcc::Library &lib, coredcc::BlockHandle block) const = 0;
  /** What one build() left out. */
  struct BuildCounts {
    /** Faces that don't triangulate. */
    uint32_t skipped = 0;
    /** Faces drawn without a number, since theirs is past kMaxFaceNumber. */
    uint32_t unnumbered = 0;
    /** Faces drawn. */
    uint32_t faces = 0;
    /** What came of each UV set asked for, in the order asked. */
    struct Uvs {
      /** Whether the data has a set of the name. */
      bool found = false;
      /** Faces with a corner that has no UV, and faces whose points aren't all corners: 0, 0 all over them. */
      uint32_t unset = 0;
      uint32_t inner = 0;
    };
    litestl::util::Vector<Uvs> uvs;
    /** The names of the data's own sets, when one asked for isn't among them. */
    litestl::util::Vector<litestl::util::string> uvNames;
  };
  /**
   * Fills @p mesh's positions, normals, indices and faces, in the data's space, and `sides` and `spaces` if something
   * is known of its spaces. Each face number is one that
   * faceRef() turns into a pointer, for this version of the block. `uvSets` gets an entry for each of @p uvSets, all
   * 0, 0 for a set the data doesn't have.
   */
  virtual coredcc::Status build(const coredcc::Library &lib, coredcc::BlockHandle block,
                                std::span<const litestl::util::string> uvSets, RenderMesh *mesh,
                                BuildCounts *counts) = 0;
  /**
   * A pointer to face @p number of @p block, as of the version build() saw; null when there is no such face.
   * coredcc has no method for it, so each source has its own. formatRef makes it a path.
   */
  virtual coredcc::StableRef faceRef(const coredcc::Library &lib, coredcc::BlockHandle block,
                                     uint32_t number) const = 0;
};

/**
 * UberTopo's complex (`ubertopo.Complex` of double): a mesh of T(f) for every live face, each face's vertices its
 * own, with the face's normal. A vertex's face number is its face's row; a face's pointer is the block's with
 * `.faces["<id>"]` and type `ubertopo.Face`, the id being the face's persistent id as UberTopo's `id_key` spells it. The normal is the normalized sum of its triangles' cross products, which T(f)
 * winds with the face's front, so it is area-weighted and thin triangles don't spoil it. Positions are
 * tile-local, as the complex stores them: the object's matrix carries the frame's origin. The version is
 * `Complex::version()`.
 */
GeometrySource *newComplexSource();

/** What one extract() did. */
struct ExtractCounts {
  uint32_t objects = 0;
  /** Meshes made again this time. */
  uint32_t meshesBuilt = 0;
  /** Objects left out: hidden, failed, or with data no source handles (lights and cameras aren't counted). */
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
  /** What was drawn other than as the document says, for a person to read: a material value out of its range. */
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
  /** With the complex's source. */
  Extractor();
  ~Extractor();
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

  /** The data block drawn for id @p id in the last extract; a null handle for none. */
  coredcc::BlockHandle dataOf(uint32_t id) const;

  /** A pointer to face @p number of @p data; null for none. Good only while the data's version is the one last
   * extracted. */
  coredcc::StableRef faceRef(const coredcc::Library &lib, coredcc::BlockHandle data, uint32_t number) const;

  /** A shading network's last compile, and the extract that last drew it. */
  struct KeptEntry {
    network::KeptNetwork kept;
    uint64_t lastUsed = 0;
  };

private:
  struct MeshEntry {
    GeometrySource *source = nullptr;
    uint64_t sourceVersion = 0;
    /* The UV sets on the mesh, and for each what to warn of while it is asked for: said in every extract, not only in
     * the one that built the mesh. */
    struct UvSet {
      litestl::util::string name;
      litestl::util::Vector<litestl::util::string> warnings;
    };
    litestl::util::Vector<UvSet> uvSets;
  };
  /* An object to draw, and what the first pass found of it. */
  struct Drawn {
    size_t index = 0;
    GeometrySource *source = nullptr;
    RenderMaterial material;
  };
  /* The UV sets the drawn objects' shaders ask of one mesh. */
  struct Asked {
    litestl::util::Vector<litestl::util::string> names;
    litestl::util::string object;
  };
  coredcc::Status buildMesh(const coredcc::Library &lib, coredcc::BlockHandle data, GeometrySource *source,
                            const Asked &asked, RenderWorld *world, ExtractCounts *counts);

  litestl::util::Vector<GeometrySource *> sources_;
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
