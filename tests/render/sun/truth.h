#pragma once

/** \file
 * What the sun's shadows should be, by rays, and how far a picture is from that.
 */

#include "tile.h"

#include "forgedcc/render/gather/scene.h"

#include <functional>
#include <memory>
#include <vector>

namespace sunTests {

/** Runs @p row for 0 to @p n on 8 threads. */
void eachRow(int n, const std::function<void(int)> &row);

/** What each pixel's centre shows. */
struct Seen {
  int width = 0, height = 0;
  std::vector<char> hit;
  std::vector<double3> point, flat;
  /** 1 where the sun's middle reaches the surface, 0 where it doesn't. */
  std::vector<float> truth;
  /** The index of the object that shades the pixel, or -1. */
  std::vector<int> shadedBy;
};

/** A world's rays. The world must stay as it is. */
class Rays {
public:
  explicit Rays(const RenderWorld &world);
  /** Whether light along @p direction, the way it travels, reaches a point of a triangle with the normal @p flat. */
  bool reaches(const double3 &point, const double3 &flat, const float3 &direction, int *by = nullptr) const;
  Seen see(int width, int height) const;

private:
  const RenderWorld &world_;
  forgedcc::render::MeshIndex meshes_;
  forgedcc::render::gather::RayTree tree_;
  forgedcc::render::gather::CopyTrees copies_;
  forgedcc::render::EnvironmentPoints picture_;
  std::unique_ptr<forgedcc::render::gather::Scene> scene_;
};

/** Radiance, three floats a pixel. */
using Image = std::vector<float>;

/** Each pixel's share of the sun, from pictures with its shadows, without them and without the sun. -1 where it gives
 * nothing. */
std::vector<float> visibilityOf(const Image &shadowed, const Image &open, const Image &sky);

/** Shares, in percent, of the pixels that the sun would light without shadows. */
struct Errors {
  /** Lit by the rays with everything within 3 pixels, and at most 0.95 lit in the picture; and the reverse. */
  double dark = 0, leak = 0;
  /** The average difference from the rays, edges included. */
  double mean = 0;
  /** Pixels more than 5 of 255 from the picture with the rays' shadows (sRGB, no tone map). */
  double visible = 0;
  int pixels = 0;
};
Errors compare(const std::vector<float> &visible, const std::vector<float> &truth, const Seen &seen, const Image &open,
               const Image &sky);

} // namespace sunTests
