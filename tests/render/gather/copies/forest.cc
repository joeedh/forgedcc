#include "scenes.h"

#include "forgedcc/render/gather/sampling.h"
#include "forgedcc/render/testing/meshes.h"

#include <algorithm>
#include <cmath>

namespace forgedcc::render::gather {

using namespace copies;

namespace {

/* A crown of scattered triangles, 3 m in radius and 7 m high, on a trunk. */
RenderMesh treeMesh(uint64_t id, int triangles, double leaves)
{
  RenderMesh m;
  m.id = id;
  m.version = 1;
  Random random(17);
  const auto triangle = [&](const double3 &a, const double3 &b, const double3 &c) {
    double3 n = (b - a).cross(c - a);
    n.normalize();
    for (const double3 &p : {a, b, c}) {
      m.indices.append(m.vertexCount());
      for (int k = 0; k < 3; k++) {
        m.positions.append(float(p[k]));
        m.normals.append(float(n[k]));
      }
    }
  };
  constexpr int kSides = 5;
  for (int i = 0; i < kSides; i++) {
    const double a = 2.0 * kPi * i / kSides, b = 2.0 * kPi * (i + 1) / kSides;
    const double3 p(0.2 * std::cos(a), 0.2 * std::sin(a), 0.0), q(0.2 * std::cos(b), 0.2 * std::sin(b), 0.0), up(0, 0, 6.0);
    triangle(p, q, q + up);
    triangle(p, q + up, p + up);
  }
  const int count = triangles - 2 * kSides;
  const double side = std::sqrt(2.0 * leaves * kPi * 9.0 / count);
  for (int i = 0; i < count; i++) {
    double3 p;
    do {
      p = double3(2.0 * random.next() - 1.0, 2.0 * random.next() - 1.0, 2.0 * random.next() - 1.0);
    } while (p.dot(p) > 1.0);
    double3 n(2.0 * random.next() - 1.0, 2.0 * random.next() - 1.0, 2.0 * random.next() - 1.0), s, t;
    n.normalize();
    across(n, &s, &t);
    const double3 at(3.0 * p[0], 3.0 * p[1], 6.0 + 3.5 * p[2]);
    triangle(at - (s + t) * (side / 3.0), at + (s * 2.0 - t) * (side / 3.0), at + (t * 2.0 - s) * (side / 3.0));
  }
  m.computeBounds();
  return m;
}

RenderMesh stoneMesh(uint64_t id, int triangles)
{
  /* 2 * segments * (rings - 1) triangles, about twice as many segments as rings. */
  const int rings = (std::max)(3, int(std::sqrt(triangles / 4.0) + 1.0));
  const int segments = (std::max)(3, int(std::lround(triangles / 2.0 / (rings - 1))));
  return testing::makeUvSphere(id, 1.0f, segments, rings);
}

Mat4d placeOf(Random &random, double x, double y, double tilt, bool mirrored)
{
  const double size = 0.7 + 0.6 * random.next();
  return Mat4d::translation(double3(x, y, 0.0)) *
         Mat4d::rotation(double3(random.next() - 0.5, random.next() - 0.5, 0.0), tilt * random.next()) *
         Mat4d::rotation(double3(0, 0, 1), 2.0 * kPi * random.next()) *
         Mat4d::scaling(double3(mirrored ? -size : size, size, size * (0.8 + 0.4 * random.next())));
}

} // namespace

void Model::move(int step)
{
  if (power()) {
    movePole(&line, asked.copies / 2, step % 2 == 0 ? 0.01 : -0.01, nextMesh);
    nextMesh += 6;
    split();
    return;
  }
  CopyModel::Copy &c = list.copies[list.copies.size() / 2];
  c.at = Mat4d::translation(double3(step % 2 == 0 ? 0.01 : -0.01, 0, 0)) * c.at;
}

/* The power line's wires apart, if asked. Meshes that no copy uses any more go. */
void Model::split()
{
  list = CopyModel();
  loose = CopyModel();
  std::vector<int> to(line.model.meshes.size(), -1);
  const int poleMeshes = asked.kind == "whole" ? 1 : 3;
  for (const CopyModel::Copy &c : line.model.copies) {
    CopyModel &m = asked.wiresFlat && c.mesh >= poleMeshes ? loose : list;
    int &row = to[size_t(c.mesh)];
    if (row < 0) {
      row = m.addMesh(line.model.meshes[size_t(c.mesh)], line.model.materials[size_t(c.mesh)]);
    }
    m.add(row, c.at, c.material);
  }
}

RenderWorld Model::world(bool shared, uint64_t version) const
{
  RenderWorld w = ground;
  addObjects(&w, loose, 10000000, Mat4d());
  if (shared) {
    addCopies(&w, list, 2, Mat4d());
    w.placements.last().version = version;
  }
  else {
    addObjects(&w, list, 2, Mat4d());
  }
  return w;
}

uint64_t Model::triangles() const
{
  uint64_t all = 0;
  for (const CopyModel *m : {&list, &loose}) {
    for (const CopyModel::Copy &c : m->copies) {
      all += m->meshes[size_t(c.mesh)].triangleCount();
    }
  }
  return all;
}

std::unique_ptr<Model> makeModel(const Asked &a)
{
  auto m = std::make_unique<Model>();
  m->asked = a;
  if (a.kind == "poles" || a.kind == "whole") {
    m->line = powerLine(a.copies, a.kind == "whole");
    m->split();
    m->ground = powerLineWorld(a.copies, true, a.size, a.size);
    if (a.inside) {
      /* Along the row, from below the wires of the middle of the line. */
      const Mat4d &pole = m->line.model.copies[size_t(m->line.poleAt[size_t(a.copies / 2)])].at;
      const double3 at = pole.point(double3(0, 0, 0));
      m->ground.camera.world = lookAt(at + double3(-14.0, -9.0, 3.0), at + double3(4.0, 0.0, 6.0), double3(0, 0, 1));
      m->ground.camera.fovY = 0.9;
      m->ground.camera.nearClip = 0.05;
    }
    return m;
  }
  const bool forest = a.kind == "forest";
  Random random(3);
  /* A tree's box is about 6 x 6 m, a stone's 2 x 2. */
  const double spacing = forest ? 6.0 / std::sqrt(a.depth) : 6.0;
  const int across = int(std::ceil(std::sqrt(double(a.copies))));
  const double wide = spacing * across;
  if (forest) {
    m->list.addMesh(treeMesh(1000, a.triangles, a.leaves), {material(float3(0.25f, 0.5f, 0.15f), 0.0f, 0.8f)});
  }
  else {
    m->list.addMesh(stoneMesh(1000, a.triangles), {material(float3(0.55f, 0.5f, 0.45f), 0.0f, 0.8f)});
  }
  for (int i = 0; i < a.copies; i++) {
    const double jitter = forest ? 0.8 * spacing : 0.0;
    const double x = (i % across + 0.5) * spacing - 0.5 * wide + jitter * (random.next() - 0.5);
    const double y = (i / across + 0.5) * spacing - 0.5 * wide + jitter * (random.next() - 0.5);
    m->list.add(0, placeOf(random, x, y, forest ? 0.15 : 1.0, i % 3 == 0));
  }
  RenderWorld &w = m->ground;
  w.meshes.append(testing::makePlane(1, float(0.5 * wide + 10.0), float(0.5 * wide + 10.0)));
  w.objects.append(rtest::object(1, 1, Mat4d(), float3(0.3f, 0.25f, 0.2f), 0.0f, 0.9f));
  w.lights.sun.direction = float3(0.5f, 0.45f, -0.7f);
  w.lights.sun.shadowed = true;
  w.lights.environment.color = float3(0.45f, 0.58f, 0.75f);
  /* About 30 trees across the picture, whatever their number. */
  const double seen = (std::min)(wide, 12.0 * (std::max)(spacing, 3.0));
  if (a.inside) {
    w.camera.world = lookAt(double3(0.0, -0.3 * wide, 1.7), double3(0.0, 0.0, 4.0), double3(0, 0, 1));
  }
  else {
    w.camera.world = lookAt(double3(-0.4 * seen, -seen, 0.8 * seen + 8.0), double3(0, 0, 2.0), double3(0, 0, 1));
  }
  w.camera.fovY = 0.9;
  w.camera.farClip = 10000.0;
  return m;
}

} // namespace forgedcc::render::gather
