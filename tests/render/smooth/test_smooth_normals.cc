/* Averaged normals (render/extract/smooth_normals.h) on meshes whose own shape is known. No GPU.
 *
 *   forgedcc_smooth_normals_tests <case>
 *
 * Cases: shapes, flat, hard, tips, borders, given, limits, large. Exits 0 on success, 1 on a failure. */
#include "shapes.h"

#include "forgedcc/render/extract/smooth_normals.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace forgedcc::render;
using namespace smoothTests;
using extract::smoothNormals;

namespace {

int failures = 0;

bool check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
  return ok;
}
#define CHECK(expr) check((expr), #expr, __LINE__)

float radians(double degrees)
{
  return float(degrees * 3.14159265358979323846 / 180.0);
}

Shape smoothed(Shape s, double degrees)
{
  smoothNormals(radians(degrees), &s.mesh);
  return s;
}

bool sameBits(const Shape &a, const Shape &b)
{
  return a.mesh.normals.size() == b.mesh.normals.size() &&
         memcmp(a.mesh.normals.data(), b.mesh.normals.data(), a.mesh.normals.size() * sizeof(float)) == 0;
}

/* Whether no normal of the faces that @p which picks has moved by a bit. */
template <typename Fn> bool facesKept(const Shape &s, Fn &&which)
{
  bool kept = true;
  for (uint32_t v = 0; v < s.mesh.vertexCount(); v++) {
    const int face = s.faceOf(v);
    for (int k = 0; which(face) && k < 3; k++) {
      kept = kept && s.mesh.normals[v * 3 + uint32_t(k)] == float(s.faces[size_t(face)][size_t(k)]);
    }
  }
  return kept;
}

/* Every drawn normal is a unit vector, and at most the limit from its face's. */
bool sound(const Shape &s, double degrees)
{
  bool ok = true;
  for (uint32_t v = 0; v < s.mesh.vertexCount(); v++) {
    const V3 n = s.normalAt(v);
    ok = ok && std::abs(std::hypot(n[0], n[1], n[2]) - 1.0) < 1e-6 && degreesBetween(n, s.faces[size_t(s.faceOf(v))]) <= degrees + 0.002;
  }
  return ok;
}

/* The table of the plan: at most this far from the shape itself, on average. */
void testShapes()
{
  const struct {
    Shape shape;
    double flat, averaged;
  } rows[] = {{twistedPost(8), 1.6, 0.17}, {twistedPost(4), 2.0, 0.32},  {twistedPost(1), 7.5, 0.75},  {bentPlate(32), 0.12, 0.001},
              {bentPlate(8), 0.5, 0.001},   {ball(12), 2.9, 0.35},        {ball(6), 5.9, 1.1},         {cone(24, 3.0), 2.0, 0.95},
              {cone(24, 1.0), 1.0, 0.75},  {prism(24, 2.0), 2.0, 0.001}};
  for (const auto &row : rows) {
    const Shape s = smoothed(row.shape, 25.0);
    const double before = row.shape.error(), after = s.error();
    printf("%-28s flat %6.3f, averaged %6.3f degrees off\n", s.name.c_str(), before, after);
    CHECK(before >= row.flat);
    CHECK(after <= row.averaged);
    CHECK(sound(s, 25.0));
  }
}

/* The flat parts of a plate keep their normal to the last bit, up to the bend; its sides, ends and 90 degree edges too. */
void testFlat()
{
  for (const int bands : {4, 8, 32}) {
    const Shape s = smoothed(bentPlate(bands), 25.0);
    const int last = int(s.faces.size()) - 2; /* the ends are after the four faces of each band */
    CHECK(facesKept(s, [&](int f) { return f < 4 || f >= last - 4; }));
    CHECK(facesKept(s, [&](int f) { return f < last && f % 4 >= 2; }));
    CHECK(!facesKept(s, [&](int f) { return f >= 4 && f < last - 4 && f % 4 < 2; }));
  }
}

void testHard()
{
  for (const Shape &s : {box(), prism(6, 2.0), prism(8, 2.0), prism(12, 2.0)}) {
    CHECK(sameBits(s, smoothed(s, 25.0)));
  }
  const Shape round = smoothed(prism(24, 2.0), 25.0);
  CHECK(facesKept(round, [](int f) { return f >= 24; }));
}

/* Corners whose soft edges go all the way around. */
void testTips()
{
  for (const double height : {0.5, 1.0, 3.0}) {
    const Shape flat = cone(24, height), s = smoothed(flat, 25.0);
    double tip = 0.0;
    for (uint32_t v = 0; v < s.mesh.vertexCount(); v++) {
      if (s.at(v)[2] > height * 0.5) {
        tip = std::max(tip, degreesBetween(s.normalAt(v), s.faces[size_t(s.faceOf(v))]));
      }
    }
    printf("%s: %.3f degrees off flat, %.3f averaged, and the tip's normals up to %.2f from their faces\n", s.name.c_str(), flat.error(),
           s.error(), tip);
    CHECK(tip < 5.0);
    CHECK(s.error() < 0.75 * flat.error());
    CHECK(facesKept(s, [](int f) { return f == 24; }));
  }
  /* A blunt corner: all faces are within the limit of each other, so they share one normal, the axis. */
  const Shape blunt = smoothed(cone(12, 0.1), 25.0);
  for (uint32_t v = 0; v < blunt.mesh.vertexCount(); v++) {
    if (blunt.at(v)[2] > 0.05) {
      CHECK(degreesBetween(blunt.normalAt(v), {0, 0, 1}) < 1e-4);
    }
  }
}

V3 folded(double x, double y, double degrees)
{
  const double a = double(radians(degrees));
  return x <= 0.0 ? V3{x, y, 0} : V3{x * std::cos(a), y, x * std::sin(a)};
}

/* Two squares that meet at x = 0 at an angle, open all around. */
Shape fold(double degrees)
{
  Shape s;
  s.add({folded(-1, 0, 0), folded(0, 0, 0), folded(0, 1, 0), folded(-1, 1, 0)});
  s.add({folded(0, 0, 0), folded(1, 0, degrees), folded(1, 1, degrees), folded(0, 1, 0)});
  return s;
}

void testBorders()
{
  const Shape open = smoothed(fold(20.0), 25.0);
  for (uint32_t v = 0; v < open.mesh.vertexCount(); v++) {
    const bool edge = open.at(v)[0] == 0.0;
    const V3 face = open.faces[size_t(open.faceOf(v))];
    CHECK(std::abs(degreesBetween(open.normalAt(v), face) - (edge ? 10.0 : 0.0)) < 1e-3);
  }
  /* A third face on the edge: which two belong together isn't known. */
  Shape three = fold(20.0);
  three.add({folded(0, 0, 0), folded(1, 0, 10.0), folded(1, 1, 10.0), folded(0, 1, 0)});
  CHECK(sameBits(three, smoothed(three, 25.0)));
  /* Two faces that lie on each other run along the edge in one direction, so they aren't one surface. */
  Shape over;
  over.add({folded(0, 0, 0), folded(1, 0, 5.0), folded(1, 1, 5.0), folded(0, 1, 0)});
  over.add({folded(0, 0, 0), folded(1, 0, 15.0), folded(1, 1, 15.0), folded(0, 1, 0)});
  CHECK(sameBits(over, smoothed(over, 25.0)));
  /* Faces that touch only at a corner. */
  Shape corner;
  corner.add({{0, 0, 0}, {1, 0, 0.1}, {0, 1, 0}});
  corner.add({{0, 0, 0}, {-1, 0, 0.1}, {0, -1, 0}});
  CHECK(sameBits(corner, smoothed(corner, 25.0)));
  /* -0 and 0 are one place. */
  Shape zero = fold(20.0);
  for (float &p : zero.mesh.positions) {
    p = p == 0.0f && &p > zero.mesh.positions.data() + 12 ? -0.0f : p;
  }
  CHECK(sameBits(open, smoothed(zero, 25.0)));
}

/* Smooth normals that a block gives stay, and flat faces beside them too. */
void testGiven()
{
  Shape s = fold(20.0);
  const V3 leaning = unit({0.05, 0.0, 1.0});
  for (size_t k = 0; k < 3; k++) {
    s.mesh.normals[uint32_t(k)] = float(leaning[k]);
  }
  CHECK(sameBits(s, smoothed(s, 25.0)));
  CHECK(!sameBits(fold(20.0), smoothed(fold(20.0), 25.0)));
  /* A sheet with shared vertices, as generated ground has. */
  Shape ground;
  for (int j = 0; j < 9; j++) {
    for (int i = 0; i < 9; i++) {
      const V3 n = unit({-0.2 * std::cos(i * 0.5), 0.1, 1.0});
      const V3 p = {i * 1.0, j * 1.0, 0.4 * std::sin(i * 0.5) - 0.1 * j};
      for (size_t k = 0; k < 3; k++) {
        ground.mesh.positions.append(float(p[k]));
        ground.mesh.normals.append(float(n[k]));
      }
      ground.mesh.faces.append(0.0f);
      if (i < 8 && j < 8) {
        const uint32_t a = uint32_t(j * 9 + i);
        for (const uint32_t v : {a, a + 1, a + 10, a, a + 10, a + 9}) {
          ground.mesh.indices.append(v);
        }
      }
    }
  }
  CHECK(sameBits(ground, smoothed(ground, 25.0)));
}

void testLimits()
{
  for (const double angle : {5.0, 15.0, 24.0, 30.0, 45.0, 90.0}) {
    const Shape s = fold(angle);
    CHECK(!sameBits(s, smoothed(s, angle)));
    CHECK(sameBits(s, smoothed(s, angle - 0.01)));
  }
  const Shape s = fold(20.0);
  for (const float none : {0.0f, -1.0f, std::numeric_limits<float>::quiet_NaN()}) {
    Shape same = s;
    smoothNormals(none, &same.mesh);
    CHECK(sameBits(s, same));
  }
  /* 180 degrees joins everything, and still gives unit normals. */
  const Shape all = smoothed(box(), 180.0);
  CHECK(!sameBits(all, box()) && sound(all, 180.0));
  /* Triangles without a size, and a mesh without anything. */
  Shape thin = fold(20.0);
  thin.mesh.indices.append(0);
  thin.mesh.indices.append(1);
  thin.mesh.indices.append(1);
  CHECK(sound(smoothed(thin, 25.0), 25.0));
  RenderMesh empty;
  smoothNormals(radians(25.0), &empty);
  CHECK(empty.normals.size() == 0);
}

/* 101,568 triangles, and a cone whose tip has 5,000 faces: the time is printed, not judged. */
void testLarge()
{
  for (Shape s : {ball(92), cone(5000, 3.0)}) {
    const auto start = std::chrono::steady_clock::now();
    smoothNormals(radians(25.0), &s.mesh);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    printf("%s: %u triangles in %.1f ms, %.4f degrees off\n", s.name.c_str(), s.mesh.triangleCount(), ms, s.error());
    CHECK(s.error() < 0.2);
  }
}

} // namespace

int main(int argc, char **argv)
{
  const struct {
    const char *name;
    void (*run)();
  } cases[] = {{"shapes", testShapes}, {"flat", testFlat},   {"hard", testHard},     {"tips", testTips},
               {"borders", testBorders}, {"given", testGiven}, {"limits", testLimits}, {"large", testLarge}};
  for (const auto &c : cases) {
    if (argc == 2 && strcmp(argv[1], c.name) == 0) {
      c.run();
      printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
      return failures == 0 ? 0 : 1;
    }
  }
  printf("usage: forgedcc_smooth_normals_tests shapes|flat|hard|tips|borders|given|limits|large\n");
  return 1;
}
