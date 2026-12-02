#include "forgedcc/render/mat4.h"

#include <cmath>

namespace forgedcc::render {

Mat4d Mat4d::fromColumns(const double *values)
{
  Mat4d r;
  for (int i = 0; i < 16; i++) {
    r.m[i] = values[i];
  }
  return r;
}

Mat4d Mat4d::translation(const double3 &t)
{
  Mat4d r;
  r.m[12] = t[0];
  r.m[13] = t[1];
  r.m[14] = t[2];
  return r;
}

Mat4d Mat4d::scaling(const double3 &s)
{
  Mat4d r;
  r.m[0] = s[0];
  r.m[5] = s[1];
  r.m[10] = s[2];
  return r;
}

Mat4d Mat4d::rotation(const double3 &axis, double radians)
{
  /* Rodrigues: R = cI + s[a]x + (1 - c) a aᵀ. */
  const double len = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
  const double x = axis[0] / len, y = axis[1] / len, z = axis[2] / len;
  const double c = std::cos(radians), s = std::sin(radians), t = 1.0 - c;
  Mat4d r;
  r.at(0, 0) = c + t * x * x;
  r.at(0, 1) = t * x * y - s * z;
  r.at(0, 2) = t * x * z + s * y;
  r.at(1, 0) = t * x * y + s * z;
  r.at(1, 1) = c + t * y * y;
  r.at(1, 2) = t * y * z - s * x;
  r.at(2, 0) = t * x * z - s * y;
  r.at(2, 1) = t * y * z + s * x;
  r.at(2, 2) = c + t * z * z;
  return r;
}

Mat4d Mat4d::operator*(const Mat4d &b) const
{
  Mat4d r;
  for (int c = 0; c < 4; c++) {
    for (int row = 0; row < 4; row++) {
      double sum = 0.0;
      for (int k = 0; k < 4; k++) {
        sum += at(row, k) * b.at(k, c);
      }
      r.at(row, c) = sum;
    }
  }
  return r;
}

double3 Mat4d::point(const double3 &p) const
{
  double3 r;
  for (int row = 0; row < 3; row++) {
    r[row] = at(row, 0) * p[0] + at(row, 1) * p[1] + at(row, 2) * p[2] + at(row, 3);
  }
  return r;
}

double3 Mat4d::direction(const double3 &d) const
{
  double3 r;
  for (int row = 0; row < 3; row++) {
    r[row] = at(row, 0) * d[0] + at(row, 1) * d[1] + at(row, 2) * d[2];
  }
  return r;
}

bool Mat4d::finite() const
{
  for (double v : m) {
    if (!std::isfinite(v)) {
      return false;
    }
  }
  return true;
}

} // namespace forgedcc::render
