#include "scenes.h"

#include "forgedcc/render/placements.h"
#include "forgedcc/render/shadow_region.h"
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace forgedcc::render;

namespace sun_experiment {

namespace {

constexpr double kDegree = 0.017453292519943295;

RenderMaterial matt(const float3 &color)
{
  RenderMaterial m;
  m.baseColor = color;
  m.roughness = 1.0f;
  return m;
}

RenderWorld emptyWorld()
{
  RenderWorld w;
  w.lights.environment.color = float3(0.12f, 0.16f, 0.22f);
  w.camera.fovY = 0.8;
  w.camera.nearClip = 0.1;
  w.camera.farClip = 8000.0;
  return w;
}

void addObject(RenderWorld *w, const RenderMesh &m, const Mat4d &at, const float3 &color)
{
  RenderObject o;
  o.id = uint32_t(w->objects.size()) + 1;
  o.mesh = m.id;
  o.world = at;
  o.material = matt(color);
  w->meshes.append(m);
  w->objects.append(o);
}

double hash(int i, int k)
{
  const double s = std::sin(i * 12.9898 + k * 78.233) * 43758.5453;
  return s - std::floor(s);
}

} // namespace

void Boxes::add(const double3 &centre, const double3 &half)
{
  boxes_.push_back({centre, half});
}

void Boxes::one(RenderWorld *w, const float3 &color) const
{
  RenderMesh all;
  all.id = w->meshes.size() + 1;
  all.version = 1;
  for (const Box &b : boxes_) {
    const RenderMesh m = testing::makeBox(1, float3(float(b.half[0]), float(b.half[1]), float(b.half[2])));
    const uint32_t first = all.vertexCount();
    for (uint32_t v = 0; v < m.vertexCount(); v++) {
      for (uint32_t k = 0; k < 3; k++) {
        all.positions.append(m.positions[int(v * 3 + k)] + float(b.centre[k]));
        all.normals.append(m.normals[int(v * 3 + k)]);
      }
    }
    for (const uint32_t i : m.indices) {
      all.indices.append(first + i);
    }
  }
  all.computeBounds();
  addObject(w, all, Mat4d::translation(double3(0, 0, 0)), color);
}

void Boxes::each(RenderWorld *w, const float3 &color) const
{
  for (const Box &b : boxes_) {
    addObject(w, testing::makeBox(w->meshes.size() + 1, float3(float(b.half[0]), float(b.half[1]), float(b.half[2]))),
              Mat4d::translation(b.centre), color);
  }
}

void setSun(RenderWorld *w, double elevation, double azimuth)
{
  const double e = elevation * kDegree, a = azimuth * kDegree;
  w->lights.sun.direction = float3(float(-std::cos(e) * std::cos(a)), float(-std::cos(e) * std::sin(a)), float(-std::sin(e)));
  w->lights.sun.color = float3(1.0f, 0.93f, 0.82f);
  w->lights.sun.intensity = float(1.2 / std::sin(e));
}

void look(RenderWorld *w, const double3 &eye, const double3 &at, double fov)
{
  w->camera.world = lookAt(eye, at, double3(0, 0, 1));
  w->camera.fovY = fov;
}

RenderWorld makeRoom(double ground)
{
  RenderWorld w = emptyWorld();
  Boxes walls, things;
  walls.add(double3(0, 0, -0.1), double3(5.2, 4.2, 0.1));
  walls.add(double3(0, 0, 3.1), double3(5.2, 4.2, 0.1));
  walls.add(double3(-5.1, 0, 1.5), double3(0.1, 4.2, 1.5));
  walls.add(double3(5.1, 0, 1.5), double3(0.1, 4.2, 1.5));
  walls.add(double3(0, 4.1, 1.5), double3(5.0, 0.1, 1.5));
  /* The wall towards -y, with windows from x = -3 to -1 and 1 to 3. */
  walls.add(double3(0, -4.1, 0.45), double3(5.0, 0.1, 0.45));
  walls.add(double3(0, -4.1, 2.7), double3(5.0, 0.1, 0.3));
  for (const double x : {-4.0, 0.0, 4.0}) {
    walls.add(double3(x, -4.1, 1.65), double3(1.0, 0.1, 0.75));
  }
  walls.one(&w, float3(0.7f, 0.68f, 0.64f));
  things.add(double3(0.5, -1.0, 0.74), double3(0.9, 0.5, 0.02));
  for (const double x : {-0.35, 1.35}) {
    for (const double y : {-1.45, -0.55}) {
      things.add(double3(x, y, 0.36), double3(0.03, 0.03, 0.36));
    }
  }
  for (int i = 0; i < 6; i++) {
    things.add(double3(-4.8, 0.5, 0.3 + 0.4 * i), double3(0.15, 1.0, 0.01));
  }
  things.each(&w, float3(0.5f, 0.35f, 0.2f));
  if (ground > 0.0) {
    addObject(&w, testing::makePlane(w.meshes.size() + 1, float(ground / 2), float(ground / 2)),
              Mat4d::translation(double3(0, 0, -0.21)), float3(0.2f, 0.3f, 0.1f));
  }
  setSun(&w, 35.0, -70.0);
  return w;
}

RenderWorld makePlaneAndBox(double size)
{
  RenderWorld w = emptyWorld();
  addObject(&w, testing::makePlane(1, float(size / 2), float(size / 2)), Mat4d::translation(double3(0, 0, 0)),
            float3(0.4f, 0.4f, 0.4f));
  addObject(&w, testing::makeBox(2, float3(0.5f, 0.5f, 0.5f)), Mat4d::translation(double3(0, 0, 0.5)), float3(0.7f, 0.3f, 0.2f));
  look(&w, double3(2.2, -3.0, 2.0), double3(0, 0, 0.4));
  setSun(&w, 35.0, 200.0);
  return w;
}

RenderWorld makeCity(bool oneMesh)
{
  RenderWorld w = emptyWorld();
  Boxes b;
  b.add(double3(0, 0, -0.5), double3(350, 350, 0.5));
  for (int i = -10; i <= 10; i++) {
    for (int j = -10; j <= 10; j++) {
      const double h = 4.0 + 26.0 * hash(i + 40, j + 40);
      b.add(double3(i * 32 + 16, j * 32 + 16, h), double3(9, 9, h));
    }
  }
  if (oneMesh) {
    b.one(&w, float3(0.5f, 0.48f, 0.45f));
  }
  else {
    b.each(&w, float3(0.5f, 0.48f, 0.45f));
  }
  /* In a crossing, looking along a street. */
  look(&w, double3(0, 0, 1.7), double3(-30, 100, 6));
  setSun(&w, 25.0, 60.0);
  return w;
}

RenderWorld makeTowers()
{
  RenderWorld w = emptyWorld();
  addObject(&w, testing::makePlane(1, 8000.0f, 8000.0f), Mat4d::translation(double3(0, 0, 0)), float3(0.4f, 0.42f, 0.35f));
  Boxes b;
  for (int i = -2; i <= 2; i++) {
    b.add(double3(i * 60, 3000, 100), double3(12, 12, 100));
  }
  for (int i = 0; i < 6; i++) {
    b.add(double3(-10 + 4 * i, -15, 1), double3(0.1, 0.1, 1));
  }
  b.each(&w, float3(0.6f, 0.5f, 0.4f));
  look(&w, double3(0, 0, 3), double3(20, -100, 0));
  setSun(&w, 3.0, 90.0);
  return w;
}

RenderWorld makeRidge()
{
  RenderWorld w = emptyWorld();
  RenderMesh m;
  m.id = 1;
  m.version = 1;
  constexpr int n = 300;
  const auto height = [](double x, double y) {
    const double d = (y - 600.0 - 60.0 * std::sin(x / 150.0)) / 120.0;
    return 150.0 * std::exp(-d * d) + 3.0 * std::sin(x / 40.0) * std::sin(y / 55.0) + 0.3 * std::sin(x / 5.0) * std::sin(y / 6.0);
  };
  for (int j = 0; j <= n; j++) {
    for (int i = 0; i <= n; i++) {
      const double x = -1500.0 + 10.0 * i, y = -1500.0 + 10.0 * j, e = 1.0;
      const double dx = (height(x + e, y) - height(x - e, y)) / (2 * e), dy = (height(x, y + e) - height(x, y - e)) / (2 * e);
      const double l = std::sqrt(dx * dx + dy * dy + 1.0);
      for (const double p : {x, y, height(x, y)}) {
        m.positions.append(float(p));
      }
      for (const double p : {-dx / l, -dy / l, 1.0 / l}) {
        m.normals.append(float(p));
      }
    }
  }
  for (uint32_t j = 0; j < n; j++) {
    for (uint32_t i = 0; i < n; i++) {
      const uint32_t a = j * (n + 1) + i, d = a + n + 1;
      for (const uint32_t k : {a, a + 1, d + 1, a, d + 1, d}) {
        m.indices.append(k);
      }
    }
  }
  m.computeBounds();
  addObject(&w, m, Mat4d::translation(double3(0, 0, 0)), float3(0.3f, 0.35f, 0.2f));
  look(&w, double3(0, -500, 12), double3(200, 0, 0));
  setSun(&w, 8.0, 90.0);
  return w;
}

RenderWorld makeForest(int n, bool copies)
{
  RenderWorld w = emptyWorld();
  const int across = int(std::ceil(std::sqrt(double(n))));
  const double side = across * 3.0;
  addObject(&w, testing::makePlane(1, float(side), float(side)), Mat4d::translation(double3(0, 0, 0)), float3(0.3f, 0.35f, 0.2f));
  Boxes tree;
  tree.add(double3(0, 0, 1.0), double3(0.1, 0.1, 1.0));
  tree.add(double3(0, 0, 3.0), double3(0.8, 0.8, 1.2));
  RenderWorld one;
  tree.one(&one, float3(0.1f, 0.3f, 0.1f));
  RenderMesh m = one.meshes[0];
  m.id = 2;
  w.meshes.append(m);
  std::vector<float> rows;
  std::vector<int32_t> kinds(size_t(n), 0);
  for (int i = 0; i < n; i++) {
    const Mat4d at = Mat4d::translation(double3((i % across + hash(i, 1)) * 3.0 - side / 2, (i / across + hash(i, 2)) * 3.0 - side / 2, 0));
    for (int k = 0; k < 12; k++) {
      rows.push_back(float(at.at(k / 4, k % 4)));
    }
    if (!copies) {
      RenderObject o;
      o.id = uint32_t(w.objects.size()) + 1;
      o.mesh = 2;
      o.world = at;
      o.material = matt(float3(0.1f, 0.3f, 0.1f));
      w.objects.append(o);
    }
  }
  if (copies) {
    CopiedMesh kind;
    kind.key = kind.mesh = 2;
    kind.bounds = m.bounds;
    CopyList list;
    list.transforms = rows;
    list.meshes = kinds;
    list.kinds = std::span<const CopiedMesh>(&kind, 1);
    RenderPlacements p;
    p.id = 1;
    p.version = 1;
    const coredcc::Status s = makePlacements(list, &p);
    if (!s.ok()) {
      printf("the copies: %s\n", s.message());
      std::exit(1);
    }
    w.placements.append(p);
    RenderObject o;
    o.id = 2;
    o.placements = 1;
    o.material = matt(float3(0.1f, 0.3f, 0.1f));
    w.objects.append(o);
  }
  look(&w, double3(0, 0, 1.7), double3(10, 30, 1.5));
  setSun(&w, 30.0, 40.0);
  return w;
}

double ratioOf(const RenderWorld &w, uint32_t width, uint32_t height)
{
  const ViewMatrices v = viewMatrices(w.camera, width, height);
  const ShadowView s = fitShadow(w, v, 2048);
  const ViewSlice whole(v, w.camera.nearClip, w.camera.farClip);
  const MeshIndex index(w);
  double nearest = w.camera.farClip;
  for (const RenderObject &o : w.objects) {
    forEachPlaced(index, o, [&](const Placed &p) {
      if (boundsInView(v, p.bounds())) {
        nearest = nearestSeen(whole, p, p.bounds(), v.origin, nearest);
      }
    });
  }
  return s.texelWorld / whole.pixelAt(nearest);
}

} // namespace sun_experiment
