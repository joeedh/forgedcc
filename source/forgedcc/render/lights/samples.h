#pragma once

/** \file
 * The sequences an accumulated frame's samples follow (stage 5 of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md, "What moves"). Each depends only on the sample's number
 * (lights/light_points.h's, also on the light's place in the list): there is no clock and no stored state, so the same call gives
 * the same bytes. Sample 0 changes nothing, so a single frame is the ordinary one. Tested without a GPU
 * (tests/render/test_samples.cc).
 */

#include <cstdint>

namespace forgedcc::render {

/** The most samples one call accumulates (FrameSettings::accumulate). */
constexpr uint32_t kMaxAccumulate = 4096;

/** A shift of the picture, in pixels: x to the right, y down. */
struct PixelShift {
  double x = 0.0;
  double y = 0.0;
};

/**
 * Sample @p sample's shift: R2(i) − ½ in each axis, where R2 (Martin Roberts, 2018) is the low-discrepancy sequence
 * frac(½ + i (1/g, 1/g²)) and g ≈ 1.3247 the plastic number. Each component lies in [−½, ½); sample 0's is (0, 0).
 */
PixelShift pixelShift(uint32_t sample);

/**
 * How far sample @p sample turns AO's pattern of directions, as a fraction of the turn between two directions:
 * frac(i / φ), with φ the golden ratio, in [0, 1); 0 for sample 0. It goes in GpuView::ao[3].
 */
float aoTurn(uint32_t sample);

/**
 * What a sample of an accumulated call costs once the shaders run, for its warning. The graphics driver compiles a
 * shader at the first draw with it, which can take longer than all the samples, and a later call doesn't pay it again.
 * So only the samples in the middle count: after the first two, which between them draw with every pipeline of the
 * samples, and before the last, which also runs the passes after them. The frame waits for the GPU after the samples
 * waitsAfter() names, and gives the time then.
 */
class SampleClock {
public:
  explicit SampleClock(uint32_t samples) : samples_(samples) {}
  /** Whether the frame waits for sample @p i (from 0): the second, every 8th (experiment B8), the last but one. */
  bool waitsAfter(uint32_t i) const;
  /** The GPU is done with sample @p i, at @p seconds on any clock. */
  void waited(uint32_t i, double seconds);
  /** The seconds a sample took in the middle; 0 with fewer than 4 samples, where there is no middle. */
  double perSample() const;

private:
  uint32_t samples_;
  uint32_t waits_ = 0, first_ = 0, last_ = 0;
  double from_ = 0.0, to_ = 0.0;
};

} // namespace forgedcc::render
