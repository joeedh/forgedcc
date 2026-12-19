#pragma once

/** \file
 * Where on a light each sample of an accumulated frame stands (stage 6c of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Stage 6c"): a light with a size casts its shadow from
 * another point of its surface in every sample, and a sun with an angle from another point of its disc, so their
 * average is a soft shadow. Sample 0 stands at the centre. Like lights/samples.h, a point depends on nothing but the
 * light, its place in the list and the sample's number. No GPU; tests/render/test_samples.cc tests it.
 */

#include "forgedcc/render/world.h"

#include <cstdint>

namespace forgedcc::render {

/** A point of a light's surface. */
struct LightPlace {
  double3 position;
  /**
   * A sphere's: the surface's normal there, as its z and its turn around z in radians. At the centre (sample 0) z is
   * 2, and the sphere counts as a disc of πr² that faces the surface.
   */
  float normalZ = 2.0f;
  float normalTurn = 0.0f;
};

/**
 * Two numbers in [−1, 1], spread evenly over the samples: Halton's points in bases 2 and 3, moved so that sample 0 is
 * (0, 0). Not the R2 of pixelShift: a light's point in step with the pixel's shift would tie a shadow to one side of
 * each pixel. The light's @p place in the list turns or mirrors the square, so that lights don't move together.
 */
void lightSquare(uint32_t sample, int place, double *x, double *y);

/** A point of the unit disc from a point of the square [−1, 1]², keeping areas and the centre (Shirley and Chiu). */
void squareToDisc(double x, double y, double *u, double *v);

/** Where sample @p sample stands on @p light, the world's light number @p place. A Point stays where it is. */
LightPlace lightPlace(const PointLight &light, int place, uint32_t sample);

/** The direction that sample @p sample's light of @p sun travels: its own in sample 0 and with an angle of 0, else
 * one to another point of its disc. Not normalized. */
float3 sunPlace(const SunLight &sun, uint32_t sample);

} // namespace forgedcc::render
