#include "judge.h"

#include <algorithm>
#include <cmath>

namespace bentTests {

using namespace forgedcc::render;

namespace {

/* Points a pixel, along x and along y. Odd, so that one is the pixel's centre. */
constexpr int kPoints = 5;
constexpr double kDegree = 3.14159265358979323846 / 180.0;
/* Steps are at least this deep, in pixels. */
constexpr double kLeastStep = 0.02;
/* Right, lower, and the two lower diagonals. */
constexpr int kWays[4][2] = {{1, 0}, {0, 1}, {1, 1}, {-1, 1}};

/* What changes evenly across the picture on a triangle and falls with the depth: 1 / depth, or -depth in an
 * orthographic view. It is c + x * dx + y * dy at the point (x, y), in pixels. */
struct Plane {
  double c = 0, dx = 0, dy = 0;
  double at(double x, double y) const
  {
    return c + dx * x + dy * y;
  }
};

struct Drawn {
  Plane plane;
  double3 normal;
  int object = 0, face = 0;
};

double angleBetween(const double3 &a, const double3 &b)
{
  return std::acos(std::clamp(a.dot(b), -1.0, 1.0));
}

} // namespace

void Marks::add(const Marks &m)
{
  surface += m.surface;
  wrong += m.wrong;
  edges += m.edges;
  edgesMissed += m.edgesMissed;
  for (int i = 0; i < 5; i++) {
    steps[i] += m.steps[i];
    missed[i] += m.missed[i];
  }
}

int Marks::missedFrom(int from) const
{
  int n = 0;
  for (int i = from; i < 5; i++) {
    n += missed[i];
  }
  return n;
}

Truth::Truth(const RenderWorld &world, uint32_t size) : size_(int(size))
{
  const rtest::Scene scene = rtest::traceable(world);
  const RenderCamera &cam = world.camera;
  const bool flat = cam.projection == Projection::Orthographic;
  const double3 eye = cam.world.point(double3(0, 0, 0)), forward = cam.world.direction(double3(0, 0, -1));
  /* A pixel's step to the right and down, at depth 1 in a perspective view. */
  const double step = (flat ? cam.orthoHeight : 2.0 * std::tan(cam.fovY / 2)) / size_;
  const double3 right = cam.world.direction(double3(1, 0, 0)) * step, down = cam.world.direction(double3(0, -1, 0)) * step;
  const double middle = size_ / 2.0;

  /* The nearest triangle at each point. */
  const int across = size_ * kPoints;
  std::vector<int> nearest(size_t(across) * across, -1);
  std::vector<double> value(nearest.size(), -INFINITY);
  std::vector<Drawn> drawn(scene.triangles.size());
  for (int t = 0; t < int(scene.triangles.size()); t++) {
    const rtest::WorldTriangle &tri = scene.triangles[t];
    const double3 corners[3] = {tri.a - eye, tri.b - eye, tri.c - eye};
    const double3 n = (corners[1] - corners[0]).cross(corners[2] - corners[0]);
    const double facing = flat ? n.dot(forward) : n.dot(corners[0]);
    if (facing >= 0.0) {
      continue; /* its back, or edge-on */
    }
    Drawn &d = drawn[t];
    d.normal = tri.normal;
    d.object = tri.object;
    d.face = tri.face;
    /* n dot p is the same all over the plane, with p = depth * (forward + right * x + down * y), or in an
     * orthographic view p = depth * forward + right * x + down * y, x and y from the picture's middle. */
    d.plane.dx = n.dot(right) / facing;
    d.plane.dy = n.dot(down) / facing;
    d.plane.c = (flat ? -n.dot(corners[0]) : n.dot(forward)) / facing - (d.plane.dx + d.plane.dy) * middle;
    double x[3], y[3];
    for (int k = 0; k < 3; k++) {
      const double depth = flat ? 1.0 : corners[k].dot(forward);
      x[k] = (corners[k].dot(right) / (step * step * depth) + middle) * kPoints;
      y[k] = (corners[k].dot(down) / (step * step * depth) + middle) * kPoints;
    }
    const double area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    auto clampTo = [&](double v) { return std::clamp(int(v), 0, across - 1); };
    const int x0 = clampTo(std::min({x[0], x[1], x[2]})), x1 = clampTo(std::max({x[0], x[1], x[2]}));
    const int y0 = clampTo(std::min({y[0], y[1], y[2]})), y1 = clampTo(std::max({y[0], y[1], y[2]}));
    for (int py = y0; py <= y1; py++) {
      for (int px = x0; px <= x1; px++) {
        const double cx = px + 0.5, cy = py + 0.5;
        bool inside = true;
        for (int k = 0; k < 3 && inside; k++) {
          const int m = (k + 1) % 3;
          inside = ((x[m] - x[k]) * (cy - y[k]) - (cx - x[k]) * (y[m] - y[k])) / area >= -1e-9;
        }
        const size_t at = size_t(py) * across + px;
        const double v = d.plane.at(cx / kPoints, cy / kPoints);
        if (inside && v > value[at]) {
          value[at] = v;
          nearest[at] = t;
        }
      }
    }
  }

  const size_t pixels = size_t(size_) * size_;
  surface_.assign(pixels, 0);
  marked_.assign(pixels, 0);
  for (int k = 0; k < 2; k++) {
    step_[k].assign(pixels, 0.0f);
    edge_[k].assign(pixels, 0);
  }
  for (int y = 0; y < size_; y++) {
    for (int x = 0; x < size_; x++) {
      surface_[size_t(y) * size_ + x] = nearest[size_t(y * kPoints + kPoints / 2) * across + x * kPoints + kPoints / 2] >= 0;
      for (int k = 0; k < 4; k++) {
        const int wx = kWays[k][0], wy = kWays[k][1];
        if (x + wx < 0 || x + wx >= size_ || y + wy >= size_) {
          continue;
        }
        double deepest = 0.0, angle = 0.0;
        int px = x * kPoints + kPoints / 2, py = y * kPoints + kPoints / 2;
        for (int i = 0; i < kPoints; i++, px += wx, py += wy) {
          const size_t from = size_t(py) * across + px, to = size_t(py + wy) * across + px + wx;
          const int a = nearest[from], b = nearest[to];
          if (a == b) {
            continue;
          }
          if (a < 0 || b < 0) {
            deepest = INFINITY;
            continue;
          }
          /* On one surface the change lies between what the two triangles' planes give. */
          const Drawn &da = drawn[a], &db = drawn[b];
          const double change = value[to] - value[from];
          const double ga = (da.plane.dx * wx + da.plane.dy * wy) / kPoints, gb = (db.plane.dx * wx + db.plane.dy * wy) / kPoints;
          const double over = std::max({std::min(ga, gb) - change, change - std::max(ga, gb), 0.0});
          const double pixel = flat ? step : step * value[from]; /* the change over a pixel's height in depth */
          deepest = over / pixel > kLeastStep ? std::max(deepest, over / pixel) : deepest;
          if (da.object != db.object) {
            angle = 180.0 * kDegree;
          }
          else if (da.face != db.face) {
            angle = std::max(angle, angleBetween(da.normal, db.normal));
          }
        }
        const size_t p = size_t(y) * size_ + x, q = size_t(y + wy) * size_ + x + wx;
        if (deepest > 0.0 || angle > 10.0 * kDegree) {
          marked_[p] = marked_[q] = 1;
        }
        if (k < 2) {
          step_[k][p] = float(deepest);
          edge_[k][p] = deepest == 0.0 && angle > 20.0 * kDegree ? 1 : 0;
        }
      }
    }
  }
}

Marks Truth::judge(const std::vector<uint8_t> &lines) const
{
  auto lineBy = [&](int x, int y) {
    for (int b = std::max(y - 1, 0); b <= std::min(y + 1, size_ - 1); b++) {
      for (int a = std::max(x - 1, 0); a <= std::min(x + 1, size_ - 1); a++) {
        if (lines[size_t(b) * size_ + a] != 0) {
          return true;
        }
      }
    }
    return false;
  };
  Marks m;
  for (int y = 0; y < size_; y++) {
    for (int x = 0; x < size_; x++) {
      const size_t p = size_t(y) * size_ + x;
      m.surface += surface_[p];
      m.wrong += surface_[p] != 0 && lines[p] != 0 && marked_[p] == 0 ? 1 : 0;
      for (int k = 0; k < 2; k++) {
        const float deep = step_[k][p];
        if (deep == 0.0f && edge_[k][p] == 0) {
          continue;
        }
        const bool found = lineBy(x, y) || lineBy(x + kWays[k][0], y + kWays[k][1]);
        if (deep == 0.0f) {
          m.edges++;
          m.edgesMissed += found ? 0 : 1;
          continue;
        }
        for (int i = 4; i >= 0; i--) {
          if (deep >= kStepSizes[i]) {
            m.steps[i]++;
            m.missed[i] += found ? 0 : 1;
            break;
          }
        }
      }
    }
  }
  return m;
}

} // namespace bentTests
