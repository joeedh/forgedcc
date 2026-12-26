#pragma once

/* What the tests of the Bump node share, on relief_bench.h: heights made of waves, whose slope is known exactly, as a 16-bit
 * image; the network that draws a normal; and the slope that each pixel of a frame shows. */

#include "relief_bench.h"

namespace {

constexpr double kTurn = 2.0 * 3.14159265358979323846;

/* Heights from 0 to 1 over the image's square, (0, 0) its lower left corner, that repeat. */
struct Waves {
  struct Wave {
    int across, up;
    double size, phase;
  };
  std::vector<Wave> list;
  double at(double u, double v) const
  {
    double h = 0.5;
    for (const Wave &w : list) {
      h += w.size * std::sin(kTurn * (w.across * u + w.up * v) + w.phase);
    }
    return h;
  }
  /* How much it grows along u and along v. */
  double3 slope(double u, double v) const
  {
    double3 g(0.0, 0.0, 0.0);
    for (const Wave &w : list) {
      const double c = kTurn * w.size * std::cos(kTurn * (w.across * u + w.up * v) + w.phase);
      g += double3(c * w.across, c * w.up, 0.0);
    }
    return g;
  }
};

/* Waves in every direction, the shortest @p shortest of the image long; each as steep as the others. */
[[maybe_unused]] Waves manyWaves(int shortest)
{
  Waves w;
  double sum = 0.0;
  for (int across = -shortest; across <= shortest; across += shortest / 4) {
    for (int up = 0; up <= shortest; up += shortest / 4) {
      const double l = std::hypot(across, up);
      if (l > 0.0 && l <= shortest) {
        w.list.push_back({across, up, 1.0 / l, 2.399963 * double(w.list.size() * w.list.size() % 97)});
        sum += 1.0 / l;
      }
    }
  }
  for (Waves::Wave &wave : w.list) {
    wave.size *= 0.5 / sum;
  }
  return w;
}

/* The heights as a 16-bit PNG with a texel's height at its middle. */
[[maybe_unused]] void writeHeights(Bench &b, const char *name, int width, int height, const std::function<double(double, double)> &at)
{
  std::vector<uint8_t> raw;
  for (int y = 0; y < height; y++) {
    raw.push_back(0);
    for (int x = 0; x < width; x++) {
      const double h = at((x + 0.5) / width, 1.0 - (y + 0.5) / height);
      const uint16_t v = uint16_t(std::lround(std::min(std::max(h, 0.0), 1.0) * 65535.0));
      raw.push_back(uint8_t(v >> 8));
      raw.push_back(uint8_t(v & 255));
    }
  }
  const imageTests::Bytes bytes = imageTests::rawPng(uint32_t(width), uint32_t(height), 16, 0, raw.data(), raw.size());
  FILE *f = fopen((b.folder + "/" + name).c_str(), "wb");
  CHECK(f != nullptr && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  if (f != nullptr) {
    fclose(f);
  }
}

/* The normal that output @p out of @p from gives, as the emission: 0.5 + 0.5 n. Returns the node that gives it. */
[[maybe_unused]] NodeId showNormal(Bench &b, NodeId from, const char *out)
{
  const NodeId half = b.add(renderkit::kShaderVectorMathNode), shown = b.add(renderkit::kShaderVectorMathNode);
  b.set(half, "operation", PropValue::ofEnum(4));
  b.literal(half, "scale", PropValue::ofFloat(0.5));
  b.link(from, out, half, "a");
  b.set(shown, "operation", PropValue::ofEnum(0));
  b.literal(shown, "b", PropValue::ofVec3(0.5, 0.5, 0.5));
  b.link(half, "vector", shown, "a");
  b.link(shown, "vector", b.principled, "emission");
  return shown;
}

/* A Bump node whose normal is shown, with its Distance. Nothing is linked to its Height yet. */
[[maybe_unused]] NodeId showBump(Bench &b, double distance)
{
  const NodeId bump = b.add(renderkit::kShaderBumpNode);
  b.literal(bump, "distance", PropValue::ofFloat(distance));
  showNormal(b, bump, "normal");
  b.placed = true;
  b.placement = centred(Mat4d());
  return bump;
}

/* An Image Texture node that reads @p file, in the numbers it has. */
[[maybe_unused]] NodeId heightImage(Bench &b, const char *file, const char *name)
{
  const NodeId image = b.add(renderkit::kShaderImageTextureNode);
  setImage(b, image, openImage(b, file, name, "data"));
  return image;
}

/* The pixel's place in a frame of the bench's view, on the box. */
[[maybe_unused]] Hit placeOf(const Bench &b, uint32_t px, uint32_t py)
{
  const double k = b.viewHeight / kSize;
  return relief::lookDown(b.placement, (px + 0.5) * k - b.viewHeight / 2, b.viewHeight / 2 - (py + 0.5) * k);
}

/* The normal a pixel shows, unit. */
[[maybe_unused]] double3 normalAt(const Linear &img, uint32_t px, uint32_t py)
{
  return relief::unit(double3(img.at(px, py, 0), img.at(px, py, 1), img.at(px, py, 2)) * 2.0 - double3(1.0, 1.0, 1.0));
}

/* The slope that bends @p own to @p bent. */
[[maybe_unused]] double3 slopeOf(const double3 &own, const double3 &bent)
{
  return own - bent / bent.dot(own);
}

/* The slope of heights that grow by @p g along the box's x, y and z, in units, on the surface at @p h. */
[[maybe_unused]] double3 onSurface(const Hit &h, const double3 &g)
{
  const double3 all = h.grows[0] * g[0] + h.grows[1] * g[1] + h.grows[2] * g[2];
  return all - h.normal * all.dot(h.normal);
}

struct Slopes {
  int count = 0;
  int broken = 0;
  /* Of the exact slopes, and of the difference from them. */
  double typical = 0.0, off = 0.0, worst = 0.0;
};

/* Every pixel's slope against @p exact, which has the bump's Distance in it. Pixels near an edge of the box are left out. */
[[maybe_unused]] Slopes against(const Bench &b, const Linear &img, const std::function<double3(const Hit &)> &exact, Slopes s = Slopes())
{
  s.typical *= s.typical * s.count;
  s.off *= s.off * s.count;
  for (uint32_t py = 0; py < kSize; py++) {
    for (uint32_t px = 0; px < kSize; px++) {
      const Hit h = placeOf(b, px, py);
      if (!h.ok || h.edge < 0.06) {
        continue;
      }
      const double3 want = exact(h), d = slopeOf(h.normal, normalAt(img, px, py)) - want;
      const double off = std::sqrt(d.dot(d));
      s.count++;
      if (!std::isfinite(off)) {
        s.broken++;
        continue;
      }
      s.typical += want.dot(want);
      s.off += off * off;
      s.worst = std::max(s.worst, off);
    }
  }
  if (s.count > 0) {
    s.typical = std::sqrt(s.typical / s.count);
    s.off = std::sqrt(s.off / s.count);
  }
  return s;
}

/* Prints them, and fails when the typical difference is above @p limit of the typical slope. */
[[maybe_unused]] void judge(const Slopes &s, const char *what, double limit)
{
  const double off = s.off / std::max(s.typical, 1e-9), worst = s.worst / std::max(s.typical, 1e-9);
  printf("%s: %d pixels, slopes of %.3f; off by %.1f%%, at worst %.1f%%\n", what, s.count, s.typical, off * 100, worst * 100);
  if (!(s.count > 300 && s.broken == 0 && off <= limit)) {
    printf("FAILED: %s (the limit is %.1f%%, %d pixels aren't finite)\n", what, limit * 100, s.broken);
    failures++;
  }
}

} // namespace
