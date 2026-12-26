#include "forgedcc/render/placements.h"

#include "forgedcc/render/lights/cast_groups.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace forgedcc::render {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Map;
using litestl::util::Vector;

namespace {

/* A flat transform's determinant isn't exactly 0 in floats, and can have either sign. This share of the product of the
 * columns' lengths is well above that error. */
constexpr double kFlatShare = 1e-6;
/* How far apart a clump's copies may be, by the middles of their boxes and as a share of the whole list's longest side. */
constexpr double kClumpShare = 0.25;

bool mirrorsClearly(const Mat4d &m)
{
  const double3 a(m.at(0, 0), m.at(1, 0), m.at(2, 0)), b(m.at(0, 1), m.at(1, 1), m.at(2, 1)),
      c(m.at(0, 2), m.at(1, 2), m.at(2, 2));
  const double lengths = std::sqrt(a.dot(a)) * std::sqrt(b.dot(b)) * std::sqrt(c.dot(c));
  return a.dot(b.cross(c)) < -kFlatShare * lengths;
}

uint64_t mix(uint64_t h, uint64_t v)
{
  h = (h ^ v) * 0x9e3779b97f4a7c15ull;
  return h ^ (h >> 32);
}

struct GroupKey {
  int32_t kind = 0;
  int32_t material = -1;
  bool mirrored = false;
  bool operator==(const GroupKey &) const = default;
  uint64_t computeHash() const
  {
    return mix(uint64_t(uint32_t(kind)) << 32 | uint32_t(material), mirrored ? 1 : 0);
  }
};

void join(Bounds3d *to, const Bounds3d &b)
{
  to->add(b.min);
  to->add(b.max);
}

/* @p b moved by -@p centre, a little larger where a float needs it. */
Bounds3f around(const Bounds3d &b, const double3 &centre)
{
  constexpr float kInfinity = std::numeric_limits<float>::infinity();
  Bounds3f r;
  for (int i = 0; i < 3; i++) {
    r.min[i] = std::nextafter(float(b.min[i] - centre[i]), -kInfinity);
    r.max[i] = std::nextafter(float(b.max[i] - centre[i]), kInfinity);
  }
  return r;
}

bool finite(const Bounds3f &b)
{
  for (int i = 0; i < 3; i++) {
    if (!std::isfinite(b.min[i]) || !std::isfinite(b.max[i])) {
      return false;
    }
  }
  return true;
}

/* One copy: its group and its place on the curve, by which the copies are sorted, and its place in the list. */
struct Sorted {
  uint64_t key = 0;
  uint32_t place = 0;
};

} // namespace

Mat4d copyMatrix(const float *rows)
{
  Mat4d m;
  for (int r = 0; r < 3; r++) {
    for (int c = 0; c < 4; c++) {
      m.at(r, c) = double(rows[r * 4 + c]);
    }
  }
  return m;
}

void fitClump(const RenderPlacements &list, const Bounds3f &mesh, RenderPlacements::Clump *clump)
{
  Bounds3d all, smallest;
  for (uint32_t i = clump->first; i < clump->first + clump->count; i++) {
    const Bounds3d b = worldBounds(mesh, copyMatrix(&list.rows[int(i * 12)]));
    join(&all, b);
    smallest = i == clump->first || longestSide(b) < longestSide(smallest) ? b : smallest;
  }
  clump->box = around(all, double3(0, 0, 0));
  clump->smallest = around(smallest, double3(0, 0, 0));
}

Status makePlacements(const CopyList &list, RenderPlacements *out, Vector<GroupSource> *sources)
{
  out->rows.clear();
  out->places.clear();
  out->groups.clear();
  out->clumps.clear();
  out->origin = list.origin;
  if (sources != nullptr) {
    sources->clear();
  }
  const size_t count = list.meshes.size();
  if (list.transforms.size() != count * 12 || (list.materials.size() != 0 && list.materials.size() != count) ||
      count >= std::numeric_limits<uint32_t>::max())
  {
    return Status::error(StatusCode::InvalidArgument, "a list of copies has arrays of different lengths");
  }
  for (float f : list.transforms) {
    if (!std::isfinite(f)) {
      return Status::error(StatusCode::InvalidArgument, "a copy's transform isn't finite");
    }
  }
  if (!std::isfinite(list.origin[0]) || !std::isfinite(list.origin[1]) || !std::isfinite(list.origin[2])) {
    return Status::error(StatusCode::InvalidArgument, "a list of copies has an origin that isn't finite");
  }

  /* Each copy's group and box. */
  Map<GroupKey, int> groupOf;
  Vector<RenderPlacements::Group> groups;
  Vector<GroupSource> made;
  Vector<Bounds3d> boxes;
  Vector<Sorted> copies;
  boxes.resize(count);
  copies.ensure_capacity(count);
  Bounds3d whole;
  uint32_t materials = 0;
  Map<uint64_t, int> keys;
  for (size_t i = 0; i < count; i++) {
    const int32_t k = list.meshes[i];
    if (k < 0 || size_t(k) >= list.kinds.size()) {
      return Status::error(StatusCode::InvalidArgument, "a copy is of a mesh that isn't in the list");
    }
    const CopiedMesh &kind = list.kinds[size_t(k)];
    if (kind.mesh == 0 || kind.bounds.empty()) {
      continue;
    }
    const Mat4d m = copyMatrix(&list.transforms[i * 12]);
    const Bounds3d box = worldBounds(kind.bounds, m);
    boxes[int(i)] = box;
    join(&whole, box);
    const GroupKey key{k, list.materials.size() == 0 ? -1 : list.materials[i], mirrorsClearly(m)};
    const int *have = groupOf.lookup_ptr(key);
    int group = have == nullptr ? -1 : *have;
    if (group < 0) {
      group = int(groups.size());
      groupOf.insert(key, group);
      RenderPlacements::Group g;
      g.mesh = kind.mesh;
      g.mirrored = key.mirrored;
      g.firstMaterial = materials;
      materials += kind.materials;
      g.key = mix(mix(kind.key, uint64_t(uint32_t(key.material)) + 1), key.mirrored ? 1 : 2);
      /* Two rows of `kinds` may have one key, with different materials. */
      while (g.key == 0 || !keys.add(g.key, group)) {
        g.key++;
      }
      groups.append(g);
      made.append({key.kind, key.material});
    }
    copies.append({uint64_t(group) << 30, uint32_t(i)});
  }
  for (Sorted &c : copies) {
    c.key |= mortonCode(boxes[int(c.place)], whole);
  }
  std::sort(copies.begin(), copies.end(), [](const Sorted &a, const Sorted &b) {
    return a.key != b.key ? a.key < b.key : a.place < b.place;
  });

  const double limit = kClumpShare * longestSide(whole);
  out->rows.resize(copies.size() * 12);
  out->places.resize(copies.size());
  bool good = true;
  uint32_t numbers = 0;
  for (int first = 0; first < int(copies.size()) && good;) {
    RenderPlacements::Clump c;
    c.group = uint32_t(copies[first].key >> 30);
    c.first = uint32_t(first);
    numbers = first > 0 && uint32_t(copies[first - 1].key >> 30) == c.group ? numbers + 1 : 0;
    c.number = numbers;
    Bounds3d box = boxes[int(copies[first].place)], middles;
    middles.add((box.min + box.max) * 0.5);
    int smallest = first, end = first + 1;
    for (; end < int(copies.size()) && end - first < int(kMaxClumpCopies); end++) {
      if (uint32_t(copies[end].key >> 30) != c.group) {
        break;
      }
      const Bounds3d &b = boxes[int(copies[end].place)];
      Bounds3d joined = middles;
      joined.add((b.min + b.max) * 0.5);
      if (longestSide(joined) > limit) {
        break;
      }
      middles = joined;
      join(&box, b);
      smallest = longestSide(b) < longestSide(boxes[int(copies[smallest].place)]) ? end : smallest;
    }
    c.count = uint32_t(end - first);
    const double3 centre = (box.min + box.max) * 0.5;
    c.centre = list.origin + centre;
    c.box = around(box, centre);
    c.smallest = around(boxes[int(copies[smallest].place)], centre);
    for (int i = first; i < end; i++) {
      const float *from = &list.transforms[size_t(copies[i].place) * 12];
      float *to = &out->rows[i * 12];
      for (int k = 0; k < 12; k++) {
        to[k] = k % 4 == 3 ? float(double(from[k]) - centre[k / 4]) : from[k];
      }
      out->places[i] = copies[i].place;
    }
    good = finite(c.box);
    out->clumps.append(c);
    first = end;
  }
  if (!good) {
    out->rows.clear();
    out->places.clear();
    out->clumps.clear();
    return Status::error(StatusCode::InvalidArgument, "a list of copies is too large for a float");
  }
  out->groups = static_cast<Vector<RenderPlacements::Group> &&>(groups);
  if (sources != nullptr) {
    *sources = static_cast<Vector<GroupSource> &&>(made);
  }
  return Status();
}

} // namespace forgedcc::render
