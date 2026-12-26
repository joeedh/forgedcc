#include "tile.h"

#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <cmath>
#include <vector>

using namespace forgedcc::render;

namespace sun_experiment {

namespace {

constexpr double kTau = 6.283185307179586;
/* Distances from the road's middle where one strip ends and the next starts, each with normals of its own. */
constexpr double kLane = 3.5, kShoulder = 5.0, kSide = 5.25, kBlend = 45.0;

double wide(double x, double y)
{
  return 10.0 * std::sin(kTau * (0.8 * x + 0.6 * y) / 900.0 + 0.7) + 4.0 * std::sin(kTau * (0.5 * x - 0.87 * y) / 420.0 + 2.1);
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
  switch (strip) {
  case 0:
    return base + 0.7 - o.crown * a;
  case 1:
    return base + 0.7 - o.crown * a;
  case 2:
    return base + (0.7 - o.crown * kShoulder) * (kSide - a) / (kSide - kShoulder);
  default:
    break;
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

int stripOf(double a)
{
  return a < kLane ? 0 : (a < kShoulder ? 1 : (a < kSide ? 2 : 3));
}

struct Strip {
  int kind;
  std::vector<double> lines;
};

RenderMaterial matt(const float3 &color)
{
  RenderMaterial m;
  m.baseColor = color;
  m.roughness = 1.0f;
  return m;
}

} // namespace

double roadCentre(double x)
{
  return 40.0 * std::sin(kTau * x / 400.0);
}

double groundHeight(const TileOptions &o, double x, double y)
{
  return stripHeight(o, x, y, stripOf(std::fabs(y - roadCentre(x))));
}

RenderWorld makeTileWorld(const TileOptions &o)
{
  RenderWorld w;
  RenderMesh m;
  m.id = 1;
  m.version = 1;
  const double half = 0.5 * o.size;
  const int columns = int(std::lround(o.size / (5.0 * o.spacing))) * o.split;
  /* The ground's lines, by their distance from the road's middle: close together at the road, 5 m apart far from it. */
  std::vector<double> ground{kSide};
  for (double step = 0.75 * o.spacing; ground.back() < 1000.0; step = std::fmin(step * 1.12, 5.0 * o.spacing)) {
    ground.push_back(ground.back() + step);
  }
  while (ground.size() > 2 && ground[ground.size() - 2] >= half) {
    ground.pop_back();
  }
  std::vector<Strip> strips{{0, {0.0, 1.75, kLane}}, {1, {kLane, kShoulder}}, {2, {kShoulder, kSide}}, {3, ground}};
  uint32_t first = 0;
  for (const int part : {3, 0, 1}) {
    for (const Strip &s : strips) {
      if ((s.kind == 2 ? 1 : s.kind) != part) {
        continue;
      }
      std::vector<double> lines;
      for (size_t i = 0; i + 1 < s.lines.size(); i++) {
        for (int k = 0; k < o.split; k++) {
          lines.push_back(s.lines[i] + (s.lines[i + 1] - s.lines[i]) * k / o.split);
        }
      }
      lines.push_back(s.lines.back());
      for (const double side : {1.0, -1.0}) {
        const uint32_t start = m.vertexCount(), n = uint32_t(lines.size());
        for (int i = 0; i <= columns; i++) {
          const double x = -half + o.size * i / columns;
          for (const double v : lines) {
            const double y = roadCentre(x) + side * v, e = 1e-3;
            /* A step off the middle line changes sides, so the slope there is taken from inside. */
            const double yy = roadCentre(x) + side * std::fmax(v, 0.01);
            const double dx = (stripHeight(o, x + e, yy, s.kind) - stripHeight(o, x - e, yy, s.kind)) / (2 * e);
            const double dy = (stripHeight(o, x, yy + e, s.kind) - stripHeight(o, x, yy - e, s.kind)) / (2 * e);
            const double l = std::sqrt(dx * dx + dy * dy + 1.0);
            for (const double p : {x, y, stripHeight(o, x, y, s.kind)}) {
              m.positions.append(float(p));
            }
            for (const double p : {-dx / l, -dy / l, 1.0 / l}) {
              m.normals.append(float(p));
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
    MeshPart p;
    p.firstIndex = first;
    p.indexCount = uint32_t(m.indices.size()) - first;
    first = uint32_t(m.indices.size());
    m.parts.append(p);
  }
  m.computeBounds();
  w.meshes.append(m);
  w.partMaterials.append(matt(float3(0.16f, 0.24f, 0.09f)));
  w.partMaterials.append(matt(float3(0.22f, 0.22f, 0.23f)));
  w.partMaterials.append(matt(float3(0.45f, 0.42f, 0.36f)));
  RenderObject tile;
  tile.id = 1;
  tile.mesh = 1;
  tile.partMaterials = 0;
  w.objects.append(tile);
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
  const double e = o.elevation * kTau / 360.0, turn = o.azimuth * kTau / 360.0;
  w.lights.sun.direction = float3(float(-std::cos(e) * std::cos(turn)), float(-std::cos(e) * std::sin(turn)), float(-std::sin(e)));
  w.lights.sun.color = float3(1.0f, 0.93f, 0.82f);
  /* A low sun is drawn brighter, so that the ground is as bright in every picture. */
  w.lights.sun.intensity = float(1.2 / std::sin(e));
  w.lights.environment.color = float3(0.12f, 0.16f, 0.22f);
  return w;
}

void placeCamera(RenderWorld *w, const TileOptions &o, View view)
{
  const double x = 58.0, y = roadCentre(x);
  if (view == View::Bend) {
    const double3 eye(x, y, groundHeight(o, x, y) + 4.0);
    const double3 at(112.0, roadCentre(112.0) - 1.0, groundHeight(o, 112.0, roadCentre(112.0)) + 0.5);
    w->camera.world = lookAt(eye, at, double3(0, 0, 1));
  }
  else if (view == View::All) {
    w->camera.world = lookAt(double3(-0.8, -1.2, 0.9) * o.size, double3(0, 0, 0), double3(0, 0, 1));
  }
  else {
    const double3 at(100.0, 40.0, groundHeight(o, 100.0, 40.0));
    w->camera.world = lookAt(at + double3(-12.0, -8.0, 60.0), at, double3(0, 0, 1));
  }
  w->camera.fovY = 0.8;
  w->camera.nearClip = 0.1;
  w->camera.farClip = 8000.0;
}

} // namespace sun_experiment
