#pragma once

/** \file
 * The C++ mirrors of the structs in shaders/frame.slang, and how they're filled. Matrices are
 * stored row by row: Slang's `mul(M, v)` reads them that way (S2's rule).
 */

#include "forgedcc/render/environment.h"
#include "forgedcc/render/shadow.h"

#include <cstdint>

namespace forgedcc::render {

struct GpuPointLight {
  float position[4];
  float radiance[4];
};

struct GpuView {
  float viewProj[16];
  float invViewProj[16];
  float eye[4];
  float forward[4];
  float shadowViewProj[16];
  float shadow[4];
  float sunToward[4];
  float sunRadiance[4];
  float environment[4];
  float irradiance[9][4];
  uint32_t counts[4];
  GpuPointLight points[kMaxPointLights];
  float origin[4];
  float shading[4];
  /** Radius, strength, 1 when on, and the sample's turn; the texture's size in use, and one over its whole size. */
  float ao[4];
  float aoSize[4];
};
static_assert(sizeof(GpuView) == 1024, "GpuView must match ViewData in frame.slang");

/** A shadow map's matrix, for render/shaders/cast.slang (stage 4a): ViewData's first field alone. */
struct GpuCast {
  float viewProj[16];
};
static_assert(sizeof(GpuCast) == 64, "GpuCast must match CastData in cast.slang");

struct GpuObject {
  float model[16];
  float normalMatrix[16];
  float baseColorMetallic[4];
  float emissionRoughness[4];
  uint32_t id[4];
};
static_assert(sizeof(GpuObject) == 176, "GpuObject must match ObjectData in frame.slang");

struct GpuPost {
  float settings[4];
};

/** The passes `lines` and `sharpen` (stage 3b); LinesData in lines.slang and sharpen.slang. */
struct GpuLines {
  float outline[4]; /* strength, width in pixels, the smooth angle, 1 when on */
  float cavity[4];  /* ridge, valley, width in pixels, 1 when on */
  float sharpen[4]; /* strength */
};

/** @p m's elements as float, row by row. */
void storeRows(float *dst, const Mat4d &m);

/** The view and lights, relative to @p v's origin, with the sun's @p shadow in a map @p mapSize square. */
GpuView makeGpuView(const ViewMatrices &v, const RenderLights &lights, const ShadowView &shadow = ShadowView(),
                    uint32_t mapSize = 0);

/**
 * The environment's part of @p g: its intensity, the last level of a prefiltered cube of @p specularLevels,
 * and the irradiance @p sh times the intensity.
 */
void storeEnvironment(GpuView *g, const IrradianceSh &sh, float intensity, uint32_t specularLevels);
/** The shading's part of @p g: the camera's @p origin, the exposure, and the luminance weights over their sum. */
void storeShading(GpuView *g, const RenderShading &s, const double3 &origin);

/** One object, relative to @p origin. */
GpuObject makeGpuObject(const RenderObject &o, const double3 &origin, uint32_t valuesStart = 0);

} // namespace forgedcc::render
