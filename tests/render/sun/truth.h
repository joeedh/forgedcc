#pragma once

/** \file
 * What the sun's shadows should be, by rays, and what is wrong with a picture of them.
 */

#include "tile.h"

#include "forgedcc/render/frame_settings.h"
#include "forgedcc/render/gather/scene.h"

#include <functional>
#include <memory>
#include <vector>

namespace sun_experiment {

/** Runs @p row for 0 to @p n on 8 threads. */
void eachRow(int n, const std::function<void(int)> &row);

/** A world's rays, and what each pixel's centre shows. */
struct Seen {
  int width = 0, height = 0;
  std::vector<char> hit;
  std::vector<double3> point, normal, flat;
  /** 1 where the sun reaches the same triangles, 0 where it doesn't. */
  std::vector<float> truth;
  /** The same for the exact ground without the poles; asked at every other pixel each way, -1 elsewhere. */
  std::vector<float> exact;
  /** The object that shades the pixel, or -1. */
  std::vector<int> shadedBy;
};

class Rays {
public:
  explicit Rays(const forgedcc::render::RenderWorld &world);
  /** Whether light along @p direction (the way it travels) reaches a point of a triangle with normal @p flat. */
  bool reaches(const double3 &point, const double3 &flat, const float3 &direction, int *by = nullptr) const;
  void see(const TileOptions &o, int width, int height, bool exact, Seen *out) const;
  const forgedcc::render::gather::Scene &scene() const
  {
    return *scene_;
  }

private:
  const forgedcc::render::RenderWorld &world_;
  forgedcc::render::MeshIndex meshes_;
  forgedcc::render::gather::RayTree tree_;
  forgedcc::render::EnvironmentPoints picture_;
  std::unique_ptr<forgedcc::render::gather::Scene> scene_;
};

/** Radiance, three floats a pixel. */
using Image = std::vector<float>;

struct Errors {
  /** Shares of the pixels that the sun would light without shadows. */
  double dark = 0, leak = 0, mean = 0, visible = 0;
  /** Pixels that count, and those dark by mistake. */
  int pixels = 0, darkPixels = 0;
};

/**
 * Each pixel's visibility from three pictures: with shadows, without, and without the sun. -1 where the sun gives nothing.
 */
std::vector<float> visibilityOf(const Image &shadowed, const Image &open, const Image &sky);
/**
 * - dark: lit by the rays with everything within 3 pixels, and at most 0.95 lit in the picture. leak: the reverse.
 * - mean: the average difference from the rays, edges included.
 * - visible: pixels that are more than 5 of 255 from the picture with the rays' shadows (sRGB, no tone map).
 */
Errors compare(const std::vector<float> &visible, const std::vector<float> &truth, const Seen &seen, const Image &open,
               const Image &sky, std::vector<char> *darkOnes = nullptr);

/** Why a pixel is dark by mistake: what the map's texels within the filter's reach show. */
enum class Why { OwnPlane, OthersBias, Relief, Unknown };
/**
 * Looks at the 16 texels that the lookup reads, in the map that was drawn, and by rays along the sun at what each shows. Of
 * those that darken the point:
 * - OwnPlane: the texel shows the point's own plane, so the bias is too small for it;
 * - OthersBias: another surface, which would not darken it with the bias that the point's own slope asks for;
 * - Relief: another surface that darkens it even then: the texel is wider than the detail.
 */
Why whyDark(const Rays &rays, const forgedcc::render::ShadowView &map, const forgedcc::gpu::Readback &drawn, uint32_t size,
            double slopeBias, const double3 &origin, const double3 &point, const double3 &flat);

/** The shader's lookup in C++, on a map read back. */
class Lookup {
public:
  Lookup(const forgedcc::render::ShadowView &view, const forgedcc::gpu::Readback &map, uint32_t size, const double3 &origin)
      : view_(view), map_(map), size_(size), origin_(origin)
  {
  }
  double at(const double3 &point, const double3 &normal) const;

private:
  const forgedcc::render::ShadowView &view_;
  const forgedcc::gpu::Readback &map_;
  uint32_t size_;
  double3 origin_;
};

} // namespace sun_experiment
