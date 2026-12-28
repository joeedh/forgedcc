#pragma once

/** \file
 * A data block's triangles as a RenderMesh, through coredcc's RenderGeometry (docs/plans/2026-12-21-render-geometry-source.md):
 * UberTopo's complex, and any other native block that has the capability. The meshes that a block draws many copies of come the
 * same way, through its RenderInstances.
 */

#include "forgedcc/render/extract/complex_facts.h"
#include "forgedcc/render/world.h"

#include "coredcc/api/context.h"
#include "coredcc/lib/block.h"
#include "coredcc/scene/instance_buffers.h"

#include <memory>
#include <optional>
#include <span>

namespace forgedcc::render::extract {

/** The version of @p data's render geometry: another number means that it may have changed. None if the block has none, so
 * that one query answers both. */
std::optional<double> geometryVersion(const coredcc::Library &lib, coredcc::BlockHandle data);

/** What a block calls the materials of its triangles (coredcc's RenderGeometry::materialNames, docs/materials.md). */
struct MeshNames {
  /** By number, as the block states them: a name may come twice, and an empty one is none. */
  litestl::util::Vector<litestl::util::string> byNumber;
  /** Each name once, in the order of their first numbers. */
  litestl::util::Vector<litestl::util::string> names;
  /** By number: where its name is in `names`, or -1. */
  litestl::util::Vector<int> placeOf;

  void set(const litestl::util::Vector<litestl::util::string> &stated);
  /** Where the name of the triangles with number @p number is in `names`, or -1. */
  int nameOf(uint32_t number) const
  {
    return number < placeOf.size() ? placeOf[int(number)] : -1;
  }
};

/** A mesh with material names. */
struct NamedMesh {
  MeshNames names;
  /** One for each of its parts, in their order: neighbours never have the same name. A mesh with one part has it here, and
   * none in RenderMesh::parts. */
  struct Part {
    /** Into `names.names`, or -1. */
    int name = -1;
    /** In the mesh's own space. */
    double area = 0.0;
  };
  litestl::util::Vector<Part> parts;
  /** How many parts it would have, when they are more than kMaxMeshParts: `parts` is then empty. */
  uint32_t tooMany = 0;
};

/** The names of @p data's material numbers, without reading a triangle; none for a block that states none. An error is the
 * block's own, and leaves none pending. No error may be pending in the runtime. */
coredcc::Status geometryNames(coredcc::Context &ctx, coredcc::BlockHandle data, MeshNames *out);

/** What one readMesh() found. */
struct MeshFacts {
  /** Parts of the block it left out: faces that don't triangulate. */
  uint32_t skipped = 0;
  /** Whether `faces` and `uvNames` are known, which they are for a complex. */
  bool complex = false;
  FaceFacts faces;
  /** For each set asked for, whether the block has it. All true for a mesh without vertices, which lacks nothing. */
  litestl::util::Vector<bool> uvFound;
  /** The names of the block's own sets, when one asked for isn't among them. */
  litestl::util::Vector<litestl::util::string> uvNames;
  /** Null for a mesh without material names. */
  std::shared_ptr<const NamedMesh> named;
};

/**
 * Fills all of @p mesh but its id and version, bounds included, with the UV sets named @p uvSets, each name once.
 * RenderMesh::validate() accepts what it makes. The triangles are in the order of their material numbers, in parts by the
 * numbers' names. An error leaves @p mesh as it was: the block's own, or a size that the GPU has
 * no buffer for. No error may be pending in the runtime.
 */
/** Reads @p data's triangles and the UV sets named. The set "" is its active UV set, @p active, or with none the
 * bare role `uv`, which only a block with one unnamed set answers. Sets that come to one name are read once. @p smooth is the limit
 * for averaged normals in radians, 0 for the block's own (smooth_normals.h). */
coredcc::Status readMesh(coredcc::Context &ctx, coredcc::BlockHandle data, std::span<const litestl::util::string> uvSets,
                         const litestl::util::string &active, float smooth, RenderMesh *mesh, MeshFacts *facts);

/** What one readPrototype() found. */
struct PrototypeFacts {
  /** The material number of each of its parts, in their order. A mesh with one part has its number here, and none in
   * RenderMesh::parts. */
  litestl::util::Vector<uint32_t> numbers;
  /** How many parts it would have, when they are more than kMaxMeshParts: `numbers` is then empty, and so are the mesh's. */
  uint32_t tooMany = 0;
  /** As MeshFacts::uvFound. */
  litestl::util::Vector<bool> uvFound;
  uint32_t skipped = 0;
};

/**
 * readMesh() for the mesh of prototype @p prototype of @p instances, whose list is up to date. Its parts are by material
 * number: what a number means is said by the list, and differs between prototypes with one mesh.
 *
 * The faces are numbered from kMaxFaceNumber down (face n has kMaxFaceNumber - n), so that their numbers aren't those of faces
 * in the block's own mesh, which an object can show beside its copies.
 */
coredcc::Status readPrototype(coredcc::Context &ctx, const coredcc::InstanceBuffers &instances, int32_t prototype,
                              std::span<const litestl::util::string> uvSets, const litestl::util::string &active,
                              float smooth, RenderMesh *mesh, PrototypeFacts *facts);

/** WebGPU's own limit on a buffer, which forgedcc's device doesn't raise. */
inline constexpr uint64_t kMaxBufferBytes = uint64_t(256) << 20;

/** OutOfRange if a mesh of this size needs a buffer larger than kMaxBufferBytes. */
coredcc::Status fitsBuffers(uint64_t vertices, uint64_t indices);

} // namespace forgedcc::render::extract
