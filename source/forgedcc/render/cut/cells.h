#pragma once

/** \file
 * Which objects fill each cell of an arrangement (docs/plans/2026-12-19-cut-view.md, "Which cells are solid").
 *
 * Each component changes a count on crossing its walls:
 * - balanced (as many segments go into every point as out of it): by the way the walls face;
 * - uneven (a wall shared between two cells, or a face turned over): by one on going inside the outline round the whole
 *   component. So everything it encloses counts as one solid, except what is open to the outside.
 * An object fills a cell when its sum there is above 0. If all its components are balanced and it is inside out as a
 * whole, its signs are turned round first.
 *
 * In a marked object (RenderMesh::spaces) the walls also count how often each space holds a cell:
 * - The object fills the cell when a solid space holds it, or when an unknown one does and the rule above fills it. Each
 *   space is counted alone: of two solids that cross, UberTopo may take one to be inside the other, and their sum would be
 *   0 outside that one.
 * - An empty space that holds the cell too doesn't change that: a beam through a room is filled. So a room that UberTopo
 *   took to be inside a solid that it only crosses is filled, as the walls round it then seem to hold it. The counts are
 *   the same as the beam's.
 * - A space that isn't closed along the section lost a wall. It is left out, and where no other space holds a cell, the
 *   rule above decides.
 *
 * The counts are carried from cell to cell, so a cell costs only as much as the objects that reach it.
 */

#include "forgedcc/render/cut/arrange.h"

#include <functional>

namespace forgedcc::render::cut {

/** ownersOf() gives up when the cells together would have more objects than this: of thousands in nearly one spot, each cell
 * has most. */
inline constexpr size_t kMaxOwners = size_t(32) << 20;

/** Cells and the objects in each: of(c), in ascending order. */
struct CellOwners {
  /** False when there would be more than kMaxOwners. Nothing else is then set. */
  bool ok = true;
  litestl::util::Vector<int> objects;
  /** For each cell, where its run begins in `objects`; one more entry ends the last. */
  litestl::util::Vector<uint32_t> first;
  /** By object: 1 when one of its spaces isn't closed along the section. */
  litestl::util::Vector<uint8_t> lost;

  std::span<const int> of(int cell) const
  {
    return std::span<const int>(objects.data() + first[cell], first[cell + 1] - first[cell]);
  }
};

/** Sets a 1 for each point of the plane from which a ray meets nothing of the object (openToOutside, closed.h). */
using OutsideTest =
    std::function<void(int object, std::span<const double2> points, litestl::util::Vector<uint8_t> *open)>;

/** @p arrangement must be ok. @p marked: empty, or 1 for each marked object. */
CellOwners ownersOf(const Arrangement &arrangement, int objects, const OutsideTest &outside,
                    std::span<const uint8_t> marked = {});

} // namespace forgedcc::render::cut
