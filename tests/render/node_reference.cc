/* nodes.slang in C++ (node_reference.h). Each function follows its Slang line by line. */
#include "node_reference.h"

#include <algorithm>
#include <cmath>

namespace nref {

namespace {

float saturate(float x)
{
  return std::min(std::max(x, 0.0f), 1.0f);
}

float lerp(float a, float b, float t)
{
  return a + t * (b - a);
}

V3 lerp3(V3 a, V3 b, float t)
{
  return {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t)};
}

V3 add(V3 a, V3 b)
{
  return {a.x + b.x, a.y + b.y, a.z + b.z};
}

V3 sub(V3 a, V3 b)
{
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}

V3 mul(V3 a, float s)
{
  return {a.x * s, a.y * s, a.z * s};
}

float dot(V3 a, V3 b)
{
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

float divide(float a, float b)
{
  return b == 0.0f ? 0.0f : a / b;
}

float overlay(float a, float b, float f)
{
  return a < 0.5f ? a * (1.0f - f + 2.0f * f * b) : 1.0f - (1.0f - f + 2.0f * f * (1.0f - b)) * (1.0f - a);
}

uint32_t pcgX(int32_t cx, int32_t cy, int32_t cz)
{
  uint32_t v[3] = {uint32_t(cx), uint32_t(cy), uint32_t(cz)};
  for (uint32_t &c : v) {
    c = c * 1664525u + 1013904223u;
  }
  v[0] += v[1] * v[2];
  v[1] += v[2] * v[0];
  v[2] += v[0] * v[1];
  for (uint32_t &c : v) {
    c ^= c >> 16u;
  }
  v[0] += v[1] * v[2];
  v[1] += v[2] * v[0];
  v[2] += v[0] * v[1];
  return v[0];
}

float gradientDot(int32_t cx, int32_t cy, int32_t cz, V3 d)
{
  const uint32_t h = pcgX(cx, cy, cz) % 12u;
  const float u = h < 8u ? d.x : d.y;
  const float v = h < 4u ? d.y : d.z;
  return ((h & 1u) != 0u ? -u : u) + ((h & 2u) != 0u ? -v : v);
}

float fade(float t)
{
  return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

} // namespace

float nodeMath(float a, float b, int op)
{
  switch (op) {
  case 0:
    return a + b;
  case 1:
    return a - b;
  case 2:
    return a * b;
  case 3:
    return divide(a, b);
  case 4:
    if (a >= 0.0f) {
      return std::pow(a, b);
    }
    if (b != std::floor(b)) {
      return 0.0f;
    }
    return (std::fmod(std::fabs(b), 2.0f) == 1.0f ? -1.0f : 1.0f) * std::pow(-a, b);
  case 5:
    return std::min(a, b);
  case 6:
    return std::max(a, b);
  case 7:
    return std::fabs(a);
  case 8:
    return std::floor(a);
  case 9:
    return a - std::floor(a);
  case 10:
    return std::sin(a);
  default:
    return std::cos(a);
  }
}

V3 vectorMathVector(V3 a, V3 b, float scale, int op)
{
  switch (op) {
  case 0:
    return add(a, b);
  case 1:
    return sub(a, b);
  case 2:
    return {a.x * b.x, a.y * b.y, a.z * b.z};
  case 3:
    return {divide(a.x, b.x), divide(a.y, b.y), divide(a.z, b.z)};
  case 4:
    return mul(a, scale);
  case 6:
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
  case 7: {
    const float l = std::sqrt(dot(a, a));
    return l == 0.0f ? V3{} : mul(a, 1.0f / l);
  }
  default:
    return {};
  }
}

float vectorMathValue(V3 a, V3 b, int op)
{
  switch (op) {
  case 5:
    return dot(a, b);
  case 8:
    return std::sqrt(dot(a, a));
  case 9: {
    const V3 d = sub(a, b);
    return std::sqrt(dot(d, d));
  }
  default:
    return 0.0f;
  }
}

V3 mixColor(float factor, V3 a, V3 b, int blend, bool clampResult)
{
  const float f = saturate(factor);
  V3 r;
  for (int c = 0; c < 3; c++) {
    const float x = a[c], y = b[c];
    float v;
    switch (blend) {
    case 0:
      v = lerp(x, y, f);
      break;
    case 1:
      v = x + f * y;
      break;
    case 2:
      v = lerp(x, x * y, f);
      break;
    case 3:
      v = x - f * y;
      break;
    case 4:
      v = 1.0f - (1.0f - f + f * (1.0f - y)) * (1.0f - x);
      break;
    case 5:
      v = overlay(x, y, f);
      break;
    case 6:
      v = lerp(x, std::min(x, y), f);
      break;
    default:
      v = lerp(x, std::max(x, y), f);
      break;
    }
    (c == 0 ? r.x : (c == 1 ? r.y : r.z)) = clampResult ? saturate(v) : v;
  }
  return r;
}

void colorRamp(const std::vector<RampStop> &stops, float factor, int interpolation, V3 *color, float *alpha)
{
  const int count = int(stops.size());
  auto take = [&](const RampStop &s) {
    *color = s.color;
    *alpha = s.alpha;
  };
  if (factor <= stops[0].position || count == 1) {
    return take(stops[0]);
  }
  for (int k = 0; k + 1 < count; k++) {
    const float p0 = stops[k].position, p1 = stops[k + 1].position;
    if (factor < p1) {
      if (interpolation == 1) {
        return take(stops[k]);
      }
      float t = p1 > p0 ? (factor - p0) / (p1 - p0) : 1.0f;
      if (interpolation == 2) {
        t = t * t * (3.0f - 2.0f * t);
      }
      *color = lerp3(stops[k].color, stops[k + 1].color, t);
      *alpha = lerp(stops[k].alpha, stops[k + 1].alpha, t);
      return;
    }
  }
  take(stops[count - 1]);
}

float perlin(V3 p)
{
  const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
  const int32_t cx = int32_t(fx), cy = int32_t(fy), cz = int32_t(fz);
  const V3 f{p.x - fx, p.y - fy, p.z - fz};
  const V3 u{fade(f.x), fade(f.y), fade(f.z)};
  auto g = [&](int dx, int dy, int dz) {
    return gradientDot(cx + dx, cy + dy, cz + dz, sub(f, V3{float(dx), float(dy), float(dz)}));
  };
  const float x00 = lerp(g(0, 0, 0), g(1, 0, 0), u.x);
  const float x10 = lerp(g(0, 1, 0), g(1, 1, 0), u.x);
  const float x01 = lerp(g(0, 0, 1), g(1, 0, 1), u.x);
  const float x11 = lerp(g(0, 1, 1), g(1, 1, 1), u.x);
  return lerp(lerp(x00, x10, u.y), lerp(x01, x11, u.y), u.z);
}

float fbm(V3 p, float detail, float roughness)
{
  const float d = std::min(std::max(detail, 0.0f), 15.0f);
  const int whole = int(std::floor(d));
  const float r = saturate(roughness);
  float amplitude = 1.0f, frequency = 1.0f, sum = 0.0f, norm = 0.0f;
  for (int k = 0; k <= whole; k++) {
    sum += amplitude * perlin(mul(p, frequency));
    norm += amplitude;
    amplitude *= r;
    frequency *= 2.0f;
  }
  float n = sum / norm;
  const float part = d - float(whole);
  if (part > 0.0f) {
    const float more = (sum + amplitude * perlin(mul(p, frequency))) / (norm + amplitude);
    n = lerp(n, more, part);
  }
  return 0.5f + 0.5f * n;
}

void noiseTexture(V3 vector, float scale, float detail, float roughness, float *factor, V3 *color)
{
  const V3 p = mul(vector, scale);
  *factor = fbm(p, detail, roughness);
  *color = {*factor, fbm(add(p, V3{37.1f, 11.3f, 5.7f}), detail, roughness),
            fbm(add(p, V3{-13.9f, 29.3f, 51.1f}), detail, roughness)};
}

} // namespace nref
