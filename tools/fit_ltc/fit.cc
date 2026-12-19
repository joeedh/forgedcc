#include "fit.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <thread>

namespace forgedcc::ltc {

namespace {

constexpr double kPi = 3.14159265358979323846;
/* Samples a side of each distribution while fitting, and those of the lobe's integral. */
constexpr int kFitSamples = 24;
constexpr int kAlbedoSamples = 1024;

/* M = B·C and its inverse, by the parts: both are cheap that way. */
class Cosine {
public:
  Cosine(const Params &p, double NoV) : p_(p)
  {
    const double angle = std::acos(NoV) + p.past;
    const double s = std::sin(angle), c = std::cos(angle);
    axisX_ = {c, 0.0, s};
    axisZ_ = {-s, 0.0, c};
  }
  /* M·d. */
  Vec3 forward(const Vec3 &d) const
  {
    const double x = p_.m11 * d.x + p_.m13 * d.z, y = p_.m22 * d.y;
    return axisX_ * x + Vec3{0.0, y, 0.0} + axisZ_ * d.z;
  }
  /* M⁻¹·l. */
  Vec3 inverse(const Vec3 &l) const
  {
    const double z = dot(axisZ_, l);
    return {(dot(axisX_, l) - p_.m13 * z) / p_.m11, l.y / p_.m22, z};
  }
  double density(const Vec3 &l) const
  {
    const Vec3 o = normalized(inverse(l));
    if (o.z <= 0.0) {
      return 0.0;
    }
    const Vec3 back = forward(o);
    const double length = std::sqrt(dot(back, back));
    return o.z / kPi * length * length * length / (p_.m11 * p_.m22);
  }
  Vec3 sample(double u, double w) const
  {
    const double cosine = std::sqrt(u), sine = std::sqrt(std::fmax(0.0, 1.0 - u)), phi = 2.0 * kPi * w;
    return normalized(forward({sine * std::cos(phi), sine * std::sin(phi), cosine}));
  }

private:
  Params p_;
  Vec3 axisX_, axisZ_;
};

/*
 * The cubed difference between the lobe over its integral, and the fitted cosine, over samples of both: each
 * sample's share is divided by the sum of the two densities (multiple importance sampling).
 */
double fitError(const Params &p, double NoV, const Vec3 &v, double alpha, double integral)
{
  const Cosine fitted(p, NoV);
  double sum = 0.0;
  auto add = [&](const Vec3 &l) {
    const double g = fitted.density(l);
    if (l.z <= 0.0 && g <= 0.0) {
      return;
    }
    const double f = lobe(v, l, alpha) / integral;
    const double difference = std::fabs(f - g);
    const double half = dot(v, v + l) > 0.0 ? lightDensity(v, l, alpha) : 0.0;
    sum += difference * difference * difference / (half + g + 1e-30);
  };
  for (int j = 0; j < kFitSamples; j++) {
    for (int i = 0; i < kFitSamples; i++) {
      const double u = (i + 0.5) / kFitSamples, w = (j + 0.5) / kFitSamples;
      add(fitted.sample(u, w));
      add(sampleLight(v, u, w, alpha));
    }
  }
  return sum / (kFitSamples * kFitSamples);
}

using Cost = std::function<double(const double *)>;

/* The Nelder–Mead search over three numbers: the best point it finds from @p x, in @p x. */
void nelderMead(double *x, double step, const Cost &cost)
{
  constexpr int n = 3, kMaxSteps = 200;
  constexpr double kTolerance = 1e-6;
  double s[n + 1][n], y[n + 1];
  for (int i = 0; i <= n; i++) {
    for (int k = 0; k < n; k++) {
      s[i][k] = x[k] + (i == k + 1 ? step : 0.0);
    }
    y[i] = cost(s[i]);
  }
  for (int it = 0; it < kMaxSteps; it++) {
    int low = 0, high = 0;
    for (int i = 1; i <= n; i++) {
      low = y[i] < y[low] ? i : low;
      high = y[i] > y[high] ? i : high;
    }
    int second = low;
    for (int i = 0; i <= n; i++) {
      second = i != high && y[i] > y[second] ? i : second;
    }
    if (2.0 * std::fabs(y[low] - y[high]) < kTolerance * (std::fabs(y[low]) + std::fabs(y[high]))) {
      break;
    }
    /* A point on the line from the worst corner through the others' centre: 2 reflects, 3 goes further. */
    double centre[n] = {};
    for (int i = 0; i <= n; i++) {
      for (int k = 0; k < n && i != high; k++) {
        centre[k] += s[i][k] / n;
      }
    }
    auto along = [&](double t, double *out) {
      for (int k = 0; k < n; k++) {
        out[k] = s[high][k] + t * (centre[k] - s[high][k]);
      }
      return cost(out);
    };
    auto replace = [&](const double *p, double value) {
      std::copy(p, p + n, s[high]);
      y[high] = value;
    };
    double reflected[n], tried[n];
    const double atReflected = along(2.0, reflected);
    if (atReflected < y[low]) {
      const double atFurther = along(3.0, tried);
      atFurther < atReflected ? replace(tried, atFurther) : replace(reflected, atReflected);
      continue;
    }
    if (atReflected < y[second]) {
      replace(reflected, atReflected);
      continue;
    }
    const double atInside = along(atReflected < y[high] ? 1.5 : 0.5, tried);
    if (atInside < std::fmin(atReflected, y[high])) {
      replace(tried, atInside);
      continue;
    }
    for (int i = 0; i <= n; i++) {
      if (i != low) {
        for (int k = 0; k < n; k++) {
          s[i][k] = 0.5 * (s[i][k] + s[low][k]);
        }
        y[i] = cost(s[i]);
      }
    }
  }
  int low = 0;
  for (int i = 1; i <= n; i++) {
    low = y[i] < y[low] ? i : low;
  }
  std::copy(s[low], s[low] + n, x);
}

} // namespace

Vec3 normalized(const Vec3 &a)
{
  return a * (1.0 / std::sqrt(dot(a, a)));
}

double alphaOf(double roughness)
{
  const double r = std::fmax(roughness, 0.02);
  return r * r;
}

double lobe(const Vec3 &v, const Vec3 &l, double alpha, double *fresnel)
{
  if (l.z <= 0.0) {
    if (fresnel) {
      *fresnel = 0.0;
    }
    return 0.0;
  }
  const Vec3 h = normalized(v + l);
  const double NoV = std::fabs(v.z) + 1e-5, NoL = l.z, a2 = alpha * alpha;
  if (fresnel) {
    *fresnel = std::pow(1.0 - std::fmin(1.0, std::fmax(0.0, dot(v, h))), 5.0);
  }
  const double a = h.z * alpha, k = alpha / (h.x * h.x + h.y * h.y + a * a);
  const double distribution = k * k / kPi;
  const double visibility = 0.5 / (NoL * std::sqrt((NoV - NoV * a2) * NoV + a2) +
                                   NoV * std::sqrt((NoL - NoL * a2) * NoL + a2));
  return distribution * visibility * NoL;
}

double lightDensity(const Vec3 &v, const Vec3 &l, double alpha)
{
  const Vec3 h = normalized(v + l);
  if (h.z <= 0.0) {
    return 0.0;
  }
  const double a = h.z * alpha, k = alpha / (h.x * h.x + h.y * h.y + a * a);
  return k * k / kPi * h.z / (4.0 * std::fabs(dot(v, h)) + 1e-30);
}

Vec3 sampleLight(const Vec3 &v, double u, double w, double alpha)
{
  const double phi = 2.0 * kPi * u, c = std::sqrt((1.0 - w) / (1.0 + (alpha * alpha - 1.0) * w));
  const double s = std::sqrt(std::fmax(0.0, 1.0 - c * c));
  const Vec3 h{s * std::cos(phi), s * std::sin(phi), c};
  return h * (2.0 * dot(v, h)) - v;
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

Vec3 viewFor(double NoV)
{
  return {std::sqrt(std::fmax(0.0, 1.0 - NoV * NoV)), 0.0, NoV};
}

Albedo albedo(const Vec3 &v, double alpha, int samples)
{
  Albedo a;
  for (int i = 0; i < samples; i++) {
    const Vec3 l = sampleLight(v, (i + 0.5) / samples, radicalInverse(uint32_t(i)), alpha);
    if (l.z <= 0.0) {
      continue;
    }
    double fresnel;
    const double weight = lobe(v, l, alpha, &fresnel) / lightDensity(v, l, alpha);
    a.scale += weight * (1.0 - fresnel) / samples;
    a.bias += weight * fresnel / samples;
    a.mean = a.mean + l * weight;
  }
  a.mean.y = 0.0;
  a.mean = normalized(a.mean);
  return a;
}

double roughnessAt(int x)
{
  return double(x) / (kTableSize - 1);
}

double cosineAt(int y)
{
  const double s = double(y) / (kTableSize - 1);
  return std::fmax(1.0 - s * s, 1e-3);
}

Params fitTexel(int x, int y, const Params *neighbour)
{
  const double NoV = cosineAt(y), alpha = alphaOf(roughnessAt(x));
  const Vec3 v = viewFor(NoV);
  const Albedo a = albedo(v, alpha, kAlbedoSamples);
  const double integral = a.scale + a.bias;
  /* Straight ahead the lobe is round, around the normal. */
  const bool round = y == 0;
  const double past = round ? 0.0 : std::atan2(-a.mean.x, a.mean.z) - std::acos(NoV);

  /* The search is in log(m11), log(m22) and m13 / m11, so a step is a share of the width at every roughness. */
  auto params = [&](const double *p) {
    Params r;
    r.m11 = std::exp(p[0]);
    r.m22 = round ? r.m11 : std::exp(p[1]);
    r.m13 = round ? 0.0 : p[2] * r.m11;
    r.past = past;
    return r;
  };
  const Cost cost = [&](const double *p) {
    return std::fabs(p[0]) > 20.0 || std::fabs(p[1]) > 20.0 ? 1e290 : fitError(params(p), NoV, v, alpha, integral);
  };
  Params best;
  double least = 1e300;
  for (int start = 0; start < 2; start++) {
    Params from = neighbour ? *neighbour : Params();
    if (start == 1) {
      from.m11 = from.m22 = alpha * 1.2;
      from.m13 = 0.0;
    }
    double p[3] = {std::log(from.m11), std::log(from.m22), from.m13 / from.m11};
    for (int round3 = 0; round3 < 3; round3++) {
      nelderMead(p, round3 == 0 ? 0.4 : 0.1, cost);
    }
    const double e = cost(p);
    if (e < least) {
      least = e;
      best = params(p);
    }
  }
  return best;
}

double roundToHalf(double d)
{
  return fromHalfBits(halfBits(d));
}

uint16_t halfBits(double d)
{
  const uint16_t sign = std::signbit(d) ? 0x8000 : 0;
  d = std::fabs(d);
  if (d < 0x1p-14) {
    return uint16_t(sign | uint16_t(std::nearbyint(d * 0x1p24)));
  }
  if (d >= 65520.0) {
    return uint16_t(sign | 0x7c00);
  }
  int exponent;
  const double fraction = std::frexp(d, &exponent); /* in [0.5, 1) */
  /* A fraction that rounds up to 1 carries into the exponent by itself. */
  const int mantissa = int(std::nearbyint(fraction * 2048.0)) - 1024;
  return uint16_t(sign | uint16_t(((exponent + 14) << 10) + mantissa));
}

double fromHalfBits(uint16_t h)
{
  const int exponent = (h >> 10) & 31, mantissa = h & 1023;
  const double d = exponent == 0 ? std::ldexp(double(mantissa), -24) : std::ldexp(double(mantissa + 1024), exponent - 25);
  return (h & 0x8000) != 0 ? -d : d;
}

std::vector<Params> fitTable(int threads)
{
  std::vector<Params> table(kTableSize * kTableSize);
  std::vector<std::thread> workers;
  for (int t = 0; t < threads; t++) {
    workers.emplace_back([&table, t, threads]() {
      for (int y = t; y < kTableSize; y += threads) {
        for (int x = kTableSize - 1; x >= 0; x--) {
          Params *at = &table[y * kTableSize + x];
          const Params p = fitTexel(x, y, x + 1 < kTableSize ? at + 1 : nullptr);
          *at = {roundToHalf(p.m11), roundToHalf(p.m22), roundToHalf(p.m13), roundToHalf(p.past)};
        }
      }
    });
  }
  for (std::thread &w : workers) {
    w.join();
  }
  return table;
}

Params sampleTable(const std::vector<Params> &table, double roughness, double NoV)
{
  const double x = roughness * (kTableSize - 1), y = std::sqrt(std::fmax(0.0, 1.0 - NoV)) * (kTableSize - 1);
  const int i = std::min(int(x), kTableSize - 2), j = std::min(int(y), kTableSize - 2);
  const double fx = x - i, fy = y - j;
  Params r{0.0, 0.0, 0.0, 0.0};
  for (int b = 0; b < 2; b++) {
    for (int a = 0; a < 2; a++) {
      const Params &p = table[(j + b) * kTableSize + i + a];
      const double w = (a ? fx : 1.0 - fx) * (b ? fy : 1.0 - fy);
      r.m11 += w * p.m11;
      r.m22 += w * p.m22;
      r.m13 += w * p.m13;
      r.past += w * p.past;
    }
  }
  return r;
}

double polygonIntegral(const Params &p, double NoV, const std::vector<Vec3> &corners)
{
  const Cosine fitted(p, NoV);
  std::vector<Vec3> moved, kept;
  for (const Vec3 &c : corners) {
    moved.push_back(fitted.inverse(c));
  }
  for (size_t i = 0; i < moved.size(); i++) {
    const Vec3 &a = moved[i], &b = moved[(i + 1) % moved.size()];
    if (a.z > 0.0) {
      kept.push_back(normalized(a));
    }
    if ((a.z > 0.0) != (b.z > 0.0)) {
      kept.push_back(normalized(a + (b - a) * (a.z / (a.z - b.z))));
    }
  }
  double sum = 0.0;
  for (size_t i = 0; kept.size() >= 3 && i < kept.size(); i++) {
    const Vec3 &a = kept[i], &b = kept[(i + 1) % kept.size()];
    const Vec3 c = cross(a, b);
    const double s = std::sqrt(dot(c, c));
    if (s > 1e-14) {
      sum += std::atan2(s, dot(a, b)) * c.z / s;
    }
  }
  return std::fabs(sum) / (2.0 * kPi);
}

} // namespace forgedcc::ltc
