#pragma once

/** \file
 * Draws a world and compares the sun's shadows with rays (truth.h).
 */

#include "truth.h"

#include "forgedcc/render/cache.h"
#include "forgedcc/render/renderer.h"

#include <memory>
#include <string>

namespace sunTests {

using forgedcc::render::FrameOutputs;
using forgedcc::render::FrameSettings;
using forgedcc::render::SunShadowSplit;

/** A world with what the comparison needs: the pixels as rays see them, its radiance with the sun unshadowed and without
 * the sun. */
struct Scene {
  RenderWorld world;
  std::unique_ptr<Rays> rays;
  Seen seen;
  Image open, sky;
};

class Bench {
public:
  Bench(forgedcc::render::Renderer &r, uint32_t pixels) : size(pixels), renderer(r) {}

  /** One sample a pixel, no tone map, a map of 2048. */
  FrameSettings settings(SunShadowSplit split) const;
  /** Fills in the rest of @p s for its world and camera. */
  void prepare(Scene *s);
  /** Drops the cache of the scene prepared last, for a world whose meshes have its meshes' ids. */
  void forget()
  {
    cache_.reset();
  }
  /** Draws with the cache of the scene prepared last. Stops the program when the frame fails. */
  void draw(const RenderWorld &w, const FrameSettings &s, FrameOutputs *out);
  Image radiance(const RenderWorld &w, FrameSettings s, FrameOutputs *out = nullptr);
  Errors errors(const Scene &s, const FrameSettings &settings, FrameOutputs *out = nullptr);
  /** A picture for people, 4 samples a pixel. */
  void picture(const std::string &path, const Scene &s, const FrameSettings &settings);
  /** The same with the shadows of @p visible, one sample a pixel. */
  void picture(const std::string &path, const Scene &s, const std::vector<float> &visible);

  uint32_t size;
  forgedcc::render::Renderer &renderer;

private:
  std::unique_ptr<forgedcc::render::RenderCache> cache_;
};

} // namespace sunTests
