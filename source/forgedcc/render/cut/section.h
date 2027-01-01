#pragma once

/** \file
 * One mesh's section by a plane, and its cut face (docs/plans/2026-12-19-cut-view.md, "Steps", 4 and 5), in the mesh's
 * own frame.
 */

#include "forgedcc/render/cut/cells.h"
#include "forgedcc/render/cut/closed.h"
#include "forgedcc/render/cut/key_table.h"

#include <functional>

namespace forgedcc::render::cut {

/** Where the plane cuts one triangle. The solid is on the left of a → b, seen from where the plane's normal points to. */
struct Segment {
  float3 a, b;
  /** The triangle's, not unit length. */
  double3 normal;
  WallSpaces spaces = {};
  /** Piece::spacesOnly. */
  bool spacesOnly = false;
};

struct Section {
  litestl::util::Vector<Segment> segments;
  /** Whether the plane also cuts triangles that were peeled off as open and aren't known to be between two spaces. */
  bool cutsOpen = false;
  /** Whether those make a ring by themselves: a box without its lid, cut below the rim. */
  bool openRing = false;
};

Section traceSection(const ClosedMesh &mesh, const CutPlane &plane, double tolerance);

/** An OutsideTest for one mesh, whose plane coordinates @p toFrame turns into points of the mesh's frame. */
OutsideTest outsideOf(const ClosedMesh &mesh, const CutPlane &plane, std::function<double3(const double2 &)> toFrame);

/** Triangles with one normal, built corner by corner. Its cost depends only on the face's own corners, whatever their
 * numbers are: the faces of a group number theirs together. */
class FaceBuilder {
public:
  /** @p corners: about how many there will be. */
  FaceBuilder(RenderMesh *out, const double3 &normal, size_t corners);
  /** Returns the vertex of corner @p key, adding it at @p point on the first call. */
  uint32_t corner(uint32_t key, const std::function<float3()> &point);
  /** Triangles with two corners at one vertex are left out. */
  void triangle(uint32_t a, uint32_t b, uint32_t c);

private:
  RenderMesh *out_;
  float3 normal_;
  uint32_t first_;
  /* The corners' numbers, in the order of their vertices from first_ on. */
  KeyTable<1> corners_;
};

struct FillNotes {
  /** Nothing is filled, but only because of what is known of the mesh's spaces. */
  bool emptied = false;
  /** A space isn't closed along the section (CellOwners::lost). */
  bool lost = false;
};

/**
 * The cut face in @p out, empty when nothing is filled: its corners have the bits of the section's, and it faces where
 * the plane's normal points to, in the mesh's frame: the renderer turns the triangles of a mirrored object itself.
 * False when segments still crossed after the last round.
 */
bool fillSection(const Section &section, const ClosedMesh &mesh, const CutPlane &plane, RenderMesh *out,
                 FillNotes *notes = nullptr);

} // namespace forgedcc::render::cut
