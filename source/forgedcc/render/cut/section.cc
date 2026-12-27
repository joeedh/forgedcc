#include "forgedcc/render/cut/section.h"

#include <bit>
#include <cmath>

namespace forgedcc::render::cut {

using litestl::util::Vector;

namespace {

double3 wide(const float3 &p)
{
  return double3(p[0], p[1], p[2]);
}

bool same(const float3 &a, const float3 &b)
{
  return a[0] == b[0] && a[1] == b[1] && a[2] == b[2];
}

/* @p from: each segment's triangle. */
void trace(const ClosedMesh &mesh, const Vector<uint32_t> &triangles, const Vector<double> &depth, double tolerance,
           Vector<Segment> *out, Vector<uint32_t> *from)
{
  for (int t = 0; t < int(triangles.size()); t += 3) {
    CutEnd v[3];
    bool in[3];
    int kept = 0;
    for (int i = 0; i < 3; i++) {
      const uint32_t p = triangles.data()[t + i];
      v[i] = {mesh.points.data()[p], depth.data()[p]};
      in[i] = v[i].depth > tolerance;
      kept += in[i];
    }
    if (kept == 0 || kept == 3) {
      continue;
    }
    Segment s;
    for (int i = 0; i < 3; i++) {
      const int j = (i + 1) % 3;
      if (in[i] && !in[j]) {
        s.b = edgePoint(v[i], v[j], tolerance);
      }
      if (!in[i] && in[j]) {
        s.a = edgePoint(v[j], v[i], tolerance);
      }
    }
    if (!same(s.a, s.b)) {
      s.normal = (wide(v[1].point) - wide(v[0].point)).cross(wide(v[2].point) - wide(v[0].point));
      out->append(s);
      from->append(uint32_t(t / 3));
    }
  }
}

/* Whether the segments hold a ring: one whose two ends were joined already. */
bool hasRing(const Vector<Segment> &segments)
{
  KeyTable<2> points(segments.size());
  Vector<uint32_t> up;
  auto root = [&](const float3 &p) {
    const uint64_t x = std::bit_cast<uint32_t>(p[0] + 0.0f), y = std::bit_cast<uint32_t>(p[1] + 0.0f);
    uint32_t i = points.add({{x << 32 | y, std::bit_cast<uint32_t>(p[2] + 0.0f)}});
    if (i == up.size()) {
      up.append(i);
    }
    while (up[i] != i) {
      up[i] = up[up[i]];
      i = up[i];
    }
    return i;
  };
  for (const Segment &s : segments) {
    const uint32_t a = root(s.a), b = root(s.b);
    if (a == b) {
      return true;
    }
    up[a] = b;
  }
  return false;
}

} // namespace

Section traceSection(const ClosedMesh &mesh, const CutPlane &plane, double tolerance)
{
  Section s;
  Vector<double> depth;
  depth.ensure_capacity(mesh.points.size());
  for (const float3 &p : mesh.points) {
    depth.append(plane.depth(wide(p)));
  }
  /* The spaces of segment g, of a triangle in @p walls: the first with the segment if it counts, the others as copies. */
  auto addTo = [&](const Segment &g, uint32_t triangle, const Vector<ClosedMesh::Wall> &walls, int *next, bool counts) {
    bool known = false;
    while (*next < int(walls.size()) && walls[*next].triangle < triangle) {
      ++*next;
    }
    for (int i = *next; i < int(walls.size()) && walls[i].triangle == triangle; i++) {
      s.segments.append(g);
      s.segments.last().spaces = walls[i].spaces;
      s.segments.last().spacesOnly = known || !counts;
      known = true;
    }
    return known;
  };
  Vector<Segment> closed, cut, open;
  Vector<uint32_t> from;
  trace(mesh, mesh.triangles, depth, tolerance, &closed, &from);
  int next = 0;
  s.segments.ensure_capacity(closed.size());
  for (int i = 0; i < int(closed.size()); i++) {
    if (!addTo(closed[i], from[i], mesh.walls, &next, true)) {
      s.segments.append(closed[i]);
    }
  }
  from.clear();
  trace(mesh, mesh.open, depth, tolerance, &cut, &from);
  next = 0;
  for (int i = 0; i < int(cut.size()); i++) {
    if (!addTo(cut[i], from[i], mesh.openWalls, &next, false)) {
      open.append(cut[i]);
    }
  }
  s.cutsOpen = open.size() > 0;
  s.openRing = hasRing(open);
  return s;
}

OutsideTest outsideOf(const ClosedMesh &mesh, const CutPlane &plane, std::function<double3(const double2 &)> toFrame)
{
  return [&mesh, plane, toFrame](int, std::span<const double2> points, Vector<uint8_t> *open) {
    Vector<double3> from;
    for (const double2 &p : points) {
      from.append(toFrame(p));
    }
    openToOutside(mesh, plane, std::span<const double3>(from.data(), from.size()), open);
  };
}

FaceBuilder::FaceBuilder(RenderMesh *out, const double3 &normal, size_t corners)
    : out_(out), normal_(float(normal[0]), float(normal[1]), float(normal[2])), first_(out->vertexCount()), corners_(corners)
{
}

uint32_t FaceBuilder::corner(uint32_t key, const std::function<float3()> &point)
{
  const uint32_t v = first_ + corners_.add({{key}});
  if (v == out_->vertexCount()) {
    const float3 p = point();
    for (int i = 0; i < 3; i++) {
      out_->positions.append(p[i]);
      out_->normals.append(normal_[i]);
    }
  }
  return v;
}

void FaceBuilder::triangle(uint32_t a, uint32_t b, uint32_t c)
{
  if (a != b && b != c && c != a) {
    out_->indices.append(a);
    out_->indices.append(b);
    out_->indices.append(c);
  }
}

bool fillSection(const Section &section, const ClosedMesh &mesh, const CutPlane &plane, RenderMesh *out,
                 FillNotes *notes)
{
  /* Dropping the normal's largest axis keeps the floats as they are, so points on one line stay on one line. */
  int drop = 0;
  for (int i = 1; i < 3; i++) {
    drop = std::fabs(plane.normal[i]) > std::fabs(plane.normal[drop]) ? i : drop;
  }
  const int u = (drop + 1) % 3, v = (drop + 2) % 3;
  const bool turned = plane.normal[drop] < 0.0; /* u, v go clockwise seen from the normal */
  auto flat = [&](const float3 &p) { return double2(p[u], p[v]); };
  auto toFrame = [plane, drop, u, v](const double2 &p) {
    double3 q;
    q[u] = p[0];
    q[v] = p[1];
    q[drop] = (plane.distance - plane.normal[u] * p[0] - plane.normal[v] * p[1]) / plane.normal[drop];
    return q;
  };
  Vector<Piece> pieces;
  pieces.ensure_capacity(section.segments.size());
  for (const Segment &s : section.segments) {
    pieces.append({flat(turned ? s.b : s.a), flat(turned ? s.a : s.b), 0, 0.0, s.spaces, s.spacesOnly});
  }
  const Arrangement r = arrange(std::span<const Piece>(pieces.data(), pieces.size()));
  if (!r.ok) {
    return false;
  }
  const uint8_t marked = mesh.marked;
  const OutsideTest outside = outsideOf(mesh, plane, toFrame);
  const CellOwners owners = ownersOf(r, 1, outside, std::span<const uint8_t>(&marked, 1));
  if (!owners.ok) {
    return false;
  }
  if (notes != nullptr && mesh.marked) {
    notes->lost = owners.lost.size() > 0 && owners.lost[0] != 0;
    notes->emptied = owners.objects.size() == 0 && ownersOf(r, 1, outside).objects.size() > 0;
  }
  Vector<uint32_t> endAt; /* a segment's end at the point: twice the segment, and one more for its second end */
  endAt.resize(r.givenPoints);
  for (uint32_t i = 0; i < uint32_t(r.ends.size()); i++) {
    endAt.data()[r.ends.data()[i]] = i;
  }
  FaceBuilder builder(out, plane.normal, r.points.size());
  auto corner = [&](uint32_t point) {
    return builder.corner(point, [&] {
      if (point < r.givenPoints) {
        const uint32_t e = endAt.data()[point];
        const Segment &s = section.segments.data()[e / 2];
        return ((e & 1) != 0) != turned ? s.b : s.a;
      }
      const double3 p = toFrame(r.points.data()[point]);
      return float3(float(p[0]), float(p[1]), float(p[2]));
    });
  };
  for (int t = 0; t < int(r.cellOf.size()); t++) {
    if (owners.of(r.cellOf.data()[t]).size() > 0) {
      const uint32_t *p = r.triangles.data() + t * 3;
      const uint32_t a = corner(p[0]), b = corner(p[1]), c = corner(p[2]);
      if (turned) {
        builder.triangle(a, c, b);
      }
      else {
        builder.triangle(a, b, c);
      }
    }
  }
  if (out->indices.size() == 0) {
    out->positions.clear();
    out->normals.clear();
  }
  out->computeBounds();
  return true;
}

} // namespace forgedcc::render::cut
