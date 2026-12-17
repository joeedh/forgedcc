/* Outputs for people and agents to read (render/output/readable.h). */
#include "forgedcc/render/output/readable.h"

#include <cmath>

namespace forgedcc::render::output {

using litestl::util::Vector;

namespace {

uint8_t to8(double v)
{
  return uint8_t(std::lround(std::fmin(std::fmax(v, 0.0), 1.0) * 255.0));
}

/* HSL to RGB, each 0 to 1. */
uint32_t fromHsl(double h, double s, double l)
{
  const double c = (1.0 - std::fabs(2.0 * l - 1.0)) * s;
  const double hp = h * 6.0;
  const double x = c * (1.0 - std::fabs(std::fmod(hp, 2.0) - 1.0));
  double r = 0.0, g = 0.0, b = 0.0;
  if (hp < 1.0) {
    r = c, g = x;
  }
  else if (hp < 2.0) {
    r = x, g = c;
  }
  else if (hp < 3.0) {
    g = c, b = x;
  }
  else if (hp < 4.0) {
    g = x, b = c;
  }
  else if (hp < 5.0) {
    r = x, b = c;
  }
  else {
    r = c, b = x;
  }
  const double m = l - c * 0.5;
  return uint32_t(to8(r + m)) << 16 | uint32_t(to8(g + m)) << 8 | uint32_t(to8(b + m));
}

} // namespace

uint32_t idColor(uint32_t id)
{
  if (id == 0) {
    return 0;
  }
  static const double lightness[4] = {0.41, 0.51, 0.60, 0.71};
  static const double saturation[3] = {0.90, 0.79, 0.52};
  const uint32_t b = (id / 64) % 64;
  const double hue = std::fmod(double(id) * 0.618034, 1.0);
  const uint32_t k = id % 4;
  const double l = lightness[k] + (k == 0 ? 1.0 : -1.0) * 0.012 * double(b % 8);
  const double s = saturation[(id / 4) % 3] - 0.02 * double(b / 8);
  return fromHsl(hue, s, l);
}

Vector<uint8_t> idColorPixels(const uint32_t *ids, size_t count)
{
  Vector<uint8_t> rgba;
  rgba.resize(int(count * 4));
  for (size_t i = 0; i < count; i++) {
    const uint32_t c = idColor(ids[i]);
    rgba[int(i * 4)] = uint8_t(c >> 16);
    rgba[int(i * 4 + 1)] = uint8_t(c >> 8);
    rgba[int(i * 4 + 2)] = uint8_t(c);
    rgba[int(i * 4 + 3)] = 255;
  }
  return rgba;
}

DepthGrey depthGrey(const float *depth, size_t count)
{
  DepthGrey g;
  bool any = false;
  for (size_t i = 0; i < count; i++) {
    if (depth[i] > 0.0f) {
      g.nearDepth = any ? std::fmin(g.nearDepth, depth[i]) : depth[i];
      g.farDepth = any ? std::fmax(g.farDepth, depth[i]) : depth[i];
      any = true;
    }
  }
  g.pixels.resize(int(count * 2));
  const double span = double(g.farDepth) - double(g.nearDepth);
  for (size_t i = 0; i < count; i++) {
    uint8_t grey = 0, alpha = 0;
    if (depth[i] > 0.0f) {
      grey = span > 0.0 ? to8((double(g.farDepth) - double(depth[i])) / span) : 255;
      alpha = 255;
    }
    g.pixels[int(i * 2)] = grey;
    g.pixels[int(i * 2 + 1)] = alpha;
  }
  return g;
}

} // namespace forgedcc::render::output
