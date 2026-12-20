#pragma once

/* What the cut view's tests share: meshes, planes, and checks that don't use the code under test. */

#include "forgedcc/render/cut/cut.h"

#include <array>
#include <cstdio>
#include <vector>

namespace cuttest {

using namespace forgedcc::render;
using litestl::math::double2;
using litestl::util::Vector;
using forgedcc::render::cut::CutObject;
using forgedcc::render::cut::CutPlane;
using forgedcc::render::cut::CutResult;
using forgedcc::render::cut::CutState;
using forgedcc::render::cut::WorldCut;

extern int failures;
void check(bool ok, const char *what, const char *file, int line);
/** Whether |got - expected| is at most @p within; prints both if not. */
void checkNear(double got, double expected, double within, const char *what, const char *file, int line);
#define CHECK(expr) ::cuttest::check((expr), #expr, __FILE__, __LINE__)
#define CHECK_NEAR(got, expected, within) \
  ::cuttest::checkNear((got), (expected), (within), #got " is " #expected, __FILE__, __LINE__)

/** A small generator of our own, so every run sees the same cases. */
struct Random {
  uint64_t state;
  explicit Random(uint64_t seed) : state(seed * 0x9E3779B97F4A7C15ull + 1) {}
  /** 0 to 1. */
  double unit();
  double between(double a, double b)
  {
    return a + (b - a) * unit();
  }
  int below(int n)
  {
    return int(unit() * n) % n;
  }
  double3 direction();
  /** A turn about a random axis. */
  Mat4d turn();
};

using Corners = std::vector<double3>;

/**
 * Solids made of quads. A quad with the same four corners as an earlier one isn't added again, so cells share a wall
 * whose front is the way the first cell gave it, as UberTopo's builder does.
 */
struct Solids {
  std::vector<Corners> quads;

  void quad(const Corners &corners);
  /** Its faces look out, or in with @p inward. @p leave: a side left out: -x, +x, -y, +y, -z, +z, or -1. */
  void box(const double3 &low, const double3 &high, bool inward = false, int leave = -1);
  RenderMesh mesh() const;
};

RenderMesh boxMesh(const double3 &low, const double3 &high);
/** One mesh with the triangles of both. */
RenderMesh joined(const RenderMesh &a, const RenderMesh &b);
/** @p mesh with its positions and normals through @p m, rounded to floats. */
RenderMesh baked(const RenderMesh &mesh, const Mat4d &m);
/** A ball of 4 n (n - 1) triangles, radius 1. */
RenderMesh ball(int n);

CutPlane planeAt(const double3 &point, const double3 &normal);

/** A world with one object for each mesh: ids from 1, in order. */
struct Scene {
  RenderWorld world;
  int add(const RenderMesh &mesh, const Mat4d &matrix = Mat4d());
};

/** A scene and its cut, with every result mesh checked: valid, facing the plane's normal, on the kept side. */
struct Cut {
  WorldCut cut;
  CutResult r;

  Cut(const RenderWorld &world, const CutPlane &plane);
  /** Cuts again, and checks again. */
  void again(const RenderWorld &world, const CutPlane &plane);
  /** Of the cut face @p object's triangles that are its own, in the world. */
  double ownArea(const RenderWorld &world, int object) const;
  double sharedArea(const RenderWorld &world, int object) const;
};

/** The cut face's area of one mesh alone. */
double cutArea(const RenderMesh &mesh, const CutPlane &plane);

/** A mesh's triangles on the plane, for asking whether they cover a point of it. */
struct Cover {
  std::vector<std::array<double2, 3>> triangles;
  double3 origin, u, v;

  /** @p origin: a point of the plane. */
  Cover(const CutPlane &plane, const double3 &origin);
  void add(const RenderMesh &mesh, const Mat4d &world);
  double3 point(const double2 &p) const
  {
    return origin + u * p[0] + v * p[1];
  }
  bool covers(const double2 &p) const;
};

/** How often the mesh winds round @p p, from its triangles' solid angles. */
double winding(const RenderMesh &mesh, const double3 &p);
double volume(const RenderMesh &mesh);
/** Whether the triangles of both close up: along each edge, by position, as many go one way as the other. */
bool closesWith(const RenderMesh &a, const RenderMesh &b);

/** The area two convex polygons share, by clipping one with the other's sides. Both counter-clockwise. */
double sharedArea(const std::vector<double2> &a, const std::vector<double2> &b);
/** The section of the box [0, 1]³ through @p world, in @p cover's coordinates, counter-clockwise. */
std::vector<double2> boxSection(const Mat4d &world, const CutPlane &plane, const Cover &cover);

/** Runs the case named by argv[1]. */
struct Case {
  const char *name;
  void (*run)();
};
int runCase(int argc, char **argv, const Case *cases, int count);

} // namespace cuttest
