#pragma once

/** \file
 * What only UberTopo can say of a mesh, beside coredcc's RenderGeometry: a face's path and the spaces the cut view needs, for
 * a complex (ubertopo/dcc/complex_render.h) and for what a procedural graph makes (ubertopo/dcc/proc/generated_faces.h),
 * what came of a complex's UV sets, and which of a graph's copies are wires and which are bodies. For a block of another kind each says that it knows
 * nothing. UberTopo's headers stay in the source file.
 */

#include "forgedcc/render/world.h"

#include "coredcc/lib/block.h"
#include "coredcc/lib/library.h"
#include "coredcc/props/ref.h"

#include <span>

namespace forgedcc::render::extract {

/** A pointer to the face that @p number means in the mesh of version @p version; null when the block has another version by
 * now, for no such face, and for a block that is neither a complex nor a generated one. Null too for a generated face whose
 * key other faces have. */
coredcc::StableRef faceRef(const coredcc::Library &lib, coredcc::BlockHandle data, double version, uint32_t number);

/** The same for what a generated block shows now. Null for a block of another kind. */
coredcc::StableRef shownFaceRef(const coredcc::Library &lib, coredcc::BlockHandle block, uint32_t number);

/** Fills @p mesh's `sides` and `spaces`, or sets `spacesLost`, from its `faces`. It goes through every face: the extractor
 * calls it once for each version of a block. */
void readSpaces(const coredcc::Library &lib, coredcc::BlockHandle data, RenderMesh *mesh);

/** Whether the copies that @p block lists are fastened to its mesh (RenderPlacements::attached). Those of a generated block
 * are: they are wires, which end in its bodies, and bodies that would else be in the mesh. */
bool copiesAreAttached(const coredcc::Library &lib, coredcc::BlockHandle block);

/** Whether the copy @p place of the list that @p block gives is a body of a generated block, which would be in the block's
 * mesh if it weren't listed. False for a wire, and for the copies of other blocks. */
bool copyIsBody(const coredcc::Library &lib, coredcc::BlockHandle block, uint32_t place);

/** The number that the first face of such a body has in the block's mesh. Its other faces follow, in the order of its
 * prototype's. UINT32_MAX for what isn't a body. */
uint32_t firstFaceOfCopy(const coredcc::Library &lib, coredcc::BlockHandle block, uint32_t place);

/** What a complex's mesh holds of its faces. */
struct FaceFacts {
  /** Faces drawn, and those of them without a number, since theirs is past kMaxFaceNumber. */
  uint32_t drawn = 0;
  uint32_t unnumbered = 0;
  struct Uvs {
    /** Faces drawn with 0, 0 all over: with a corner that has no UV, and with points that aren't all corners. */
    uint32_t unset = 0;
    uint32_t inner = 0;
  };
  /** For each set asked for. */
  litestl::util::Vector<Uvs> uvs;
};
/** False for a block that isn't a complex. */
bool readFaceFacts(const coredcc::Library &lib, coredcc::BlockHandle data, std::span<const litestl::util::string> uvSets,
                   FaceFacts *out);

/** The names of a complex's UV sets into @p out; false for another kind of block. */
bool readUvNames(const coredcc::Library &lib, coredcc::BlockHandle data, litestl::util::Vector<litestl::util::string> *out);

} // namespace forgedcc::render::extract
