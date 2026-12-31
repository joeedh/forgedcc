#include "tile.h"

#include "forgedcc/render/placements.h"
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>

using namespace forgedcc::render;

namespace sunTests {

namespace {

constexpr double kTau = 6.283185307179586;
/* Distances from the road's middle where one strip ends and the next starts, each with normals of its own. */
constexpr double kLane = 3.5, kShoulder = 5.0, kSide = 5.25, kBlend = 45.0;
/* The road's height over its ground, and how much the lanes fall away from its middle. */
constexpr double kRaised = 0.7, kCrown = 0.04;

double wide(double x, double y)
{
  return 10.0 * std::sin(kTau * (0.8 * x + 0.6 * y) / 900.0 + 0.7) +
         4.0 * std::sin(kTau * (0.5 * x - 0.87 * y) / 420.0 + 2.1);
}

double hills(double x, double y)
{
  return wide(x, y) + 1.5 * std::sin(kTau * (0.95 * x + 0.3 * y) / 230.0 + 4.0) +
         0.5 * std::sin(kTau * (0.2 * x + 0.98 * y) / 120.0 + 1.0);
}

/* Strip 0 is a lane, 1 the shoulder, 2 the road's steep side, 3 the ground. */
double stripHeight(const TileOptions &o, double x, double y, int strip)
{
  const double a = std::fabs(y - roadCentre(x)), base = wide(x, roadCentre(x));
  if (strip < 2) {
    return base + kRaised - kCrown * a;
  }
  if (strip == 2) {
    return base + (kRaised - kCrown * kShoulder) * (kSide - a) / (kSide - kShoulder);
  }
  double t = (a - kSide) / (kBlend - kSide);
  t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
  t = t * t * (3.0 - 2.0 * t);
  double h = hills(x, y);
  if (o.bumpy) {
    h += 0.2 * std::sin(kTau * x / 9.0) * std::sin(kTau * (y + 0.3 * x) / 11.0);
  }
  return base + (h - base) * t;
}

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
  w.camera.nearClip = 0.1;
  w.camera.farClip = 8000.0;
  return w;
}

} // namespace

double roadCentre(double x)
{
  return 40.0 * std::sin(kTau * x / 400.0);
}

double groundHeight(const TileOptions &o, double x, double y)
{
  const double a = std::fabs(y - roadCentre(x));
  return stripHeight(o, x, y, a < kLane ? 0 : (a < kShoulder ? 1 : (a < kSide ? 2 : 3)));
}

RenderWorld makeTile(const TileOptions &o)
{
  RenderWorld w = emptyWorld();
  RenderMesh m;
  m.id = 1;
  m.version = 1;
  const double half = 0.5 * o.size, spacing = o.bumpy ? 0.5 : 1.0;
  const int columns = int(std::lround(o.size / (5.0 * spacing)));
  /* The ground's lines, by their distance from the road's middle: close together at the road, 5 m apart far from it. */
  std::vector<double> ground{kSide};
  for (double step = 0.75 * spacing; ground.back() < half; step = std::fmin(step * 1.12, 5.0 * spacing)) {
    ground.push_back(ground.back() + step);
  }
  const std::vector<double> strips[4] = {{0.0, 1.75, kLane}, {kLane, kShoulder}, {kShoulder, kSide}, ground};
  /* The parts are the ground, the lanes, and the shoulders with the road's sides. */
  const std::vector<int> parts[3] = {{3}, {0}, {1, 2}};
  for (const std::vector<int> &part : parts) {
    MeshPart p;
    p.firstIndex = uint32_t(m.indices.size());
    for (const int kind : part) {
      const std::vector<double> &lines = strips[kind];
      for (const double side : {1.0, -1.0}) {
        const uint32_t start = m.vertexCount(), n = uint32_t(lines.size());
        for (int i = 0; i <= columns; i++) {
          const double x = -half + o.size * i / columns;
          for (const double v : lines) {
            /* A step off the middle line changes sides, so the slope there is taken from inside. */
            const double y = roadCentre(x) + side * v, yy = roadCentre(x) + side * std::fmax(v, 0.01), e = 1e-3;
            const double dx = (stripHeight(o, x + e, yy, kind) - stripHeight(o, x - e, yy, kind)) / (2 * e);
            const double dy = (stripHeight(o, x, yy + e, kind) - stripHeight(o, x, yy - e, kind)) / (2 * e);
            const double l = std::sqrt(dx * dx + dy * dy + 1.0);
            for (const double q : {x, y, stripHeight(o, x, y, kind)}) {
              m.positions.append(float(q));
            }
            for (const double q : {-dx / l, -dy / l, 1.0 / l}) {
              m.normals.append(float(q));
            }
          }
        }
        for (uint32_t i = 0; i < uint32_t(columns); i++) {
          for (uint32_t j = 0; j + 1 < n; j++) {
            const uint32_t a = start + i * n + j, b = a + n, c = b + 1, d = a + 1;
            const uint32_t left[6] = {a, b, c, a, c, d}, right[6] = {a, c, b, a, d, c};
            for (const uint32_t k : side > 0 ? left : right) {
              m.indices.append(k);
            }
          }
        }
      }
    }
    p.indexCount = uint32_t(m.indices.size()) - p.firstIndex;
    m.parts.append(p);
  }
  m.computeBounds();
  addObject(&w, m, Mat4d(), float3(0.2f, 0.2f, 0.2f));
  w.objects[0].partMaterials = 0;
  w.partMaterials.append(matt(float3(0.16f, 0.24f, 0.09f)));
  w.partMaterials.append(matt(float3(0.22f, 0.22f, 0.23f)));
  w.partMaterials.append(matt(float3(0.45f, 0.42f, 0.36f)));
  if (o.poles) {
    w.meshes.append(testing::makeBox(2, float3(0.075f, 0.075f, 4.0f)));
    for (const double v : {7.0, 35.0}) {
      for (double x = -100.0; x <= std::fmin(300.0, half); x += 20.0) {
        RenderObject pole;
        pole.id = uint32_t(w.objects.size()) + 1;
        pole.mesh = 2;
        const double y = roadCentre(x) + v;
        pole.world = Mat4d::translation(double3(x, y, groundHeight(o, x, y) + 3.9));
        pole.material = matt(float3(0.4f, 0.35f, 0.3f));
        w.objects.append(pole);
      }
    }
  }
  setSun(&w, o.elevation, 45.0);
  return w;
}

void placeCamera(RenderWorld *w, const TileOptions &o, View view)
{
  const double x = 58.0, y = roadCentre(x);
  if (view == View::Bend) {
    const double3 at(112.0, roadCentre(112.0) - 1.0, groundHeight(o, 112.0, roadCentre(112.0)) + 0.5);
    look(w, double3(x, y, groundHeight(o, x, y) + 4.0), at);
  }
  else if (view == View::All) {
    look(w, double3(-0.8, -1.2, 0.9) * o.size, double3(0, 0, 0));
  }
  else {
    const double3 at(100.0, 40.0, groundHeight(o, 100.0, 40.0));
    look(w, at + double3(-12.0, -8.0, 60.0), at);
  }
}

void addObject(RenderWorld *w, const RenderMesh &m, const Mat4d &at, const float3 &color)
{
  w->meshes.append(m);
  RenderObject o;
  o.id = uint32_t(w->objects.size()) + 1;
  o.mesh = m.id;
  o.world = at;
  o.material = matt(color);
  w->objects.append(o);
}

void addBox(RenderWorld *w, const double3 &centre, const double3 &half, const float3 &color)
{
  addObject(w, testing::makeBox(w->meshes.size() + 1, float3(float(half[0]), float(half[1]), float(half[2]))),
            Mat4d::translation(centre), color);
}

void setSun(RenderWorld *w, double elevation, double azimuth)
{
  const double e = elevation * kTau / 360.0, turn = azimuth * kTau / 360.0;
  w->lights.sun.direction =
      float3(float(-std::cos(e) * std::cos(turn)), float(-std::cos(e) * std::sin(turn)), float(-std::sin(e)));
  w->lights.sun.color = float3(1.0f, 0.93f, 0.82f);
  w->lights.sun.intensity = float(1.2 / std::sin(e));
}

void look(RenderWorld *w, const double3 &eye, const double3 &at, double fov)
{
  w->camera.world = lookAt(eye, at, double3(0, 0, 1));
  w->camera.fovY = fov;
}

RenderWorld makeTower()
{
  RenderWorld w = emptyWorld();
  addObject(&w, testing::makePlane(1, 300.0f, 300.0f), Mat4d(), float3(0.4f, 0.42f, 0.35f));
  addBox(&w, double3(0, 0, 50), double3(10, 10, 50), float3(0.6f, 0.55f, 0.5f));
  for (int i = 0; i < 4; i++) {
    addBox(&w, double3(-6 + 4 * i, 3, 101), double3(0.3, 0.3, 1), float3(0.5f, 0.3f, 0.2f));
    addBox(&w, double3(25 + 12 * i, 20, 4), double3(3, 3, 4), float3(0.5f, 0.3f, 0.2f));
  }
  look(&w, double3(-14, -14, 125), double3(12, 10, 85), 1.0);
  setSun(&w, 35.0, 120.0);
  return w;
}

RenderWorld makeGap()
{
  RenderWorld w = emptyWorld();
  RenderMesh ground = testing::makePlane(1, 400.0f, 400.0f);
  addObject(&w, ground, Mat4d::translation(double3(0, 700, 0)), float3(0.4f, 0.42f, 0.35f));
  addBox(&w, double3(0, 10, 98), double3(2, 2, 0.1), float3(0.6f, 0.55f, 0.5f));
  addBox(&w, double3(0.3, 10, 99.5), double3(0.3, 0.3, 0.05), float3(0.3f, 0.4f, 0.6f));
  addBox(&w, double3(0, 700, 10), double3(10, 10, 10), float3(0.5f, 0.3f, 0.2f));
  look(&w, double3(0, 0, 102), double3(0, 100, 72), 0.8);
  setSun(&w, 30.0, 200.0);
  return w;
}

RenderWorld makeStoreys(bool ground, bool ledge)
{
  RenderWorld w = emptyWorld();
  addBox(&w, double3(0, 0, 3), double3(10, 4.5, 3), float3(0.6f, 0.55f, 0.5f));
  addObject(&w, testing::makePlane(w.meshes.size() + 1, 10.0f, 4.5f), Mat4d::translation(double3(0, 0, 3)), float3(0.4f, 0.4f, 0.4f));
  if (ground) {
    addObject(&w, testing::makePlane(w.meshes.size() + 1, 30.0f, 30.0f), Mat4d(), float3(0.4f, 0.42f, 0.35f));
  }
  if (ledge) {
    addBox(&w, double3(5, -4.6, 4), double3(1.5, 0.1, 0.05), float3(0.5f, 0.3f, 0.2f));
  }
  look(&w, double3(2, -8, 4), double3(6, -4.5, 3));
  return w;
}

RenderWorld makePlaneAndBox(double size)
{
  RenderWorld w = emptyWorld();
  addObject(&w, testing::makePlane(1, float(size / 2), float(size / 2)), Mat4d(), float3(0.4f, 0.4f, 0.4f));
  addBox(&w, double3(0, 0, 0.5), double3(0.5, 0.5, 0.5), float3(0.7f, 0.3f, 0.2f));
  look(&w, double3(2.2, -3.0, 2.0), double3(0, 0, 0.4));
  setSun(&w, 35.0, 200.0);
  return w;
}

RenderWorld makeForest(int across)
{
  RenderWorld w = emptyWorld();
  const double side = across * 3.0;
  addObject(&w, testing::makePlane(1, float(side), float(side)), Mat4d(), float3(0.3f, 0.35f, 0.2f));
  const RenderMesh tree = testing::makeBox(2, float3(0.4f, 0.4f, 2.0f));
  w.meshes.append(tree);
  std::vector<float> rows;
  for (int i = 0; i < across * across; i++) {
    const double x = (i % across) * 3.0 - side / 2, y = (i / across) * 3.0 - side / 2, turn = 0.7 * i;
    const Mat4d at = Mat4d::translation(double3(x, y, 2.0)) * Mat4d::rotation(double3(0, 0, 1), turn);
    for (int k = 0; k < 12; k++) {
      rows.push_back(float(at.at(k / 4, k % 4)));
    }
  }
  const std::vector<int32_t> kinds(size_t(across) * size_t(across), 0);
  CopiedMesh kind;
  kind.key = kind.mesh = 2;
  kind.bounds = tree.bounds;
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
  look(&w, double3(0, 0, 1.7), double3(10, 30, 1.5));
  setSun(&w, 30.0, 40.0);
  return w;
}

RenderWorld makeBoxes(int n)
{
  RenderWorld w;
  w.meshes.append(testing::makeBox(1, float3(0.4f, 0.4f, 0.4f)));
  int across = 1;
  while (across * across < n) {
    across++;
  }
  for (int i = 0; i < n; i++) {
    RenderObject o;
    o.id = uint32_t(i) + 1;
    o.mesh = 1;
    o.world = Mat4d::translation(double3(i % across, i / across, 0.4));
    w.objects.append(o);
  }
  w.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
  look(&w, double3(-3, -3, 4), double3(across * 0.4, across * 0.4, 0));
  w.camera.nearClip = 0.1;
  w.camera.farClip = 4000.0;
  return w;
}

RenderWorld makeMixed(uint32_t seed)
{
  std::mt19937 rng(seed);
  const auto between = [&rng](double a, double b) { return a + (b - a) * (double(rng()) / 4294967296.0); };
  RenderWorld w = makePlaneAndBox(400.0);
  for (int i = 0; i < 300; i++) {
    const double size = std::exp(between(-2.0, 2.0));
    addBox(&w, double3(0, 0, 0), double3(size, size * between(0.2, 1.0), size * between(0.2, 3.0)), float3(0.5f, 0.4f, 0.3f));
    RenderObject &o = w.objects.last();
    o.world = Mat4d::translation(double3(between(-150, 150), between(-150, 150), between(0, 20))) *
              Mat4d::rotation(double3(between(-1, 1), between(-1, 1), 1), between(0, 3));
    o.visible = between(0, 1) > 0.1;
    o.castsShadows = between(0, 1) > 0.2;
  }
  look(&w, double3(between(-60, 60), between(-60, 60), between(3, 40)), double3(0, 0, 0), between(0.4, 1.4));
  if (seed % 3 == 2) {
    w.camera.projection = Projection::Orthographic;
    w.camera.orthoHeight = between(5, 80);
  }
  setSun(&w, between(4, 80), between(0, 360));
  return w;
}

} // namespace sunTests
