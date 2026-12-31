#pragma once

/* Shadows from the environment (docs/renderer/shadows.md), run by
 * forgedcc_render_tests: test_sky.cc against rays, test_sky_rules.cc for the rules. */

#include "forgedcc/render/renderer.h"

#include <functional>
#include <vector>

namespace rtest {

/** The cases, for the usage line. sky_hash is sky_again's other process. */
constexpr const char *kSkyCases = "sky_even|sky_gradient|sky_spot|sky_open|sky_ao|sky_soft|sky_below|sky_above|"
                                  "sky_surfaces|sky_stale|sky_odd|sky_output|sky_again|sky_hash";

/** Runs case @p which; false if it isn't one of these. */
bool runSkyCase(const char *which, forgedcc::render::Renderer &r, bool hardware);

namespace sky {

using forgedcc::render::double3;
using forgedcc::render::Environment;
using forgedcc::render::float3;
using forgedcc::render::FrameOutputs;
using forgedcc::render::FrameSettings;
using forgedcc::render::Renderer;
using forgedcc::render::RenderWorld;

constexpr uint32_t kImage = 128;
constexpr float kColor = 0.5f;

/** An equirectangular picture @p width by half that, of @p radiance in each texel's direction. */
Environment picture(uint32_t width, const std::function<float3(const double3 &)> &radiance);
/** Every direction the same. */
Environment even(float radiance);
/** Bright at the horizon and around a hazy sun, dim below. */
Environment gradient();
/** One bright texel of 1.4° in the dark, the direction to it and the irradiance on a surface facing it. */
Environment spot(double3 *toward, double *irradiance);

/** An environment as rays towards its texels that aren't black, each texel in parts² pieces, worked out once for all points. */
struct SkyRays {
  struct Ray {
    double3 direction;
    double light; /* the texel's radiance times its solid angle, red */
  };
  std::vector<Ray> rays;
  double intensity;
  int pieces;

  SkyRays(const Environment &e, int parts);
};

/** A floor and boxes along the axes, in a render world and as rays see them. */
struct Blocks {
  RenderWorld world;
  std::vector<double3> lows, highs;
  float floorHalf = 0.0f;

  void floor(float half);
  void box(const double3 &centre, const double3 &half);
  /** An orthographic camera. */
  void look(const double3 &eye, const double3 &target, double height);
  int hit(const double3 &from, const double3 &d, double *t, double3 *normal) const;
  /** The irradiance at @p p facing @p n, red: the sum over @p sky's rays, of those that the blocks leave open;
   * of all when @p open. */
  double light(const SkyRays &sky, const double3 &p, const double3 &n, bool open) const;
};

/** A frame of @p samples with the radiance read back, shadows from the environment on or off. */
FrameSettings settings(uint32_t samples, bool on);
/** Draws with a cache of its own; with FORGEDCC_TEST_OUT set, also writes a picture named @p label there. */
bool draw(Renderer &r, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out, const char *label = nullptr);
/** FrameOutputs::hdr's channel @p c, scaled. */
double radianceAt(const FrameOutputs &out, uint32_t x, uint32_t y, int c);

bool runBlocks(const char *which, Renderer &r);
bool runRules(const char *which, Renderer &r, bool hardware);

} // namespace sky

} // namespace rtest
