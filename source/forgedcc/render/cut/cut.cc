#include "forgedcc/render/cut/cut.h"

#include "forgedcc/render/view.h"

#include "litestl/util/map.h"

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

Status WorldCut::cut(const RenderWorld &world, const CutPlane &plane, CutResult *out)
{
  *out = CutResult();
  if (!(std::fabs(plane.normal.dot(plane.normal) - 1.0) < 1e-9) || !std::isfinite(plane.distance)) {
    return Status::error(StatusCode::InvalidArgument, "the cut's plane isn't finite, or its normal isn't unit length");
  }
  const MeshIndex index(world);
  for (const RenderObject &o : world.objects) {
    const bool missing = index.find(o.mesh) == nullptr && (o.mesh != 0 || o.placements == 0);
    if (o.visible && (missing || !o.world.finite())) {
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
  Vector<int> clippedOf; /* by object: its entry in clipped_ if it has a cut face, else -1 */
  for (const RenderObject &o : world.objects) {
    clippedOf.append(-1);
    out->objects.append(CutObject());
    CutObject &r = out->objects.last();
    r.copies = o.visible && o.placements != 0;
    if (!o.visible || o.mesh == 0) {
      r.state = CutState::Hidden;
      continue;
    }
    const RenderMesh &mesh = *index.find(o.mesh);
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
    if (side != PlaneSide::Crossing) {
      r.state = side == PlaneSide::Kept ? CutState::Whole : CutState::LeftOut;
      continue;
    }
    const Clipped &c = clipped_[at];
    r.state = CutState::Cut;
    r.mesh = c.mesh;
    r.face = c.face;
    r.open = c.open;
    r.wallLost = c.wallLost;
    r.spacesLost = mesh.spacesLost;
    r.crossing = c.crossing;
    if (c.face != 0) {
      r.area = worldArea(*kept(c.face), o.world, plane.normal);
      clippedOf.last() = at;
    }
  }
  shareFaces(world, plane, clippedOf, out);
  dropUnused();
  return Status();
}

void WorldCut::shareFaces(const RenderWorld &world, const CutPlane &plane, const Vector<int> &clippedOf, CutResult *out)
{
  Vector<FaceInput> inputs;
  Vector<Member> members;
  for (int i = 0; i < int(clippedOf.size()); i++) {
    if (clippedOf[i] >= 0) {
      const Clipped &c = clipped_[clippedOf[i]];
      const Source &s = sources_[c.source];
      inputs.append({i, world.objects[i].world, c.plane, &c.section, &s.closed, kept(c.face), s.error});
      members.append({i, c.face, world.objects[i].world});
    }
  }
  if (!samePlane(met_.plane, plane) || !same(met_.members, members)) {
    met_.places = facesThatMeet(std::span<const FaceInput>(inputs.data(), inputs.size()), plane);
    met_.plane = plane;
    met_.members = members;
  }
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
    for (const Member &m : of) {
      out->objects[m.object].overlapsUnknown = !g.ok;
    }
    for (const Overlap &o : g.overlaps) {
      out->overlaps.append({of[o.first].object, of[o.second].object, o.area});
    }
    for (const Named &f : g.faces) {
      out->objects[of[f.place].object].face = f.mesh;
    }
    for (const Named &f : g.shared) {
      out->shared.append({of[f.place].object, f.mesh});
    }
  }
  out->overlaps.sort([](const Overlap &a, const Overlap &b) -> int32_t {
    return a.first != b.first ? a.first - b.first : a.second - b.second;
  });
  out->shared.sort([](const CutShared &a, const CutShared &b) -> int32_t { return a.object - b.object; });
}

/* Faces and matrices only: the objects may have moved up or down in the world. */
bool WorldCut::same(const Vector<Member> &a, const Vector<Member> &b)
{
  if (a.size() != b.size()) {
    return false;
  }
  for (int i = 0; i < int(a.size()); i++) {
    if (a[i].face != b[i].face || !sameMatrix(a[i].world, b[i].world)) {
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
