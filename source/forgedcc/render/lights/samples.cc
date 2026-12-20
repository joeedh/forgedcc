#include "forgedcc/render/lights/samples.h"

#include <cmath>

namespace forgedcc::render {

namespace {

/* The plastic number, the real root of x³ = x + 1, and the golden ratio's inverse. */
constexpr double kPlastic = 1.32471795724474602596;
constexpr double kGoldenInverse = 0.61803398874989484820;

double fraction(double x)
{
  return x - std::floor(x);
}

} // namespace

PixelShift pixelShift(uint32_t sample)
{
  const double i = double(sample);
  PixelShift s;
  s.x = fraction(0.5 + i / kPlastic) - 0.5;
  s.y = fraction(0.5 + i / (kPlastic * kPlastic)) - 0.5;
  return s;
}

float aoTurn(uint32_t sample)
{
  return float(fraction(double(sample) * kGoldenInverse));
}

bool SampleClock::waitsAfter(uint32_t i) const
{
  return i > 0 && i + 1 < samples_ && (i == 1 || i + 2 == samples_ || (i + 1) % 8 == 0);
}

void SampleClock::waited(uint32_t i, double seconds)
{
  if (waits_++ == 0) {
    first_ = i;
    from_ = seconds;
  }
  last_ = i;
  to_ = seconds;
}

double SampleClock::perSample() const
{
  return last_ > first_ ? (to_ - from_) / double(last_ - first_) : 0.0;
}

} // namespace forgedcc::render
