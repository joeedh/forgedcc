#include "forgedcc/render/cut/cut.h"

#include "forgedcc/render/view.h"

#include "litestl/util/map.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>

namespace forgedcc::render::cut {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Map;
using litestl::util::Vector;

namespace {

double3 wide(const float3 &p)
{
  return double3(p[0], p[1], p[2]);
}

double determinantOf(const Mat4d &m)
{
  return m.direction({1, 0, 0}).cross(m.direction({0, 1, 0})).dot(m.direction({0, 0, 1}));
}

bool sameMatrix(const Mat4d &a, const Mat4d &b)
{
  for (int i = 0; i < 16; i++) {
    if (a.m[i] != b.m[i]) {
      return false;
    }
  }
  return true;
}

bool samePlane(const CutPlane &a, const CutPlane &b)
{
  return a.normal[0] == b.normal[0] && a.normal[1] == b.normal[1] && a.normal[2] == b.normal[2] &&
         a.distance == b.distance;
}

/* A cut face's area once it is in the world, seen from @p normal; a matrix that mirrors turns its triangles round. */
double worldArea(const RenderMesh &mesh, const Mat4d &world, const double3 &normal)
{
  double twice = 0.0;
  for (int t = 0; t < int(mesh.indices.size()); t += 3) {
    const double3 a = wide(mesh.position(mesh.indices[t]));
    const double3 b = world.direction(wide(mesh.position(mesh.indices[t + 1])) - a);
    const double3 c = world.direction(wide(mesh.position(mesh.indices[t + 2])) - a);
    twice += b.cross(c).dot(normal);
  }
  return mirrors(world) ? -0.5 * twice : 0.5 * twice;
}

/* Whether the world has every mesh that @p o draws. */
bool hasMeshes(const MeshIndex &index, const RenderObject &o)
{
  if ((o.mesh != 0 || o.placements == 0) && index.find(o.mesh) == nullptr) {
    return false;
  }
  const RenderPlacements *list = index.placements(o.placements);
  bool all = o.placements == 0 || list != nullptr;
  for (int g = 0; all && list != nullptr && g < int(list->groups.size()); g++) {
    all = index.find(list->groups[g].mesh) != nullptr;
  }
  return all;
}

/* Keeps the entries that were used, in their order. */
template <typename T> void dropUnusedOf(Vector<T> *v)
{
  Vector<T> kept;
  for (T &x : *v) {
    if (x.used) {
      kept.append(static_cast<T &&>(x));
    }
  }
  *v = static_cast<Vector<T> &&>(kept);
}

} // namespace

const RenderMesh *WorldCut::find(uint64_t id) const
{
  for (const RenderMesh &m : meshes) {
    if (m.id == id) {
      return &m;
    }
  }
  return nullptr;
}

const RenderMesh *WorldCut::kept(uint64_t id) const
{
  const uint32_t i = places_.meshes.lookup({{id}});
  return i == kNoIndex ? nullptr : &meshes[int(i)];
}

void WorldCut::clear()
{
  places_ = Places();
  meshes.clear();
  sources_.clear();
  clipped_.clear();
  groups_.clear();
  met_ = {};
  copies.clear();
}

uint64_t WorldCut::keep(RenderMesh &&mesh, CutResult *out)
{
  do {
    lastId_++;
  } while (places_.world.lookup({{lastId_}}) != kNoIndex); /* a source's id can be a hash */
  mesh.id = lastId_;
  mesh.version = 1;
  places_.meshes.add({{lastId_}});
  meshes.append(static_cast<RenderMesh &&>(mesh));
  out->made++;
  return lastId_;
}

int WorldCut::sourceOf(const RenderMesh &mesh)
{
  const uint32_t at = places_.sources.add({{mesh.id, mesh.version}});
  if (at < uint32_t(sources_.size())) {
    sources_[int(at)].used = true;
    return int(at);
  }
  Source s;
  s.mesh = mesh.id;
  s.version = mesh.version;
  s.tolerance = snapTolerance(mesh);
  s.error = 8.0 * floatStep(mesh);
  s.closed = closedPart(mesh, s.tolerance);
  sources_.append(static_cast<Source &&>(s));
  return int(sources_.size()) - 1;
}

/* @p flat: the object's matrix flattens it. */
int WorldCut::clip(const RenderMesh &mesh, const CutPlane &local, bool flat, CutResult *out)
{
  const KeyTable<7>::Key key = {{mesh.id, mesh.version, std::bit_cast<uint64_t>(local.normal[0]),
                                 std::bit_cast<uint64_t>(local.normal[1]), std::bit_cast<uint64_t>(local.normal[2]),
                                 std::bit_cast<uint64_t>(local.distance),
                                 uint64_t(flat)}};
  const uint32_t at = places_.clipped.add(key);
  if (at < uint32_t(clipped_.size())) {
    Clipped &have = clipped_[int(at)];
    have.used = true;
    if (have.source >= 0) {
      sources_[have.source].used = true;
    }
    return int(at);
  }
  Clipped c;
  c.key = key;
  c.plane = local;
  RenderMesh kept;
  c.side = clipMesh(mesh, local, snapTolerance(mesh), &kept);
  if (c.side == PlaneSide::Crossing) {
    c.mesh = keep(static_cast<RenderMesh &&>(kept), out);
    c.source = sourceOf(mesh);
    const Source &s = sources_[c.source];
    RenderMesh face;
    FillNotes notes;
    if (!flat) { /* a flattened object has no inside */
      c.section = traceSection(s.closed, local, s.tolerance);
      c.crossing = !fillSection(c.section, s.closed, local, &face, &notes);
    }
    const bool filled = face.indices.size() > 0;
    c.open = c.section.openRing ||
             (!c.crossing && !filled && ((c.section.cutsOpen && !notes.emptied) || notes.lost));
    c.wallLost = notes.lost && !c.open;
    if (filled) {
      c.face = keep(static_cast<RenderMesh &&>(face), out);
    }
  }
  clipped_.append(static_cast<Clipped &&>(c));
  return int(clipped_.size()) - 1;
}

CutPiece WorldCut::pieceOf(const Clipped &c, const RenderMesh &mesh, const Mat4d &world, const CutPlane &plane) const
{
  CutPiece p;
  p.mesh = c.mesh;
  p.face = c.face;
  p.open = c.open;
  p.wallLost = c.wallLost;
  p.spacesLost = mesh.spacesLost;
  p.crossing = c.crossing;
  if (c.face != 0) {
    p.area = worldArea(*kept(c.face), world, plane.normal);
  }
  return p;
}

Status WorldCut::cut(const RenderWorld &world, const CutPlane &plane, CutResult *out)
{
  *out = CutResult();
  if (!(std::fabs(plane.normal.dot(plane.normal) - 1.0) < 1e-9) || !std::isfinite(plane.distance)) {
    return Status::error(StatusCode::InvalidArgument, "the cut's plane isn't finite, or its normal isn't unit length");
  }
  const MeshIndex index(world);
  for (const RenderObject &o : world.objects) {
    if (o.visible && (!hasMeshes(index, o) || !o.world.finite())) {
      char text[96];
      snprintf(text, sizeof(text), "object %u can't be cut: its mesh is missing or its matrix isn't finite", o.id);
      return Status::error(StatusCode::InvalidArgument, text);
    }
  }
  places_ = Places();
  for (const RenderMesh &m : world.meshes) {
    places_.world.add({{m.id}});
  }
  for (const RenderMesh &m : meshes) {
    places_.meshes.add({{m.id}});
  }
  for (Source &s : sources_) {
    places_.sources.add({{s.mesh, s.version}});
    s.used = false;
  }
  for (Clipped &c : clipped_) {
    places_.clipped.add(c.key);
    c.used = false;
  }
  for (Group &g : groups_) {
    g.used = false;
  }
  copies.begin(world);
  Vector<Filled> filled;
  Vector<Listed> listed;
  Taken taken;
  for (int i = 0; i < int(world.objects.size()); i++) {
    const RenderObject &o = world.objects[i];
    out->objects.append(CutObject());
    CutObject &r = out->objects.last();
    const RenderMesh *own = o.visible && o.mesh != 0 ? index.find(o.mesh) : nullptr;
    if (own == nullptr || own->indices.size() == 0) {
      r.state = r.own = CutState::Hidden;
    }
    else {
      const RenderMesh &mesh = *own;
      CutPlane local;
      PlaneSide side;
      int at = -1;
      if (!planeInFrame(plane, o.world, &local)) {
        /* Flattened onto a plane parallel to the cut: all of it is on one side. */
        side = plane.depth(o.world.point({0, 0, 0})) > 0.0 ? PlaneSide::Kept : PlaneSide::LeftOut;
      }
      else {
        side = sideOf(mesh, local, snapTolerance(mesh));
        if (side == PlaneSide::Crossing) {
          at = clip(mesh, local, determinantOf(o.world) == 0.0, out);
          side = clipped_[at].side;
        }
      }
      r.own = side == PlaneSide::Kept ? CutState::Whole : side == PlaneSide::LeftOut ? CutState::LeftOut : CutState::Cut;
      r.state = r.own;
      if (r.own == CutState::Cut) {
        static_cast<CutPiece &>(r) = pieceOf(clipped_[at], mesh, o.world, plane);
        if (r.face != 0) {
          filled.append({{i, -1}, at, o.world, 0.0, false});
        }
      }
    }
    if (o.visible && o.placements != 0) {
      /* After its own mesh, and in the document's order: a piece's place among the filled ones says which is the first of an
       * overlap. */
      listed.append({i, index.placements(o.placements), CopySides()});
      cutCopies(o, index, plane, &listed.last(), &taken, &filled, out);
    }
  }
  Vector<SharedFace> shared;
  shareFaces(plane, filled, &shared, out);
  listCopies(world, index, listed, shared, out);
  dropUnused();
  copies.end();
  return Status();
}

/* Which of an object's copies are kept, and the cut ones into @p out and @p filled. */
void WorldCut::cutCopies(const RenderObject &o, const MeshIndex &index, const CutPlane &plane, Listed *listed,
                         Taken *taken, Vector<Filled> *filled, CutResult *out)
{
  const RenderPlacements &list = *listed->list;
  listed->sides = sidesOf(list, o.world, plane, index);
  Vector<CrossedCopy> &crossing = listed->sides.crossing;
  out->copiesInPlane += uint32_t(crossing.size());
  /* As in the document's list. The rows' order can change with any copy, also one that is far away, and neither the first of
   * an overlap nor which copies are cut may depend on that. */
  std::sort(crossing.begin(), crossing.end(), [&list](const CrossedCopy &a, const CrossedCopy &b) {
    return list.places[int(a.row)] < list.places[int(b.row)];
  });
  Vector<CutCopy> cut;
  Vector<Filled> faces; /* with the place in `cut` */
  for (const CrossedCopy &c : crossing) {
    uint8_t &row = listed->sides.rows[int(c.row)];
    if (!taken->full && (taken->copies >= limits.copies || taken->triangles >= limits.triangles)) {
      taken->full = true;
      out->tooManyTriangles = taken->copies < limits.copies;
    }
    if (taken->full) {
      out->objects[listed->object].tooMany++;
      row = uint8_t(PlaneSide::LeftOut);
      continue;
    }
    const int at = clip(*c.mesh, c.plane, flattens(c.world), out);
    taken->copies++;
    row = uint8_t(clipped_[at].side);
    if (clipped_[at].side != PlaneSide::Crossing) {
      continue;
    }
    while (int(taken->counted.size()) <= at) {
      taken->counted.append(0);
    }
    if (taken->counted[at] == 0) {
      taken->counted[at] = 1;
      for (uint64_t id : {clipped_[at].mesh, clipped_[at].face}) {
        taken->triangles += id != 0 ? kept(id)->indices.size() / 3 : 0;
      }
    }
    CutCopy copy;
    static_cast<CutPiece &>(copy) = pieceOf(clipped_[at], *c.mesh, c.world, plane);
    copy.object = listed->object;
    copy.row = c.row;
    copy.clump = c.clump;
    copy.place = list.places[int(c.row)];
    if (copy.face != 0) {
      const double off = placeError(list, list.clumps[int(c.clump)], c.row) * largestColumn(o.world);
      faces.append({{listed->object, int(cut.size())}, at, c.world, off, list.attached});
    }
    cut.append(copy);
  }
  /* The result has them by row, and the filled ones stay as they are in the document. */
  Vector<int> byRow, now;
  for (int i = 0; i < int(cut.size()); i++) {
    byRow.append(i);
  }
  now.resize(cut.size());
  std::sort(byRow.begin(), byRow.end(), [&cut](int a, int b) { return cut[a].row < cut[b].row; });
  for (int i : byRow) {
    now[i] = int(out->copies.size());
    out->copies.append(cut[i]);
  }
  for (Filled &f : faces) {
    f.place.copy = now[f.place.copy];
    filled->append(f);
  }
}

void WorldCut::shareFaces(const CutPlane &plane, const Vector<Filled> &filled, Vector<SharedFace> *shared, CutResult *out)
{
  Vector<FaceInput> inputs;
  Vector<Member> members;
  for (int i = 0; i < int(filled.size()); i++) {
    const Filled &f = filled[i];
    const Clipped &c = clipped_[f.clipped];
    const Source &s = sources_[c.source];
    inputs.append({i, f.world, c.plane, &c.section, &s.closed, kept(c.face), s.error, f.placeError, f.place.object, f.attached});
    members.append({f.place, c.face, f.world, f.attached});
  }
  if (!samePlane(met_.plane, plane) || !same(met_.members, members)) {
    met_.places = facesThatMeet(std::span<const FaceInput>(inputs.data(), inputs.size()), plane);
    met_.plane = plane;
    met_.members = members;
  }
  const auto piece = [&](const CutPlace &p) -> CutPiece & {
    return p.copy < 0 ? static_cast<CutPiece &>(out->objects[p.object]) : out->copies[p.copy];
  };
  for (const Vector<int> &places : met_.places) {
    Vector<FaceInput> in;
    Vector<Member> of;
    for (int p : places) {
      in.append(inputs[p]);
      in.last().object = int(in.size()) - 1;
      in.last().face = kept(members[p].face); /* the last group's meshes may have moved it */
      of.append(members[p]);
    }
    const Group &g = groupFor(plane, std::span<const FaceInput>(in.data(), in.size()), of, out);
    for (int i = 0; i < int(of.size()); i++) {
      CutPiece &p = piece(of[i].place);
      p.overlapsUnknown = !g.ok;
      if (g.ok && g.repeated[i] > 0.0) {
        p.area = std::fmax(p.area - g.repeated[i], 0.0);
      }
    }
    for (const Overlap &o : g.overlaps) {
      out->overlaps.append({of[o.first].place.object, of[o.second].place.object, o.area});
    }
    for (const Named &f : g.faces) {
      piece(of[f.place].place).face = f.mesh;
    }
    for (const Named &f : g.shared) {
      shared->append({of[f.place].place, f.mesh});
    }
  }
  /* Two objects can overlap in several groups. */
  std::stable_sort(out->overlaps.begin(), out->overlaps.end(), [](const Overlap &a, const Overlap &b) {
    return a.first != b.first ? a.first < b.first : a.second < b.second;
  });
  size_t count = 0;
  for (const Overlap &o : out->overlaps) {
    Overlap *last = count > 0 ? &out->overlaps[int(count) - 1] : nullptr;
    if (last != nullptr && last->first == o.first && last->second == o.second) {
      last->area += o.area;
    }
    else {
      out->overlaps[int(count++)] = o;
    }
  }
  out->overlaps.resize(count);
  std::sort(shared->begin(), shared->end(), [](const SharedFace &a, const SharedFace &b) {
    return a.place.object != b.place.object ? a.place.object < b.place.object : a.place.copy < b.place.copy;
  });
}

/* The lists that draw the copies, and what an object's copies say of it. */
void WorldCut::listCopies(const RenderWorld &world, const MeshIndex &index, const Vector<Listed> &listed,
                          const Vector<SharedFace> &shared, CutResult *out)
{
  int copy = 0;
  for (const Listed &l : listed) {
    CutObject &r = out->objects[l.object];
    const uint32_t id = world.objects[l.object].id;
    Vector<CopyMesh> cut, faces;
    for (; copy < int(out->copies.size()) && out->copies[copy].object == l.object; copy++) {
      const CutCopy &c = out->copies[copy];
      cut.append({c.row, c.clump, kept(c.mesh)});
      if (c.face != 0) {
        faces.append({c.row, c.clump, kept(c.face)});
      }
      r.area += c.area;
      r.open = r.open || c.open;
      r.wallLost = r.wallLost || c.wallLost;
      r.spacesLost = r.spacesLost || c.spacesLost;
      r.crossing = r.crossing || c.crossing;
      r.overlapsUnknown = r.overlapsUnknown || c.overlapsUnknown;
    }
    const std::span<const uint8_t> sides(l.sides.rows.data(), l.sides.rows.size());
    const size_t whole = size_t(std::count(sides.begin(), sides.end(), uint8_t(PlaneSide::Kept)));
    if (whole == sides.size()) {
      r.placements = l.list->id;
    }
    else if (whole + cut.size() > 0) {
      r.placements = copies.keep(id, CutLists::kCopies, shortened(*l.list, sides, {cut.data(), cut.size()}, index));
    }
    if (faces.size() > 0) {
      r.faces = copies.keep(id, CutLists::kFaces, singled(*l.list, {faces.data(), faces.size()}));
    }
    r.area = r.tooMany > 0 ? 0.0 : r.area;
    const bool some = whole > 0 || r.own == CutState::Whole;
    const bool gone = whole + cut.size() < sides.size() || r.own == CutState::LeftOut;
    r.state = cut.size() > 0 || r.own == CutState::Cut ? CutState::Cut
              : (some && gone) || r.tooMany > 0        ? CutState::Parted
              : some                                   ? CutState::Whole
              : gone                                   ? CutState::LeftOut
                                                       : CutState::Hidden;
  }
  /* By object, its own mesh before its copies. */
  int at = 0;
  for (int i = 0; i < int(shared.size());) {
    CutShared s{shared[i].place.object, 0, 0};
    Vector<CopyMesh> faces;
    for (; i < int(shared.size()) && shared[i].place.object == s.object; i++) {
      if (shared[i].place.copy < 0) {
        s.mesh = shared[i].mesh;
        continue;
      }
      const CutCopy &c = out->copies[shared[i].place.copy];
      faces.append({c.row, c.clump, kept(shared[i].mesh)});
    }
    if (faces.size() > 0) {
      while (listed[at].object != s.object) {
        at++;
      }
      s.placements = copies.keep(world.objects[s.object].id, CutLists::kShared,
                                 singled(*listed[at].list, {faces.data(), faces.size()}));
    }
    out->shared.append(s);
  }
}

/* The objects may have moved up or down in the world, so only which neighbours are of one object counts, not of which. */
bool WorldCut::same(const Vector<Member> &a, const Vector<Member> &b)
{
  if (a.size() != b.size()) {
    return false;
  }
  for (int i = 0; i < int(a.size()); i++) {
    if (a[i].face != b[i].face || a[i].attached != b[i].attached || !sameMatrix(a[i].world, b[i].world)) {
      return false;
    }
    if (i > 0 && (a[i].place.object == a[i - 1].place.object) != (b[i].place.object == b[i - 1].place.object)) {
      return false;
    }
  }
  return true;
}

const WorldCut::Group &WorldCut::groupFor(const CutPlane &plane, std::span<const FaceInput> inputs,
                                          const Vector<Member> &members, CutResult *out)
{
  for (Group &g : groups_) {
    if (!g.used && samePlane(g.plane, plane) && same(g.members, members)) {
      g.used = true;
      return g;
    }
  }
  GroupFaces split = splitOverlaps(inputs, plane);
  Group g;
  g.plane = plane;
  g.members = members;
  g.ok = split.ok;
  g.overlaps = split.overlaps;
  g.repeated = split.repeated;
  for (SplitFace &f : split.faces) {
    const bool empty = f.mesh.indices.size() == 0;
    g.faces.append({f.object, empty ? 0 : keep(static_cast<RenderMesh &&>(f.mesh), out)});
  }
  for (SplitFace &f : split.shared) {
    if (f.mesh.indices.size() > 0) {
      g.shared.append({f.object, keep(static_cast<RenderMesh &&>(f.mesh), out)});
    }
  }
  groups_.append(static_cast<Group &&>(g));
  return groups_.last();
}

void WorldCut::dropUnused()
{
  /* Sources are named by place. */
  Vector<int> place;
  int next = 0;
  for (const Source &s : sources_) {
    place.append(s.used ? next++ : -1);
  }
  dropUnusedOf(&sources_);
  dropUnusedOf(&clipped_);
  dropUnusedOf(&groups_);
  Map<uint64_t, int> used;
  for (Clipped &c : clipped_) {
    c.source = c.source < 0 ? -1 : place[c.source];
    used.add_overwrite(c.mesh, 0);
    used.add_overwrite(c.face, 0);
  }
  for (const Group &g : groups_) {
    for (const Vector<Named> *list : {&g.faces, &g.shared}) {
      for (const Named &f : *list) {
        used.add_overwrite(f.mesh, 0);
      }
    }
  }
  Vector<RenderMesh> kept;
  for (RenderMesh &m : meshes) {
    if (used.contains(m.id)) {
      kept.append(static_cast<RenderMesh &&>(m));
    }
  }
  meshes = static_cast<Vector<RenderMesh> &&>(kept);
}

} // namespace forgedcc::render::cut
