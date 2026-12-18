/* Solids for the back-face pass's experiment and tests (solids.h). */
#include "solids.h"

#include <algorithm>
#include <cmath>

namespace rtest::solids {

using forgedcc::render::RenderMesh;

namespace {

V3 operator-(V3 a, V3 b)
{
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}
V3 operator+(V3 a, V3 b)
{
  return {a.x + b.x, a.y + b.y, a.z + b.z};
}
V3 operator*(V3 a, double s)
{
  return {a.x * s, a.y * s, a.z * s};
}


} // namespace

RenderMesh meshOf(uint64_t id, const std::vector<Polygon> &polys, V3 centre, int flip)
{
  RenderMesh m;
  m.id = id;
  m.version = 1;
  for (int f = 0; f < int(polys.size()); f++) {
    Polygon p = polys[f];
    V3 n{0, 0, 0}, mid{0, 0, 0};
    for (size_t i = 0; i < p.size(); i++) {
      const V3 a = p[i], b = p[(i + 1) % p.size()];
      n = n + V3{(a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y)};
      mid = mid + a * (1.0 / p.size());
    }
    const V3 out = mid - centre;
    if ((n.x * out.x + n.y * out.y + n.z * out.z < 0) != (f == flip)) {
      std::reverse(p.begin(), p.end());
      n = n * -1.0;
    }
    const double len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    const uint32_t base = m.vertexCount();
    for (const V3 &v : p) {
      for (double c : {v.x, v.y, v.z}) {
        m.positions.append(float(c));
      }
      for (double c : {n.x / len, n.y / len, n.z / len}) {
        m.normals.append(float(c));
      }
      m.faces.append(float(f));
    }
    for (uint32_t i = 1; i + 1 < p.size(); i++) {
      for (uint32_t k : {base, base + i, base + i + 1}) {
        m.indices.append(k);
      }
    }
  }
  m.computeBounds();
  return m;
}

RenderMesh meshOfFaces(uint64_t id, const std::vector<Polygon> &polys, const std::vector<int> &faces)
{
  RenderMesh m = meshOf(id, polys, {0, 0, 0});
  /* meshOf may have turned polygons to face away from the origin: build again as given. */
  m.positions.clear();
  m.normals.clear();
  m.indices.clear();
  m.faces.clear();
  for (int f = 0; f < int(polys.size()); f++) {
    const Polygon &p = polys[f];
    V3 n{0, 0, 0};
    for (size_t i = 0; i < p.size(); i++) {
      const V3 a = p[i], b = p[(i + 1) % p.size()];
      n = n + V3{(a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y)};
    }
    const double len = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
    const uint32_t base = m.vertexCount();
    for (const V3 &v : p) {
      for (double c : {v.x, v.y, v.z}) {
        m.positions.append(float(c));
      }
      for (double c : {n.x / len, n.y / len, n.z / len}) {
        m.normals.append(float(c));
      }
      m.faces.append(float(faces[f]));
    }
    for (uint32_t i = 1; i + 1 < p.size(); i++) {
      for (uint32_t k : {base, base + i, base + i + 1}) {
        m.indices.append(k);
      }
    }
  }
  m.computeBounds();
  return m;
}

Polygon facing(Polygon p, V3 outward)
{
  V3 n{0, 0, 0};
  for (size_t i = 0; i < p.size(); i++) {
    const V3 a = p[i], b = p[(i + 1) % p.size()];
    n = n + V3{(a.y - b.y) * (a.z + b.z), (a.z - b.z) * (a.x + b.x), (a.x - b.x) * (a.y + b.y)};
  }
  if (n.x * outward.x + n.y * outward.y + n.z * outward.z < 0) {
    std::reverse(p.begin(), p.end());
  }
  return p;
}

/* A box from −h to h, with the top (+z) cut into n × n and each side into s strips: T-junctions where they meet. */
std::vector<Polygon> box(V3 h, int n, int s, bool open)
{
  std::vector<Polygon> p;
  for (int i = 0; i < n; i++) {
    for (int j = 0; j < n && !open; j++) {
      const double x0 = -h.x + 2 * h.x * i / n, x1 = -h.x + 2 * h.x * (i + 1) / n;
      const double y0 = -h.y + 2 * h.y * j / n, y1 = -h.y + 2 * h.y * (j + 1) / n;
      p.push_back({{x0, y0, h.z}, {x1, y0, h.z}, {x1, y1, h.z}, {x0, y1, h.z}});
    }
  }
  p.push_back({{-h.x, -h.y, -h.z}, {h.x, -h.y, -h.z}, {h.x, h.y, -h.z}, {-h.x, h.y, -h.z}});
  for (int k = 0; k < s; k++) {
    const double a = -1 + 2.0 * k / s, b = -1 + 2.0 * (k + 1) / s;
    p.push_back({{a * h.x, -h.y, -h.z}, {b * h.x, -h.y, -h.z}, {b * h.x, -h.y, h.z}, {a * h.x, -h.y, h.z}});
    p.push_back({{a * h.x, h.y, -h.z}, {b * h.x, h.y, -h.z}, {b * h.x, h.y, h.z}, {a * h.x, h.y, h.z}});
    p.push_back({{-h.x, a * h.y, -h.z}, {-h.x, b * h.y, -h.z}, {-h.x, b * h.y, h.z}, {-h.x, a * h.y, h.z}});
    p.push_back({{h.x, a * h.y, -h.z}, {h.x, b * h.y, -h.z}, {h.x, b * h.y, h.z}, {h.x, a * h.y, h.z}});
  }
  return p;
}

/* A prism whose cross-section in x and z is a triangle with an angle of @p degrees at the origin. */
std::vector<Polygon> wedge(double degrees)
{
  const double a = degrees * 3.14159265358979323846 / 180.0;
  const V3 A{-0.5, 0, 0}, B{0.5, 0, 0}, C{-0.5 + std::cos(a), 0, std::sin(a)};
  const V3 y0{0, -0.5, 0}, y1{0, 0.5, 0};
  return {{A + y0, B + y0, B + y1, A + y1},
          {A + y0, C + y0, C + y1, A + y1},
          {B + y0, C + y0, C + y1, B + y1},
          {A + y0, B + y0, C + y0},
          {A + y1, B + y1, C + y1}};
}

} // namespace rtest::solids
