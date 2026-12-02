#include "forgedcc/render/testing/meshes.h"

#include <cmath>

namespace forgedcc::render::testing {

namespace {

constexpr double kPi = 3.14159265358979323846;

void addVertex(RenderMesh &m, const float3 &p, const float3 &n)
{
  for (int i = 0; i < 3; i++) {
    m.positions.append(p[i]);
    m.normals.append(n[i]);
  }
}

void addTriangle(RenderMesh &m, uint32_t a, uint32_t b, uint32_t c)
{
  m.indices.append(a);
  m.indices.append(b);
  m.indices.append(c);
}

RenderMesh start(uint64_t id)
{
  RenderMesh m;
  m.id = id;
  m.version = 1;
  return m;
}

} // namespace

RenderMesh makeBox(uint64_t id, const float3 &h)
{
  RenderMesh m = start(id);
  /* Per face: its normal axis and sign, and two axes u, v with u × v = the normal, so the
   * corners (−u,−v), (+u,−v), (+u,+v), (−u,+v) go counter-clockwise seen from outside. */
  struct Face {
    int axis;
    float sign;
    int u, v;
  };
  const Face faces[6] = {{0, 1, 1, 2}, {0, -1, 2, 1}, {1, 1, 2, 0}, {1, -1, 0, 2}, {2, 1, 0, 1}, {2, -1, 1, 0}};
  const float su[4] = {-1, 1, 1, -1};
  const float sv[4] = {-1, -1, 1, 1};
  for (const Face &f : faces) {
    const uint32_t base = m.vertexCount();
    float3 n(0.0f, 0.0f, 0.0f);
    n[f.axis] = f.sign;
    for (int k = 0; k < 4; k++) {
      float3 p(0.0f, 0.0f, 0.0f);
      p[f.axis] = f.sign * h[f.axis];
      p[f.u] = su[k] * h[f.u];
      p[f.v] = sv[k] * h[f.v];
      addVertex(m, p, n);
    }
    addTriangle(m, base, base + 1, base + 2);
    addTriangle(m, base, base + 2, base + 3);
  }
  m.computeBounds();
  return m;
}

RenderMesh makeUvSphere(uint64_t id, float radius, int segments, int rings)
{
  RenderMesh m = start(id);
  segments = segments < 3 ? 3 : segments;
  rings = rings < 2 ? 2 : rings;
  /* Directions in double, so every vertex is the radius from the centre to float's rounding. */
  auto add = [&](double theta, double phi) {
    const double x = std::sin(theta) * std::cos(phi), y = std::sin(theta) * std::sin(phi), z = std::cos(theta);
    const float3 n{float(x), float(y), float(z)};
    addVertex(m, float3(float(x * radius), float(y * radius), float(z * radius)), n);
  };
  add(0.0, 0.0);
  for (int i = 1; i < rings; i++) {
    for (int j = 0; j < segments; j++) {
      add(kPi * i / rings, 2.0 * kPi * j / segments);
    }
  }
  add(kPi, 0.0);
  const uint32_t top = 0;
  const uint32_t bottom = m.vertexCount() - 1;
  auto ring = [&](int i, int j) { return uint32_t(1 + (i - 1) * segments + (j % segments)); };
  for (int j = 0; j < segments; j++) {
    addTriangle(m, top, ring(1, j), ring(1, j + 1));
  }
  for (int i = 1; i < rings - 1; i++) {
    for (int j = 0; j < segments; j++) {
      const uint32_t a = ring(i, j), b = ring(i, j + 1), c = ring(i + 1, j), d = ring(i + 1, j + 1);
      addTriangle(m, a, c, d);
      addTriangle(m, a, d, b);
    }
  }
  for (int j = 0; j < segments; j++) {
    addTriangle(m, bottom, ring(rings - 1, j + 1), ring(rings - 1, j));
  }
  m.computeBounds();
  return m;
}

RenderMesh makePlane(uint64_t id, float halfX, float halfY)
{
  RenderMesh m = start(id);
  const float3 n(0.0f, 0.0f, 1.0f);
  addVertex(m, float3(-halfX, -halfY, 0.0f), n);
  addVertex(m, float3(halfX, -halfY, 0.0f), n);
  addVertex(m, float3(halfX, halfY, 0.0f), n);
  addVertex(m, float3(-halfX, halfY, 0.0f), n);
  addTriangle(m, 0, 1, 2);
  addTriangle(m, 0, 2, 3);
  m.computeBounds();
  return m;
}

} // namespace forgedcc::render::testing
