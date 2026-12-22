#pragma once

/** \file
 * A data block's triangles as a RenderMesh, through coredcc's RenderGeometry (docs/plans/2026-12-21-render-geometry-source.md):
 * UberTopo's complex, and any other native block that has the capability.
 */

#include "forgedcc/render/extract/complex_facts.h"
#include "forgedcc/render/world.h"

#include "coredcc/api/context.h"
#include "coredcc/lib/block.h"

#include <optional>
#include <span>

namespace forgedcc::render::extract {

/** The version of @p data's render geometry: another number means that it may have changed. None if the block has none, so
 * that one query answers both. */
std::optional<double> geometryVersion(const coredcc::Library &lib, coredcc::BlockHandle data);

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
};

/**
 * Fills all of @p mesh but its id and version, bounds included, with the UV sets named @p uvSets, each name once.
 * RenderMesh::validate() accepts what it makes. An error leaves @p mesh as it was: the block's own, or a size that the GPU has
 * no buffer for. No error may be pending in the runtime.
 */
/** Reads @p data's triangles and the UV sets named. The set "" is its active UV set, @p active, or with none the
 * bare role `uv`, which only a block with one unnamed set answers. Sets that come to one name are read once. */
coredcc::Status readMesh(coredcc::Context &ctx, coredcc::BlockHandle data, std::span<const litestl::util::string> uvSets,
                         const litestl::util::string &active, RenderMesh *mesh, MeshFacts *facts);

/** WebGPU's own limit on a buffer, which forgedcc's device doesn't raise. */
inline constexpr uint64_t kMaxBufferBytes = uint64_t(256) << 20;

/** OutOfRange if a mesh of this size needs a buffer larger than kMaxBufferBytes. */
coredcc::Status fitsBuffers(uint64_t vertices, uint64_t indices);

} // namespace forgedcc::render::extract
