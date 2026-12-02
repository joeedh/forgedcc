#pragma once

/** \file
 * A camera's matrices for a frame (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md), on the CPU.
 *
 * - **Relative to the camera's origin:** the GPU sees positions minus the camera's position, in
 *   float, so a large world keeps its precision near the camera. `origin` is that position.
 * - **Reversed depth:** the near plane maps to depth 1 and the far plane to 0 (clear to 0,
 *   compare greater). Clip space is WebGPU's: x right, y up, depth 0 to 1.
 * - **Pixels:** (0, 0) is the top-left corner of the image; a pixel's centre is at +0.5.
 */

#include "forgedcc/render/world.h"

namespace forgedcc::render {

struct ViewMatrices {
  /** The camera's position in the world. */
  double3 origin;
  /** Relative world (world minus origin) to view: the camera's rotation, inverted. */
  Mat4d view;
  Mat4d projection;
  /** projection * view. */
  Mat4d viewProjection;
};

/** The matrices of @p camera for an image @p width by @p height pixels. */
ViewMatrices viewMatrices(const RenderCamera &camera, uint32_t width, uint32_t height);

/** @p world with @p origin taken from its translation. */
Mat4d relativeTo(const Mat4d &world, const double3 &origin);

/** The inverse transpose of @p m's upper 3×3, in a 4×4 with no translation: it carries normals. */
Mat4d normalMatrix(const Mat4d &m);

/** A camera frame at @p eye looking at @p target, with @p up as near its +y as it can be. */
Mat4d lookAt(const double3 &eye, const double3 &target, const double3 &up);

struct Ray {
  double3 origin;
  /** Unit length. */
  double3 direction;
};

/** The ray in the world through the point (@p x, @p y) of the image, in pixels. */
Ray pixelRay(const RenderCamera &camera, uint32_t width, uint32_t height, double x, double y);

} // namespace forgedcc::render
