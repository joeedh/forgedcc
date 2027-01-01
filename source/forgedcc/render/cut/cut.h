#pragma once

/** \file
 * Cutting a render world by a plane (docs/plans/2026-12-19-cut-view.md): the part on the plane's side is left out, and
 * closed solids get a face where they are cut. On the CPU, with no GPU and no change to the world.
 *
 * WorldCut keeps what it made, by the source mesh, its version and the plane in the mesh's frame. The same call again
 * makes no mesh and gives the same ids, so nothing is uploaded again. What a call doesn't use is dropped.
 *
 * A cut object's faces are separate meshes in the object's own frame, so each is drawn with the object's matrix. The
 * copies that an object draws (RenderObject::placements) are cut each as an object of its own is, and drawn by lists that
 * the cut makes (copies.h).
 */

#include "forgedcc/render/cut/copies.h"
#include "forgedcc/render/cut/key_table.h"
#include "forgedcc/render/cut/overlap.h"

namespace forgedcc::render::cut {

enum class CutState : int32_t {
  /** RenderObject::visible is false: not looked at. Or it draws nothing. */
  Hidden,
  /** Wholly on the kept side: drawn with its own mesh. */
  Whole,
  /** Wholly on the side left out. */
  LeftOut,
  /** The plane goes through its mesh, or through one of its copies. */
  Cut,
  /** The plane cuts no part of the object, but it removes some of what the object draws and keeps the rest. */
  Parted,
};

/** One mesh that the plane goes through: an object's own, or a copy. Mesh ids are WorldCut's; 0 is none. */
struct CutPiece {
  /** The part that is kept. */
  uint64_t mesh = 0;
  /** The cut face, without what is shared with other pieces. 0 when nothing is filled, or all of it is shared. */
  uint64_t face = 0;
  /** The whole cut face's area in the world, with what is shared with other objects. What an earlier piece of the same
   * object has too isn't in it: the object's own mesh comes first, and then its copies as they are in the document's list.
   * With overlapsUnknown it is in it. */
  double area = 0.0;
  /** It is cut where it isn't a closed solid, and isn't filled there. */
  bool open = false;
  /** A space of the mesh isn't closed where it is cut, as a wall is missing, so what is filled may be wrong there. */
  bool wallLost = false;
  /** RenderMesh::spacesLost. */
  bool spacesLost = false;
  /** Its section's segments still crossed after the last round, so it isn't filled. */
  bool crossing = false;
  /** It meets other cut faces, but they couldn't be triangulated together, or there are too many in one spot: overlaps may
   * be missing. */
  bool overlapsUnknown = false;
};

/** What the cut did to one object. `mesh` and `face` are of its own mesh. The area is that of its mesh and its copies
 * together, and what several of them share counts once. Each of the flags is set when it is for one of them. */
struct CutObject : CutPiece {
  /** Of its mesh and its copies together, and of its mesh alone: Hidden without one, or when it has no triangles. */
  CutState state = CutState::Whole;
  CutState own = CutState::Whole;
  /** The placements to draw it with: its own when all copies are kept as they are, else a list in WorldCut::copies, or 0
   * when none is kept. */
  uint64_t placements = 0;
  /** The placements of its copies' cut faces, in WorldCut::copies, or 0. A group's `firstMaterial` is the place of the
   * copy's group in the object's own placements. */
  uint64_t faces = 0;
  /** How many of its copies in the plane are left out because of CutLimits. Its area is then 0, as part of it is missing,
   * and its overlaps are only those of the copies that are cut. */
  uint32_t tooMany = 0;
};

/** A copy that is cut. */
struct CutCopy : CutPiece {
  int object = 0;
  /** Its places in RenderPlacements::places and `clumps` of the object's own list, and what `places` has there. */
  uint32_t row = 0;
  uint32_t clump = 0;
  uint32_t place = 0;
};

/** One of an object's pieces: its own mesh, with `copy` -1, or a row of CutResult::copies. */
struct CutPlace {
  int object = 0;
  int copy = -1;
};

/** The overlaps of which an object is the first: one mesh in its frame, for those of its own mesh, and placements for
 * those of its copies, each with the copy that is the first in the document's list. Either can be 0. */
struct CutShared {
  int object = 0;
  uint64_t mesh = 0;
  uint64_t placements = 0;
};

struct CutResult {
  /** One for each of the world's objects, in their order. */
  litestl::util::Vector<CutObject> objects;
  /** The copies that are cut, by object and then by row. */
  litestl::util::Vector<CutCopy> copies;
  /** How many copies the plane may cross, by their meshes' boxes, also those that are too many. */
  uint32_t copiesInPlane = 0;
  /** Copies are left out because of CutLimits::triangles, not of CutLimits::copies. */
  bool tooManyTriangles = false;
  /** By their places in the world's objects, in ascending order, with the area of what both fill. When copies of one object
   * overlap, or a copy and its object's own mesh, both numbers are that object's, and the area is that of what two or more
   * of them fill. Copies that are attached to that mesh overlap neither it nor each other (overlap.h). */
  litestl::util::Vector<Overlap> overlaps;
  litestl::util::Vector<CutShared> shared;
  /** Meshes made by this call; 0 when all were kept from the last one. */
  int made = 0;
};

class WorldCut {
public:
  WorldCut() = default;
  WorldCut(const WorldCut &) = delete;
  WorldCut &operator=(const WorldCut &) = delete;

  /**
   * Cuts the visible objects of @p world. An error when the plane isn't valid (planeThrough), or an object's mesh, its
   * placements or one of their meshes is missing, or its matrix isn't finite; what was kept is then unchanged.
   */
  coredcc::Status cut(const RenderWorld &world, const CutPlane &plane, CutResult *out);

  /**
   * The meshes the last result names, and whole cut faces that were split since. A caller may move them into a world to
   * draw them, but must put them back, in any order, before the next call. Their ids have the top bit set.
   */
  litestl::util::Vector<RenderMesh> meshes;
  /** The lists that the last result names. */
  CutLists copies;
  /** By id, or null. */
  const RenderMesh *find(uint64_t id) const;
  /** For tests: a lower limit needs fewer copies to reach it. */
  CutLimits limits;
  /** Drops everything. */
  void clear();

private:
  /* A source mesh's closed part. */
  struct Source {
    uint64_t mesh = 0, version = 0;
    double tolerance = 0.0, error = 0.0;
    ClosedMesh closed;
    bool used = true;
  };
  /* A source cut by a plane in its frame. */
  struct Clipped {
    KeyTable<7>::Key key = {};
    int source = -1;
    CutPlane plane;
    PlaneSide side = PlaneSide::Crossing;
    uint64_t mesh = 0, face = 0;
    Section section;
    bool open = false, wallLost = false, crossing = false, used = true;
  };
  /* A piece with a cut face. */
  struct Filled {
    CutPlace place;
    int clipped = -1;
    Mat4d world;
    double placeError = 0.0;
    bool attached = false;
  };
  /* What counts towards the limits, so far. */
  struct Taken {
    uint32_t copies = 0;
    uint64_t triangles = 0;
    bool full = false;
    litestl::util::Vector<uint8_t> counted; /* by place in clipped_ */
  };
  /* An object's copies, while they are cut. */
  struct Listed {
    int object = 0;
    const RenderPlacements *list = nullptr;
    CopySides sides;
  };
  struct Member {
    CutPlace place;
    uint64_t face = 0;
    Mat4d world;
    bool attached = false;
  };
  struct Named {
    int place = 0; /* in the group */
    uint64_t mesh = 0;
  };
  struct SharedFace {
    CutPlace place;
    uint64_t mesh = 0;
  };
  /* Pieces whose faces meet, triangulated together. */
  struct Group {
    CutPlane plane;
    litestl::util::Vector<Member> members;
    bool ok = true;
    litestl::util::Vector<Overlap> overlaps; /* by place in the group, of the first piece of each object */
    litestl::util::Vector<double> repeated;  /* GroupFaces::repeated */
    litestl::util::Vector<Named> faces, shared;
    bool used = true;
  };

  /* Where each is in its list, by key: places_.meshes by id, .sources by mesh and version, .clipped by Clipped::key. Made
   * again by each call. A key's number in its table is its place. */
  struct Places {
    KeyTable<1> meshes;
    KeyTable<1> world; /* the ids of the world's own meshes, which no mesh made here may take */
    KeyTable<2> sources;
    KeyTable<7> clipped;
  } places_;

  uint64_t lastId_ = uint64_t(1) << 63;
  litestl::util::Vector<Source> sources_;
  litestl::util::Vector<Clipped> clipped_;
  litestl::util::Vector<Group> groups_;
  /* Which faces met in the last call, by place in its members. */
  struct {
    CutPlane plane;
    litestl::util::Vector<Member> members;
    litestl::util::Vector<litestl::util::Vector<int>> places;
  } met_;

  /* find(), through places_: for use within a call. */
  const RenderMesh *kept(uint64_t id) const;
  uint64_t keep(RenderMesh &&mesh, CutResult *out);
  int sourceOf(const RenderMesh &mesh);
  int clip(const RenderMesh &mesh, const CutPlane &local, bool flat, CutResult *out);
  CutPiece pieceOf(const Clipped &c, const RenderMesh &mesh, const Mat4d &world, const CutPlane &plane) const;
  void cutCopies(const RenderObject &o, const MeshIndex &index, const CutPlane &plane, Listed *listed, Taken *taken,
                 litestl::util::Vector<Filled> *filled, CutResult *out);
  void shareFaces(const CutPlane &plane, const litestl::util::Vector<Filled> &filled,
                  litestl::util::Vector<SharedFace> *shared, CutResult *out);
  void listCopies(const RenderWorld &world, const MeshIndex &index, const litestl::util::Vector<Listed> &listed,
                  const litestl::util::Vector<SharedFace> &shared, CutResult *out);
  static bool same(const litestl::util::Vector<Member> &a, const litestl::util::Vector<Member> &b);
  const Group &groupFor(const CutPlane &plane, std::span<const FaceInput> inputs,
                        const litestl::util::Vector<Member> &members, CutResult *out);
  void dropUnused();
};

} // namespace forgedcc::render::cut
