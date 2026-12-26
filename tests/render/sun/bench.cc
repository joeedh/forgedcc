#include "bench.h"

#include "forgedcc/render/output/files.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace forgedcc::render;

namespace sunTests {

namespace {

void stopOn(const coredcc::Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.message());
    std::exit(1);
  }
}

} // namespace

FrameSettings Bench::settings(SunShadowSplit split) const
{
  FrameSettings s;
  s.width = s.height = size;
  s.samples = 1;
  s.toneMap = ToneMap::Plain;
  s.shadowMapSize = 2048;
  s.sunShadowSplit = split;
  s.outputs.toneMapped = false;
  return s;
}

void Bench::prepare(Scene *s)
{
  cache_ = std::make_unique<RenderCache>(renderer.device());
  s->rays = std::make_unique<Rays>(s->world);
  s->seen = s->rays->see(int(size), int(size));
  SunLight &sun = s->world.lights.sun;
  const SunLight kept = sun;
  sun.shadowed = false;
  s->open = radiance(s->world, settings(SunShadowSplit::Never));
  sun.intensity = 0.0f;
  s->sky = radiance(s->world, settings(SunShadowSplit::Never));
  sun = kept;
}

void Bench::draw(const RenderWorld &w, const FrameSettings &s, FrameOutputs *out)
{
  if (cache_ == nullptr) {
    cache_ = std::make_unique<RenderCache>(renderer.device());
  }
  stopOn(renderer.render(*cache_, w, s, out), "a frame");
}

Image Bench::radiance(const RenderWorld &w, FrameSettings s, FrameOutputs *out)
{
  FrameOutputs own;
  FrameOutputs &o = out != nullptr ? *out : own;
  s.outputs.hdr = true;
  /* Without the display picture an accumulated frame's `hdr` holds one sample only. */
  s.outputs.display = s.accumulate > 1;
  draw(w, s, &o);
  Image image(size_t(o.hdr.width) * o.hdr.height * 3);
  for (size_t i = 0; i < image.size() / 3; i++) {
    for (size_t k = 0; k < 3; k++) {
      float v = 0.0f;
      if (o.hdr.bytesPerTexel == 16) {
        std::memcpy(&v, o.hdr.data.data() + i * 16 + k * 4, 4);
      }
      else {
        uint16_t h = 0;
        std::memcpy(&h, o.hdr.data.data() + i * 8 + k * 2, 2);
        v = output::halfToFloat(h);
      }
      image[i * 3 + k] = v * o.hdrScale;
    }
  }
  return image;
}

Errors Bench::errors(const Scene &s, const FrameSettings &settings, FrameOutputs *out)
{
  return compare(visibilityOf(radiance(s.world, settings, out), s.open, s.sky), s.seen.truth, s.seen, s.open, s.sky);
}

void Bench::picture(const std::string &path, const Scene &s, const FrameSettings &settings)
{
  FrameSettings f = settings;
  f.samples = 4;
  FrameOutputs out;
  draw(s.world, f, &out);
  stopOn(output::writeDisplay(path.c_str(), out.display), "a picture");
}

void Bench::picture(const std::string &path, const Scene &s, const std::vector<float> &visible)
{
  std::vector<uint8_t> rgb(s.open.size());
  for (size_t i = 0; i < rgb.size(); i++) {
    const double l = s.sky[i] + std::max(0.0f, visible[i / 3]) * (s.open[i] - s.sky[i]);
    rgb[i] = uint8_t(std::lround(255.0 * std::pow(std::clamp(l, 0.0, 1.0), 1.0 / 2.2)));
  }
  stopOn(output::writePng(path.c_str(), size, size, 3, rgb.data()), "a picture");
}

} // namespace sunTests
