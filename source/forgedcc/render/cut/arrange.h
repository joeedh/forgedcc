#pragma once

/** \file
 * The segments of one or more sections as one triangulation, whose cells the segments divide (docs/plans/
 * 2026-12-19-cut-view.md, "Steps", 5). UberTopo's geom/cdt triangulates, with exact predicates.
 *
 * Points stay doubles throughout: rounding them between rounds made near-copies cross for ever.
 */

#include "forgedcc/render/cut/closed.h"

#include "litestl/math/vector.h"
#include "litestl/util/vector.h"

#include <cstdint>
#include <span>

namespace forgedcc::render::cut {

using litestl::math::double2;

/** How often crossing segments are split before giving up. One round is usually enough. */
inline constexpr int kMaxRounds = 16;
/**
 * When segments still cross after so many rounds, a segment is from then on also split at points that are only near it: no further than kNear of how far all points
 * reach from the first one. A crossing near a segment's end is then that end, and no new point.
 *
 * A crossing's point is rounded, so the two halves of a segment bend a little there and can cross a neighbour that the whole
 * one didn't. With many segments that nearly lie on each other, as those of boxes that stand on one grid and are turned
 * together, each round then made twice as many crossings as the one before, without end. Split at one another's points they
 * become the same segments. kNear is far more than the rounding of doubles and far less than that of the meshes' floats.
 */
inline constexpr int kExactRounds = 4;
inline constexpr double kNear = 1e-12;
/**
 * arrange() gives up when one round would split walls more often than this, or when there would be more walls than this.
 * Thousands of outlines in nearly one spot cross each other so often that the memory for it all wouldn't be there.
 */
inline constexpr size_t kMaxSplits = size_t(1) << 20;
inline constexpr size_t kMaxWalls = size_t(4) << 20;

/** A segment of an object's section, in the plane's two coordinates. The solid is on the left of a → b. */
struct Piece {
  double2 a, b;
  /** The object, 0 and up. */
  int object = 0;
  /** How wide an overlap along it must be to count (overlap.h). 0 where overlaps aren't looked for. */
  double limit = 0.0;
  /** On its left (behind) and its right (in front). */
  WallSpaces spaces = {};
  /** Only its spaces count: it isn't in the closed mesh, or was dropped from it because it came before. */
  bool spacesOnly = false;
};

/** One object's segments between two points a < b, all those of one component together; or their spaces, all the same ones
 * together. A wall with spaces has left, right and part 0: where a solid is by its faces doesn't depend on it. */
struct Wall {
  uint32_t a = 0, b = 0;
  int object = 0;
  /** The component, numbered over all objects: parts that hang together at one point only are components of their own,
   * found before crossings are split. */
  int part = 0;
  /** How many segments have the solid on the left and on the right of a → b. */
  int left = 0, right = 0;
  double limit = 0.0;
  /** On the left of a → b (behind) and on its right, and how many segments have them. */
  WallSpaces spaces = {};
  int times = 0;
};

/** The walls between two points: `count` of them from `first`, and the cells on the left and right of a → b. */
struct Border {
  uint32_t a = 0, b = 0;
  uint32_t first = 0, count = 0;
  int left = 0, right = 0;
};

struct Arrangement {
  /** False when segments still crossed after kMaxRounds, there were too many crossings (kMaxSplits, kMaxWalls), or the
   * triangulator gave up. Nothing else is then set. */
  bool ok = true;
  int rounds = 0;
  int crossings = 0;
  /** How many pairs of boxes round borders were compared, in all rounds. */
  uint64_t compared = 0;
  /** The pieces' own ends come first, then the crossings. */
  litestl::util::Vector<double2> points;
  uint32_t givenPoints = 0;
  /** Two points for each piece: its a and b. */
  litestl::util::Vector<uint32_t> ends;
  litestl::util::Vector<Wall> walls;
  litestl::util::Vector<Border> borders;
  /** How many components there are. */
  int parts = 0;
  /** Three points per triangle, counter-clockwise, and each one's cell. The outer cell's triangles are included. */
  litestl::util::Vector<uint32_t> triangles;
  litestl::util::Vector<int> cellOf;
  int cells = 0;
  /** The cell that reaches to infinity. */
  int outer = -1;
};

/** The sweep that finds the crossings goes along the axis @p sweep, 0 or 1, or the faster one with -1. The result is the same
 * but for `compared`. */
Arrangement arrange(std::span<const Piece> pieces, int maxRounds = kMaxRounds, int sweep = -1);

/**
 * The order in which arrange() puts @p points into the triangulation, by their places. The triangulation is the same for
 * every order; only its time isn't.
 *
 * The points come in random rounds, each about twice as large as the one before, the first of about 16 points. Within a
 * round they follow a Morton curve, so that each lies near the last one. With one curve through all points nearly every new
 * point is outside or at the edge of what is there, and many triangles are replaced each time: 189 on average in long
 * ground with 2,000 poles, and 4 with the rounds. The same points give the same order.
 */
litestl::util::Vector<uint32_t> insertionOrder(std::span<const double2> points);

} // namespace forgedcc::render::cut
