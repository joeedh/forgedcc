#pragma once

/** \file
 * What the cut does to an object's copies (RenderPlacements; docs/renderer/copies.md). No GPU.
 *
 * - Copies on one side of the plane are kept or left out. Whole clumps are decided by their boxes, and only in those that
 *   the plane may cross is each copy looked at.
 * - A copy that the plane crosses is clipped and filled as an object's mesh is (cut.h).
 * - The object is then drawn with a list that has the kept copies in their old groups and clumps, and each cut copy as a
 *   group and a clump of its own. Its filled face is in a second list, and what it shares with other faces in a third.
 * - Every copy in these lists keeps its place in the block's list (RenderPlacements::places and `source`), so its key can
 *   be found.
 */

#include "forgedcc/render/cut/clip.h"
#include "forgedcc/render/cut/key_table.h"

#include <span>

namespace forgedcc::render::cut {

/** The most copies that one cut goes through, and the most triangles that what it leaves of them may have. The first is about
 * what WARP draws within 10 s (docs/renderer/copies.md has the measurements), the second bounds the memory. */
inline constexpr uint32_t kMaxCutCopies = 20480;
inline constexpr uint64_t kMaxCutTriangles = 8'000'000;

/**
 * Where a cut stops cutting copies. They are counted object after object, and in an object as they are in the document's
 * list. From the first that is too many on, those in the plane are left out, and CutObject::tooMany says how many.
 */
struct CutLimits {
  uint32_t copies = kMaxCutCopies;
  /** Of the kept parts and the filled faces. Copies that are cut alike share one piece, which counts once. The piece that
   * reaches the limit is still cut. Objects' own meshes don't count. */
  uint64_t triangles = kMaxCutTriangles;
};

/** A copy whose mesh's box the plane crosses. */
struct CrossedCopy {
  /** Its place in RenderPlacements::places, and its clump's. */
  uint32_t row = 0;
  uint32_t clump = 0;
  const RenderMesh *mesh = nullptr;
  Mat4d world;
  /** The plane in the mesh's frame. */
  CutPlane plane;
};

struct CopySides {
  /** A PlaneSide for each row. */
  litestl::util::Vector<uint8_t> rows;
  /** The rows that are Crossing, in ascending order. */
  litestl::util::Vector<CrossedCopy> crossing;
};

/** Where the copies of @p list are. @p object is its object's matrix. The world of @p index must have all of its meshes. */
CopySides sidesOf(const RenderPlacements &list, const Mat4d &object, const CutPlane &plane, const MeshIndex &index);

/** How far off the place of the copy in @p row of @p clump can be, in the space of its list, as the list's numbers are
 * floats: 4 float steps of its largest distance from RenderPlacements::origin along an axis. */
double placeError(const RenderPlacements &list, const RenderPlacements::Clump &clump, uint32_t row);

/** A copy drawn with a mesh of its own. */
struct CopyMesh {
  uint32_t row = 0;
  uint32_t clump = 0;
  const RenderMesh *mesh = nullptr;
};

/**
 * The copies of @p list whose side in @p rows is Kept, and then those of @p cut. The groups of @p list keep their places,
 * and each cut copy has one of its own after them, with the materials of its old one.
 */
RenderPlacements shortened(const RenderPlacements &list, std::span<const uint8_t> rows, std::span<const CopyMesh> cut,
                           const MeshIndex &index);

/** The copies @p faces of @p list alone, each a group of its own. Group::firstMaterial is the place of the copy's group in
 * @p list, so that a caller can give the faces a material for each of those groups. */
RenderPlacements singled(const RenderPlacements &list, std::span<const CopyMesh> faces);

/**
 * The lists that a cut made, kept for the next one. Each belongs to an object and has the same id from cut to cut. Its
 * version changes when its copies do, and its meshVersion when only their meshes do; no version is used twice.
 */
class CutLists {
public:
  enum Kind : uint32_t { kCopies, kFaces, kShared };

  /** A caller may move them into a world to draw them, but must put them back in the same order before the next cut. */
  litestl::util::Vector<RenderPlacements> lists;

  /** Starts a cut of @p world: until end(), no list is in use. */
  void begin(const RenderWorld &world);
  /** The id of the list of kind @p kind for the object with the id @p object, which has the copies of @p made. */
  uint64_t keep(uint32_t object, Kind kind, RenderPlacements &&made);
  /** Drops the lists that aren't in use. */
  void end();
  void clear();

private:
  struct Owner {
    uint32_t object = 0;
    Kind kind = kCopies;
    bool used = false;
  };
  /* By place in `lists`. */
  litestl::util::Vector<Owner> owners_;
  /* While a cut is made: where each owner's list is, and the ids that the world's own lists have. */
  KeyTable<2> places_;
  KeyTable<1> taken_;
  uint64_t lastId_ = uint64_t(1) << 63;
  uint64_t lastVersion_ = 0;

  uint64_t freshId();
};

} // namespace forgedcc::render::cut
