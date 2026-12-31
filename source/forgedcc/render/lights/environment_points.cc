#include "forgedcc/render/lights/environment_points.h"

#include "forgedcc/render/environment.h"
#include "forgedcc/render/lights/light_points.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace forgedcc::render {

namespace {

constexpr double kPi = 3.14159265358979323846;

/* The last index whose sum is not above @p t, of @p count parts with @p count + 1 sums. A part of 0 is never it while
 * t is below the whole. */
uint32_t partOf(const double *sums, uint32_t count, double t)
{
  const double *after = std::upper_bound(sums, sums + count + 1, t);
  const uint32_t i = after == sums ? 0 : uint32_t(after - sums) - 1;
  return i < count ? i : count - 1;
}

/* How far @p t is through part @p i, from 0 to 1. */
double through(const double *sums, uint32_t i, double t)
{
  const double whole = sums[i + 1] - sums[i];
  return whole > 0.0 ? std::fmin((t - sums[i]) / whole, 1.0) : 0.5;
}

} // namespace

void EnvironmentPoints::build(const Environment &e)
{
  HdrImage image;
  if (e.kind == EnvironmentKind::Constant) {
    image.width = image.height = 1;
    for (int k = 0; k < 3; k++) {
      image.rgb.append(e.color[k]);
    }
  }
  else {
    image.width = e.width;
    image.height = e.height;
    image.rgb = e.image;
  }
  for (float &v : image.rgb) {
    v = std::fmin(v, kHalfMax);
  }
  image = fitImage(image, kEnvironmentPointsWidth);
  width_ = image.width;
  height_ = image.height;
  rgb_ = image.rgb;
  rows_.resize(height_ + 1);
  columns_.resize(size_t(height_) * (width_ + 1));
  rows_[0] = 0.0;
  for (uint32_t r = 0; r < height_; r++) {
    const double angle = 2.0 * kPi / width_ * (std::cos(kPi * r / height_) - std::cos(kPi * (r + 1) / height_));
    double *sums = columns_.data() + size_t(r) * (width_ + 1);
    sums[0] = 0.0;
    for (uint32_t c = 0; c < width_; c++) {
      const float *p = rgb_.data() + (size_t(r) * width_ + c) * 3;
      sums[c + 1] = sums[c] + (double(p[0]) + double(p[1]) + double(p[2])) * angle;
    }
    rows_[int(r + 1)] = rows_[int(r)] + sums[width_];
  }
}

EnvironmentPlace EnvironmentPoints::place(uint32_t sample) const
{
  EnvironmentPlace p;
  const double whole = height_ > 0 ? rows_[int(height_)] : 0.0;
  if (!(whole > 0.0)) {
    return p;
  }
  /* The lights' sequence, not the pixel's shift's (B11): R2 in step with that shift never settles. Its axes are swapped
   * (place 4): 4 steps of the shift's x come back to within 0.02, and so would the turn in base 2. Each quarter of the
   * sky would then have its own strip of the pixel, and pixels on an upright edge would miss their shadows. */
  double x, y;
  /* CLAUDENOTE: temporary experiment. */
  const char *expPlace = getenv("EXP_PLACE"), *expX = getenv("EXP_X"), *expY = getenv("EXP_Y");
  lightSquare(sample, expPlace ? atoi(expPlace) : 4, &x, &y);
  auto moved = [](double v, const char *by) {
    v = by ? v + atof(by) : v;
    return v >= 1.0 ? v - 2.0 : v;
  };
  x = moved(x, expX);
  y = moved(y, expY);
  const double down = (0.5 * y + 0.5) * whole;
  const uint32_t r = partOf(rows_.data(), height_, down);
  const double *sums = columns_.data() + size_t(r) * (width_ + 1);
  const double across = (0.5 * x + 0.5) * sums[width_];
  const uint32_t c = partOf(sums, width_, across);
  /* Even over the texel's patch of the sphere: in the turn and in z. */
  const double top = std::cos(kPi * r / height_), bottom = std::cos(kPi * (r + 1) / height_);
  const double z = top + (bottom - top) * through(rows_.data(), r, down);
  const double turn = 2.0 * kPi * ((c + through(sums, c, across)) / width_ - 0.5);
  const double flat = std::sqrt(std::fmax(0.0, 1.0 - z * z));
  p.toward = double3(flat * std::cos(turn), flat * std::sin(turn), z);
  const float *t = rgb_.data() + (size_t(r) * width_ + c) * 3;
  p.light = double3(t[0], t[1], t[2]) * (whole / (double(t[0]) + double(t[1]) + double(t[2])));
  return p;
}

bool EnvironmentPoints::dark() const
{
  return height_ == 0 || !(rows_[int(height_)] > 0.0);
}

size_t EnvironmentPoints::texel(const double3 &toward) const
{
  const double across = (0.5 + std::atan2(toward[1], toward[0]) / (2.0 * kPi)) * width_;
  const double down = std::acos(std::fmin(1.0, std::fmax(-1.0, toward[2]))) / kPi * height_;
  const uint32_t c = std::min(uint32_t(std::fmax(across, 0.0)), width_ - 1);
  const uint32_t r = std::min(uint32_t(std::fmax(down, 0.0)), height_ - 1);
  return (size_t(r) * width_ + c) * 3;
}

double3 EnvironmentPoints::light(const double3 &toward) const
{
  if (height_ == 0) {
    return double3(0.0, 0.0, 0.0);
  }
  const float *t = rgb_.data() + texel(toward);
  return double3(t[0], t[1], t[2]);
}

double3 EnvironmentPoints::pick(double x, double y) const
{
  const double down = y * rows_[int(height_)];
  const uint32_t r = partOf(rows_.data(), height_, down);
  const double *sums = columns_.data() + size_t(r) * (width_ + 1);
  const double across = x * sums[width_];
  const uint32_t c = partOf(sums, width_, across);
  const double top = std::cos(kPi * r / height_), bottom = std::cos(kPi * (r + 1) / height_);
  const double z = top + (bottom - top) * through(rows_.data(), r, down);
  const double turn = 2.0 * kPi * ((c + through(sums, c, across)) / width_ - 0.5);
  const double flat = std::sqrt(std::fmax(0.0, 1.0 - z * z));
  return double3(flat * std::cos(turn), flat * std::sin(turn), z);
}

double EnvironmentPoints::chance(const double3 &toward) const
{
  if (dark()) {
    return 0.0;
  }
  const double3 l = light(toward);
  return (l[0] + l[1] + l[2]) / rows_[int(height_)];
}

} // namespace forgedcc::render
