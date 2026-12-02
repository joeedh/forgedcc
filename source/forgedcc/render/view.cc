#include "forgedcc/render/view.h"

#include <cmath>

namespace forgedcc::render {

namespace {

double3 normalized(const double3 &v)
{
  return v / std::sqrt(v.dot(v));
}

double3 column(const Mat4d &m, int c)
{
  return double3(m.at(0, c), m.at(1, c), m.at(2, c));
}

} // namespace

ViewMatrices viewMatrices(const RenderCamera &camera, uint32_t width, uint32_t height)
{
  ViewMatrices r;
  r.origin = column(camera.world, 3);
  /* The camera is rigid: its rotation's inverse is its transpose. */
  for (int row = 0; row < 3; row++) {
    for (int c = 0; c < 3; c++) {
      r.view.at(row, c) = camera.world.at(c, row);
    }
  }
  const double aspect = double(width) / double(height);
  const double n = camera.nearClip, f = camera.farClip;
  Mat4d p;
  p.m[0] = p.m[5] = p.m[10] = p.m[15] = 0.0;
  if (camera.projection == Projection::Perspective) {
    /* Clip w = −z. Depth = A + B / (−z), with 1 at −z = n and 0 at −z = f: B = n f / (f − n),
     * A = −n / (f − n); clip z = A (−z) + B. */
    const double t = 1.0 / std::tan(camera.fovY * 0.5);
    p.at(0, 0) = t / aspect;
    p.at(1, 1) = t;
    p.at(2, 2) = n / (f - n);
    p.at(2, 3) = n * f / (f - n);
    p.at(3, 2) = -1.0;
  }
  else {
    /* Depth = (f + z) / (f − n): 1 at z = −n, 0 at z = −f. */
    const double halfH = camera.orthoHeight * 0.5;
    p.at(0, 0) = 1.0 / (halfH * aspect);
    p.at(1, 1) = 1.0 / halfH;
    p.at(2, 2) = 1.0 / (f - n);
    p.at(2, 3) = f / (f - n);
    p.at(3, 3) = 1.0;
  }
  r.projection = p;
  r.viewProjection = p * r.view;
  return r;
}

Mat4d relativeTo(const Mat4d &world, const double3 &origin)
{
  Mat4d r = world;
  r.m[12] -= origin[0];
  r.m[13] -= origin[1];
  r.m[14] -= origin[2];
  return r;
}

Mat4d normalMatrix(const Mat4d &m)
{
  /* The inverse transpose is the cofactor matrix over the determinant. */
  const double3 a = column(m, 0), b = column(m, 1), c = column(m, 2);
  const double3 ca = b.cross(c), cb = c.cross(a), cc = a.cross(b);
  const double det = a.dot(ca);
  Mat4d r;
  for (int row = 0; row < 3; row++) {
    r.at(row, 0) = ca[row] / det;
    r.at(row, 1) = cb[row] / det;
    r.at(row, 2) = cc[row] / det;
  }
  return r;
}

Mat4d lookAt(const double3 &eye, const double3 &target, const double3 &up)
{
  const double3 forward = normalized(target - eye);
  const double3 right = normalized(forward.cross(up));
  const double3 cameraUp = right.cross(forward);
  Mat4d r;
  for (int i = 0; i < 3; i++) {
    r.at(i, 0) = right[i];
    r.at(i, 1) = cameraUp[i];
    r.at(i, 2) = -forward[i];
    r.at(i, 3) = eye[i];
  }
  return r;
}

Ray pixelRay(const RenderCamera &camera, uint32_t width, uint32_t height, double x, double y)
{
  const double ndcX = x / width * 2.0 - 1.0;
  const double ndcY = 1.0 - y / height * 2.0;
  const double aspect = double(width) / double(height);
  Ray r;
  if (camera.projection == Projection::Perspective) {
    const double t = std::tan(camera.fovY * 0.5);
    r.origin = column(camera.world, 3);
    r.direction = normalized(camera.world.direction(double3(ndcX * t * aspect, ndcY * t, -1.0)));
  }
  else {
    const double halfH = camera.orthoHeight * 0.5;
    r.origin = camera.world.point(double3(ndcX * halfH * aspect, ndcY * halfH, 0.0));
    r.direction = normalized(camera.world.direction(double3(0.0, 0.0, -1.0)));
  }
  return r;
}

} // namespace forgedcc::render
