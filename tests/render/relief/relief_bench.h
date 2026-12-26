#pragma once

/* What the relief tests share, on image_bench.h: where the box lies, a small normal map, and frames whose radiance is
 * read, under lights that each test sets. */

#include "../image_bench.h"
#include "relief_reference.h"

namespace {

using relief::Hit;
using render::double3;
using render::Mat4d;

/* The box from (0, 0, 0) to (2, 2, 2), centred, turned by @p m, which must keep it over the middle of the view. */
Mat4d centred(const Mat4d &m)
{
  return m * Mat4d::translation(double3(-1, -1, -1));
}

struct Lie {
  const char *what;
  Mat4d m;
};

[[maybe_unused]] const std::vector<Lie> &lies()
{
  const double q = 3.14159265358979323846 / 2;
  static const std::vector<Lie> all = {
      {"+z up", Mat4d()},
      {"+y up", Mat4d::rotation(double3(1, 0, 0), q)},
      {"-y up", Mat4d::rotation(double3(1, 0, 0), -q)},
      {"-x up", Mat4d::rotation(double3(0, 1, 0), q)},
      {"+x up", Mat4d::rotation(double3(0, 1, 0), -q)},
      {"-z up", Mat4d::rotation(double3(1, 0, 0), 2 * q)},
      {"turned about z", Mat4d::rotation(double3(0, 0, 1), 0.5)},
      {"mirrored", Mat4d::scaling(double3(-1, 1, 1))},
      {"+x up, mirrored", Mat4d::rotation(double3(0, 1, 0), -q) * Mat4d::scaling(double3(1, -1, 1))},
      {"slanted", Mat4d::rotation(double3(1, 0.4, 0), 0.6)},
      {"slanted, mirrored and uneven", Mat4d::rotation(double3(0.3, 1, 0.2), 0.7) * Mat4d::scaling(double3(1.6, -1.2, 1.1))},
      {"sheared", Mat4d::rotation(double3(0, 0, 1), 0.4) * Mat4d::scaling(double3(1.5, 1, 1)) *
                      Mat4d::rotation(double3(1, 1, 0), 0.5)}};
  return all;
}

/* 4 × 4 texels that lean every way, by up to 50 degrees. */
[[maybe_unused]] std::vector<uint8_t> leaningPixels()
{
  std::vector<uint8_t> px;
  for (int i = 0; i < 16; i++) {
    const double x = 0.75 * std::sin(1.7 * i + 0.4), y = 0.6 * std::cos(2.3 * i + 1.0), l = std::sqrt(x * x + y * y + 0.4);
    for (double c : {x / l, y / l, std::sqrt(0.4) / l}) {
      px.push_back(uint8_t(std::lround((c * 0.5 + 0.5) * 255.0)));
    }
  }
  return px;
}

/* The radiance of a frame. */
struct Light {
  std::vector<double> rgb;
  double at(uint32_t x, uint32_t y, int c) const
  {
    return rgb[(y * kSize + x) * 3 + c];
  }
};

[[maybe_unused]] render::FrameSettings plainFrame()
{
  render::FrameSettings fs;
  fs.width = fs.height = kSize;
  fs.samples = 1;
  fs.environmentSize = 64;
  fs.specularSize = 32;
  return fs;
}

/* `b.world` with its own lights, from (0, 0, 5). Bench::frame() extracts it first. */
[[maybe_unused]] bool shoot(Bench &b, render::FrameSettings fs, Light *out, render::FrameOutputs *all = nullptr)
{
  fs.outputs.hdr = true;
  render::FrameOutputs o;
  if (!checkOk(b.renderer->render(*b.cache, b.world, fs, &o), "rendering")) {
    return false;
  }
  for (const litestl::util::string &p : o.problems) {
    printf("problem: %s\n", p.c_str());
  }
  CHECK(o.problems.size() == 0 && o.counts.programsFailed == 0);
  const bool sum = o.hdr.data.size() >= size_t(kSize) * kSize * 16;
  out->rgb.resize(kSize * kSize * 3);
  for (uint32_t i = 0; i < kSize * kSize; i++) {
    for (int c = 0; c < 3; c++) {
      float v;
      if (sum) {
        memcpy(&v, &o.hdr.data[int(i * 16 + c * 4)], 4);
      }
      else {
        uint16_t h;
        memcpy(&h, &o.hdr.data[int(i * 8 + c * 2)], 2);
        v = halfToFloat(h);
      }
      out->rgb[i * 3 + c] = double(v) * o.hdrScale;
    }
  }
  if (all != nullptr) {
    *all = o;
  }
  return true;
}

/* The pixel's place in the world, from above; false near a face's edge. */
[[maybe_unused]] bool hitAt(const Bench &b, uint32_t px, uint32_t py, Hit *h)
{
  *h = relief::lookDown(b.placed ? b.placement : centred(Mat4d()), -1.0 + (px + 0.5) * 2.0 / kSize, 1.0 - (py + 0.5) * 2.0 / kSize);
  return h->ok && h->edge > 0.06;
}

/* Each pixel's radiance against @p expected of its place: the largest difference, as a share of the largest value wanted
 * in the picture and of at least @p least. */
[[maybe_unused]] double differs(const Bench &b, const Light &img, const std::function<double3(const Hit &)> &expected, const char *what,
               double tolerance, double least = 1e-3)
{
  double worst = 0.0, most = least;
  int count = 0, bad = 0;
  for (uint32_t py = 0; py < kSize; py++) {
    for (uint32_t px = 0; px < kSize; px++) {
      Hit h;
      if (!hitAt(b, px, py, &h)) {
        continue;
      }
      const double3 e = expected(h);
      count++;
      for (int c = 0; c < 3; c++) {
        most = std::max(most, e[c]);
        const double d = std::fabs(img.at(px, py, c) - e[c]);
        bad += std::isfinite(d) ? 0 : 1;
        worst = std::max(worst, std::isfinite(d) ? d : 0.0);
      }
    }
  }
  printf("%s: %d pixels, up to %.3f; the largest difference is %.2e of it, %d not finite\n", what, count, most, worst / most, bad);
  if (!(count > 500 && bad == 0 && worst <= tolerance * most)) {
    printf("FAILED: %s\n", what);
    failures++;
  }
  return worst / most;
}

/* A constant normal for Principled. A color is kept within 0 to 1, so it is the sum of Vector Math's literals. */
[[maybe_unused]] NodeId constantNormal(Bench &b)
{
  const NodeId n = b.add(renderkit::kShaderVectorMathNode);
  b.set(n, "operation", PropValue::ofEnum(0));
  b.link(n, "vector", b.principled, "normal");
  return n;
}

/* The material of the light tests, in the network and for the reference. */
[[maybe_unused]] render::RenderMaterial paint(Bench &b, float metallic, float roughness)
{
  render::RenderMaterial m;
  m.baseColor = render::float3(0.7f, 0.4f, 0.2f);
  m.metallic = metallic;
  m.roughness = roughness;
  b.literal(b.principled, "baseColor", PropValue::ofVec3(0.7, 0.4, 0.2));
  b.literal(b.principled, "metallic", PropValue::ofFloat(metallic));
  b.literal(b.principled, "roughness", PropValue::ofFloat(roughness));
  b.literal(b.principled, "emissionStrength", PropValue::ofFloat(0.0));
  return m;
}

} // namespace
