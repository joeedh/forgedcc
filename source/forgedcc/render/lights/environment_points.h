#pragma once

/** \file
 * Where in the environment each sample of an accumulated frame looks (stage 7 of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Stage 7"): a direction, picked with a chance in
 * proportion to the picture's brightness there, from which the sample draws a shadow map of the sun's kind. No GPU;
 * tests/render/test_samples.cc tests it.
 *
 * Because the chance follows the brightness of the same picture that gives the light, every direction carries the same
 * brightness, the whole environment's: a small bright spot is picked often instead of rarely with a huge light, so it
 * makes no noise and needs no limit. Only the color differs from sample to sample.
 */

#include "forgedcc/render/world.h"

#include "litestl/util/vector.h"

#include <cstdint>

namespace forgedcc::render {

/** A sample's direction into the environment. */
struct EnvironmentPlace {
  /** Towards the light, unit. */
  double3 toward{0.0, 0.0, 1.0};
  /** The irradiance on a surface facing it, if the whole environment shone from there: without the intensity. */
  double3 light{0.0, 0.0, 0.0};
};

/** A picture is halved to at most this many columns: its texels are then 0.35° wide, under the sun's 0.53°. */
constexpr uint32_t kEnvironmentPointsWidth = 1024;

class EnvironmentPoints {
public:
  /** Takes @p e's picture, or its constant color: clamped as environment.h's, and halved as above. */
  void build(const Environment &e);

  /** Where sample @p sample looks: the same for the same picture and number. No light when the picture is black. */
  EnvironmentPlace place(uint32_t sample) const;

private:
  uint32_t width_ = 0, height_ = 0;
  litestl::util::Vector<float> rgb_;
  /* Brightness (red plus green plus blue) times solid angle, summed up to each row, and to each column of each row. */
  litestl::util::Vector<double> rows_, columns_;
};

} // namespace forgedcc::render
