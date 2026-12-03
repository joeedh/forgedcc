#include "reference.h"

#include <cmath>
#include <cstring>

namespace forgedcc::render::reference {

namespace {

constexpr double kPi = 3.14159265358979;

double3 normalized(const double3 &v)
{
  return v / std::sqrt(v.dot(v));
}

double saturate(double x)
{
  return x < 0.0 ? 0.0 : (x > 1.0 ? 1.0 : x);
}

double3 toDouble(const float3 &v)
{
  return double3(v[0], v[1], v[2]);
}

double3 mul(const double3 &a, const double3 &b)
{
  return double3(a[0] * b[0], a[1] * b[1], a[2] * b[2]);
}

double3 baseReflectance(const RenderMaterial &m)
{
  const double3 base = toDouble(m.baseColor);
  return double3(0.04, 0.04, 0.04) * (1.0 - m.metallic) + base * double(m.metallic);
}

/* lighting.slang's directLight, with brdf.slang's evalBrdf. */
double3 directLight(const RenderMaterial &m, const double3 &n, const double3 &v, const double3 &l,
                    const double3 &radiance)
{
  const double3 h = normalized(v + l);
  const double NoV = std::fabs(n.dot(v)) + 1e-5;
  const double NoL = saturate(n.dot(l));
  const double NoH = saturate(n.dot(h));
  const double VoH = saturate(v.dot(h));
  const double3 nxh = n.cross(h);
  const double r = m.roughness < 0.02f ? 0.02 : double(m.roughness);
  const double alpha = r * r;

  const double a = NoH * alpha;
  const double k = alpha / (nxh.dot(nxh) + a * a);
  const double D = k * k / kPi;
  const double a2 = alpha * alpha;
  const double ggxL = NoV * std::sqrt((NoL - NoL * a2) * NoL + a2);
  const double ggxV = NoL * std::sqrt((NoV - NoV * a2) * NoV + a2);
  const double V = 0.5 / (ggxV + ggxL);
  const double f = std::pow(1.0 - VoH, 5.0);
  const double3 f0 = baseReflectance(m);
  const double3 F = double3(f, f, f) + f0 * (1.0 - f);

  const double3 base = toDouble(m.baseColor);
  const double3 diffuse = mul(double3(1.0, 1.0, 1.0) - F, base) * ((1.0 - m.metallic) / kPi);
  const double3 specular = F * (D * V);
  return mul(diffuse + specular, radiance) * NoL;
}

} // namespace

float halfToFloat(uint16_t h)
{
  const uint32_t sign = uint32_t(h & 0x8000) << 16;
  const uint32_t exponent = (h >> 10) & 0x1f;
  const uint32_t mantissa = h & 0x3ff;
  float f;
  if (exponent == 0) {
    f = std::ldexp(float(mantissa), -24);
  }
  else if (exponent == 31) {
    f = mantissa ? NAN : INFINITY;
  }
  else {
    f = std::ldexp(float(mantissa | 0x400), int(exponent) - 25);
  }
  uint32_t bits;
  memcpy(&bits, &f, 4);
  bits |= sign;
  memcpy(&f, &bits, 4);
  return f;
}

void Lut::texel(int x, int y, double *a, double *b) const
{
  const size_t i = (size_t(y) * size + size_t(x)) * 4;
  *a = halfToFloat(rgba[int(i)]);
  *b = halfToFloat(rgba[int(i + 1)]);
}

void Lut::sample(double NoV, double roughness, double *a, double *b) const
{
  const double x = NoV * size - 0.5, y = roughness * size - 0.5;
  const double x0 = std::floor(x), y0 = std::floor(y);
  const double fx = x - x0, fy = y - y0;
  auto clampi = [&](double c) { return int(c < 0 ? 0 : (c > size - 1 ? size - 1 : c)); };
  const int xs[2] = {clampi(x0), clampi(x0 + 1)};
  const int ys[2] = {clampi(y0), clampi(y0 + 1)};
  *a = *b = 0.0;
  for (int j = 0; j < 2; j++) {
    for (int i = 0; i < 2; i++) {
      double ta, tb;
      texel(xs[i], ys[j], &ta, &tb);
      const double w = (i ? fx : 1.0 - fx) * (j ? fy : 1.0 - fy);
      *a += w * ta;
      *b += w * tb;
    }
  }
}

double3 shade(const RenderLights &lights, const Lut &lut, const RenderMaterial &m, const double3 &position,
              const double3 &n, const double3 &eye, double sunVisibility, const EnvironmentProbe *probe)
{
  const double3 v = normalized(eye - position);
  /* The environment by the split sum. A constant one is its own prefiltered radiance, and its
   * irradiance is π times it. */
  const double intensity = lights.environment.intensity;
  const double3 constant = toDouble(lights.environment.color);
  const double3 r = n * (2.0 * n.dot(v)) - v;
  const double3 radiance = (probe ? probe->prefiltered(normalized(r), m.roughness) : constant) * intensity;
  const double3 irradiance = (probe ? probe->irradiance(n) : constant * kPi) * intensity;
  double A, B;
  lut.sample(saturate(n.dot(v)), m.roughness, &A, &B);
  const double3 f0 = baseReflectance(m);
  double3 color = toDouble(m.emission);
  color += mul(radiance, f0 * A + double3(B, B, B));
  color += mul(irradiance, toDouble(m.baseColor)) * ((1.0 - m.metallic) / kPi);

  const double3 toward = normalized(toDouble(lights.sun.direction) * -1.0);
  color += directLight(m, n, v, toward, toDouble(lights.sun.color) * (double(lights.sun.intensity) * sunVisibility));
  for (const PointLight &p : lights.points) {
    const double3 d = p.position - position;
    const double d2 = d.dot(d);
    color += directLight(m, n, v, d / std::sqrt(d2), toDouble(p.color) * (double(p.intensity) / d2));
  }
  return color;
}

double radicalInverse(uint32_t bits)
{
  bits = (bits << 16u) | (bits >> 16u);
  bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
  bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
  bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
  bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
  return double(bits) * 2.3283064365386963e-10;
}

namespace {

double alphaOf(double roughness)
{
  const double r = roughness < 0.02 ? 0.02 : roughness;
  return r * r;
}

/* A half vector around +z, distributed as D(h) (n.h). */
double3 sampleGgx(double xi0, double xi1, double alpha)
{
  const double phi = 2.0 * kPi * xi0;
  const double cosTheta = std::sqrt((1.0 - xi1) / (1.0 + (alpha * alpha - 1.0) * xi1));
  const double sinTheta = std::sqrt(1.0 - cosTheta * cosTheta);
  return double3(sinTheta * std::cos(phi), sinTheta * std::sin(phi), cosTheta);
}

double visibility(double NoV, double NoL, double alpha)
{
  const double a2 = alpha * alpha;
  const double ggxL = NoV * std::sqrt((NoL - NoL * a2) * NoL + a2);
  const double ggxV = NoL * std::sqrt((NoV - NoV * a2) * NoV + a2);
  return 0.5 / (ggxV + ggxL);
}

} // namespace

void integrateBrdf(double NoV, double roughness, uint32_t samples, double *a, double *b)
{
  const double3 v(std::sqrt(1.0 - NoV * NoV), 0.0, NoV);
  const double alpha = alphaOf(roughness);
  *a = *b = 0.0;
  for (uint32_t i = 0; i < samples; i++) {
    const double3 h = sampleGgx((i + 0.5) / samples, radicalInverse(i), alpha);
    double VoH = v.dot(h);
    const double3 l = h * (2.0 * VoH) - v;
    const double NoL = saturate(l[2]);
    if (NoL > 0.0) {
      VoH = saturate(VoH);
      const double g = 4.0 * visibility(NoV, NoL, alpha) * NoL * VoH / h[2];
      const double fc = std::pow(1.0 - VoH, 5.0);
      *a += (1.0 - fc) * g;
      *b += fc * g;
    }
  }
  *a /= samples;
  *b /= samples;
}

double3 cubeDirection(int face, double u, double v)
{
  const double x = u * 2.0 - 1.0, y = v * 2.0 - 1.0;
  double3 d;
  switch (face) {
    case 0: d = double3(1.0, -y, -x); break;
    case 1: d = double3(-1.0, -y, x); break;
    case 2: d = double3(x, 1.0, y); break;
    case 3: d = double3(x, -1.0, -y); break;
    case 4: d = double3(x, -y, 1.0); break;
    default: d = double3(-x, -y, -1.0); break;
  }
  return normalized(d);
}

double3 prefilterMeanDirection(const double3 &n, double roughness, uint32_t samples)
{
  const double3 up = std::fabs(n[2]) < 0.999 ? double3(0, 0, 1) : double3(1, 0, 0);
  const double3 fx = normalized(up.cross(n));
  const double3 fy = n.cross(fx);
  const double alpha = alphaOf(roughness);
  double3 sum(0.0, 0.0, 0.0);
  double weight = 0.0;
  for (uint32_t i = 0; i < samples; i++) {
    const double3 h = sampleGgx((i + 0.5) / samples, radicalInverse(i), alpha);
    const double3 hw = fx * h[0] + fy * h[1] + n * h[2];
    const double3 l = hw * (2.0 * h[2]) - n;
    const double NoL = n.dot(l);
    if (NoL > 0.0) {
      sum += l * NoL;
      weight += NoL;
    }
  }
  return sum / weight;
}

double3 reinhard(const double3 &radiance, double exposure)
{
  double3 r;
  for (int i = 0; i < 3; i++) {
    const double x = radiance[i] * exposure;
    r[i] = x / (1.0 + x);
  }
  return r;
}

double3 aces(const double3 &radiance, double exposure)
{
  static const double toRrt[3][3] = {
      {0.59719, 0.35458, 0.04823}, {0.07600, 0.90834, 0.01566}, {0.02840, 0.13383, 0.83777}};
  static const double fromOdt[3][3] = {
      {1.60475, -0.53108, -0.07367}, {-0.10208, 1.10813, -0.00605}, {-0.00327, -0.07276, 1.07602}};
  const double3 x = radiance * exposure;
  double3 v, out;
  for (int r = 0; r < 3; r++) {
    v[r] = toRrt[r][0] * x[0] + toRrt[r][1] * x[1] + toRrt[r][2] * x[2];
    v[r] = (v[r] * (v[r] + 0.0245786) - 0.000090537) / (v[r] * (0.983729 * v[r] + 0.4329510) + 0.238081);
  }
  for (int r = 0; r < 3; r++) {
    out[r] = saturate(fromOdt[r][0] * v[0] + fromOdt[r][1] * v[1] + fromOdt[r][2] * v[2]);
  }
  return out;
}

double encodeSrgb(double c)
{
  c = saturate(c);
  return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
}

} // namespace forgedcc::render::reference
