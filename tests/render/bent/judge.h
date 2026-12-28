#pragma once

/** \file
 * Which pixels of a picture should have a line, found without the renderer: every triangle is drawn in C++ with
 * several points a pixel, and between neighbouring points the exact planes say whether the surface goes on.
 */

#include "../scene.h"

#include <cstdint>
#include <vector>

namespace bentTests {

/** The depths of steps are sorted by these, in pixels at the step's place: from each to the next. */
constexpr double kStepSizes[5] = {0.05, 0.2, 1.0, 4.0, 16.0};

/** Lines compared with what should be there. */
struct Marks {
  int surface = 0;
  /** Pixels on a line, with no step and no edge above 10 degrees at them. */
  int wrong = 0;
  /** Pairs of pixels side by side with a step between them, by its depth, and those with no line within a pixel. */
  int steps[5] = {0, 0, 0, 0, 0}, missed[5] = {0, 0, 0, 0, 0};
  /** The same for edges above 20 degrees and outlines of objects. */
  int edges = 0, edgesMissed = 0;

  void add(const Marks &m);
  /** Missed steps of kStepSizes[@p from] and deeper. */
  int missedFrom(int from) const;
};

class Truth {
public:
  /** @p world as its camera sees it in a picture @p size pixels square. */
  Truth(const forgedcc::render::RenderWorld &world, uint32_t size);
  /** @p lines has a value other than 0 for each pixel on a line. */
  Marks judge(const std::vector<uint8_t> &lines) const;

private:
  int size_;
  std::vector<uint8_t> surface_;
  /* A pixel at which a line is right. */
  std::vector<uint8_t> marked_;
  /* To the right and lower neighbour: the step's depth in pixels, and whether there is an edge. */
  std::vector<float> step_[2];
  std::vector<uint8_t> edge_[2];
};

} // namespace bentTests
