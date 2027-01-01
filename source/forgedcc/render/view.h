#pragma once

/** \file
 * A camera's matrices for a frame (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md), on the CPU.
 *
 * - **Relative to the camera's origin:** the GPU sees positions minus the camera's position, in
 *   float, so a large world keeps its precision near the camera. `origin` is that position.
 * - **Reversed depth:** the near plane maps to depth 1 and the far plane to 0 (clear to 0,
 *   compare greater). In WebGPU's clip space, x points right, y points up and depth runs from 0 to 1.
 * - **Pixels** are counted from the top-left corner of the image, which is (0, 0), and a pixel's centre is at +0.5.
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

/**
 * @p v with its picture shifted by (@p x, @p y) pixels of an image @p width by @p height, x to the right and y down
 * (stage 5's accumulated samples): clip x and y move by 2 x / width and −2 y / height times clip w, so the shift is the
 * same in pixels at every depth, in perspective and orthographic views alike. A shift of (0, 0) returns @p v as it is.
 */
ViewMatrices shiftedView(const ViewMatrices &v, double x, double y, uint32_t width, uint32_t height);

/** @p world with @p origin taken from its translation. */
Mat4d relativeTo(const Mat4d &world, const double3 &origin);

/** Whether @p m mirrors (a negative determinant), which turns a mesh's triangles round: an odd number of negative
 * scales, as (−1, 1, 1). */
bool mirrors(const Mat4d &m);
/** A flat transform's determinant isn't exactly 0 in floats, and can have either sign. A determinant within kFlatShare times the
 * product of the columns' lengths counts as 0, and that limit is well above the rounding error. */
constexpr double kFlatShare = 1e-6;
/** Whether @p m makes what it places flat, so that it has no inside: as good as scaled to 0 along an axis, turned or not. */
bool flattens(const Mat4d &m);
/** The inverse transpose of @p m's upper 3×3, in a 4×4 with no translation: it carries normals. */
Mat4d normalMatrix(const Mat4d &m);
/** The same up to a positive scale that keeps it finite where @p m flattens: the cofactors with the determinant's sign,
 * the largest element 1. With @p mirrored the sign is the other one, for copies whose own transforms mirror. */
Mat4d cofactorMatrix(const Mat4d &m, bool mirrored);

/** A camera frame at @p eye looking at @p target, with @p up as near its +y as it can be. */
Mat4d lookAt(const double3 &eye, const double3 &target, const double3 &up);

struct Ray {
  double3 origin;
  /** Unit length. */
  double3 direction;
};

/** The ray in the world through the point (@p x, @p y) of the image, in pixels. */
Ray pixelRay(const RenderCamera &camera, uint32_t width, uint32_t height, double x, double y);

/** By default "frame all" looks at the scene from the front, the right and above (z is up). */
constexpr double kFrameFrom[3] = {1.0, -1.4, 0.9};

/**
 * "Frame all": places @p camera, keeping its projection and field of view, so the sphere around @p bounds fills
 * the image of @p width by @p height pixels with a margin of 5%. It looks at the sphere's centre from the
 * direction @p from (not zero), with z as near up as it can be, and its clip planes hold the sphere. Empty
 * bounds are taken as the unit sphere at the origin.
 */
void frameAll(RenderCamera *camera, const Bounds3d &bounds, uint32_t width, uint32_t height, const double3 &from);

/** The named views of stage 2b of the renderer's pipeline: orthographic, along the axes (z up, the front towards −y),
 * and one from the front, right and above. */
enum class NamedView : int32_t { Front, Back, Left, Right, Top, Bottom, Iso };

/** The view named @p name ("front", "back", "left", "right", "top", "bottom", "iso"); false for another name. */
bool namedView(const char *name, NamedView *view);

/**
 * The direction @p view looks from (unit, towards the camera) and its up. `top` has +y up in the picture and `bottom`
 * −y, so +x is to the right in both.
 */
void namedViewAxes(NamedView view, double3 *from, double3 *up);

/**
 * Places @p camera, orthographic, for @p view so that the eight corners of @p bounds, on the picture's two axes, fill
 * it: the larger side takes 1/1.05 of the picture, the margin frameAll leaves. The clip planes come from the sphere
 * around the bounds, as frameAll's do. Empty bounds are taken as the cube from −1 to 1.
 */
void frameNamedView(RenderCamera *camera, const Bounds3d &bounds, uint32_t width, uint32_t height, NamedView view);

} // namespace forgedcc::render
