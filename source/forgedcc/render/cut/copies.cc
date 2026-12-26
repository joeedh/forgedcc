#include "forgedcc/render/cut/copies.h"

#include "forgedcc/render/placements.h"

#include <cmath>
#include <cstring>
#include <limits>

namespace forgedcc::render::cut {

using litestl::util::Vector;

namespace {

/* As placements.cc has it for what counts as mirrored. */
constexpr double kFlatShare = 1e-6;

/* No linear part of @p clump's transforms makes anything longer than this. */
double largestScale(const RenderPlacements &list, const RenderPlacements::Clump &clump)
{
  float most = 0.0f;
  const float *rows = list.rows.data() + size_t(clump.first) * 12;
  for (uint32_t i = 0; i < clump.count; i++, rows += 12) {
    float sum = 0.0f;
    for (int r = 0; r < 12; r += 4) {
      sum += rows[r] * rows[r] + rows[r + 1] * rows[r + 1] + rows[r + 2] * rows[r + 2];
    }
    most = sum > most ? sum : most;
  }
  return std::sqrt(double(most)) * 1.00001;
}

uint64_t mix(uint64_t h, uint64_t v)
{
  h = (h ^ v) * 0x9e3779b97f4a7c15ull;
  return h ^ (h >> 32);
}

/* The rows [first, first + count) of @p from after those of @p to, with their places. */
void appendRows(const RenderPlacements &from, uint32_t first, uint32_t count, RenderPlacements *to)
{
  const size_t had = to->places.size();
  to->places.resize(had + count);
  to->rows.resize((had + count) * 12);
  memcpy(to->places.data() + had, from.places.data() + first, size_t(count) * sizeof(uint32_t));
  memcpy(to->rows.data() + had * 12, from.rows.data() + size_t(first) * 12, size_t(count) * 12 * sizeof(float));
}

/* Each of @p copies after what @p out has, as a group and a clump of its own. */
void appendSingles(const RenderPlacements &list, std::span<const CopyMesh> copies, bool groupsAsMaterials,
                   RenderPlacements *out)
{
  KeyTable<1> keys(out->groups.size() + copies.size());
  for (const RenderPlacements::Group &g : out->groups) {
    keys.add({{g.key}});
  }
  for (const CopyMesh &c : copies) {
    const RenderPlacements::Clump &from = list.clumps[int(c.clump)];
    RenderPlacements::Group g = list.groups[int(from.group)];
    /* From the copy's place, so that it keeps what the GPU has for it while the plane moves. */
    g.key = mix(mix(g.key, uint64_t(list.places[int(c.row)]) + 1), 3);
    while (g.key == 0 || keys.lookup({{g.key}}) != kNoIndex) {
      g.key++;
    }
    keys.add({{g.key}});
    g.mesh = c.mesh->id;
    g.firstMaterial = groupsAsMaterials ? from.group : g.firstMaterial;
    RenderPlacements::Clump one;
    one.group = uint32_t(out->groups.size());
    one.first = out->copyCount();
    one.count = 1;
    one.centre = from.centre;
    appendRows(list, c.row, 1, out);
    fitClump(*out, c.mesh->bounds, &one);
    out->groups.append(g);
    out->clumps.append(one);
  }
}

/* The parts of a list that its version stands for. */
bool sameCopies(const RenderPlacements &a, const RenderPlacements &b)
{
  bool same = a.source == b.source && a.places.size() == b.places.size() && a.groups.size() == b.groups.size() &&
              a.clumps.size() == b.clumps.size();
  for (int i = 0; same && i < int(a.groups.size()); i++) {
    const RenderPlacements::Group &g = a.groups[i], &h = b.groups[i];
    same = g.key == h.key && g.mirrored == h.mirrored && g.firstMaterial == h.firstMaterial;
  }
  for (int i = 0; same && i < int(a.clumps.size()); i++) {
    const RenderPlacements::Clump &c = a.clumps[i], &d = b.clumps[i];
    same = c.group == d.group && c.first == d.first && c.count == d.count && c.number == d.number && c.centre == d.centre;
  }
  return same && (a.places.size() == 0 ||
                  (memcmp(a.places.data(), b.places.data(), a.places.size() * sizeof(uint32_t)) == 0 &&
                   memcmp(a.rows.data(), b.rows.data(), a.rows.size() * sizeof(float)) == 0));
}

/* The rest, for two lists with the same copies. */
bool sameMeshes(const RenderPlacements &a, const RenderPlacements &b)
{
  bool same = true;
  for (int i = 0; same && i < int(a.groups.size()); i++) {
    same = a.groups[i].mesh == b.groups[i].mesh;
  }
  for (int i = 0; same && i < int(a.clumps.size()); i++) {
    const RenderPlacements::Clump &c = a.clumps[i], &d = b.clumps[i];
    same = c.box.min == d.box.min && c.box.max == d.box.max && c.smallest.min == d.smallest.min &&
           c.smallest.max == d.smallest.max;
  }
  return same;
}

} // namespace

bool flattens(const Mat4d &world)
{
  const double3 a = world.direction({1, 0, 0}), b = world.direction({0, 1, 0}), c = world.direction({0, 0, 1});
  const double lengths = std::sqrt(a.dot(a)) * std::sqrt(b.dot(b)) * std::sqrt(c.dot(c));
  return std::fabs(a.cross(b).dot(c)) <= kFlatShare * lengths;
}

double placeError(const RenderPlacements &list, const RenderPlacements::Clump &clump, uint32_t row)
{
  double most = 0.0;
  for (int i = 0; i < 3; i++) {
    const double at = clump.centre[i] - list.origin[i] + double(list.rows[int(row * 12) + i * 4 + 3]);
    most = std::fmax(most, std::fabs(at));
  }
  const float f = float(most);
  return 4.0 * (double(std::nextafter(f, std::numeric_limits<float>::max())) - double(f));
}

CopySides sidesOf(const RenderPlacements &list, const Mat4d &object, const CutPlane &plane, const MeshIndex &index)
{
  CopySides s;
  s.rows.resize(list.places.size());
  for (int k = 0; k < int(list.clumps.size()); k++) {
    const RenderPlacements::Clump &c = list.clumps[k];
    const RenderMesh &mesh = *index.find(list.groups[int(c.group)].mesh);
    const double tolerance = snapTolerance(mesh);
    const Mat4d at = object * Mat4d::translation(c.centre);
    CutPlane local;
    PlaneSide side = PlaneSide::Crossing;
    if (planeInFrame(plane, at, &local)) {
      side = sideOf(c.box, local, 0.0);
      /* A copy is kept when it is further than its mesh's tolerance, which its transform scales. */
      if (side == PlaneSide::Kept && sideOf(c.box, local, tolerance * largestScale(list, c)) != PlaneSide::Kept) {
        side = PlaneSide::Crossing;
      }
    }
    memset(s.rows.data() + c.first, int(side), c.count);
    for (uint32_t row = c.first; side == PlaneSide::Crossing && row < c.first + c.count; row++) {
      CrossedCopy copy;
      copy.world = at * copyMatrix(&list.rows[int(row * 12)]);
      PlaneSide own;
      if (planeInFrame(plane, copy.world, &copy.plane)) {
        own = sideOf(mesh, copy.plane, tolerance);
      }
      else {
        /* Flattened onto a plane parallel to the cut: all of it is on one side. */
        own = plane.depth(copy.world.point({0, 0, 0})) > 0.0 ? PlaneSide::Kept : PlaneSide::LeftOut;
      }
      s.rows[int(row)] = uint8_t(own);
      if (own == PlaneSide::Crossing) {
        copy.row = row;
        copy.clump = uint32_t(k);
        copy.mesh = &mesh;
        s.crossing.append(copy);
      }
    }
  }
  return s;
}

RenderPlacements shortened(const RenderPlacements &list, std::span<const uint8_t> rows, std::span<const CopyMesh> cut,
                           const MeshIndex &index)
{
  RenderPlacements out;
  out.source = list.source != 0 ? list.source : list.id;
  out.origin = list.origin;
  out.groups = list.groups;
  out.places.ensure_capacity(list.places.size());
  out.rows.ensure_capacity(list.rows.size());
  const auto kept = [&](uint32_t row) { return rows[row] == uint8_t(PlaneSide::Kept); };
  for (const RenderPlacements::Clump &c : list.clumps) {
    RenderPlacements::Clump part = c;
    part.first = out.copyCount();
    const uint32_t end = c.first + c.count;
    for (uint32_t row = c.first; row < end;) {
      const uint32_t first = row;
      while (row < end && kept(row)) {
        row++;
      }
      if (row > first) {
        appendRows(list, first, row - first, &out);
      }
      while (row < end && !kept(row)) {
        row++;
      }
    }
    part.count = out.copyCount() - part.first;
    if (part.count == 0) {
      continue;
    }
    if (part.count < c.count) {
      fitClump(out, index.find(list.groups[int(c.group)].mesh)->bounds, &part);
    }
    out.clumps.append(part);
  }
  appendSingles(list, cut, false, &out);
  return out;
}

RenderPlacements singled(const RenderPlacements &list, std::span<const CopyMesh> faces)
{
  RenderPlacements out;
  out.source = list.source != 0 ? list.source : list.id;
  out.origin = list.origin;
  appendSingles(list, faces, true, &out);
  return out;
}

void CutLists::begin(const RenderWorld &world)
{
  places_ = KeyTable<2>();
  taken_ = KeyTable<1>();
  for (const RenderPlacements &p : world.placements) {
    taken_.add({{p.id}});
  }
  for (Owner &o : owners_) {
    places_.add({{o.object, o.kind}});
    o.used = false;
  }
}

uint64_t CutLists::freshId()
{
  do {
    lastId_++;
  } while (taken_.lookup({{lastId_}}) != kNoIndex); /* a block's list has a hash for an id */
  return lastId_;
}

uint64_t CutLists::keep(uint32_t object, Kind kind, RenderPlacements &&made)
{
  const int at = int(places_.add({{object, kind}}));
  if (at == int(lists.size())) {
    made.id = freshId();
    made.version = ++lastVersion_;
    made.meshVersion = ++lastVersion_;
    lists.append(static_cast<RenderPlacements &&>(made));
    owners_.append({object, kind, true});
    return lists.last().id;
  }
  RenderPlacements &have = lists[at];
  owners_[at].used = true;
  const bool copies = sameCopies(have, made);
  if (!copies || !sameMeshes(have, made)) {
    made.id = have.id;
    made.version = copies ? have.version : ++lastVersion_;
    made.meshVersion = ++lastVersion_;
    have = static_cast<RenderPlacements &&>(made);
  }
  if (taken_.lookup({{have.id}}) != kNoIndex) {
    have.id = freshId();
  }
  return have.id;
}

void CutLists::end()
{
  Vector<RenderPlacements> kept;
  Vector<Owner> owners;
  for (int i = 0; i < int(lists.size()); i++) {
    if (owners_[i].used) {
      kept.append(static_cast<RenderPlacements &&>(lists[i]));
      owners.append(owners_[i]);
    }
  }
  lists = static_cast<Vector<RenderPlacements> &&>(kept);
  owners_ = static_cast<Vector<Owner> &&>(owners);
}

void CutLists::clear()
{
  lists.clear();
  owners_.clear();
}

} // namespace forgedcc::render::cut
