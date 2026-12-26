#pragma once

/** \file
 * The C++ mirrors of the structs in shaders/frame.slang, and how they're filled. Matrices are
 * stored row by row: Slang's `mul(M, v)` reads them that way (S2's rule).
 */

#include "forgedcc/render/environment.h"
#include "forgedcc/render/lights/cube_shadow.h"
#include "forgedcc/render/lights/environment_points.h"
#include "forgedcc/render/lights/light_points.h"
#include "forgedcc/render/shadow.h"
#include "forgedcc/render/world.h"

#include <cstdint>

namespace forgedcc::render {

/**
 * A light (docs/renderer/lights.md).
 */
struct GpuLight {
  /** Relative to the camera's origin; w: 0 point, 1 rectangle, 2 disc, 3 sphere. */
  float position[4];
  /** w: its cube in the cube array, or -1 when it casts no shadow. */
  float radiance[4];
  /** Half the light's width; a spot: its direction. w: the cosine of its inner cone, -1 for a light that isn't a spot. */
  float right[4];
  /** Half the light's height; a sphere's, also a spot's, x its radius, and with soft shadows (stage 6c) y and z the
   * normal at the sample's point as LightPlace has it. w: the cosine of its outer cone, -2 when none. */
  float up[4];
  /** The cube's matrix M by rows (lights/cube_shadow.h); w: near, 2 / (N k), 1 / (N k). */
  float toShadow[3][4];
  /** The cube's origin, the light's centre or the sample's point, relative to the camera's origin; w: 2 / N, a texel's
   * width on a face at distance 1. */
  float shadowOrigin[4];
};
static_assert(sizeof(GpuLight) == 128, "GpuLight must match LightData in frame.slang");

struct GpuView {
  float viewProj[16];
  float invViewProj[16];
  float eye[4];
  float forward[4];
  float shadowViewProj[16];
  float shadow[4];
  float sunToward[4];
  float sunRadiance[4];
  /** The intensity, the prefiltered cube's last level, and with bounced light the sample's shift of the picture. */
  float environment[4];
  /** The harmonics; with bounced light the last numbers of the first two are the picture's width and height. */
  float irradiance[9][4];
  uint32_t counts[4];
  GpuLight points[kMaxPointLights];
  float origin[4];
  float shading[4];
  /** Radius, strength, 1 when on, and the sample's turn; the texture's size in use, and one over its whole size. */
  float ao[4];
  float aoSize[4];
  /** Stage 7: the map of the sample's direction into the environment; that direction, w 1 when the map is drawn; and
   * the irradiance on a surface facing it. All 0 without FrameSettings::environmentShadows. */
  float environmentViewProj[16];
  float environmentToward[4];
  float environmentLight[4];
  /** x: 1 when the main pass leaves out the light that scatters (docs/plans/2026-12-21-subsurface-scattering.md); y: 1
   * for the base color after the blur; z, w: the sample's offset of the blur's radii, and its turn. */
  float scatter[4];
  /** xy: a pixel's height in scene units at linear depth z is x z + y; z: the blur's taps; w: 1 when each pixel moves
   * the sample's offset of the radii, in an accumulated frame (passes/scatter.cc). */
  float scatterPixel[4];
  /** The sun's maps when SunFit changes the fit: their matrices; each texel's two sides in the world and the map's place
   * in the texture; the sun's axes, w the number of maps (0: the old lookup) and the normal offset; one over the
   * texture's columns and rows. */
  float sunMatrices[kMaxSunMaps][16];
  float sunTexels[kMaxSunMaps][4];
  float sunAcross[4];
  float sunUp[4];
  float sunAtlas[4];
};
static_assert(sizeof(GpuView) == 3056, "GpuView must match ViewData in frame.slang");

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
  /** The object's id, where its material's values start, 1 when the fixed material scatters, and for a clump of copies
   * 1 + the place of its first transform. */
  uint32_t id[4];
};
static_assert(sizeof(GpuObject) == 176, "GpuObject must match ObjectData in frame.slang");

/** What a draw of @p slot passes as firstInstance: the shaders take the slot and the copy apart again. */
constexpr uint32_t firstInstanceOf(uint32_t slot)
{
  return slot * kMaxClumpCopies;
}
/** A copy's transform in the transform buffer: CopyData in frame.slang, RenderPlacements::rows as they are. */
constexpr uint64_t kCopyBytes = 12 * sizeof(float);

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

/** @p v's matrix and its inverse into @p g: all an accumulated frame's samples change, with AO's turn (stage 5). */
void storeViewProjection(GpuView *g, const ViewMatrices &v);

/** The sun's shadow view in @p g, for a map @p mapSize square; nothing when it isn't valid. */
void storeSunShadow(GpuView *g, const ShadowView &shadow, uint32_t mapSize);

/** The view and lights, relative to @p v's origin, with the sun's @p shadow in a map @p mapSize square. */
GpuView makeGpuView(const ViewMatrices &v, const RenderLights &lights, const ShadowView &shadow = ShadowView(),
                    uint32_t mapSize = 0);

/**
 * The environment's part of @p g: its intensity, the last level of a prefiltered cube of @p specularLevels,
 * and the irradiance @p sh times the intensity.
 */
void storeEnvironment(GpuView *g, const IrradianceSh &sh, float intensity, uint32_t specularLevels);
/** Bounced light's part of @p g, after storeEnvironment: the picture's size. */
void storeBouncedLight(GpuView *g, uint32_t width, uint32_t height);
/** The shading's part of @p g: the camera's @p origin, the exposure, and the luminance weights over their sum. */
void storeShading(GpuView *g, const RenderShading &s, const double3 &origin);

/** Point light @p light's cube @p c, the cube array's cube @p cube, with faces @p size texels square (stage 4b). */
void storeCube(GpuView *g, int light, const CubeShadow &c, uint32_t cube, const double3 &origin, uint32_t size);

/** The normal at @p place on light @p light, for a sphere; nothing for another shape (stage 6c). */
void storePlace(GpuView *g, int light, const LightPlace &place);

/** The sample's direction into the environment, its light times @p intensity, and its map (stage 7). */
void storeEnvironmentPlace(GpuView *g, const EnvironmentPlace &place, float intensity, const ShadowView &shadow);

/** One object drawn with its `material`, relative to @p origin. */
GpuObject makeGpuObject(const RenderObject &o, const double3 &origin, uint32_t valuesStart = 0);
/** The clump @p c of @p o's copies, whose first transform is at @p firstTransform. @p mirrored: they are mirrored. */
GpuObject makeGpuClump(const RenderObject &o, const RenderPlacements::Clump &c, bool mirrored, const double3 &origin,
                       uint32_t firstTransform);
/** Gives @p g another material, whose program's values start at @p valuesStart. */
void storeMaterial(GpuObject *g, const RenderMaterial &m, uint32_t valuesStart);

} // namespace forgedcc::render
