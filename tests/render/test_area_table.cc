/* The area lights' table (stage 6b of docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Tests"), no GPU.
 *
 *   forgedcc_area_table_tests fit | errors
 *
 * - fit: the committed table, render/data/ggx_area_64.bin, equals a fresh fit within 1e-3 at 100 texels. Each texel
 *   is fitted from its stored neighbour, as tools/fit_ltc did, so one can be checked without its row.
 * - errors: its highlights against numerical integration, for the plan's 9 roughnesses at F0 0.04 and 1: the worst
 *   error of 144 random rectangles is at most 10% above experiment 1's. */
#include "fit.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <random>

using namespace forgedcc::ltc;

namespace {

constexpr double kPi = 3.14159265358979323846;
int failures = 0;

void check(bool ok, const char *what)
{
  if (!ok) {
    printf("FAILED: %s\n", what);
    failures++;
  }
}

std::vector<Params> committed()
{
  std::vector<uint16_t> halves(kTableSize * kTableSize * 4);
  FILE *f = fopen(FORGEDCC_AREA_TABLE, "rb");
  const size_t n = f ? fread(halves.data(), 2, halves.size(), f) : 0;
  const bool end = f && fgetc(f) == EOF;
  if (f) {
    fclose(f);
  }
  check(n == halves.size() && end, "the committed table has 64 x 64 texels of 4 half floats");
  std::vector<Params> table;
  for (size_t i = 0; i < halves.size(); i += 4) {
    table.push_back({fromHalfBits(halves[i]), fromHalfBits(halves[i + 1]), fromHalfBits(halves[i + 2]),
                     fromHalfBits(halves[i + 3])});
  }
  return table;
}

void testFit(const std::vector<Params> &table)
{
  double worst[4] = {};
  for (int i = 0; i < 100; i++) {
    /* 41 steps the 4,096 texels evenly, and 41 and 64 have no common factor, so every column comes up. */
    const int texel = i * 41 + i / 25, x = texel % kTableSize, y = texel / kTableSize;
    const Params &at = table[size_t(texel)];
    const Params p = fitTexel(x, y, x + 1 < kTableSize ? &table[size_t(texel) + 1] : nullptr);
    const double d[4] = {p.m11 - at.m11, p.m22 - at.m22, p.m13 - at.m13, p.past - at.past};
    for (int k = 0; k < 4; k++) {
      worst[k] = std::fmax(worst[k], std::fabs(d[k]));
      if (!(std::fabs(d[k]) <= 1e-3)) {
        printf("texel (%d, %d), value %d: %g from the committed one\n", x, y, k, d[k]);
        check(false, "a fresh fit within 1e-3");
      }
    }
  }
  printf("100 texels: worst difference %.2g %.2g %.2g %.2g (widths, skew, angle)\n", worst[0], worst[1], worst[2],
         worst[3]);
}

struct Expected {
  double roughness, worst;
};
/* Experiment 1's worst errors, as a share of a fully lit highlight: those of the fit itself, except at roughness
 * 0.02, where reading between the table's texels dominates. The experiment has 0.041 for that, at F0 0.04 only; the
 * metal gets the same limit. */
const Expected kDielectric[] = {{0.02, 0.041}, {0.05, 0.006}, {0.10, 0.033}, {0.15, 0.127}, {0.20, 0.107},
                                {0.30, 0.105}, {0.50, 0.214}, {0.70, 0.268}, {1.00, 0.314}};
const Expected kMetal[] = {{0.02, 0.041}, {0.05, 0.004}, {0.10, 0.060}, {0.15, 0.162}, {0.20, 0.161},
                           {0.30, 0.269}, {0.50, 0.284}, {0.70, 0.148}, {1.00, 0.006}};

/* The experiment's rectangles and samples, with its random numbers: the order in which they are drawn matters. */
void testErrors(const std::vector<Params> &table)
{
  std::mt19937 generator(1);
  std::uniform_real_distribution<double> uniform(0, 1);
  auto u = [&]() { return uniform(generator); };
  for (int metal = 0; metal < 2; metal++) {
    const double f0 = metal ? 1.0 : 0.04;
    for (const Expected &e : metal ? kMetal : kDielectric) {
      double worst = 0.0, squares = 0.0;
      int count = 0;
      for (double nominal : {0.98, 0.85, 0.6, 0.35, 0.15, 0.05}) {
        const double roughness = std::fmin(1.0, std::fmax(0.02, e.roughness + (u() - 0.5) * 0.01));
        const double NoV = std::fmin(0.999, nominal * (1 + 0.03 * (u() - 0.5)));
        const double alpha = alphaOf(roughness);
        const Vec3 v = viewFor(NoV);
        const Albedo a = albedo(v, alpha, 4096);
        const double full = f0 * a.scale + a.bias;
        const Params p = sampleTable(table, roughness, NoV);
        constexpr int kSamples = 1 << 15;
        std::vector<Vec3> lights;
        std::vector<double> weights;
        for (int i = 0; i < kSamples; i++) {
          const Vec3 l = sampleLight(v, (i + 0.5) / kSamples, radicalInverse(uint32_t(i)), alpha);
          if (l.z > 0.0) {
            double fresnel;
            const double w = lobe(v, l, alpha, &fresnel) / lightDensity(v, l, alpha);
            lights.push_back(l);
            weights.push_back(w * (f0 + (1 - f0) * fresnel) / kSamples / full);
          }
        }
        for (int q = 0; q < 24; q++) {
          /* A rectangle of any size near the mirror direction, tilted. */
          const Vec3 mirror{-v.x, 0.0, v.z};
          const double off = 0.6 * std::pow(u(), 2), turn = 2 * kPi * u();
          const Vec3 t1 = normalized(cross(mirror, {0.01, 1, 0})), t2 = cross(mirror, t1);
          Vec3 centre = normalized(mirror + (t1 * std::cos(turn) + t2 * std::sin(turn)) * std::tan(off));
          if (centre.z < 0.02) {
            centre = mirror;
          }
          const double w = 0.03 + 1.2 * std::pow(u(), 3), h = 0.03 + 1.2 * std::pow(u(), 3);
          Vec3 tilt;
          tilt.x = u() - 0.5;
          tilt.y = u() - 0.5;
          tilt.z = u() - 0.5;
          const Vec3 n = normalized(centre + tilt * 0.5);
          Vec3 x = normalized(cross(n, {0.3, 0.5, 0.8}));
          const Vec3 y = cross(n, x) * h;
          x = x * w;
          double truth = 0.0;
          for (size_t i = 0; i < lights.size(); i++) {
            const double d = dot(lights[i], n), t = std::fabs(d) < 1e-9 ? 0.0 : dot(centre, n) / d;
            const Vec3 at = lights[i] * t - centre;
            if (t > 0.0 && std::fabs(dot(at, x)) <= w * w && std::fabs(dot(at, y)) <= h * h) {
              truth += weights[i];
            }
          }
          const double formula =
              polygonIntegral(p, NoV, {centre - x - y, centre + x - y, centre + x + y, centre - x + y});
          worst = std::fmax(worst, std::fabs(formula - truth));
          squares += (formula - truth) * (formula - truth);
          count++;
        }
      }
      printf("F0 %.2f, roughness %.2f: worst %.4f (experiment 1: %.3f), rms %.4f\n", f0, e.roughness, worst, e.worst,
             std::sqrt(squares / count));
      /* The experiment's numbers have three decimals. */
      check(worst <= e.worst * 1.1 + 0.0005, "at most 10% above experiment 1's worst error");
    }
  }
}

} // namespace

int main(int argc, char **argv)
{
  const char *which = argc > 1 ? argv[1] : "";
  const std::vector<Params> table = committed();
  if (failures == 0 && strcmp(which, "fit") == 0) {
    testFit(table);
  }
  else if (failures == 0 && strcmp(which, "errors") == 0) {
    testErrors(table);
  }
  else {
    printf("usage: forgedcc_area_table_tests fit | errors\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
