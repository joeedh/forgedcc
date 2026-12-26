/* Bounced light with copies (docs/renderer/bounced-light.md, "Copies"), without a GPU.
 *
 *   forgedcc_gather_copies_tests <case>
 *
 * The measure is the same scene with an object for each copy. The cases are listed in cases.h by file. Exits 0 on
 * success, 1 on a failure. */
#include "cases.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace forgedcc::render::gather {

Gathered lightOf(const RenderWorld &world, uint32_t size, const GatherSettings &settings)
{
  LightGatherer gatherer;
  Gathered g;
  CHECK(rtest::checkOk(gatherer.gather(world, settings, size, size, &g), "gathering"));
  CHECK(g.warning.size() == 0);
  return g;
}

Off offBetween(const Gathered &a, const Gathered &b)
{
  Off o;
  std::vector<double> off;
  double sumA = 0.0, sumB = 0.0;
  for (int i = 0; i < int(a.points.size()); i++) {
    if ((a.points[i].triangle < 0) != (b.points[i].triangle < 0)) {
      o.notBoth++;
      continue;
    }
    if (a.points[i].triangle < 0) {
      continue;
    }
    double here = 0.0, there = 0.0, apart = 0.0;
    for (int c = 0; c < 3; c++) {
      here += double(a.light[i][c]);
      there += double(b.light[i][c]);
      apart += std::fabs(double(a.light[i][c]) - double(b.light[i][c]));
    }
    sumA += here;
    sumB += there;
    off.push_back(100.0 * apart / std::fmax(here, 1e-9));
  }
  std::sort(off.begin(), off.end());
  o.points = int(off.size());
  if (o.points > 0) {
    o.median = off[off.size() / 2];
    o.most95 = off[size_t(0.95 * double(off.size() - 1))];
    o.all = 100.0 * (sumB / sumA - 1.0);
  }
  return o;
}

void print(const char *what, const Off &o)
{
  printf("%s: %d points, %d seen in one only; off %.4f%% at the median, %.3f%% at 95%%; all light %+.4f%%\n", what, o.points,
         o.notBoth, o.median, o.most95, o.all);
}

} // namespace forgedcc::render::gather

int main(int argc, char **argv)
{
  using namespace forgedcc::render::gather;
  const struct {
    const char *name;
    void (*run)();
  } cases[] = {
      {"rays", testRays},     {"parents", testParents}, {"thin", testThin},       {"light", testLight},
      {"forest", testForest}, {"paths", testPaths},     {"chance", testChance},   {"threads", testThreads},
      {"kept", testKept},     {"planes", testCutPlanes}, {"limits", testLimits},  {"flat", testFlat},
  };
  for (const auto &c : cases) {
    if (argc == 2 && strcmp(argv[1], c.name) == 0) {
      c.run();
      printf("%s: %s\n", c.name, rtest::failures == 0 ? "passed" : "FAILED");
      return rtest::failures == 0 ? 0 : 1;
    }
  }
  fprintf(stderr, "one case, of:");
  for (const auto &c : cases) {
    fprintf(stderr, " %s", c.name);
  }
  fprintf(stderr, "\n");
  return 2;
}
