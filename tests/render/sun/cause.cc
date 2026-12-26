/* What makes the marks: the map's texels, its bias, or flat triangles with smooth normals. */

#include "bench.h"

#include "forgedcc/render/output/files.h"
#include "forgedcc/render/view.h"

#include <cstdio>

using namespace forgedcc::render;

namespace sun_experiment {

namespace {

void line(const char *name, const Errors &e, const char *more = "")
{
  printf("  %-34s %7.2f %7.2f %7.2f %8.2f  %s\n", name, e.dark, e.leak, e.mean, e.visible, more);
}

/* Truth from the exact ground at every other pixel; the others are left out. */
std::vector<float> only(const std::vector<float> &v, const std::vector<float> &where)
{
  std::vector<float> out = v;
  for (size_t i = 0; i < out.size(); i++) {
    out[i] = where[i] < 0.0f ? -1.0f : out[i];
  }
  return out;
}

} // namespace

void runCause(Bench &b, const std::string &folder)
{
  struct Case {
    const char *name;
    TileOptions o;
    View view;
  };
  std::vector<Case> cases;
  for (const double elevation : {5.0, 10.0, 20.0}) {
    TileOptions o;
    o.elevation = elevation;
    cases.push_back({"2 km", o, View::Bend});
  }
  TileOptions o;
  cases.push_back({"2 km from above", o, View::Down});
  o.bumpy = true;
  o.spacing = 0.65;
  cases.push_back({"2 km, bumpy", o, View::Bend});
  o = TileOptions();
  o.size = 500.0;
  cases.push_back({"500 m, the same triangles", o, View::Bend});
  o = TileOptions();
  o.split = 2;
  cases.push_back({"2 km, triangles halved", o, View::Bend});
  o.split = 4;
  o.size = 500.0;
  cases.push_back({"500 m, triangles quartered", o, View::Bend});
  printf("shares in %% of the pixels that the sun lights without shadows\n");
  printf("  %-34s %7s %7s %7s %8s\n", "", "dark", "leak", "mean", "visible");
  int number = 0;
  for (const Case &c : cases) {
    Ground g;
    b.prepare(c.o, c.view, true, &g);
    printf("%s, sun at %.0f degrees, %u triangles\n", c.name, c.o.elevation, g.world.meshes[0].triangleCount());
    /* (c): the same rays against the exact ground, so no map is in it. */
    line("rays: triangles against exact", compare(only(g.seen.truth, g.seen.exact), g.seen.exact, g.seen, g.open, g.sky));
    for (const uint32_t size : {2048u, 4096u, 8192u, 16384u}) {
      const Mode m = today(size);
      FrameOutputs out;
      const std::vector<float> v = b.visibility(g, m, size == 2048 ? &out : nullptr);
      std::vector<char> dark;
      const Errors e = compare(v, g.seen.truth, g.seen, g.open, g.sky, &dark);
      char more[200] = "";
      if (size == 2048) {
        std::vector<int> count(4, 0);
        const ViewMatrices view = viewMatrices(g.world.camera, uint32_t(b.size), uint32_t(b.size));
        int n = 0;
        for (size_t i = 0; i < dark.size(); i += 7) {
          if (dark[i]) {
            count[size_t(whyDark(*g.rays, out.shadow, out.sunMap, size, -m.slope, view.origin, g.seen.point[i], g.seen.flat[i]))]++;
            n++;
          }
        }
        const double all = n > 0 ? n / 100.0 : 1.0;
        snprintf(more, sizeof(more), "a texel %.2f m; own plane %.0f%%, other's bias %.0f%%, relief %.0f%%, unknown %.0f%% of %d",
                 out.shadow.texelWorld, count[0] / all, count[1] / all, count[2] / all, count[3] / all, n);
      }
      line(m.name.c_str(), e, more);
    }
    for (const float slope : {0.0f, -6.0f, -10.0f, -20.0f}) {
      const Mode m = today(2048, slope);
      char name[64];
      snprintf(name, sizeof(name), "2048, slope bias %.0f", slope);
      line(name, compare(b.visibility(g, m), g.seen.truth, g.seen, g.open, g.sky));
    }
    Mode offset = today(2048);
    offset.fit.normalOffset = 2.0f;
    line("2048 + normal offset", compare(b.visibility(g, offset), g.seen.truth, g.seen, g.open, g.sky));
    if (!folder.empty()) {
      const std::string base = folder + "/cause" + std::to_string(number++);
      b.picture(base + "_today.png", g, b.visibility(g, today(2048)));
      b.picture(base + "_rays.png", g, g.seen.truth);
    }
    fflush(stdout);
  }
}

} // namespace sun_experiment
