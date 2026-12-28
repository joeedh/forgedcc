#include "shapes.h"

#include "../solids.h"

#include <cmath>
#include <functional>
#include <vector>

namespace bentTests {

using namespace forgedcc::render;
using rtest::solids::Polygon;
using rtest::solids::V3;

namespace {

constexpr double kPi = 3.14159265358979323846;

/* A box from -h to h, each side cut into cells[a] by cells[b] and moved by @p to. A cell that isn't flat any more
 * becomes two triangles, each a face of its own. */
RenderMesh movedBox(uint64_t id, const double h[3], const int cells[3], const std::function<V3(V3)> &to)
{
  std::vector<Polygon> polys;
  std::vector<int> faces;
  for (int axis = 0; axis < 3; axis++) {
    const int a = (axis + 1) % 3, b = (axis + 2) % 3;
    for (int side = -1; side <= 1; side += 2) {
      auto corner = [&](int i, int j) {
        double p[3];
        p[axis] = side * h[axis];
        p[a] = h[a] * (2.0 * i / cells[a] - 1.0);
        p[b] = h[b] * (2.0 * j / cells[b] - 1.0);
        return to({p[0], p[1], p[2]});
      };
      for (int i = 0; i < cells[a]; i++) {
        for (int j = 0; j < cells[b]; j++) {
          Polygon q = {corner(i, j), corner(i + 1, j), corner(i + 1, j + 1), corner(i, j + 1)};
          if (side < 0) {
            std::swap(q[1], q[3]);
          }
          auto from = [&](int k) { return double3(q[k].x - q[0].x, q[k].y - q[0].y, q[k].z - q[0].z); };
          const bool flat = std::fabs(from(1).cross(from(2)).dot(from(3))) < 1e-12;
          if (flat) {
            polys.push_back(q);
            faces.push_back(int(faces.size()));
            continue;
          }
          for (const Polygon &t : {Polygon{q[0], q[1], q[2]}, Polygon{q[0], q[2], q[3]}}) {
            polys.push_back(t);
            faces.push_back(int(faces.size()));
          }
        }
      }
    }
  }
  return rtest::solids::meshOfFaces(id, polys, faces);
}

void addVertex(RenderMesh *m, const double3 &p, const double3 &n)
{
  for (int k = 0; k < 3; k++) {
    m->positions.append(float(p[k]));
    m->normals.append(float(n[k]));
  }
  m->faces.append(0.0f);
}

void addTriangle(RenderMesh *m, uint32_t a, uint32_t b, uint32_t c)
{
  for (uint32_t v : {a, b, c}) {
    m->indices.append(v);
  }
}

} // namespace

RenderMesh twistedPost(uint64_t id, int across)
{
  const double h[3] = {0.5, 0.5, 2.0};
  const int cells[3] = {across, across, 32};
  return movedBox(id, h, cells, [](V3 p) {
    const double c = std::cos(kPi / 8 * p.z), s = std::sin(kPi / 8 * p.z);
    return V3{p.x * c - p.y * s, p.x * s + p.y * c, p.z};
  });
}

RenderMesh cubeBall(uint64_t id, int count)
{
  const double h[3] = {1.0, 1.0, 1.0};
  const int cells[3] = {count, count, count};
  return movedBox(id, h, cells, [](V3 p) {
    const double s = 1.2 / std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
    return V3{p.x * s, p.y * s, p.z * s};
  });
}

RenderMesh smoothSphere(uint64_t id, int around, int up)
{
  RenderMesh m;
  m.id = id;
  m.version = 1;
  auto add = [&](double a, double b) {
    const double3 p(std::sin(b) * std::cos(a), std::sin(b) * std::sin(a), std::cos(b));
    addVertex(&m, p, p);
  };
  add(0, 0);
  for (int j = 1; j < up; j++) {
    for (int i = 0; i < around; i++) {
      add(2 * kPi * i / around, kPi * j / up);
    }
  }
  add(0, kPi);
  auto at = [&](int i, int j) { return uint32_t(1 + (j - 1) * around + i % around); };
  const uint32_t last = m.vertexCount() - 1;
  for (int i = 0; i < around; i++) {
    addTriangle(&m, 0, at(i, 1), at(i + 1, 1));
    for (int j = 1; j + 1 < up; j++) {
      addTriangle(&m, at(i, j), at(i, j + 1), at(i + 1, j + 1));
      addTriangle(&m, at(i, j), at(i + 1, j + 1), at(i + 1, j));
    }
    addTriangle(&m, at(i, up - 1), last, at(i + 1, up - 1));
  }
  m.computeBounds();
  return m;
}

RenderMesh hills(uint64_t id, double height)
{
  constexpr int kCells = 60;
  constexpr double kSide = 100.0, kX = 0.25, kY = 0.2;
  RenderMesh m;
  m.id = id;
  m.version = 1;
  for (int j = 0; j <= kCells; j++) {
    for (int i = 0; i <= kCells; i++) {
      const double x = kSide * (double(i) / kCells - 0.5), y = kSide * (double(j) / kCells - 0.5);
      const double3 up(-height * kX * std::cos(kX * x) * std::cos(kY * y), height * kY * std::sin(kX * x) * std::sin(kY * y),
                       1.0);
      addVertex(&m, double3(x, y, height * std::sin(kX * x) * std::cos(kY * y)), up / std::sqrt(up.dot(up)));
    }
  }
  for (int j = 0; j < kCells; j++) {
    for (int i = 0; i < kCells; i++) {
      const uint32_t a = uint32_t(j * (kCells + 1) + i), b = a + 1, c = b + kCells + 1, d = a + kCells + 1;
      addTriangle(&m, a, b, c);
      addTriangle(&m, a, c, d);
    }
  }
  m.computeBounds();
  return m;
}

RenderMesh steppedSlabs(uint64_t id)
{
  std::vector<Polygon> p;
  std::vector<int> f;
  int face = 0;
  auto add = [&](const Polygon &poly, V3 out, int number) {
    p.push_back(rtest::solids::facing(poly, out));
    f.push_back(number);
  };
  const double steps[3] = {0.002, 0.02, -0.05};
  for (int k = 0; k < 3; k++, face += 11) {
    const double x[4] = {k * 1.2, k * 1.2 + 0.25, k * 1.2 + 0.75, k * 1.2 + 1.0}, y[4] = {0.0, 0.5, 1.5, 2.0}, top = 0.5;
    const double mid = top + steps[k];
    for (int i = 0; i < 3; i++) {
      for (int j = 0; j < 3; j++) {
        const bool middle = i == 1 && j == 1;
        const double z = middle ? mid : top;
        add({{x[i], y[j], z}, {x[i + 1], y[j], z}, {x[i + 1], y[j + 1], z}, {x[i], y[j + 1], z}}, {0, 0, 1},
            face + (middle ? 1 : 0));
      }
      add({{x[i], 0, 0}, {x[i + 1], 0, 0}, {x[i + 1], 0, top}, {x[i], 0, top}}, {0, -1, 0}, face + 2);
      add({{x[i], 2, 0}, {x[i + 1], 2, 0}, {x[i + 1], 2, top}, {x[i], 2, top}}, {0, 1, 0}, face + 3);
      add({{x[0], y[i], 0}, {x[0], y[i + 1], 0}, {x[0], y[i + 1], top}, {x[0], y[i], top}}, {-1, 0, 0}, face + 4);
      add({{x[3], y[i], 0}, {x[3], y[i + 1], 0}, {x[3], y[i + 1], top}, {x[3], y[i], top}}, {1, 0, 0}, face + 5);
    }
    add({{x[0], 0, 0}, {x[3], 0, 0}, {x[3], 2, 0}, {x[0], 2, 0}}, {0, 0, -1}, face + 6);
    /* The step's walls face out of a middle that is higher, and into one that is lower. */
    const double s = steps[k] > 0 ? 1.0 : -1.0;
    add({{x[1], y[1], top}, {x[2], y[1], top}, {x[2], y[1], mid}, {x[1], y[1], mid}}, {0, -s, 0}, face + 7);
    add({{x[1], y[2], top}, {x[2], y[2], top}, {x[2], y[2], mid}, {x[1], y[2], mid}}, {0, s, 0}, face + 8);
    add({{x[1], y[1], top}, {x[1], y[2], top}, {x[1], y[2], mid}, {x[1], y[1], mid}}, {-s, 0, 0}, face + 9);
    add({{x[2], y[1], top}, {x[2], y[2], top}, {x[2], y[2], mid}, {x[2], y[1], mid}}, {s, 0, 0}, face + 10);
  }
  return rtest::solids::meshOfFaces(id, p, f);
}

RenderMesh boxBetween(uint64_t id, const double3 &lo, const double3 &hi)
{
  std::vector<Polygon> p;
  std::vector<int> f;
  for (Polygon q : rtest::solids::box({1, 1, 1})) {
    for (V3 &v : q) {
      v = {v.x < 0 ? lo[0] : hi[0], v.y < 0 ? lo[1] : hi[1], v.z < 0 ? lo[2] : hi[2]};
    }
    f.push_back(int(f.size()));
    p.push_back(q);
  }
  const RenderMesh turned = rtest::solids::meshOf(id, p, {(lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, (lo[2] + hi[2]) / 2});
  return turned;
}

} // namespace bentTests
