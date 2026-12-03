#pragma once

/** \file
 * A 4×4 double matrix for the render world (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md).
 *
 * Column-major, applied to column vectors: element (row r, column c) is `m[c * 4 + r]`, and the
 * translation is `m[12..14]`. This is how coredcc stores `ObjectEval::dataWorld()`, so a matrix
 * from the scene is copied, never transposed. The GPU gets rows (gpu_data.h's storeRows), because
 * Slang's `mul(M, v)` reads them that way.
 */

#include "litestl/math/vector.h"

namespace forgedcc::render {

using litestl::math::double3;
using litestl::math::float3;

struct Mat4d {
  double m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

  static Mat4d identity()
  {
    return Mat4d();
  }
  /** From 16 values, column by column. */
  static Mat4d fromColumns(const double *values);
  static Mat4d translation(const double3 &t);
  static Mat4d scaling(const double3 &s);
  /** A right-handed rotation of @p radians about @p axis (normalized here). */
  static Mat4d rotation(const double3 &axis, double radians);

  double at(int row, int column) const
  {
    return m[column * 4 + row];
  }
  double &at(int row, int column)
  {
    return m[column * 4 + row];
  }

  /** `this * b`: @p b applies first. */
  Mat4d operator*(const Mat4d &b) const;
  /** The point through the matrix, taking the last row as (0, 0, 0, 1). */
  double3 point(const double3 &p) const;
  /** The direction through the upper 3×3. */
  double3 direction(const double3 &d) const;
  /** Whether every element is finite. */
  bool finite() const;
  /** The inverse, by Gauss-Jordan elimination with partial pivoting; false, and identity, if singular. */
  bool inverted(Mat4d *out) const;
};

} // namespace forgedcc::render
