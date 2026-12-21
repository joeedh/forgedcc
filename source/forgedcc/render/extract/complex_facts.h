#pragma once

/** \file
 * What only UberTopo can say of a complex's mesh, beside coredcc's RenderGeometry (ubertopo/dcc/complex_render.h): a face's
 * path, the spaces the cut view needs, and what came of its UV sets. For a block of another kind each says that it knows
 * nothing. UberTopo's headers stay in the source file.
 */

#include "forgedcc/render/world.h"

#include "coredcc/lib/block.h"
#include "coredcc/lib/library.h"
#include "coredcc/props/ref.h"

#include <span>

namespace forgedcc::render::extract {

/** A pointer to the face that @p number means in the mesh of version @p version; null when the block has another version by
 * now, for no such face, and for a block that isn't a complex. */
coredcc::StableRef faceRef(const coredcc::Library &lib, coredcc::BlockHandle data, double version, uint32_t number);

/** Fills @p mesh's `sides` and `spaces`, or sets `spacesLost`, from its `faces`. */
void readSpaces(const coredcc::Library &lib, coredcc::BlockHandle data, RenderMesh *mesh);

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
