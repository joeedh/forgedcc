/* The sequences of an accumulated frame's samples without a GPU (see
 * docs/renderer/frame.md): render/lights/samples.h's shifts and AO
 * turns, view.h's shiftedView, light_points.h's places and environment_points.h's directions.
 *
 *   forgedcc_samples_tests samples */
#include "forgedcc/render/lights/environment_points.h"
#include "forgedcc/render/lights/light_points.h"
#include "forgedcc/render/lights/samples.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

using namespace forgedcc::render;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

/* The errors, over many straight edges through a pixel, of the fraction of the first @p n samples on one side against
 * the area on that side: what an edge's pixel gets wrong when accumulated. The worst pixel, and the worst angle's mean
 * over the offsets, which is what a long edge gets wrong on average. Edges are fixed, not random. */
struct EdgeErrors {
  double worst = 0.0, worstMean = 0.0;
};

EdgeErrors edgeErrors(uint32_t n)
{
  EdgeErrors r;
  for (int a = 0; a < 90; a++) {
    double sum = 0.0;
    const double angle = (double(a) + 0.37) * 3.14159265358979323846 / 90.0;
    const double nx = std::cos(angle), ny = std::sin(angle);
    for (int o = 0; o < 21; o++) {
      const double offset = (double(o) - 10.0) / 20.0 * 0.7;
      uint32_t inside = 0;
      for (uint32_t i = 0; i < n; i++) {
        const PixelShift s = pixelShift(i);
        inside += nx * s.x + ny * s.y < offset;
      }
      /* The area of the unit pixel, centred at 0, below the line n · p = offset, by fine sampling. */
      constexpr int kFine = 400;
      uint32_t area = 0;
      for (int y = 0; y < kFine; y++) {
        for (int x = 0; x < kFine; x++) {
          const double px = (x + 0.5) / kFine - 0.5, py = (y + 0.5) / kFine - 0.5;
          area += nx * px + ny * py < offset;
        }
      }
      const double e = std::fabs(double(inside) / double(n) - double(area) / double(kFine * kFine));
      r.worst = std::max(r.worst, e);
      sum += e;
    }
    r.worstMean = std::max(r.worstMean, sum / 21.0);
  }
  return r;
}

void testShifts()
{
  const PixelShift zero = pixelShift(0);
  CHECK(zero.x == 0.0 && zero.y == 0.0);
  CHECK(aoTurn(0) == 0.0f);
  /* R2: frac(1/2 + i (1/g, 1/g²)) − 1/2, with g the plastic number. */
  const PixelShift one = pixelShift(1);
  CHECK(std::fabs(one.x - (-0.24512233375330728)) < 1e-12 && std::fabs(one.y - (-0.43015970900143945)) < 1e-12);
  std::vector<std::pair<double, double>> seen;
  bool inRange = true;
  for (uint32_t i = 0; i < kMaxAccumulate; i++) {
    const PixelShift s = pixelShift(i);
    inRange = inRange && s.x >= -0.5 && s.x < 0.5 && s.y >= -0.5 && s.y < 0.5;
    seen.push_back({s.x, s.y});
    const PixelShift again = pixelShift(i);
    CHECK(memcmp(&again, &s, sizeof(s)) == 0);
  }
  CHECK(inRange);
  std::sort(seen.begin(), seen.end());
  CHECK(std::adjacent_find(seen.begin(), seen.end()) == seen.end());

  /* An edge's pixels, as average_edge draws them: on average within 0.03 at 64 samples, and better with more. A
   * single pixel can be off by more: about N^(-3/4) is the best any 64 points do for every half-plane. */
  const EdgeErrors e16 = edgeErrors(16), e64 = edgeErrors(64), e256 = edgeErrors(256);
  printf("samples: edge pixels are off by %.4f at worst and %.4f on average along the worst edge with 16 samples, "
         "%.4f and %.4f with 64, %.4f and %.4f with 256\n",
         e16.worst, e16.worstMean, e64.worst, e64.worstMean, e256.worst, e256.worstMean);
  CHECK(e64.worstMean <= 0.03 && e64.worst <= 0.08);
  CHECK(e256.worst < e64.worst && e64.worst < e16.worst && e256.worstMean < e64.worstMean);
}

void testTurns()
{
  for (uint32_t n : {16u, 64u, 256u}) {
    std::vector<float> t;
    bool inRange = true;
    for (uint32_t i = 0; i < n; i++) {
      const float v = aoTurn(i);
      inRange = inRange && v >= 0.0f && v < 1.0f;
      t.push_back(v);
    }
    std::sort(t.begin(), t.end());
    float gap = 1.0f - t.back() + t.front();
    for (size_t i = 1; i < t.size(); i++) {
      gap = std::max(gap, t[i] - t[i - 1]);
    }
    printf("samples: the widest gap between %u AO turns is %.4f (even spacing: %.4f)\n", n, double(gap), 1.0 / n);
    CHECK(inRange);
    CHECK(gap < 2.0f / float(n));
  }
}

/* Clip coordinates to pixels: x to the right, y down, (0, 0) the top-left corner. */
void pixelOf(const ViewMatrices &v, const double3 &point, uint32_t w, uint32_t h, double *x, double *y)
{
  const double3 q = point - v.origin;
  double c[4];
  for (int r = 0; r < 4; r++) {
    c[r] = v.viewProjection.at(r, 0) * q[0] + v.viewProjection.at(r, 1) * q[1] + v.viewProjection.at(r, 2) * q[2] +
           v.viewProjection.at(r, 3);
  }
  *x = (c[0] / c[3] + 1.0) * 0.5 * double(w);
  *y = (1.0 - c[1] / c[3]) * 0.5 * double(h);
}

void testShiftedView()
{
  const uint32_t w = 640, h = 360;
  for (int ortho = 0; ortho < 2; ortho++) {
    RenderCamera cam;
    cam.projection = ortho ? Projection::Orthographic : Projection::Perspective;
    cam.world = lookAt(double3(3.0, -4.0, 2.5), double3(0.2, 0.1, 0.3), double3(0.0, 0.0, 1.0));
    const ViewMatrices v = viewMatrices(cam, w, h);
    CHECK(memcmp(&v, &v, sizeof(v)) == 0);
    const ViewMatrices same = shiftedView(v, 0.0, 0.0, w, h);
    CHECK(memcmp(&same.viewProjection, &v.viewProjection, sizeof(v.viewProjection)) == 0);
    double worst = 0.0;
    for (uint32_t i = 1; i < 40; i++) {
      const PixelShift s = pixelShift(i);
      const ViewMatrices moved = shiftedView(v, s.x, s.y, w, h);
      for (const double3 &p : {double3(0.2, 0.1, 0.3), double3(-1.0, 0.5, 0.0), double3(1.5, 1.0, 1.2)}) {
        double x0, y0, x1, y1;
        pixelOf(v, p, w, h, &x0, &y0);
        pixelOf(moved, p, w, h, &x1, &y1);
        worst = std::max(worst, std::max(std::fabs(x1 - x0 - s.x), std::fabs(y1 - y0 - s.y)));
      }
      /* The depth doesn't move. */
      CHECK(memcmp(&moved.projection.m[2], &v.projection.m[2], sizeof(double)) == 0);
    }
    printf("samples: %s shifts are off by at most %.2e pixels\n", ortho ? "orthographic" : "perspective", worst);
    CHECK(worst < 1e-9);
  }
}

/* Stage 6c: the points of a light that the samples stand on. */
void testLightPoints()
{
  PointLight panel, disc, ball, point;
  panel.shape = LightShape::Rectangle;
  panel.right = float3(0.5f, 0.0f, 0.0f);
  panel.up = float3(0.0f, 0.0f, 0.25f);
  panel.position = double3(1.0, 2.0, 3.0);
  disc = panel;
  disc.shape = LightShape::Disc;
  ball.shape = LightShape::Sphere;
  ball.radius = 0.5f;
  ball.position = panel.position;
  point.position = panel.position;
  /* Sample 0 is the centre exactly, and a point stays there. */
  for (const PointLight *l : {&panel, &disc, &ball, &point}) {
    const LightPlace p = lightPlace(*l, 3, 0);
    CHECK(memcmp(&p.position, &l->position, sizeof(p.position)) == 0 && p.normalZ == 2.0f);
  }
  const LightPlace still = lightPlace(point, 3, 17);
  CHECK(memcmp(&still.position, &point.position, sizeof(still.position)) == 0);

  for (uint32_t n : {16u, 64u, 256u}) {
    /* The share of the points in each quadrant and ring, and the mean, against a surface evenly lit. */
    double worst = 0.0;
    bool on = true;
    for (int place = 0; place < 8; place++) {
      double meanX = 0.0, meanY = 0.0, inner = 0.0, meanZ = 0.0, north = 0.0;
      for (uint32_t i = 0; i < n; i++) {
        const double3 r = lightPlace(panel, place, i).position - panel.position;
        on = on && std::fabs(r[0]) <= 0.5 && std::fabs(r[2]) <= 0.25 && r[1] == 0.0;
        meanX += r[0] / 0.5 / n;
        meanY += r[2] / 0.25 / n;
        const double3 d = lightPlace(disc, place, i).position - disc.position;
        const double u = d[0] / 0.5, v = d[2] / 0.25;
        on = on && u * u + v * v <= 1.0 + 1e-9;
        inner += u * u + v * v < 0.5 ? 1.0 / n : 0.0;
        const LightPlace s = lightPlace(ball, place, i);
        const double3 o = (s.position - ball.position) / 0.5;
        if (i > 0) {
          const double across = std::sqrt(1.0 - double(s.normalZ) * s.normalZ);
          on = on && std::fabs(o.dot(o) - 1.0) < 1e-9 && std::fabs(o[2] - s.normalZ) < 1e-6 &&
               std::fabs(o[0] - across * std::cos(double(s.normalTurn))) < 1e-5 &&
               std::fabs(o[1] - across * std::sin(double(s.normalTurn))) < 1e-5;
        }
        meanZ += o[2] / n;
        north += o[0] > 0.0 ? 1.0 / n : 0.0;
      }
      for (double e : {meanX, meanY, inner - 0.5, meanZ, north - 0.5}) {
        worst = std::max(worst, std::fabs(e));
      }
    }
    printf("samples: the shares and means of %u points of a light are off by at most %.4f\n", n, worst);
    CHECK(on);
    CHECK(worst <= 2.0 / n);
  }
  /* Lights beside each other in the list don't move together. */
  const double3 a = lightPlace(panel, 0, 5).position, b = lightPlace(panel, 1, 5).position;
  CHECK(std::fabs(a[0] - b[0]) > 1e-3 || std::fabs(a[2] - b[2]) > 1e-3);

  /* The sun: its own direction in sample 0 and without an angle, else within half the angle of it. */
  SunLight sun;
  sun.direction = float3(0.3f, -0.5f, -0.8f);
  const float3 sharp = sunPlace(sun, 9);
  CHECK(memcmp(&sun.direction, &sharp, sizeof(sharp)) == 0);
  for (float3 direction : {float3(0.3f, -0.5f, -0.8f), float3(0.0f, 0.0f, -1.0f), float3(1.0f, 0.0f, 0.0f)}) {
    sun.direction = direction;
    sun.angle = 0.1f;
    const float3 first = sunPlace(sun, 0);
    CHECK(memcmp(&first, &direction, sizeof(first)) == 0);
    double most = 0.0, x = 0.0, y = 0.0, z = 0.0;
    const double length = std::sqrt(double(direction.dot(direction)));
    for (uint32_t i = 0; i < 256; i++) {
      const float3 d = sunPlace(sun, i);
      const double l = std::sqrt(double(d.dot(d)));
      most = std::max(most, std::acos(std::min(1.0, double(d.dot(direction)) / (l * length))));
      x += d[0] / l / 256.0;
      y += d[1] / l / 256.0;
      z += d[2] / l / 256.0;
    }
    const double along = (x * direction[0] + y * direction[1] + z * direction[2]) / length;
    const double off = std::sqrt(std::max(0.0, x * x + y * y + z * z - along * along));
    printf("samples: a sun of 0.1 radians turns by up to %.4f, and by %.5f on average\n", most, off);
    CHECK(most <= 0.05001 && most > 0.045 && off < 0.001);
  }
}

/* Stage 7's directions into the environment: each carries the whole environment's brightness, and the mean of any
 * surface's light over the samples is its light from the picture, also with one very bright texel. */
/* A pixel on the corner between two walls: some samples fall on one wall, some on the other, by their shift. Each part of
 * a pixel must see the light from all round, or the corner's pixels are too bright or too dark
 * (docs/debugging/rendering.md, "A thin bright line"). */
void testDirectionsAcrossPixel()
{
  Environment constant;
  constant.color = float3(1.0f, 1.0f, 1.0f);
  EnvironmentPoints points;
  points.build(constant);
  const uint32_t counts[3] = {16, 64, 256};
  const double limits[3] = {0.35, 0.15, 0.06};
  for (int n = 0; n < 3; n++) {
    double worst = 0.0;
    for (int wall = 0; wall < 16; wall++) {
      const double turn = 3.14159265358979323846 / 8.0 * wall;
      const double3 normal(std::cos(turn), std::sin(turn), 0.0);
      for (const double border : {-0.25, 0.0, 0.25}) {
        double left = 0.0, above = 0.0;
        for (uint32_t i = 0; i < counts[n]; i++) {
          /* 4 times the cosine: its mean over the sphere is 1 */
          const double light = 4.0 * std::max(0.0, points.place(i).toward.dot(normal)) / counts[n];
          const PixelShift s = pixelShift(i);
          left += s.x < border ? light : 0.0;
          above += s.y < border ? light : 0.0;
        }
        worst = std::max(worst, std::max(std::fabs(left - (border + 0.5)), std::fabs(above - (border + 0.5))));
      }
    }
    printf("samples: a part of a pixel gets its share of a wall's light within %.3f with %u samples\n", worst, counts[n]);
    CHECK(worst < limits[n]);
  }
}

void testEnvironmentPoints()
{
  constexpr double kPi = 3.14159265358979323846;
  Environment e;
  e.kind = EnvironmentKind::Image;
  e.width = 64;
  e.height = 32;
  const double3 normals[3] = {double3(0, 0, 1), double3(0.6, -0.8, 0), double3(0, 0.6, -0.8)};
  double light[3][3] = {}, all[3] = {};
  for (uint32_t i = 0; i < e.width * e.height; i++) {
    const uint32_t c = i % e.width, r = i / e.width;
    float texel[3] = {0.2f + 0.01f * float(c), r < 16 ? 1.0f : 0.0f, 0.5f};
    if (c == 40 && r == 9) {
      texel[0] = 4000.0f; /* red, so that the color of the light differs between directions */
    }
    constexpr int kFine = 8;
    const double angle = 2.0 * kPi / e.width * (std::cos(kPi * r / e.height) - std::cos(kPi * (r + 1) / e.height));
    for (int f = 0; f < kFine * kFine; f++) {
      const double turn = 2.0 * kPi * ((c + (f % kFine + 0.5) / kFine) / e.width - 0.5);
      const double z = std::cos(kPi * (r + (f / kFine + 0.5) / kFine) / e.height), flat = std::sqrt(1.0 - z * z);
      const double3 d(flat * std::cos(turn), flat * std::sin(turn), z);
      for (int k = 0; k < 3; k++) {
        all[k] += texel[k] * angle / (kFine * kFine);
        for (int n = 0; n < 3; n++) {
          light[n][k] += texel[k] * std::max(0.0, d.dot(normals[n])) * angle / (kFine * kFine);
        }
      }
    }
    for (float v : texel) {
      e.image.append(v);
    }
  }
  EnvironmentPoints points;
  points.build(e);
  const double whole = all[0] + all[1] + all[2];
  constexpr uint32_t kSamples = 4096;
  double mean[3][3] = {}, unit = 0.0, bright = 0.0, most = 0.0;
  for (uint32_t i = 0; i < kSamples; i++) {
    const EnvironmentPlace p = points.place(i);
    unit = std::max(unit, std::fabs(p.toward.dot(p.toward) - 1.0));
    bright = std::max(bright, std::fabs((p.light[0] + p.light[1] + p.light[2]) / whole - 1.0));
    for (int n = 0; n < 3; n++) {
      for (int k = 0; k < 3; k++) {
        mean[n][k] += p.light[k] * std::max(0.0, p.toward.dot(normals[n])) / kSamples;
      }
    }
  }
  for (int n = 0; n < 3; n++) {
    for (int k = 0; k < 3; k++) {
      most = std::max(most, std::fabs(mean[n][k] - light[n][k]) / whole);
    }
  }
  printf("samples: directions into a picture: each has the whole's brightness within %.1e; %u of them give three surfaces "
         "their light within %.4f of it\n", bright, kSamples, most);
  CHECK(unit < 1e-12 && bright < 1e-6 && most < 0.002);

  /* A constant color: even over the sphere, so its mean direction is nowhere. Then black, and a picture too large. */
  Environment constant;
  constant.color = float3(2.0f, 1.0f, 0.0f);
  points.build(constant);
  double3 middle(0, 0, 0);
  for (uint32_t i = 0; i < 1024; i++) {
    middle = middle + points.place(i).toward / 1024.0;
  }
  const EnvironmentPlace first = points.place(0);
  CHECK(std::sqrt(middle.dot(middle)) < 0.005 && std::fabs(first.light[0] - 8.0 * kPi) < 1e-9 &&
        std::fabs(first.light[1] - 4.0 * kPi) < 1e-9 && first.light[2] == 0.0);
  constant.color = float3(0.0f, 0.0f, 0.0f);
  points.build(constant);
  const EnvironmentPlace dark = points.place(3);
  CHECK(dark.light.dot(dark.light) == 0.0 && dark.toward.dot(dark.toward) == 1.0);
  e.width = 3000;
  e.height = 1501;
  e.image.clear();
  e.image.resize(size_t(e.width) * e.height * 3);
  e.image[int((size_t(400) * e.width + 700) * 3)] = 1e30f;
  points.build(e);
  const double3 want(std::sin(kPi * 400.5 / 1501) * std::cos(2.0 * kPi * (700.5 / 3000 - 0.5)),
                     std::sin(kPi * 400.5 / 1501) * std::sin(2.0 * kPi * (700.5 / 3000 - 0.5)),
                     std::cos(kPi * 400.5 / 1501));
  const EnvironmentPlace far = points.place(77);
  printf("samples: the one bright texel of a large picture, found %.4f radians away, with %g\n",
         std::acos(std::min(1.0, far.toward.dot(want))), far.light[0]);
  CHECK(far.toward.dot(want) > std::cos(0.01) && far.light[0] > 0.0 && far.light[0] < 1.0);
}

/* A call whose first draws take @p first seconds and its last sample @p last, as compiling shaders does, and every
 * other sample @p each: what the clock makes of one sample. */
double timed(uint32_t n, double first, double each, double last, int *waits)
{
  SampleClock clock(n);
  double now = 0.0;
  *waits = 0;
  for (uint32_t i = 0; i < n; i++) {
    now += i == 0 ? first : i + 1 == n ? last : each;
    if (clock.waitsAfter(i)) {
      clock.waited(i, now);
      ++*waits;
    }
  }
  return clock.perSample();
}

void testClock()
{
  int waits = 0;
  for (uint32_t n : {4u, 5u, 9u, 10u, 17u, 32u, 300u}) {
    const double quick = timed(n, 0.002, 0.002, 0.002, &waits), compiled = timed(n, 34.0, 0.002, 5.0, &waits);
    CHECK(std::fabs(quick - 0.002) < 1e-9 && std::fabs(compiled - 0.002) < 1e-9);
    CHECK(waits <= int(n / 8) + 2);
  }
  /* A slow call is slow at any number of samples that has a middle. */
  CHECK(std::fabs(timed(64, 1.0, 0.25, 1.0, &waits) - 0.25) < 1e-9);
  /* No middle: nothing is claimed. */
  for (uint32_t n : {1u, 2u, 3u}) {
    CHECK(timed(n, 34.0, 34.0, 34.0, &waits) == 0.0);
  }
  /* The GPU's queue never holds more than 8 samples. */
  const SampleClock clock(300);
  for (uint32_t i = 0, since = 0; i + 1 < 300; i++) {
    since = clock.waitsAfter(i) ? 0 : since + 1;
    CHECK(since < 8);
  }
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc < 2 || strcmp(argv[1], "samples") != 0) {
    printf("usage: forgedcc_samples_tests samples\n");
    return 1;
  }
  testShifts();
  testTurns();
  testShiftedView();
  testLightPoints();
  testEnvironmentPoints();
  testDirectionsAcrossPixel();
  testClock();
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
