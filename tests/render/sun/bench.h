#pragma once

/** \file
 * Drawing the tile for the experiment on the sun's shadows, and the ways of fitting the map that it compares.
 */

#include "truth.h"

#include "forgedcc/render/cache.h"
#include "forgedcc/render/renderer.h"

#include <memory>
#include <string>
#include <vector>

namespace sun_experiment {

/** One way to draw the sun's shadows. */
struct Mode {
  std::string name;
  forgedcc::render::SunFit fit;
  uint32_t size = 2048;
  /** The slope part of the map's bias: -3 today. */
  float slope = -3.0f;
};

/** The old fit with a map of @p size. */
Mode today(uint32_t size, float slope = -3.0f);
/** A fit to what is seen. */
Mode fitted(const char *name, forgedcc::render::ClipTo clipTo, bool rect, uint32_t maps, float normalOffset, bool steady = false,
            uint32_t size = 2048);
/** Those that the tables list. */
std::vector<Mode> fixes();

/** Radiance of a frame without the sun, with it unshadowed, and the pixels as rays see them. */
struct Ground {
  forgedcc::render::RenderWorld world;
  TileOptions options;
  std::unique_ptr<Rays> rays;
  Seen seen;
  Image sky, open;
};

class Bench {
public:
  /** False when the adapter or the renderer fails; it says so. */
  bool init(bool hardware);
  forgedcc::render::Renderer &renderer(float slope = -3.0f);
  forgedcc::gpu::Device &device()
  {
    return dev_;
  }
  /** Stops the program when the frame fails. */
  void draw(const forgedcc::render::RenderWorld &w, const forgedcc::render::FrameSettings &s, forgedcc::render::FrameOutputs *out,
            float slope = -3.0f);
  Image radiance(const forgedcc::render::RenderWorld &w, forgedcc::render::FrameSettings s, float slope = -3.0f,
                 forgedcc::render::FrameOutputs *out = nullptr);
  /** The settings of a measured frame: one sample a pixel, no tone map. */
  forgedcc::render::FrameSettings settings(const Mode &m) const;
  void prepare(const TileOptions &o, View view, bool exact, Ground *g);
  /** The rest of prepare(), for a world and a camera that @p g has already. */
  void prepareWorld(Ground *g);
  /** The same world from another place or with another sun. */
  void look(bool exact, Ground *g);
  std::vector<float> visibility(const Ground &g, const Mode &m, forgedcc::render::FrameOutputs *out = nullptr);
  /** A picture for people, 4 samples a pixel; with @p truth, its shadows are the rays' and it has one sample. */
  void picture(const std::string &path, const Ground &g, const Mode &m);
  void picture(const std::string &path, const Ground &g, const std::vector<float> &visible);

  int size = 900;

private:
  struct Slot {
    float slope = 0.0f;
    std::unique_ptr<forgedcc::render::Renderer> renderer;
    std::unique_ptr<forgedcc::render::RenderCache> cache;
    const forgedcc::render::RenderWorld *world = nullptr;
  };
  Slot &slot(float slope);
  forgedcc::gpu::Device dev_;
  std::vector<std::unique_ptr<Slot>> slots_;
};

double median(std::vector<double> v);

/* The parts of the experiment, each a command (main.cc). */
void runCause(Bench &b, const std::string &folder);
void runFixes(Bench &b, const std::string &folder);
void runMoving(Bench &b);
void runPoles(Bench &b, const std::string &folder);
void runSamples(Bench &b);
void runSky(Bench &b);
void runTimes(Bench &b, int repeat);
void runPictures(Bench &b, const std::string &folder);

} // namespace sun_experiment
