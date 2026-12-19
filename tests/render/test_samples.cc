/* The sequences of an accumulated frame's samples without a GPU (stage 5 of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md, "What moves"): render/lights/samples.h's shifts and AO
 * turns, and view.h's shiftedView.
 *
 *   forgedcc_samples_tests samples */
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
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
