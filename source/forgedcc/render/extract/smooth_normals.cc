#include "forgedcc/render/extract/smooth_normals.h"

#include "forgedcc/render/cut/key_table.h"

#include "litestl/util/vector.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace forgedcc::render::extract {

using cut::KeyTable;
using litestl::util::Vector;

namespace {

constexpr double kDegree = std::numbers::pi / 180.0;
/* Faces up to this far apart are one flat part. */
constexpr double kFlat = 0.05 * kDegree;
/* An edge of exactly the limit counts as soft, whichever way its normals were rounded. */
constexpr double kRounding = 0.001 * kDegree;
constexpr uint32_t kNone = 0xffffffffu;

struct Normal {
  double x = 0.0, y = 0.0, z = 0.0;
};

double dot(const Normal &a, const Normal &b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

Normal difference(const float *to, const float *from)
{
  return {double(to[0]) - from[0], double(to[1]) - from[1], double(to[2]) - from[2]};
}

template <typename T> Vector<T> filled(size_t count, T value)
{
  Vector<T> v;
  v.resize(count);
  std::fill(v.begin(), v.end(), value);
  return v;
}

/* Numbers in groups, each called by its smallest member. */
class Groups {
public:
  explicit Groups(size_t count)
  {
    up_.resize(count);
    for (uint32_t i = 0; i < uint32_t(count); i++) {
      up_.data()[i] = i;
    }
  }
  uint32_t of(uint32_t i)
  {
    uint32_t *up = up_.data();
    while (up[i] != i) {
      i = up[i] = up[up[i]];
    }
    return i;
  }
  void join(uint32_t a, uint32_t b)
  {
    a = of(a);
    b = of(b);
    up_.data()[std::max(a, b)] = std::min(a, b);
  }

private:
  Vector<uint32_t> up_;
};

/* What triangles have an edge between two positions. `low` and `high` are the vertices of the first two at the position with
 * the smaller and the larger number. */
struct Edge {
  uint32_t sides = 0;
  uint32_t low[2] = {}, high[2] = {};
  bool rises[2] = {};
};

/* A corner of a face, with what it adds to an average. */
struct Corner {
  Normal normal;
  double angle = 0.0;
  uint32_t part = 0;
  double partArea = 0.0;
  uint32_t vertex = 0;
};

/* The mesh's corners and faces. A face is called by its smallest vertex, and arrays about faces have an item for each vertex. */
struct Faces {
  Vector<Normal> normals;
  Vector<double> angles;
  Vector<double> areas;
  Vector<uint8_t> flat;
  Groups faces;
  Vector<Edge> edges;

  explicit Faces(const RenderMesh &mesh)
      : angles(filled(mesh.vertexCount(), 0.0)), areas(filled(mesh.vertexCount(), 0.0)),
        flat(filled(mesh.vertexCount(), uint8_t(1))), faces(mesh.vertexCount())
  {
    readNormals(mesh);
    readTriangles(mesh);
    const double same = std::cos(kFlat);
    for (uint32_t i = 0; i < uint32_t(mesh.vertexCount()); i++) {
      const uint32_t face = faces.of(i);
      if (!(dot(normals.data()[i], normals.data()[face]) >= same)) {
        flat.data()[face] = 0;
      }
    }
  }

private:
  void readNormals(const RenderMesh &mesh)
  {
    normals.resize(mesh.vertexCount());
    for (size_t i = 0; i < mesh.vertexCount(); i++) {
      const float *n = mesh.normals.data() + i * 3;
      const Normal read = {n[0], n[1], n[2]};
      const double length = std::sqrt(dot(read, read));
      normals.data()[i] = length > 0.0 ? Normal{read.x / length, read.y / length, read.z / length} : Normal();
    }
  }
  /* The number of each vertex's position. */
  static Vector<uint32_t> places(const RenderMesh &mesh)
  {
    Vector<uint32_t> out;
    out.resize(mesh.vertexCount());
    KeyTable<2> numbers(mesh.vertexCount() / 3);
    const auto bits = [](float f) { return uint64_t(std::bit_cast<uint32_t>(f + 0.0f)); }; /* -0 becomes 0 */
    for (size_t i = 0; i < mesh.vertexCount(); i++) {
      const float *p = mesh.positions.data() + i * 3;
      out.data()[i] = numbers.add({{bits(p[0]) << 32 | bits(p[1]), bits(p[2])}});
    }
    return out;
  }
  void readTriangles(const RenderMesh &mesh)
  {
    const Vector<uint32_t> place = places(mesh);
    const size_t triangles = mesh.indices.size() / 3;
    KeyTable<1> numbers(triangles * 3 / 2);
    edges.ensure_capacity(triangles * 3 / 2);
    Vector<double> size;
    size.resize(triangles);
    for (size_t t = 0; t < triangles; t++) {
      const uint32_t *v = mesh.indices.data() + t * 3;
      for (int k = 0; k < 3; k++) {
        const uint32_t a = v[k], b = v[(k + 1) % 3], c = v[(k + 2) % 3];
        const float *at = mesh.positions.data() + size_t(a) * 3;
        const Normal u = difference(mesh.positions.data() + size_t(b) * 3, at);
        const Normal w = difference(mesh.positions.data() + size_t(c) * 3, at);
        const Normal cross = {u.y * w.z - u.z * w.y, u.z * w.x - u.x * w.z, u.x * w.y - u.y * w.x};
        const double twice = std::sqrt(dot(cross, cross));
        angles.data()[a] += std::atan2(twice, dot(u, w));
        size.data()[t] = twice * 0.5;
        addSide(&numbers, place.data()[a], place.data()[b], a, b);
      }
      faces.join(v[0], v[1]);
      faces.join(v[1], v[2]);
    }
    for (size_t t = 0; t < triangles; t++) {
      areas.data()[faces.of(mesh.indices.data()[t * 3])] += size.data()[t];
    }
  }
  void addSide(KeyTable<1> *numbers, uint32_t from, uint32_t to, uint32_t a, uint32_t b)
  {
    if (from == to) {
      return; /* a side without length */
    }
    const uint32_t number = numbers->add(cut::edgeKey(from, to));
    if (number == edges.size()) {
      edges.append(Edge());
    }
    Edge &e = edges.data()[number];
    if (e.sides < 2) {
      const bool rises = from < to;
      e.low[e.sides] = rises ? a : b;
      e.high[e.sides] = rises ? b : a;
      e.rises[e.sides] = rises;
    }
    e.sides++;
  }
};

/* The normal of corner @p own among those around its position; false when it keeps the one it has. */
bool averageAt(const Corner &own, const Vector<Corner> &around, double soft, Normal *out)
{
  Normal sum;
  const Corner *largest = nullptr;
  double second = 0.0;
  for (const Corner &c : around) {
    if (&c != &own && !(dot(c.normal, own.normal) >= soft)) {
      continue;
    }
    sum = {sum.x + c.angle * c.normal.x, sum.y + c.angle * c.normal.y, sum.z + c.angle * c.normal.z};
    if (largest != nullptr && c.part == largest->part) {
      continue;
    }
    if (largest == nullptr || c.partArea > largest->partArea) {
      second = largest == nullptr ? 0.0 : largest->partArea;
      largest = &c;
    }
    else {
      second = std::max(second, c.partArea);
    }
  }
  if (largest->partArea >= 2.0 * second) {
    *out = largest->normal;
    return largest->part != own.part;
  }
  const double length = std::sqrt(dot(sum, sum));
  *out = {sum.x / length, sum.y / length, sum.z / length};
  return length > 1e-9;
}

} // namespace

void smoothNormals(float limit, RenderMesh *mesh)
{
  const size_t vertices = mesh->vertexCount();
  if (!(limit > 0.0f) || vertices == 0 || mesh->normals.size() != vertices * 3) {
    return;
  }
  Faces f(*mesh);
  const double soft = std::cos(std::min(double(limit) + kRounding, std::numbers::pi)), same = std::cos(kFlat);
  Groups fans(vertices), parts(vertices);
  bool any = false;
  for (const Edge &e : f.edges) {
    const uint32_t a = f.faces.of(e.low[0]), b = f.faces.of(e.low[1]);
    if (e.sides != 2 || a == b || e.rises[0] == e.rises[1] || !f.flat.data()[a] || !f.flat.data()[b]) {
      continue;
    }
    const double between = dot(f.normals.data()[a], f.normals.data()[b]);
    if (between >= soft) {
      fans.join(e.low[0], e.low[1]);
      fans.join(e.high[0], e.high[1]);
      any = true;
    }
    if (between >= same) {
      parts.join(a, b);
    }
  }
  if (!any) {
    return;
  }
  Vector<double> partAreas = filled(vertices, 0.0);
  for (uint32_t i = 0; i < uint32_t(vertices); i++) {
    if (f.faces.of(i) == i) {
      partAreas.data()[parts.of(i)] += f.areas.data()[i];
    }
  }
  /* Each fan's vertices as a list, in their order. */
  Vector<uint32_t> first = filled(vertices, kNone), next = filled(vertices, kNone);
  for (uint32_t i = uint32_t(vertices); i-- > 0;) {
    const uint32_t fan = fans.of(i);
    next.data()[i] = first.data()[fan];
    first.data()[fan] = i;
  }
  Vector<Corner> around;
  for (uint32_t fan = 0; fan < uint32_t(vertices); fan++) {
    if (first.data()[fan] == kNone || next.data()[first.data()[fan]] == kNone) {
      continue; /* not a fan's name, or a corner by itself */
    }
    around.clear();
    for (uint32_t i = first.data()[fan]; i != kNone; i = next.data()[i]) {
      const uint32_t part = parts.of(f.faces.of(i));
      around.append({f.normals.data()[i], f.angles.data()[i], part, partAreas.data()[part], i});
    }
    for (const Corner &own : around) {
      Normal n;
      if (averageAt(own, around, soft, &n)) {
        float *to = mesh->normals.data() + size_t(own.vertex) * 3;
        to[0] = float(n.x);
        to[1] = float(n.y);
        to[2] = float(n.z);
      }
    }
  }
}

} // namespace forgedcc::render::extract
