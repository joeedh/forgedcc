#pragma once

/** \file
 * The components of sections, before their crossings are split (docs/plans/2026-12-19-cut-view.md, "Which cells are
 * solid"). Two walls of an object share one when a ring of its walls goes through both: a graph's biconnected blocks.
 */

#include "forgedcc/render/cut/arrange.h"

namespace forgedcc::render::cut {

/** Sets `part` of each of @p walls without spaces, which are merged: at most one between two points for an object. Returns how many there are. */
int splitIntoParts(litestl::util::Vector<Wall> *walls);

} // namespace forgedcc::render::cut
