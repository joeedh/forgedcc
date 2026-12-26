#include "forgedcc/render/cut/clip.h"

#include "forgedcc/render/cut/key_table.h"

#include <cmath>

namespace forgedcc::render::cut {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Vector;

namespace {

bool finite3(const double3 &v)
{
  return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
}

bool before(const float3 &a, const float3 &b)
{
  for (int i = 0; i < 3; i++) {
    if (a[i] != b[i]) {
      return a[i] < b[i];
    }
  }
  return false;
}

double3 wide(const float3 &p)
{
  return double3(p[0], p[1], p[2]);
}

} // namespace

coredcc::Result<CutPlane> planeThrough(const double3 &point, const double3 &normal)
{
  if (!finite3(point) || !finite3(normal)) {
    return Status::error(StatusCode::InvalidArgument, "the cut's point or normal isn't finite");
  }
  /* Divided by its largest part first, so that the squares can't run out of range. */
  double most = 0.0;
  for (int i = 0; i < 3; i++) {
    most = std::fmax(most, std::fabs(normal[i]));
  }
  if (most == 0.0) {
    return Status::error(StatusCode::InvalidArgument, "the cut's normal is zero");
  }
  CutPlane p;
  for (int i = 0; i < 3; i++) {
    p.normal[i] = normal[i] / most;
  }
  p.normal = p.normal * (1.0 / std::sqrt(p.normal.dot(p.normal)));
  p.distance = p.normal.dot(point);
  if (!std::isfinite(p.distance)) {
    return Status::error(StatusCode::InvalidArgument, "the cut's point is too far off");
  }
  return p;
}

bool planeInFrame(const CutPlane &plane, const Mat4d &world, CutPlane *out)
{
  double3 n;
  for (int c = 0; c < 3; c++) {
    n[c] = plane.normal[0] * world.at(0, c) + plane.normal[1] * world.at(1, c) + plane.normal[2] * world.at(2, c);
  }
  const double length = std::sqrt(n.dot(n));
  if (!(length > 0.0)) {
    return false;
  }
  const double3 origin(world.at(0, 3), world.at(1, 3), world.at(2, 3));
  out->normal = n * (1.0 / length);
  out->distance = plane.depth(origin) / length;
  return std::isfinite(out->distance);
}

double floatStep(const RenderMesh &mesh)
{
  float most = 0.0f;
  for (int i = 0; i < 3 && !mesh.bounds.empty(); i++) {
    most = std::fmax(most, std::fmax(std::fabs(mesh.bounds.min[i]), std::fabs(mesh.bounds.max[i])));
  }
  return double(std::nextafter(most, std::numeric_limits<float>::max())) - double(most);
}

double snapTolerance(const RenderMesh &mesh)
{
  if (mesh.bounds.empty()) {
    return 0.0;
  }
  const double3 size = wide(mesh.bounds.max) - wide(mesh.bounds.min);
  return std::fmax(1e-6 * std::sqrt(size.dot(size)), 4.0 * floatStep(mesh));
}

float3 edgePoint(const CutEnd &kept, const CutEnd &left, double tolerance, double *share)
{
  if (left.depth >= -tolerance) {
    if (share != nullptr) {
      *share = 1.0;
    }
    return left.point;
  }
  const bool turned = before(left.point, kept.point);
  const CutEnd &a = turned ? left : kept, &b = turned ? kept : left;
  const double t = a.depth / (a.depth - b.depth);
  if (share != nullptr) {
    *share = turned ? 1.0 - t : t;
  }
  float3 p;
  for (int i = 0; i < 3; i++) {
    p[i] = float(a.point[i] + t * (double(b.point[i]) - a.point[i]));
  }
  return p;
}

PlaneSide sideOf(const RenderMesh &mesh, const CutPlane &plane, double tolerance)
{
  return sideOf(mesh.bounds, plane, tolerance);
}

PlaneSide sideOf(const Bounds3f &box, const CutPlane &plane, double tolerance)
{
  if (box.empty()) {
    return PlaneSide::Kept;
  }
  double low = plane.distance, high = plane.distance;
  for (int i = 0; i < 3; i++) {
    const double a = plane.normal[i] * box.min[i], b = plane.normal[i] * box.max[i];
    low -= std::fmax(a, b);
    high -= std::fmin(a, b);
  }
  return low > tolerance ? PlaneSide::Kept : high <= tolerance ? PlaneSide::LeftOut : PlaneSide::Crossing;
}

PlaneSide clipMesh(const RenderMesh &mesh, const CutPlane &plane, double tolerance, RenderMesh *out)
{
  const uint32_t n = mesh.vertexCount();
  const bool faces = mesh.faces.size() == n;
  for (const RenderUvSet &s : mesh.uvSets) {
    out->uvSets.append(RenderUvSet());
    out->uvSets.last().name = s.name;
  }
  Vector<double> depth;
  Vector<uint32_t> at; /* the vertex in out, or kNoIndex */
  depth.resize(n);
  at.resize(n);
  for (uint32_t v = 0; v < n; v++) {
    depth.data()[v] = plane.depth(wide(mesh.position(v)));
    at.data()[v] = kNoIndex;
  }
  /* A vertex a share `t` of the way from `from` to `to`; the caller has worked out its place and normal. */
  auto append = [&](const float3 &p, const float3 &normal, uint32_t from, uint32_t to, double t) {
    const uint32_t id = out->vertexCount();
    for (int i = 0; i < 3; i++) {
      out->positions.append(p[i]);
      out->normals.append(normal[i]);
    }
    if (faces) {
      out->faces.append(mesh.faces[int(from)]);
    }
    for (int s = 0; s < int(mesh.uvSets.size()); s++) {
      const float *a = mesh.uvSets[s].uvs.data() + size_t(from) * 2, *b = mesh.uvSets[s].uvs.data() + size_t(to) * 2;
      for (int c = 0; c < 2; c++) {
        out->uvSets[s].uvs.append(float(a[c] + t * (double(b[c]) - a[c])));
      }
    }
    return id;
  };
  auto keep = [&](uint32_t v) {
    uint32_t &id = at.data()[v];
    if (id == kNoIndex) {
      id = append(mesh.position(v), mesh.normal(v), v, v, 0.0);
    }
    return id;
  };
  auto cross = [&](uint32_t a, uint32_t b) {
    double t = 0.0;
    const float3 p = edgePoint({mesh.position(a), depth[int(a)]}, {mesh.position(b), depth[int(b)]}, tolerance, &t);
    if (t == 1.0) {
      return keep(b);
    }
    const float3 na = mesh.normal(a), nb = mesh.normal(b);
    double3 normal;
    for (int i = 0; i < 3; i++) {
      normal[i] = na[i] + t * (double(nb[i]) - na[i]);
    }
    const double length = std::sqrt(normal.dot(normal));
    float3 unit = na; /* opposite normals have no middle */
    for (int i = 0; i < 3 && length > 1e-6; i++) {
      unit[i] = float(normal[i] / length);
    }
    return append(p, unit, a, b, t);
  };
  bool changed = false;
  int part = -1; /* the one whose triangles are being written */
  for (int t = 0; t < int(mesh.indices.size()); t += 3) {
    while (part + 1 < int(mesh.parts.size()) && mesh.parts[part + 1].firstIndex <= uint32_t(t)) {
      part++;
      out->parts.append({uint32_t(out->indices.size()), 0});
    }
    uint32_t v[3], poly[4];
    bool in[3];
    for (int i = 0; i < 3; i++) {
      v[i] = mesh.indices[t + i];
      in[i] = depth[int(v[i])] > tolerance;
    }
    changed = changed || !in[0] || !in[1] || !in[2];
    int count = 0;
    for (int i = 0; i < 3; i++) {
      const int j = (i + 1) % 3;
      if (in[i]) {
        poly[count++] = keep(v[i]);
      }
      if (in[i] != in[j]) {
        poly[count++] = in[i] ? cross(v[i], v[j]) : cross(v[j], v[i]);
      }
    }
    for (int i = 2; i < count; i++) {
      if (poly[0] != poly[i - 1] && poly[i - 1] != poly[i] && poly[i] != poly[0]) {
        out->indices.append(poly[0]);
        out->indices.append(poly[i - 1]);
        out->indices.append(poly[i]);
      }
    }
  }
  if (!changed) {
    return PlaneSide::Kept;
  }
  if (out->indices.size() == 0) {
    return PlaneSide::LeftOut;
  }
  /* Those at the end without triangles, and then where each ends: where the next one starts. */
  while (out->parts.size() < mesh.parts.size()) {
    out->parts.append({uint32_t(out->indices.size()), 0});
  }
  for (int i = 0; i < int(out->parts.size()); i++) {
    const bool last = i + 1 == int(out->parts.size());
    out->parts[i].indexCount =
        (last ? uint32_t(out->indices.size()) : out->parts[i + 1].firstIndex) - out->parts[i].firstIndex;
  }
  out->computeBounds();
  return PlaneSide::Crossing;
}

} // namespace forgedcc::render::cut
