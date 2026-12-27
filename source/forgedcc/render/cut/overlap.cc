#include "forgedcc/render/cut/overlap.h"

#include "forgedcc/render/cut/key_table.h"
#include "forgedcc/render/cut/sweep.h"
#include "forgedcc/render/view.h"

#include "litestl/math/predicates.h"

#include <algorithm>
#include <cmath>

namespace forgedcc::render::cut {

using litestl::math::pred::orient2d;
using litestl::util::Vector;

namespace {

double3 wide(const float3 &p)
{
  return double3(p[0], p[1], p[2]);
}

struct FlatTriangle {
  double2 p[3]; /* counter-clockwise */
  Box2 box;
};

/* A face's triangles in the plane, with their boxes. */
Vector<FlatTriangle> flatten(const FaceInput &f, const double3 &u, const double3 &v)
{
  Vector<double2> points;
  points.ensure_capacity(f.face->vertexCount());
  for (uint32_t i = 0; i < f.face->vertexCount(); i++) {
    const double3 p = f.world.point(wide(f.face->position(i)));
    points.append(double2(p.dot(u), p.dot(v)));
  }
  Vector<FlatTriangle> out;
  for (int t = 0; t < int(f.face->indices.size()); t += 3) {
    FlatTriangle x;
    for (int i = 0; i < 3; i++) {
      x.p[i] = points[f.face->indices[t + i]];
    }
    const int side = orient2d(x.p[0], x.p[1], x.p[2]);
    if (side == 0) {
      continue;
    }
    if (side < 0) {
      std::swap(x.p[1], x.p[2]);
    }
    for (int i = 0; i < 2; i++) {
      x.box.low[i] = std::fmin(x.p[0][i], std::fmin(x.p[1][i], x.p[2][i]));
      x.box.high[i] = std::fmax(x.p[0][i], std::fmax(x.p[1][i], x.p[2][i]));
    }
    out.append(x);
  }
  return out;
}

/* Whether they share more than their borders: no edge of either has the other wholly on its outside. */
bool overlap(const FlatTriangle &a, const FlatTriangle &b)
{
  for (int way = 0; way < 2; way++) {
    const FlatTriangle &s = way == 0 ? a : b, &t = way == 0 ? b : a;
    for (int i = 0; i < 3; i++) {
      const double2 &p = s.p[i], &q = s.p[(i + 1) % 3];
      if (orient2d(p, q, t.p[0]) <= 0 && orient2d(p, q, t.p[1]) <= 0 && orient2d(p, q, t.p[2]) <= 0) {
        return false;
      }
    }
  }
  return true;
}

/* A face in the plane, its triangles sorted along the first axis. */
struct FlatFace {
  Box2 box;
  int face = 0;
  Vector<FlatTriangle> triangles;
};

bool overlap(const FlatFace &a, const FlatFace &b)
{
  if (!a.box.meets(b.box)) {
    return false;
  }
  /* Only triangles in both boxes, each against the other face's that begin within it along the first axis. */
  Vector<const FlatTriangle *> in[2];
  for (const FlatTriangle &t : a.triangles) {
    if (t.box.meets(b.box)) {
      in[0].append(&t);
    }
  }
  for (const FlatTriangle &t : b.triangles) {
    if (t.box.meets(a.box)) {
      in[1].append(&t);
    }
  }
  int at[2] = {0, 0};
  while (at[0] < int(in[0].size()) && at[1] < int(in[1].size())) {
    const int from = in[0][at[0]]->box.low[0] <= in[1][at[1]]->box.low[0] ? 0 : 1;
    const FlatTriangle &t = *in[from][at[from]++];
    const Vector<const FlatTriangle *> &others = in[1 - from];
    for (int k = at[1 - from]; k < int(others.size()) && others[k]->box.low[0] < t.box.high[0]; k++) {
      if (t.box.meets(others[k]->box) && overlap(t, *others[k])) {
        return true;
      }
    }
  }
  return false;
}

/* The plane's coordinates, from a point of it near the faces. */
struct Frame {
  double3 origin, u, v;

  double2 flat(const double3 &p) const
  {
    const double3 d = p - origin;
    return double2(d.dot(u), d.dot(v));
  }
  double3 point(const double2 &p) const
  {
    return origin + u * p[0] + v * p[1];
  }
};

class GroupSplitter {
public:
  GroupSplitter(std::span<const FaceInput> group, const CutPlane &plane) : group_(group), ownCorner_(group.size())
  {
    /* Not a vertex of the face: which of them is first depends on how it was triangulated. */
    const double3 near = group[0].world.point(wide(group[0].section->segments[0].a));
    frame_.origin = near + plane.normal * plane.depth(near);
    planeAxes(plane.normal, &frame_.u, &frame_.v);
  }
  GroupFaces run()
  {
    GroupFaces out;
    if (!arrangeAll()) {
      out.ok = false;
      return out;
    }
    const OutsideTest outside = [&](int o, std::span<const double2> points, Vector<uint8_t> *open) {
      const FaceInput &f = group_[size_t(o)];
      auto toFrame = [&](const double2 &p) { return inverse_[o].point(frame_.point(p)); };
      outsideOf(*f.closed, f.plane, toFrame)(0, points, open);
    };
    Vector<uint8_t> marked;
    for (const FaceInput &f : group_) {
      marked.append(f.closed->marked);
    }
    owners_ = ownersOf(r_, int(group_.size()), outside, std::span<const uint8_t>(marked.data(), marked.size()));
    if (!owners_.ok || !findOverlaps(&out)) {
      out = GroupFaces();
      out.ok = false;
      return out;
    }
    if (std::find(split_.begin(), split_.end(), uint8_t(1)) != split_.end()) {
      buildFaces(&out);
    }
    return out;
  }

private:
  std::span<const FaceInput> group_;
  Frame frame_;
  Vector<Mat4d> inverse_;
  Arrangement r_;
  CellOwners owners_;
  /* The corners that a member's own section gave: (member, point) to the float of its frame. */
  KeyTable<1> ownCorner_;
  Vector<float3> ownCornerAt_;
  /* For each cell of a counted overlap, its first member; else -1. */
  Vector<int> sharedBy_;
  /* By member: whether its matrix mirrors. */
  Vector<uint8_t> mirrored_;
  /* By member: whether it is in a counted overlap, or shares a cell that isn't one with what it is attached to. */
  Vector<uint8_t> split_;

  bool arrangeAll();
  /* False when there are too many pairs of objects (kMaxPairs). */
  bool findOverlaps(GroupFaces *out);
  void buildFaces(GroupFaces *out);
  void buildFace(int member, std::span<const int> triangles, RenderMesh *out);
};

bool GroupSplitter::arrangeAll()
{
  Vector<Piece> pieces;
  Vector<float3> corners;
  const double3 n = frame_.u.cross(frame_.v);
  for (int o = 0; o < int(group_.size()); o++) {
    const FaceInput &f = group_[size_t(o)];
    Mat4d inverse;
    f.world.inverted(&inverse);
    inverse_.append(inverse);
    const bool mirrored = mirrors(f.world);
    mirrored_.append(mirrored);
    const double error = f.error * largestColumn(f.world) + f.placeError;
    for (const Segment &s : f.section->segments) {
      double3 facing; /* the triangle's normal in the world */
      for (int i = 0; i < 3; i++) {
        facing[i] = inverse.at(0, i) * s.normal[0] + inverse.at(1, i) * s.normal[1] + inverse.at(2, i) * s.normal[2];
      }
      const double3 c = facing.cross(n);
      const double sine = std::sqrt(c.dot(c) / std::fmax(facing.dot(facing), 1e-300));
      const float3 &a = mirrored ? s.b : s.a, &b = mirrored ? s.a : s.b;
      pieces.append({frame_.flat(f.world.point(wide(a))), frame_.flat(f.world.point(wide(b))), o,
                     error / std::fmax(sine, 1e-9), s.spaces, s.spacesOnly});
      corners.append(a);
      corners.append(b);
    }
  }
  r_ = arrange(std::span<const Piece>(pieces.data(), pieces.size()));
  for (uint32_t i = 0; i < uint32_t(r_.ends.size()) && r_.ok; i++) {
    const uint64_t member = uint64_t(uint32_t(pieces[i / 2].object)) << 32;
    if (ownCorner_.add({{member | r_.ends[i]}}) == ownCornerAt_.size()) {
      ownCornerAt_.append(corners[i]);
    }
  }
  return r_.ok;
}

bool GroupSplitter::findOverlaps(GroupFaces *out)
{
  Vector<double> circle, area, limit; /* by cell, by cell, by entry of owners_.objects */
  circle.resize(size_t(r_.cells));
  area.resize(size_t(r_.cells));
  limit.resize(owners_.objects.size());
  sharedBy_.resize(size_t(r_.cells));
  split_.resize(group_.size());
  out->repeated.resize(group_.size());
  for (int t = 0; t < int(r_.cellOf.size()); t++) {
    const uint32_t *p = r_.triangles.data() + t * 3;
    const double2 a = r_.points[p[0]], b = r_.points[p[1]], c = r_.points[p[2]];
    const double2 x = b - a, y = c - b, z = a - c;
    const double twice = x[0] * y[1] - x[1] * y[0];
    const double round = std::sqrt(x.dot(x)) + std::sqrt(y.dot(y)) + std::sqrt(z.dot(z));
    const int cell = r_.cellOf[t];
    area[cell] += 0.5 * twice;
    circle[cell] = std::fmax(circle[cell], 2.0 * twice / round);
  }
  for (const Border &e : r_.borders) {
    for (int cell : {e.left, e.right}) {
      const std::span<const int> in = owners_.of(cell);
      for (uint32_t w = e.first; w < e.first + e.count && in.size() > 1; w++) {
        const int *end = in.data() + in.size();
        const int *at = std::lower_bound(in.data(), end, r_.walls[w].object);
        if (at != end && *at == r_.walls[w].object) {
          double &l = limit[owners_.first[cell] + uint32_t(at - in.data())];
          l = std::fmax(l, r_.walls[w].limit);
        }
      }
    }
  }
  Vector<int> bodyOf; /* the first member of each one's body */
  for (int o = 0; o < int(group_.size()); o++) {
    const bool more = o > 0 && group_[size_t(o)].body >= 0 && group_[size_t(o)].body == group_[size_t(o) - 1].body;
    bodyOf.append(more ? bodyOf.last() : o);
  }
  struct Body {
    int first = 0; /* its first member in the group */
    int loose = 0; /* how many of its members here aren't attached */
  };
  KeyTable<1> pairs;
  size_t added = 0; /* for each cell, the pairs of objects that fill it */
  Vector<int> wide; /* the members of a cell for which it is wide enough to count */
  Vector<Body> bodies;
  const auto add = [&](int p, int q, double by) {
    const uint32_t k = pairs.add({{uint64_t(uint32_t(p)) << 32 | uint32_t(q)}});
    if (k == out->overlaps.size()) {
      out->overlaps.append({group_[size_t(p)].object, group_[size_t(q)].object, 0.0});
    }
    out->overlaps[k].area += by;
  };
  for (int c = 0; c < r_.cells; c++) {
    const std::span<const int> in = owners_.of(c);
    sharedBy_[c] = -1;
    wide.clear();
    bodies.clear();
    for (uint32_t i = 0; i < uint32_t(in.size()); i++) {
      if (circle[c] > limit[owners_.first[c] + i]) {
        wide.append(in[i]);
      }
    }
    if (wide.size() < 2) {
      continue;
    }
    int loose = -1; /* the first that isn't attached */
    for (int m : wide) {
      split_[m] = 1;
      if (bodies.size() > 0 && bodies.last().first == bodyOf[m]) {
        out->repeated[m] += area[c];
      }
      else {
        bodies.append({bodyOf[m], 0});
      }
      if (!group_[size_t(m)].attached) {
        bodies.last().loose++;
        loose = loose < 0 ? m : loose;
      }
    }
    const size_t here = bodies.size() * (bodies.size() - 1) / 2;
    added += here;
    if (here > kMaxPairs || pairs.size() > kMaxPairs || added > kMaxPairsInCells) {
      return false;
    }
    for (int j = 0; j < int(bodies.size()); j++) {
      for (int i = 0; i < j; i++) {
        add(bodies[i].first, bodies[j].first, area[c]);
      }
      if (bodies[j].loose > 1) {
        add(bodies[j].first, bodies[j].first, area[c]);
      }
    }
    sharedBy_[c] = bodies.size() > 1 ? wide[0] : bodies[0].loose > 1 ? loose : -1;
  }
  std::sort(out->overlaps.begin(), out->overlaps.end(), [](const Overlap &a, const Overlap &b) {
    return a.first != b.first ? a.first < b.first : a.second < b.second;
  });
  return true;
}

void GroupSplitter::buildFaces(GroupFaces *out)
{
  Vector<Vector<int>> own, shared; /* triangles by member */
  own.resize(group_.size());
  shared.resize(group_.size());
  for (int t = 0; t < int(r_.cellOf.size()); t++) {
    const int c = r_.cellOf[t];
    const std::span<const int> in = owners_.of(c);
    if (sharedBy_[c] >= 0) {
      shared[sharedBy_[c]].append(t);
    }
    else if (in.size() > 0) {
      own[in[0]].append(t);
    }
  }
  for (int o = 0; o < int(group_.size()); o++) {
    if (split_[o]) {
      out->faces.append({group_[size_t(o)].object, RenderMesh()});
      buildFace(o, std::span<const int>(own[o].data(), own[o].size()), &out->faces.last().mesh);
    }
    if (shared[o].size() > 0) {
      out->shared.append({group_[size_t(o)].object, RenderMesh()});
      buildFace(o, std::span<const int>(shared[o].data(), shared[o].size()), &out->shared.last().mesh);
    }
  }
}

void GroupSplitter::buildFace(int member, std::span<const int> triangles, RenderMesh *out)
{
  FaceBuilder builder(out, group_[size_t(member)].plane.normal, triangles.size() + 2);
  auto corner = [&](uint32_t point) {
    return builder.corner(point, [&] {
      const uint32_t own = ownCorner_.lookup({{uint64_t(uint32_t(member)) << 32 | point}});
      if (own != kNoIndex) {
        return ownCornerAt_[own];
      }
      const double3 p = inverse_[member].point(frame_.point(r_.points[point]));
      return float3(float(p[0]), float(p[1]), float(p[2]));
    });
  };
  for (int t : triangles) {
    const uint32_t *p = r_.triangles.data() + t * 3;
    const uint32_t a = corner(p[0]), b = corner(p[1]), c = corner(p[2]);
    /* Round the normal in the world; in a mirrored object's frame that is the other way. */
    builder.triangle(a, mirrored_[member] ? c : b, mirrored_[member] ? b : c);
  }
  out->computeBounds();
}

} // namespace

double largestColumn(const Mat4d &m)
{
  double s = 0.0;
  for (int c = 0; c < 3; c++) {
    const double3 column(m.at(0, c), m.at(1, c), m.at(2, c));
    s = std::fmax(s, std::sqrt(column.dot(column)));
  }
  return s;
}

Vector<Vector<int>> facesThatMeet(std::span<const FaceInput> faces, const CutPlane &plane, uint64_t *compared)
{
  double3 u, v;
  planeAxes(plane.normal, &u, &v);
  Vector<FlatFace> placed;
  Vector<Box2> boxes;
  Vector<int> up;
  for (int i = 0; i < int(faces.size()); i++) {
    up.append(i);
    FlatFace f;
    f.face = i;
    f.triangles = flatten(faces[size_t(i)], u, v);
    if (f.triangles.size() == 0) {
      continue;
    }
    std::sort(f.triangles.begin(), f.triangles.end(),
              [](const FlatTriangle &a, const FlatTriangle &b) { return a.box.low[0] < b.box.low[0]; });
    f.box = f.triangles[0].box;
    for (const FlatTriangle &t : f.triangles) {
      for (int k = 0; k < 2; k++) {
        f.box.low[k] = std::fmin(f.box.low[k], t.box.low[k]);
        f.box.high[k] = std::fmax(f.box.high[k], t.box.high[k]);
      }
    }
    boxes.append(f.box);
    placed.append(static_cast<FlatFace &&>(f));
  }
  const int axis = sweepAxis(boxes);
  std::sort(placed.begin(), placed.end(),
            [axis](const FlatFace &a, const FlatFace &b) { return a.box.low[axis] < b.box.low[axis]; });
  auto root = [&](int i) {
    while (up[i] != i) {
      up[i] = up[up[i]];
      i = up[i];
    }
    return i;
  };
  uint64_t count = 0;
  for (int i = 0; i < int(placed.size()); i++) {
    for (int j = i + 1; j < int(placed.size()) && placed[j].box.low[axis] < placed[i].box.high[axis]; j++) {
      count++;
      const int a = root(placed[i].face), b = root(placed[j].face);
      if (a != b && overlap(placed[i], placed[j])) {
        up[std::max(a, b)] = std::min(a, b);
      }
    }
  }
  if (compared != nullptr) {
    *compared = count;
  }
  Vector<Vector<int>> groups;
  Vector<int> groupOf;
  for (int i = 0; i < int(faces.size()); i++) {
    groupOf.append(-1);
    const int top = root(i);
    if (top == i) {
      continue;
    }
    if (groupOf[top] < 0) {
      groupOf[top] = int(groups.size());
      groups.append(Vector<int>());
      groups.last().append(top);
    }
    groups[groupOf[top]].append(i);
  }
  return groups;
}

GroupFaces splitOverlaps(std::span<const FaceInput> group, const CutPlane &plane)
{
  return GroupSplitter(group, plane).run();
}

} // namespace forgedcc::render::cut
