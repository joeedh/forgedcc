#include "forgedcc/render/lights/light_points.h"

#include <cmath>

namespace forgedcc::render {

namespace {

constexpr double kPi = 3.14159265358979323846;

double halton(uint32_t i, uint32_t base)
{
  double r = 0.0, f = 1.0 / double(base);
  for (; i > 0; i /= base, f /= double(base)) {
    r += f * double(i % base);
  }
  return r;
}

/* @p x in [0, 1) moved by a half, round the end, to [−1, 1): 0 stays at the middle. */
double centred(double x)
{
  const double moved = x + 0.5;
  return 2.0 * (moved >= 1.0 ? moved - 1.0 : moved) - 1.0;
}

double3 wide(const float3 &v)
{
  return double3(v[0], v[1], v[2]);
}

} // namespace

void lightSquare(uint32_t sample, int place, double *x, double *y)
{
  double a = centred(halton(sample, 2)), b = centred(halton(sample, 3));
  if (sample == 0) {
    a = b = 0.0;
  }
  /* The square's eight symmetries keep the points' evenness and the centre. */
  a = (place & 1) ? -a : a;
  b = (place & 2) ? -b : b;
  *x = (place & 4) ? b : a;
  *y = (place & 4) ? a : b;
}

void squareToDisc(double x, double y, double *u, double *v)
{
  if (x == 0.0 && y == 0.0) {
    *u = *v = 0.0;
    return;
  }
  const bool wideX = std::fabs(x) > std::fabs(y);
  const double r = wideX ? x : y;
  const double turn = wideX ? kPi / 4.0 * (y / x) : kPi / 2.0 - kPi / 4.0 * (x / y);
  *u = r * std::cos(turn);
  *v = r * std::sin(turn);
}

LightPlace lightPlace(const PointLight &light, int place, uint32_t sample)
{
  LightPlace p;
  p.position = light.position;
  if (light.shape == LightShape::Point || sample == 0) {
    return p;
  }
  double x, y;
  lightSquare(sample, place, &x, &y);
  if (light.shape == LightShape::Sphere) {
    const double z = -x, turn = kPi * y, across = std::sqrt(std::fmax(0.0, 1.0 - z * z));
    p.normalZ = float(z);
    p.normalTurn = float(turn);
    p.position = light.position + double3(across * std::cos(turn), across * std::sin(turn), z) * double(light.radius);
    return p;
  }
  if (light.shape == LightShape::Disc) {
    squareToDisc(x, y, &x, &y);
  }
  p.position = light.position + wide(light.right) * x + wide(light.up) * y;
  return p;
}

float3 sunPlace(const SunLight &sun, uint32_t sample)
{
  if (sample == 0 || !(sun.angle > 0.0f)) {
    return sun.direction;
  }
  double x, y;
  lightSquare(sample, 0, &x, &y);
  squareToDisc(x, y, &x, &y);
  const double3 d = wide(sun.direction) / std::sqrt(wide(sun.direction).dot(wide(sun.direction)));
  const double3 helper = std::fabs(d[2]) < 0.9 ? double3(0.0, 0.0, 1.0) : double3(1.0, 0.0, 0.0);
  double3 across = helper.cross(d);
  across = across / std::sqrt(across.dot(across));
  const double3 other = d.cross(across);
  const double reach = std::tan(0.5 * double(sun.angle));
  const double3 moved = d + across * (reach * x) + other * (reach * y);
  return float3(float(moved[0]), float(moved[1]), float(moved[2]));
}

} // namespace forgedcc::render
