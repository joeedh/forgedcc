/* The fitted cube without a GPU (stage 4b of docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Tests"):
 * render/lights/cube_shadow.h's fit, its faces' matrices and its texels.
 *
 *   forgedcc_cube_fit_tests cube_fit */
#include "forgedcc/render/lights/cube_shadow.h"

#include <cmath>
#include <cstdio>
#include <cstring>

using namespace forgedcc::render;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

Bounds3d box(const double3 &lo, const double3 &hi)
{
  Bounds3d b;
  b.add(lo);
  b.add(hi);
  return b;
}

/* Clip coordinates of @p point through face @p face's matrix, relative to @p origin. */
void clipOf(const CubeShadow &c, int face, const double3 &origin, const double3 &point, double out[4])
{
  const Mat4d m = c.faceViewProjection(face, origin);
  const double3 q = point - origin;
  for (int r = 0; r < 4; r++) {
    out[r] = m.at(r, 0) * q[0] + m.at(r, 1) * q[1] + m.at(r, 2) * q[2] + m.at(r, 3);
  }
}

/* WebGPU's cube lookup: the face of direction @p d (the largest component, ties to x then y) and its (u, v). */
int lookupFace(const double3 &d, double *u, double *v)
{
  const double ax = std::fabs(d[0]), ay = std::fabs(d[1]), az = std::fabs(d[2]);
  double sc, tc, ma;
  int face;
  if (ax >= ay && ax >= az) {
    face = d[0] > 0 ? 0 : 1;
    sc = d[0] > 0 ? -d[2] : d[2];
    tc = -d[1];
    ma = ax;
  }
  else if (ay >= az) {
    face = d[1] > 0 ? 2 : 3;
    sc = d[0];
    tc = d[1] > 0 ? d[2] : -d[2];
    ma = ay;
  }
  else {
    face = d[2] > 0 ? 4 : 5;
    sc = d[2] > 0 ? d[0] : -d[0];
    tc = -d[1];
    ma = az;
  }
  *u = 0.5 * (sc / ma + 1.0);
  *v = 0.5 * (tc / ma + 1.0);
  return face;
}

/* Every corner of the casters falls in the +Z face, within 98% of it, when the light is far enough. */
void testCornersInFace()
{
  const Bounds3d casters = box(double3(-0.3, -0.2, 0.0), double3(0.5, 0.4, 0.6));
  const double3 lights[] = {double3(3, -2, 4), double3(0, 0, 5), double3(0, 0, -4), double3(0.1, 0, 9),
                            double3(-7, 0.2, 0.3), double3(200, 100, 50)};
  for (const double3 &p : lights) {
    const CubeShadow c = fitCube(p, casters);
    CHECK(c.valid && c.fitted);
    /* Unit and right-handed axes, also for a light straight above or below (the helper is then x). */
    CHECK(std::fabs(c.x.dot(c.x) - 1.0) < 1e-12 && std::fabs(c.y.dot(c.y) - 1.0) < 1e-12);
    CHECK(std::fabs(c.x.dot(c.z)) < 1e-12 && std::fabs(c.y.dot(c.z)) < 1e-12 && std::fabs(c.x.dot(c.y)) < 1e-12);
    CHECK((c.x.cross(c.y) - c.z).dot(c.x.cross(c.y) - c.z) < 1e-20);
    double worst = 0.0;
    for (int i = 0; i < 8; i++) {
      const double3 corner((i & 1) ? casters.max[0] : casters.min[0], (i & 2) ? casters.max[1] : casters.min[1],
                           (i & 4) ? casters.max[2] : casters.min[2]);
      const double3 q = c.toCube(corner - p);
      CHECK(q[2] > 0.0);
      worst = std::fmax(worst, std::fmax(std::fabs(q[0]), std::fabs(q[1])) / q[2]);
      double clip[4];
      clipOf(c, 4, double3(1, 2, 3), corner, clip);
      CHECK(std::fabs(clip[0]) <= clip[3] && std::fabs(clip[1]) <= clip[3] && clip[2] >= 0 && clip[2] <= clip[3]);
    }
    printf("light (%g, %g, %g): k %.4g, near %.3g, corners reach %.3f of the face\n", p[0], p[1], p[2], c.k,
           c.nearDepth, worst);
    CHECK(worst <= 0.98 + 1e-9);
  }
}

/* k and near: far away, at the switch, inside. */
void testStretch()
{
  const Bounds3d part = box(double3(-0.01, -0.01, 0.0), double3(0.01, 0.01, 0.003));
  const double r = std::sqrt(0.01 * 0.01 * 2 + 0.0015 * 0.0015);
  {
    const CubeShadow c = fitCube(double3(0, 0, 100.0015), part);
    CHECK(c.fitted && c.k == kMaxCubeStretch);
    CHECK(std::fabs(c.nearDepth - 1e-4 * (100.0 + r)) < 1e-12);
    printf("100 m away: k %g, a texel at the part %.3f mm at 512\n", c.k, 1000 * c.texelWorld(double3(0, 0, 0.003), 512));
    CHECK(std::fabs(c.texelWorld(double3(0, 0, 0.003), 512) - 2.0 * (100.0015 - 0.003) / (512.0 * 1000.0)) < 1e-12);
  }
  {
    const double d = 0.3;
    const CubeShadow c = fitCube(double3(0, 0, 0.0015 + d), part);
    CHECK(c.fitted && std::fabs(c.k - 0.98 * std::sqrt(d * d - r * r) / r) < 1e-9);
    printf("0.3 m away: k %.4g, a texel at the part %.4f mm at 512\n", c.k,
           1000 * c.texelWorld(double3(0, 0, 0.003), 512));
  }
  {
    /* Just past the switch, k is about 1.1; just before it, the world's axes. */
    const CubeShadow past = fitCube(double3(0, 0, 0.0015 + 1.5001 * r), part);
    const CubeShadow before = fitCube(double3(0, 0, 0.0015 + 1.4999 * r), part);
    printf("at the switch: k %.4f, then %.4f\n", past.k, before.k);
    CHECK(past.fitted && std::fabs(past.k - 1.0955) < 1e-3);
    CHECK(!before.fitted && before.k == 1.0);
  }
  {
    /* Inside the casters' bounds: the world's axes, and near from the distance to the centre. */
    const CubeShadow c = fitCube(double3(0.002, 0, 0.001), part);
    CHECK(c.valid && !c.fitted && c.k == 1.0 && c.z[2] == 1.0 && c.x[0] == 1.0);
    CHECK(c.nearDepth > 0.0 && c.nearDepth < 1e-4 * (0.003 + r) + 1e-15);
  }
  CHECK(!fitCube(double3(0, 0, 0), Bounds3d()).valid);
}

/* Each face's matrix puts a point where WebGPU's lookup in its direction reads, with depth near / m. */
void testFaces()
{
  const Bounds3d casters = box(double3(-1, -1, -1), double3(1, 1, 1));
  const double3 lights[] = {double3(0.2, -0.1, 0.3), double3(6, 2, -3)};
  int checked = 0;
  for (const double3 &p : lights) {
    const CubeShadow c = fitCube(p, casters);
    const double3 origin(0.5, -2, 1);
    for (int i = 0; i < 200; i++) {
      const double a = 0.7 * i, b = 1.3 * i + 0.4;
      const double3 dir(std::cos(a) * std::sin(b), std::sin(a) * std::sin(b), std::cos(b));
      const double3 x = p + dir * (0.5 + 0.01 * i);
      double u, v;
      const int face = lookupFace(c.toCube(x - p), &u, &v);
      double clip[4];
      clipOf(c, face, origin, x, clip);
      const double ndcX = clip[0] / clip[3], ndcY = clip[1] / clip[3];
      /* Framebuffer y goes down: v = 0 is the top, at NDC y = 1. */
      const double eu = std::fabs((ndcX + 1.0) * 0.5 - u), ev = std::fabs((1.0 - ndcY) * 0.5 - v);
      const double depth = clip[2] / clip[3];
      CHECK(eu < 1e-9 && ev < 1e-9);
      CHECK(std::fabs(depth - c.nearDepth / c.cubeDistance(x)) < 1e-12);
      checked++;
    }
  }
  printf("faces: %d points through their face's matrix\n", checked);
}

/* A spot's cone (stage 6b): taken when it is tighter than the casters, with its edge at 98% of the +Z face. */
void testCone()
{
  const Bounds3d casters = box(double3(-1, -1, -1), double3(1, 1, 1));
  const double3 light(0, 0, 10), tilted(0.6, 0.0, -0.8);
  const CubeShadow plain = fitCube(light, casters);
  for (double half : {0.02, 0.1, 0.5}) {
    const CubeShadow c = fitCube(light, casters, CubeCone{tilted, half});
    const double k = 0.98 / std::tan(half);
    const bool cone = k > plain.k;
    printf("half a cone of %g: k %.4f, the casters' %.4f, %s\n", half, c.k, plain.k, cone ? "the cone's" : "theirs");
    CHECK(c.valid && c.fitted && std::fabs(c.k - (cone ? k : plain.k)) < 1e-9 * k);
    CHECK(c.z.dot(cone ? tilted : plain.z) > 1.0 - 1e-12 && c.nearDepth == plain.nearDepth);
    if (cone) {
      for (int i = 0; i < 8; i++) {
        const double a = i * 0.7853981633974483;
        const double3 rim = c.z * std::cos(half) + (c.x * std::cos(a) + c.y * std::sin(a)) * std::sin(half);
        const double3 m = c.toCube(rim);
        CHECK(std::fabs(std::sqrt(m[0] * m[0] + m[1] * m[1]) / m[2] - 0.98) < 1e-9);
      }
    }
  }
  /* Among the casters: the cone against k = 1, so a wide one keeps the world's axes. */
  const double3 inside(0.5, 0.2, 0.9);
  CHECK(fitCube(inside, casters, CubeCone{tilted, 0.4}).fitted);
  const CubeShadow wide = fitCube(inside, casters, CubeCone{tilted, 1.2});
  CHECK(!wide.fitted && wide.k == 1.0);
  CHECK(fitCube(light, casters, CubeCone{tilted, 1.5707963267948966}).k == plain.k);
  CHECK(fitCube(light, casters, CubeCone{tilted, 1e-6}).k == kMaxCubeStretch);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc != 2 || strcmp(argv[1], "cube_fit") != 0) {
    printf("usage: forgedcc_cube_fit_tests cube_fit\n");
    return 1;
  }
  testCornersInFace();
  testStretch();
  testFaces();
  testCone();
  printf("cube_fit: %s\n", failures == 0 ? "passed" : "FAILED");
  return failures == 0 ? 0 : 1;
}
