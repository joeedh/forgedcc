#include "scenes.h"

#include "forgedcc/render/gather/sampling.h"
#include "forgedcc/render/testing/meshes.h"

namespace forgedcc::render::gather {

using namespace copies;

namespace {

RenderMesh inTwoParts(RenderMesh m)
{
  const uint32_t half = m.triangleCount() / 2 * 3;
  m.parts.append({0, half});
  m.parts.append({half, uint32_t(m.indices.size()) - half});
  return m;
}

/* A box, each side in @p pieces by @p pieces squares. */
RenderMesh dividedBox(uint64_t id, const float3 &half, int pieces)
{
  const RenderMesh whole = testing::makeBox(id, half);
  if (pieces == 1) {
    return whole;
  }
  RenderMesh m;
  m.id = id;
  m.version = whole.version;
  for (int side = 0; side < 6; side++) {
    const int axis = side / 2, u = (axis + 1) % 3, v = (axis + 2) % 3;
    const float to = side % 2 == 0 ? 1.0f : -1.0f;
    const uint32_t first = m.vertexCount();
    for (int i = 0; i <= pieces; i++) {
      for (int k = 0; k <= pieces; k++) {
        float3 p(0.0f, 0.0f, 0.0f), n(0.0f, 0.0f, 0.0f);
        p[axis] = to * half[axis];
        p[u] = to * half[u] * (2.0f * float(i) / float(pieces) - 1.0f);
        p[v] = half[v] * (2.0f * float(k) / float(pieces) - 1.0f);
        n[axis] = to;
        for (int c = 0; c < 3; c++) {
          m.positions.append(p[c]);
          m.normals.append(n[c]);
        }
      }
    }
    const uint32_t row = uint32_t(pieces) + 1;
    for (uint32_t i = 0; i < uint32_t(pieces); i++) {
      for (uint32_t k = 0; k < uint32_t(pieces); k++) {
        const uint32_t a = first + i * row + k;
        for (const uint32_t corner : {a, a + row, a + row + 1, a, a + row + 1, a + 1}) {
          m.indices.append(corner);
        }
      }
    }
  }
  m.computeBounds();
  return m;
}

} // namespace

Mixed mixed(float radiance, int lamps, int stones, int pieces)
{
  Mixed m;
  Random random(11);
  const RenderMaterial red = material(float3(0.7f, 0.15f, 0.1f), 0.0f, 0.8f),
                       white = material(float3(0.8f, 0.8f, 0.75f), 0.0f, 0.8f),
                       green = material(float3(0.15f, 0.5f, 0.2f), 0.0f, 0.8f);
  RenderMaterial glow = white;
  glow.emission = float3(radiance, 0.8f * radiance, 0.5f * radiance);
  m.plain.addMesh(inTwoParts(testing::makeUvSphere(100, 0.7f, 16, 9)), {red, white});
  m.plain.addMesh(testing::makeBox(101, float3(0.5f, 0.4f, 0.7f)), {green});
  m.plain.own.push_back(material(float3(0.1f, 0.2f, 0.8f), 0.0f, 0.8f));
  m.lamps.addMesh(dividedBox(102, float3(0.15f, 0.15f, 0.1f), pieces), {glow});
  m.unshadowed.addMesh(testing::makeBox(103, float3(0.4f, 0.4f, 0.4f)), {red});
  const auto place = [&](int i, double low, double high) {
    const double x = 20.0 * random.next() - 10.0, y = 20.0 * random.next() - 10.0,
                 z = low + (high - low) * random.next();
    const double3 axis(random.next() - 0.5, random.next() - 0.5, random.next() - 0.5);
    const double turn = 6.0 * random.next();
    const double a = 0.4 + random.next(), b = 0.4 + random.next(), c = 0.4 + random.next();
    return Mat4d::translation(double3(x, y, z)) * Mat4d::rotation(axis, turn) *
           Mat4d::scaling(double3(i % 3 == 0 ? -a : a, b, c));
  };
  for (int i = 0; i < stones; i++) {
    m.plain.add(i % 2, place(i, 0.2, 2.0), i % 5 == 0 ? 0 : -1);
  }
  for (int i = 0; i < lamps; i++) {
    m.lamps.add(0, place(i, 1.5, 3.0));
  }
  for (int i = 0; i < 40; i++) {
    m.unshadowed.add(0, place(i, 0.2, 2.0));
  }
  m.speck.addMesh(testing::makeBox(104, float3(0.01f, 0.01f, 0.01f)), {white});
  m.speck.add(0, Mat4d::translation(double3(0.0, 0.0, -0.5)));
  RenderWorld &w = m.ground;
  w.meshes.append(testing::makePlane(1, 14, 14));
  w.objects.append(rtest::object(1, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.9f));
  w.lights.sun.direction = float3(0.5f, 0.45f, -0.7f);
  w.lights.sun.intensity = 1.0f;
  w.lights.environment.color = float3(0.2f, 0.25f, 0.3f);
  w.camera.world = lookAt(double3(-5.0, -16.0, 10.0), double3(0, 0, 0.5), double3(0, 0, 1));
  w.camera.fovY = 0.9;
  return m;
}

RenderWorld worldOf(const Mixed &m, bool shared, const Mat4d &parent)
{
  RenderWorld w = m.ground;
  const CopyModel *lists[3] = {&m.plain, &m.lamps, &m.unshadowed};
  for (int k = 0; k < 3; k++) {
    if (lists[k]->copies.empty()) {
      continue;
    }
    const int from = int(w.objects.size());
    if (shared) {
      addCopies(&w, *lists[k], uint32_t(10 + k), parent);
    }
    else {
      addObjects(&w, *lists[k], uint32_t(10000 * (k + 1)), parent);
    }
    for (int i = from; k == 2 && i < int(w.objects.size()); i++) {
      w.objects[i].castsShadows = false;
    }
  }
  addCopies(&w, m.speck, 900, parent);
  return w;
}

} // namespace forgedcc::render::gather
