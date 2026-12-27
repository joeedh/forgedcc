#pragma once

/** \file
 * Overlaps between the cut faces of objects (docs/plans/2026-12-19-cut-view.md, "Overlaps").
 *
 * Objects whose cut faces meet are triangulated again together, in the world, so that no two faces lie on top of each
 * other: a cell of one object is that object's face, and a cell of two or more is an overlap.
 *
 * An overlap counts when the largest circle in one of its triangles is wider than the meshes' floats can be off:
 * 8 float steps of the mesh's largest coordinate, times the matrix's scale, over the sine of the angle between the cut
 * triangle and the plane. For a copy the error of its place is added. Narrower ones belong to the first object, and the
 * faces stay as they were if all are.
 *
 * What an attached copy (RenderPlacements::attached) shares with the mesh of its own object, or with another copy of that
 * object, isn't an overlap: two wires that start at one connector meet there, and an insulator stands on its arm. It belongs to the first of them, however wide
 * it is.
 *
 * Each cell counts once for a pair of objects, however many of their pieces fill it, and once for an object that overlaps
 * itself. GroupFaces::repeated is what an object's pieces have in common, so that its own area can count that once too.
 */

#include "forgedcc/render/cut/section.h"

namespace forgedcc::render::cut {

/** An object with a cut face. What it points to must stay while it is used. */
struct FaceInput {
  /** Its number in the result; the lower one of an overlap is its first. */
  int object = 0;
  Mat4d world;
  /** The plane in the mesh's frame. */
  CutPlane plane;
  const Section *section = nullptr;
  const ClosedMesh *closed = nullptr;
  const RenderMesh *face = nullptr;
  /** 8 float steps of the mesh's largest coordinate, in its frame. */
  double error = 0.0;
  /** How far off its matrix may place it, in the world: a copy's comes from floats, an object's doesn't. */
  double placeError = 0.0;
  /** The object that it is a piece of, and whether it is a copy that is attached to that object's mesh. The pieces of one
   * body follow each other, its own mesh first and then its copies as they are in the document. */
  int body = -1;
  bool attached = false;
};

/** splitOverlaps() gives up when more pairs of objects than this overlap, or when the pairs in each cell together are more
 * than kMaxPairsInCells. */
inline constexpr size_t kMaxPairs = size_t(8) << 20;
inline constexpr size_t kMaxPairsInCells = size_t(1024) << 20;

/** Two objects whose cut faces overlap, first <= second, and the overlap's area in the world. Both are the same when two
 * pieces of one body overlap. */
struct Overlap {
  int first = 0;
  int second = 0;
  double area = 0.0;
};

/** A face made by triangulating a group together, in the frame of its object. */
struct SplitFace {
  int object = 0;
  RenderMesh mesh;
};

struct GroupFaces {
  /** False when segments still crossed after the last round, or there is too much of something (kMaxPairs, kMaxOwners,
   * kMaxSplits): the overlaps aren't known. */
  bool ok = true;
  /** By body: the pieces of one count as its first in the group. The area is that of the cells that both fill. */
  litestl::util::Vector<Overlap> overlaps;
  /** By place in the group: how much of its cut face an earlier piece of its body fills too, attached or not. In the world,
   * and without what is too narrow to count. */
  litestl::util::Vector<double> repeated;
  /** The faces of the objects that share a cell, without the overlaps. One with no triangles has nothing of its own left. */
  litestl::util::Vector<SplitFace> faces;
  /** The overlaps' faces, one for each first object. */
  litestl::util::Vector<SplitFace> shared;
};

/** The length of the longest column of @p m's upper 3×3: how much it can lengthen an axis. */
double largestColumn(const Mat4d &m);

/** Groups of @p faces that meet, by their places in it; each group has two or more, in ascending order. @p compared, when it
 * is given, gets how many pairs of the faces' boxes were compared. */
litestl::util::Vector<litestl::util::Vector<int>> facesThatMeet(std::span<const FaceInput> faces, const CutPlane &plane,
                                                                uint64_t *compared = nullptr);

/** One group's faces split at their overlaps. @p group in ascending order of object. */
GroupFaces splitOverlaps(std::span<const FaceInput> group, const CutPlane &plane);

} // namespace forgedcc::render::cut
