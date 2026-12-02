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
              const double3 &n, const double3 &eye, double sunVisibility)
{
  const double3 v = normalized(eye - position);
  /* The environment by the split sum; a constant one is its own prefiltered radiance and irradiance. */
  const double3 env = toDouble(lights.environment.color) * double(lights.environment.intensity);
  double A, B;
  lut.sample(saturate(n.dot(v)), m.roughness, &A, &B);
  const double3 f0 = baseReflectance(m);
  double3 color = toDouble(m.emission);
  color += mul(env, f0 * A + double3(B, B, B));
  color += mul(env, toDouble(m.baseColor)) * (1.0 - m.metallic);

  const double3 toward = normalized(toDouble(lights.sun.direction) * -1.0);
  color += directLight(m, n, v, toward, toDouble(lights.sun.color) * (double(lights.sun.intensity) * sunVisibility));
  for (const PointLight &p : lights.points) {
    const double3 d = p.position - position;
    const double d2 = d.dot(d);
    color += directLight(m, n, v, d / std::sqrt(d2), toDouble(p.color) * (double(p.intensity) / d2));
  }
  return color;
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

double encodeSrgb(double c)
{
  c = saturate(c);
  return c <= 0.0031308 ? c * 12.92 : 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
}

} // namespace forgedcc::render::reference
