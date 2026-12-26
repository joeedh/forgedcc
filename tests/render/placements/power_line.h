#pragma once

/* A power line made by hand, like the one that UberTopo's generator will make (docs/plans/2026-12-25-draw-instances.md,
 * section 1): poles in rows on uneven ground, 40 m apart, with four wires from each to the next.
 *
 * - In parts, a pole is 5 copies of 3 meshes: a post, two arms and two braces, one of them mirrored.
 * - Whole, it is one copy of a mesh with three materials, and every third pole is mirrored.
 * - A span's wires hang by the ground at its two ends, so nearly every span has three meshes of its own: the upper two
 *   wires share one. 1,000 poles in parts are 8,996 copies of about 3,000 meshes. */

#include "copies.h"

namespace copies {

struct PowerLine {
  CopyModel model;
  /* The first copy of each pole and each span, and how many there are of each. */
  std::vector<int> poleAt, spanAt;
  int poleCopies = 0, spanCopies = 0;
};

/* The meshes get the ids from 1000 on. */
PowerLine powerLine(int poles, bool whole);

/* Moves pole @p pole sideways by @p by, with meshes of their own, from the id @p firstId on, for its two spans. */
void movePole(PowerLine *line, int pole, double by, uint64_t firstId);

/* The ground, as mesh @p id, under that many poles. */
RenderMesh powerLineGround(uint64_t id, int poles);

/* A world with the ground (id 1), a sky and a sun; the camera sees the whole of it. */
RenderWorld powerLineWorld(int poles, bool shadowed, uint32_t width, uint32_t height);

} // namespace copies
