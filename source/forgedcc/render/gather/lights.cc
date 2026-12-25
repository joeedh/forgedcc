#include "forgedcc/render/gather/lights.h"

namespace forgedcc::render::gather {

namespace {

/* The share of a spot's light that goes towards @p p: 1 for a lamp without a cone. The same as the shader's. */
double spotShare(const Lamp &lamp, const double3 &p)
{
  if (!lamp.spot) {
    return 1.0;
  }
  double3 away = p - lamp.place;
  away.normalize();
  const double t = std::fmin(1.0, std::fmax(0.0, (away.dot(lamp.direction) - lamp.outer) / (lamp.inner - lamp.outer)));
  return t * t * (3.0 - 2.0 * t);
}

/* 1 less the cosine of half the angle that a sphere fills, seen from outside at a squared distance. */
double capOf(const Lamp &lamp, double distanceSq)
{
  const double sinSq = lamp.radius * lamp.radius / distanceSq;
  return sinSq / (1.0 + std::sqrt(1.0 - sinSq));
}

} // namespace

Lamp::Lamp(const PointLight &l, const double3 &centre)
    : place(l.position - centre), shape(l.shape), light(wide(l.color) * double(l.intensity)), shadowed(l.shadowed)
{
  if (shape == LightShape::Rectangle || shape == LightShape::Disc) {
    right = wide(l.right);
    up = wide(l.up);
    normal = right.cross(up) * -1.0;
    const double size = normal.length();
    normal = normal * (1.0 / size);
    area = size * (shape == LightShape::Disc ? kPi : 4.0);
    radius = shape == LightShape::Disc ? std::fmax(right.length(), up.length()) : (right + up).length();
  }
  else {
    radius = shape == LightShape::Sphere ? double(l.radius) : 0.0;
    area = kPi * radius * radius;
    if (l.spotAngle > 0.0f) {
      spot = true;
      direction = wide(l.direction);
      direction.normalize();
      const double half = 0.5 * double(l.spotAngle);
      outer = std::cos(half);
      inner = std::fmax(std::cos(half * (1.0 - double(l.spotBlend))), outer + 1e-6);
    }
  }
}

double lampGuess(const Lamp &lamp, const double3 &p, const double3 &n)
{
  const double3 to = lamp.place - p;
  const double distance = to.length();
  /* The highest part of the lamp above the surface, so that one half below the horizon still counts. */
  const double facing = (to.dot(n) + lamp.radius) / (distance + lamp.radius);
  if (!(facing > 0.0)) {
    return 0.0;
  }
  const double far = std::fmax(distance, lamp.radius);
  double guess = meanOf(lamp.light) * std::fmin(facing, 1.0) / (far * far) * spotShare(lamp, p);
  if (lamp.shape == LightShape::Rectangle || lamp.shape == LightShape::Disc) {
    guess *= lamp.area * std::fmax(0.0, -to.dot(lamp.normal)) / far;
  }
  else if (lamp.shape == LightShape::Sphere) {
    guess *= lamp.area;
  }
  return guess;
}

bool aimAtLamp(const Lamp &lamp, const double3 &p, const double3 &n, double x, double y, LampAim *out)
{
  const double3 to = lamp.place - p;
  const double distanceSq = to.dot(to), distance = std::sqrt(distanceSq);
  if (lamp.shape == LightShape::Point || (lamp.shape == LightShape::Sphere && distance <= lamp.radius)) {
    const double facing = to.dot(n);
    if (!(facing > 0.0)) {
      return false;
    }
    out->to = to;
    out->chance = 0.0;
    /* Inside a sphere counts as just outside of it, as in the shader. */
    const double share = lamp.sized() ? kPi * facing / distance : facing / (distanceSq * distance);
    out->light = lamp.light * (share * spotShare(lamp, p));
    return meanOf(out->light) > 0.0;
  }
  if (lamp.shape == LightShape::Sphere) {
    const double cap = capOf(lamp, distanceSq);
    const double down = x * cap, sinSq = down * (2.0 - down), turn = 2.0 * kPi * y;
    const double3 ahead = to * (1.0 / distance);
    double3 s, t;
    across(ahead, &s, &t);
    const double side = std::sqrt(sinSq);
    const double3 dir = s * (side * std::cos(turn)) + t * (side * std::sin(turn)) + ahead * (1.0 - down);
    const double inside = std::fmax(0.0, lamp.radius * lamp.radius - distanceSq * sinSq);
    const double reach = distance * (1.0 - down) - std::sqrt(inside);
    out->to = dir * reach;
    out->cosHere = dir.dot(n);
    out->chance = 1.0 / (2.0 * kPi * cap);
  }
  else {
    if (lamp.shape == LightShape::Disc) {
      const double r = std::sqrt(x), turn = 2.0 * kPi * y;
      out->to = to + lamp.right * (r * std::cos(turn)) + lamp.up * (r * std::sin(turn));
    }
    else {
      out->to = to + lamp.right * (2.0 * x - 1.0) + lamp.up * (2.0 * y - 1.0);
    }
    const double lengthSq = out->to.dot(out->to), length = std::sqrt(lengthSq);
    const double there = -out->to.dot(lamp.normal) / length;
    if (!(there > 0.0)) {
      return false;
    }
    out->cosHere = out->to.dot(n) / length;
    out->chance = lengthSq / (there * lamp.area);
  }
  if (!(out->cosHere > 0.0)) {
    return false;
  }
  out->light = lamp.light * spotShare(lamp, p);
  return meanOf(out->light) > 0.0;
}

double lampAhead(const Lamp &lamp, const double3 &p, const double3 &dir, double3 *radiance, double *chance)
{
  const double3 to = lamp.place - p;
  double t = -1.0;
  if (lamp.shape == LightShape::Sphere) {
    const double distanceSq = to.dot(to), radiusSq = lamp.radius * lamp.radius, middle = to.dot(dir);
    if (distanceSq <= radiusSq || middle <= 0.0) {
      return -1.0;
    }
    const double3 miss = to - dir * middle;
    const double inside = radiusSq - miss.dot(miss);
    if (inside <= 0.0) {
      return -1.0;
    }
    t = middle - std::sqrt(inside);
    *chance = 1.0 / (2.0 * kPi * capOf(lamp, distanceSq));
  }
  else if (lamp.sized()) {
    const double toward = -dir.dot(lamp.normal);
    if (toward <= 0.0) {
      return -1.0;
    }
    t = -to.dot(lamp.normal) / toward;
    if (!(t > 0.0)) {
      return -1.0;
    }
    /* A panel's two sides are at right angles; a disc's radii too. */
    const double3 off = dir * t - to;
    const double a = off.dot(lamp.right) / lamp.right.dot(lamp.right), b = off.dot(lamp.up) / lamp.up.dot(lamp.up);
    if (lamp.shape == LightShape::Disc ? a * a + b * b > 1.0 : std::fabs(a) > 1.0 || std::fabs(b) > 1.0) {
      return -1.0;
    }
    *chance = t * t / (toward * lamp.area);
  }
  if (t > 0.0) {
    *radiance = lamp.light * spotShare(lamp, p);
  }
  return t;
}

} // namespace forgedcc::render::gather
