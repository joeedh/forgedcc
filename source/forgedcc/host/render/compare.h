#pragma once

/** \file
 * forgedcc::compareRenders (docs/renderer/readable-data.md): what changed
 * between two renders of one camera, on the CPU, from what the two results hold.
 *
 * - **A pixel changed** when its object, its face or its copy (RenderResult::instanceAt) is another one by name (not by
 *   number, so a copy whose place in its list changed is the same), its normal moved by more than 0.001 in some
 *   component, or its point moved along the surface's normal by more than 1/32 of the pixel's footprint (its width in the
 *   world at that depth): |Δdepth| × max(|cos θ|, 1/64) > footprint / 32, θ between the
 *   pixel's ray and the first render's normal. A face triangulated another way moves it by under 1/346 of a footprint
 *   (stage 3c's measurements), so it is the same; a move of less than 1/32 of a pixel isn't seen.
 * - **The keys of a generated object's repeated bodies aren't compared** (RenderResult::instanceIsBody). With one body more
 *   or less, all of its kind can change between copies and the object's own mesh, which nobody sees. Their faces' names
 *   tell the bodies apart. The keys of wires and of other copies are compared.
 * - **An edge that moved by a hair** isn't a change either: a pixel showing another face (or object, or copy) whose depth is
 *   within 1/32 of a footprint along the view, where each render's surface is one of the other's 8 neighbours.
 *   Another triangulation flips such pixels. So an edge between faces that meet at a shallow angle may move by up to
 *   a pixel unseen, where their depths there differ by less than that.
 * - **A pixel only shaded** has none of those changes, but another color in the picture. Such pixels are counted
 *   separately. They can appear anywhere in the picture, because the renderer refits the sun's shadow map when an object
 *   moves.
 * - **Both results need** ids, depth and normals; faces, with the copies, and the picture are compared when both have
 *   them, and one result with them and the other without is an error naming the setting.
 * - **Within one document:** objects are named by their blocks' ids, which differ between documents, so compare a
 *   document before and after an edit, not two documents.
 * - **The camera must be the same,** to the bit: set the second render's with useCameraOf(first). Sheets are refused.
 */

#include "forgedcc/host/render/result.h"

#include "coredcc/base/status.h"

#include "litestl/binding/binding.h"
#include "litestl/util/string.h"
#include "litestl/util/vector.h"

namespace forgedcc {

/** What changed from one render to another (compareRenders). A failed comparison has only its status. */
struct RenderDifference {
  coredcc::Status status;
  /** No pixel's object, face, depth or normal changed. Shaded pixels don't count. */
  bool same = false;
  /** The pixels whose object, face, depth or normal changed. */
  int32_t changedPixels = 0;
  /** Their bounds in pixels from the top left, inclusive; all −1 when none changed. */
  int32_t left = -1;
  int32_t top = -1;
  int32_t right = -1;
  int32_t bottom = -1;
  /** The pixels where only the picture's color changed; 0 when the results have no picture. */
  int32_t shadedPixels = 0;

  /** The objects at the changed pixels, in either render, as pointer text, sorted. */
  litestl::util::Vector<litestl::util::string> objects() const
  {
    return objectList;
  }
  /** The faces at the changed pixels, in either render, as faceAt gives them, sorted; empty without faces. */
  litestl::util::Vector<litestl::util::string> faces() const
  {
    return faceList;
  }
  /** Writes a PNG: the later picture in grey, changed pixels in orange, pixels only shaded in blue. It needs the
   * pictures. */
  coredcc::Status writePicture(const litestl::util::string &path) const;

  /* Not for scripts: the lists, and what writePicture draws (the later picture, and 0 / 1 changed / 2 shaded a
   * pixel). */
  litestl::util::Vector<litestl::util::string> objectList;
  litestl::util::Vector<litestl::util::string> faceList;
  int32_t width = 0;
  int32_t height = 0;
  litestl::util::Vector<uint32_t> picture;
  litestl::util::Vector<uint8_t> kinds;

  static const litestl::binding::types::Struct<RenderDifference> *defineBindings();
};

/** What changed from @p before to @p after: both rendered with one camera, neither a sheet. */
RenderDifference compareRenders(const RenderResult &before, const RenderResult &after);

} // namespace forgedcc
