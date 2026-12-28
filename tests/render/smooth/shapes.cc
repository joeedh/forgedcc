#include "shapes.h"

#include <algorithm>
#include <cmath>

namespace smoothTests {

namespace {

constexpr double kPi = 3.14159265358979323846;

V3 minus(const V3 &a, const V3 &b)
{
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

V3 cross(const V3 &a, const V3 &b)
{
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

double dot(const V3 &a, const V3 &b)
{
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* The corners of a cell with whole numbers, so that neighbours have the same bits. */
V3 around(int i, int sides, double radius, double z)
{
  const double a = 2.0 * kPi * (i % sides) / sides;
  return {radius * std::cos(a), radius * std::sin(a), z};
}

} // namespace

V3 unit(const V3 &v)
{
  const double l = std::sqrt(dot(v, v));
  return {v[0] / l, v[1] / l, v[2] / l};
}

double degreesBetween(const V3 &a, const V3 &b)
{
  const V3 c = cross(a, b);
  return std::atan2(std::sqrt(dot(c, c)), dot(a, b)) * 180.0 / kPi;
}

int Shape::add(const std::vector<V3> &corners)
{
  V3 normal = {0, 0, 0};
  for (size_t i = 1; i + 1 < corners.size(); i++) {
    const V3 c = cross(minus(corners[i], corners[0]), minus(corners[i + 1], corners[0]));
    normal = {normal[0] + c[0], normal[1] + c[1], normal[2] + c[2]};
  }
  normal = unit(normal);
  const int face = int(faces.size());
  faces.push_back(normal);
  const uint32_t first = mesh.vertexCount();
  for (const V3 &p : corners) {
    for (int k = 0; k < 3; k++) {
      mesh.positions.append(float(p[size_t(k)]));
      mesh.normals.append(float(normal[size_t(k)]));
    }
    mesh.faces.append(float(face));
  }
  for (uint32_t i = 1; i + 1 < uint32_t(corners.size()); i++) {
    for (const uint32_t v : {0u, i, i + 1}) {
      mesh.indices.append(first + v);
    }
  }
  return face;
}

void Shape::addSplit(const V3 &a, const V3 &b, const V3 &c, const V3 &d)
{
  add({a, b, c});
  add({a, c, d});
}

V3 Shape::at(uint32_t v) const
{
  return {mesh.positions[v * 3], mesh.positions[v * 3 + 1], mesh.positions[v * 3 + 2]};
}

V3 Shape::normalAt(uint32_t v) const
{
  return {mesh.normals[v * 3], mesh.normals[v * 3 + 1], mesh.normals[v * 3 + 2]};
}

double Shape::error() const
{
  constexpr int kSteps = 8;
  double sum = 0.0, total = 0.0;
  for (uint32_t t = 0; t < mesh.triangleCount(); t++) {
    const uint32_t v[3] = {mesh.indices[t * 3], mesh.indices[t * 3 + 1], mesh.indices[t * 3 + 2]};
    const V3 c = cross(minus(at(v[1]), at(v[0])), minus(at(v[2]), at(v[0])));
    const double area = std::sqrt(dot(c, c));
    for (int i = 0; i < kSteps; i++) {
      for (int j = 0; i + j < kSteps; j++) {
        const double w[3] = {1.0 - (i + j + 2.0 / 3.0) / kSteps, (i + 1.0 / 3.0) / kSteps, (j + 1.0 / 3.0) / kSteps};
        V3 p = {0, 0, 0}, n = {0, 0, 0};
        for (int k = 0; k < 3; k++) {
          for (size_t x = 0; x < 3; x++) {
            p[x] += w[k] * at(v[k])[x];
            n[x] += w[k] * normalAt(v[k])[x];
          }
        }
        sum += area * degreesBetween(n, exact(p, faceOf(v[0])));
        total += area;
      }
    }
  }
  return sum / total;
}

Shape twistedPost(int across)
{
  constexpr int kBands = 32;
  constexpr double kTurn = kPi / 8.0; /* for each unit of height */
  Shape s;
  s.name = "post, " + std::to_string(across) + " across";
  std::vector<int> sides;
  for (int side = 0; side < 4; side++) {
    const auto corner = [&](int i, int j) {
      double x = 0.5, y = double(i) / across - 0.5;
      for (int k = 0; k < side; k++) {
        const double was = x;
        x = -y;
        y = was;
      }
      const double z = 4.0 * j / kBands, c = std::cos(kTurn * z), t = std::sin(kTurn * z);
      return V3{x * c - y * t, x * t + y * c, z};
    };
    for (int i = 0; i < across; i++) {
      for (int j = 0; j < kBands; j++) {
        s.addSplit(corner(i, j), corner(i + 1, j), corner(i + 1, j + 1), corner(i, j + 1));
        sides.insert(sides.end(), {side, side});
      }
    }
  }
  s.exact = [sides](const V3 &p, int face) {
    const double a = kTurn * p[2] + sides[size_t(face)] * kPi / 2.0;
    const double nx = std::cos(a), ny = std::sin(a);
    /* The surface is n(z) . (x, y) = 1/2, whose slope along z is the other part of its normal. */
    return unit({nx, ny, kTurn * (ny * -p[0] + nx * p[1])});
  };
  return s;
}

Shape bentPlate(int bands)
{
  constexpr double kFrom = 4.0, kTo = 6.0, kEnd = 10.0, kWide = 3.0, kThick = 0.2;
  constexpr double kRadius = (kTo - kFrom) / (kPi / 2.0);
  const auto bend = [](double x, double y, double z) {
    const double angle = std::clamp((x - kFrom) / (kTo - kFrom), 0.0, 1.0) * (kPi / 2.0);
    const double inward = kRadius - (z - kThick / 2.0), rest = x < kFrom ? x - kFrom : std::max(x - kTo, 0.0);
    const double c = std::cos(angle), t = std::sin(angle);
    return V3{kFrom + inward * t + rest * c, y, kThick / 2.0 + kRadius - inward * c + rest * t};
  };
  Shape s;
  s.name = "bent plate, " + std::to_string(bands) + " bands";
  /* By face: -1 below, 1 above, and 0 for the sides and ends, which stay flat. */
  std::vector<int> bent;
  std::vector<double> xs = {0.0};
  for (int i = 0; i <= bands; i++) {
    xs.push_back(kFrom + (kTo - kFrom) * i / bands);
  }
  xs.push_back(kEnd);
  for (size_t i = 0; i + 1 < xs.size(); i++) {
    const double a = xs[i], b = xs[i + 1];
    for (const double z : {0.0, kThick}) {
      std::vector<V3> q = {bend(a, 0, z), bend(b, 0, z), bend(b, kWide, z), bend(a, kWide, z)};
      if (z == 0.0) {
        std::reverse(q.begin(), q.end());
      }
      s.add(q);
      bent.push_back(z == 0.0 ? -1 : 1);
    }
    s.add({bend(a, 0, 0), bend(b, 0, 0), bend(b, 0, kThick), bend(a, 0, kThick)});
    s.add({bend(b, kWide, 0), bend(a, kWide, 0), bend(a, kWide, kThick), bend(b, kWide, kThick)});
    bent.insert(bent.end(), {0, 0});
  }
  s.add({bend(0, kWide, 0), bend(0, 0, 0), bend(0, 0, kThick), bend(0, kWide, kThick)});
  s.add({bend(kEnd, 0, 0), bend(kEnd, kWide, 0), bend(kEnd, kWide, kThick), bend(kEnd, 0, kThick)});
  bent.insert(bent.end(), {0, 0});
  s.exact = [bent, faces = s.faces](const V3 &p, int face) {
    const double up = bent[size_t(face)];
    if (up == 0.0) {
      return faces[size_t(face)];
    }
    /* Around the bend's axis, at x = 4 and z = 0.1 + the radius: the angle from straight down, up to 90 degrees. */
    const double x = p[0] - kFrom, down = kThick / 2.0 + kRadius - p[2];
    const double angle = x <= 0.0 ? 0.0 : down <= 0.0 ? kPi / 2.0 : std::atan2(x, down);
    return V3{-up * std::sin(angle), 0.0, up * std::cos(angle)};
  };
  return s;
}

Shape ball(int count)
{
  Shape s;
  s.name = "ball, " + std::to_string(count) + " a side";
  for (size_t axis = 0; axis < 3; axis++) {
    for (const int side : {-1, 1}) {
      const auto corner = [&](int i, int j) {
        V3 p;
        p[axis] = side;
        p[(axis + 1) % 3] = 2.0 * i / count - 1.0;
        p[(axis + 2) % 3] = 2.0 * j / count - 1.0;
        return unit(p);
      };
      for (int i = 0; i < count; i++) {
        for (int j = 0; j < count; j++) {
          V3 q[4] = {corner(i, j), corner(i + 1, j), corner(i + 1, j + 1), corner(i, j + 1)};
          if (side < 0) {
            std::swap(q[1], q[3]);
          }
          s.addSplit(q[0], q[1], q[2], q[3]);
        }
      }
    }
  }
  s.exact = [](const V3 &p, int) { return unit(p); };
  return s;
}

Shape cone(int sides, double height)
{
  Shape s;
  s.name = "cone, " + std::to_string(sides) + " sides, " + std::to_string(height).substr(0, 3) + " high";
  std::vector<V3> base;
  for (int i = 0; i < sides; i++) {
    s.add({around(i, sides, 1.0, 0.0), around(i + 1, sides, 1.0, 0.0), {0, 0, height}});
    base.insert(base.begin(), around(i, sides, 1.0, 0.0));
  }
  s.add(base);
  s.exact = [sides, height](const V3 &p, int face) {
    return face == sides ? V3{0, 0, -1} : unit({p[0] * height, p[1] * height, std::hypot(p[0], p[1])});
  };
  return s;
}

Shape prism(int sides, double height)
{
  Shape s;
  s.name = "prism, " + std::to_string(sides) + " sides";
  std::vector<V3> low, high;
  for (int i = 0; i < sides; i++) {
    s.add({around(i, sides, 1.0, 0.0), around(i + 1, sides, 1.0, 0.0), around(i + 1, sides, 1.0, height), around(i, sides, 1.0, height)});
    low.insert(low.begin(), around(i, sides, 1.0, 0.0));
    high.push_back(around(i, sides, 1.0, height));
  }
  s.add(low);
  s.add(high);
  s.exact = [sides](const V3 &p, int face) {
    return face >= sides ? V3{0, 0, face == sides ? -1.0 : 1.0} : unit({p[0], p[1], 0});
  };
  return s;
}

Shape box()
{
  Shape s = prism(4, 1.5);
  s.name = "box";
  return s;
}

} // namespace smoothTests
