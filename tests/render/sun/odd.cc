/* Odd worlds and what several maps cost there: no sun, empty, huge numbers, many copies, and the map made again. */

#include "scenes.h"

#include "forgedcc/render/shadow_region.h"
#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace forgedcc::render;

namespace sun_experiment {

namespace {

using Clock = std::chrono::steady_clock;

double since(Clock::time_point start)
{
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

/* 4 maps as the quarters of one of 2048. */
Mode quarters(double coarse)
{
  Mode m = fitted("quarters", ClipTo::Boxes, true, 4, 0.0f, true);
  m.fit.coarse = coarse;
  m.fit.ratio = 1.0;
  m.fit.level = m.fit.within = true;
  return m;
}

Mode four(double coarse = 0.0, uint32_t maps = 4, uint32_t size = 2048)
{
  Mode m = fitted("4 maps", ClipTo::Boxes, true, maps, 0.0f, true, size);
  m.fit.coarse = coarse;
  m.fit.ratio = 1.0;
  return m;
}

} // namespace

void runEdge(Bench &b)
{
  b.size = 512;
  const auto one = [&](const char *name, const RenderWorld &w) {
    FrameOutputs a, c;
    forgedcc::render::RenderCache first(b.device()), second(b.device());
    FrameSettings s = b.settings(today(2048)), t = b.settings(four());
    s.outputs.hdr = t.outputs.hdr = true;
    const coredcc::Status old = b.renderer().render(first, w, s, &a);
    const Clock::time_point start = Clock::now();
    const coredcc::Status now = b.renderer().render(second, w, t, &c);
    const double ms = since(start);
    double most = 0;
    size_t differ = 0, bad = 0;
    for (size_t i = 0; now.ok() && old.ok() && i + 8 <= a.hdr.data.size() && a.hdr.data.size() == c.hdr.data.size(); i += 8) {
      differ += std::memcmp(a.hdr.data.data() + i, c.hdr.data.data() + i, 8) != 0 ? 1 : 0;
      uint16_t h = 0;
      std::memcpy(&h, c.hdr.data.data() + i, 2);
      bad += (h & 0x7c00) == 0x7c00 ? 1 : 0;
    }
    bool finite = true;
    for (uint32_t i = 0; i < c.shadow.maps; i++) {
      finite = finite && c.shadow.matrices[i].finite() && std::isfinite(c.shadow.ends[i]);
      most = std::max(most, c.shadow.texels[i][0]);
    }
    printf("%-44s today: %s; 4 maps: %s, %u maps%s, largest texel %.3g, %zu pixels differ, %zu not finite, %.0f ms\n", name,
           old.ok() ? "ok" : old.message(), now.ok() ? "ok" : now.message(), c.shadow.maps, finite ? "" : " NOT FINITE", most, differ, bad, ms);
    const coredcc::Status e = b.device().takeErrors();
    if (!e.ok()) {
      printf("  device errors: %s\n", e.message());
    }
    fflush(stdout);
  };
  RenderWorld w = makePlaneAndBox(100.0);
  one("a box on a plane", w);
  w.lights.sun.intensity = 0.0f;
  one("a sun without light", w);
  w = makePlaneAndBox(100.0);
  w.lights.sun.shadowed = false;
  one("a sun without shadows", w);
  w.objects.clear();
  w.meshes.clear();
  w.lights.sun.shadowed = true;
  one("nothing in it", w);
  w = makePlaneAndBox(100.0);
  look(&w, double3(0, 0, 5), double3(0, 1, 9));
  one("nothing in view", w);
  w = makePlaneAndBox(100.0);
  for (RenderObject &o : w.objects) {
    o.castsShadows = false;
  }
  one("no object casts", w);
  for (const double far : {1e7, 1e12, 1e18}) {
    w = makePlaneAndBox(100.0);
    RenderObject o = w.objects[1];
    o.id = 9;
    o.world = Mat4d::translation(double3(far, far, 0)) * o.world;
    w.objects.append(o);
    char name[80];
    snprintf(name, sizeof(name), "one more box %.0e m away", far);
    one(name, w);
    w.objects[2].world = Mat4d::translation(double3(0, 0, far));
    snprintf(name, sizeof(name), "one more box %.0e m above", far);
    one(name, w);
    w = makePlaneAndBox(100.0);
    w.objects[0].world = Mat4d::scaling(double3(far / 100, far / 100, 1));
    snprintf(name, sizeof(name), "the plane %.0e m wide", far);
    one(name, w);
    w.camera.farClip = far * 10;
    snprintf(name, sizeof(name), "the same with a far plane as far");
    one(name, w);
  }
  w = makePlaneAndBox(100.0);
  w.objects[1].world = Mat4d::scaling(double3(1e300, 1e300, 1e300));
  one("a box 1e300 m wide", w);
  w = makePlaneAndBox(100.0);
  w.objects[1].world = Mat4d::scaling(double3(1, 1, 0));
  one("a flattened box", w);
  w = makePlaneAndBox(100.0);
  w.camera.nearClip = 1e-6;
  w.camera.farClip = 1e9;
  one("clip planes from 1e-6 to 1e9", w);
  w.camera.projection = Projection::Orthographic;
  w.camera.orthoHeight = 1e-3;
  one("orthographic, 1 mm high", w);
}

void runMany(Bench &b, int repeat)
{
  /* The fit alone, the first time a mesh is seen and after that. */
  for (const double spacing : {1.0, 0.65, 0.35}) {
    TileOptions o;
    o.spacing = spacing;
    o.bumpy = true;
    RenderWorld w = makeTileWorld(o);
    placeCamera(&w, o, View::Bend);
    const ViewMatrices v = viewMatrices(w.camera, 900, 900);
    std::vector<double> first, again;
    for (int i = 0; i < repeat; i++) {
      w.meshes[0].version++;
      Clock::time_point t = Clock::now();
      fitShadow(w, v, 2048, four(8.0).fit);
      first.push_back(since(t));
      t = Clock::now();
      fitShadow(w, v, 2048, four(8.0).fit);
      again.push_back(since(t));
    }
    printf("fit of a mesh of %u triangles: the first time %.1f ms, then %.2f ms\n", w.meshes[0].triangleCount(), median(first), median(again));
  }
  /* A frame after an edit of the mesh, whose groups are made again. */
  for (const double spacing : {1.0, 0.35}) {
    TileOptions o;
    o.spacing = spacing;
    o.bumpy = true;
    RenderWorld w = makeTileWorld(o);
    placeCamera(&w, o, View::Bend);
    std::vector<double> ms[2];
    for (int i = 0; i < 2 * repeat + 2; i++) {
      w.meshes[0].version++;
      const FrameSettings s = b.settings(i % 2 ? quarters(6.0) : today(2048));
      FrameOutputs out;
      const Clock::time_point t = Clock::now();
      b.draw(w, s, &out);
      if (i > 1) {
        ms[i % 2].push_back(since(t));
      }
    }
    printf("a frame after an edit, %u triangles: today %.1f ms, quarters %.1f ms\n", w.meshes[0].triangleCount(), median(ms[0]), median(ms[1]));
  }
  /* The map's texture made again whenever the switch flips: two views in turns, as a sheet or two documents. */
  {
    TileOptions o;
    RenderWorld near = makeTileWorld(o);
    placeCamera(&near, o, View::Bend);
    const Mat4d close = near.camera.world;
    placeCamera(&near, o, View::All);
    const Mat4d far = near.camera.world;
    const auto run = [&](const char *name, const Mode &m, const Mat4d &p, const Mat4d &q) {
      std::vector<double> ms, bundles;
      for (int i = 0; i < 6 * repeat; i++) {
        near.camera.world = i % 2 ? p : q;
        FrameSettings s = b.settings(m);
        FrameOutputs out;
        const Clock::time_point t = Clock::now();
        b.draw(near, s, &out);
        if (i > 3) {
          ms.push_back(since(t));
          bundles.push_back(out.counts.bundlesEncoded);
        }
      }
      printf("%-44s %.1f ms a frame, %.0f bundles encoded\n", name, median(ms), median(bundles));
    };
    run("near and far in turns, today", today(2048), close, far);
    run("near and far in turns, the switch", four(8.0), close, far);
    run("near and far in turns, always 4 maps", four(), close, far);
    run("near and far in turns, the switch, quarters", quarters(8.0), close, far);
    run("near only, the switch, quarters", quarters(8.0), close, close);
    run("near only, the switch", four(8.0), close, close);
    run("far only, the switch", four(8.0), far, far);
  }
  for (const int n : {2500, 10000, 100000, 400000}) {
    RenderWorld w = makeForest(n, true);
    printf("%d trees as copies in %zu clumps, the camera among them: ratio %.1f\n", n, w.placements[0].clumps.size(), ratioOf(w, 900, 900));
    std::vector<Mode> modes{today(2048), four(8.0), four(8.0, 3), four(8.0, 4, 1024), quarters(5.0)};
    modes[1].name = "4 maps, the switch";
    modes[2].name = "3 maps, the switch";
    modes[3].name = "4 of 1024, the switch";
    std::vector<std::vector<double>> frames(modes.size()), fits(modes.size());
    std::vector<uint32_t> casters(modes.size());
    for (int round = -1; round < repeat; round++) {
      for (size_t k = 0; k < modes.size(); k++) {
        const FrameSettings s = b.settings(modes[k]);
        FrameOutputs out;
        b.draw(w, s, &out);
        for (int i = 0; i < 3; i++) {
          const Clock::time_point t = Clock::now();
          b.draw(w, s, &out);
          if (round >= 0) {
            frames[k].push_back(since(t));
          }
        }
        casters[k] = out.counts.castersDrawn;
        const Clock::time_point t = Clock::now();
        fitShadow(w, viewMatrices(w.camera, 900, 900), modes[k].size, modes[k].fit);
        fits[k].push_back(since(t));
      }
    }
    for (size_t k = 0; k < modes.size(); k++) {
      printf("  %-24s %8.1f ms a frame, fit %6.2f ms, %u casters drawn\n", modes[k].name.c_str(), median(frames[k]), median(fits[k]), casters[k]);
    }
    fflush(stdout);
  }
  /* The same trees as copies and as objects: the pictures should agree. */
  b.size = 512;
  Ground g;
  g.world = makeForest(2500, false);
  b.prepareWorld(&g);
  const std::vector<float> objects = b.visibility(g, four());
  RenderWorld copies = makeForest(2500, true);
  FrameSettings s = b.settings(four());
  const std::vector<float> same = visibilityOf(b.radiance(copies, s), g.open, g.sky);
  size_t differ = 0, all = 0;
  for (size_t i = 0; i < same.size(); i++) {
    all += objects[i] >= 0.0f ? 1 : 0;
    differ += objects[i] >= 0.0f && std::fabs(same[i] - objects[i]) > 0.25f ? 1 : 0;
  }
  const Errors e = compare(objects, g.seen.truth, g.seen, g.open, g.sky), f = compare(same, g.seen.truth, g.seen, g.open, g.sky);
  printf("2,500 trees, 4 maps: %zu of %zu pixels differ by over 0.25; objects dark %.2f leak %.2f; copies dark %.2f leak %.2f\n", differ, all,
         e.dark, e.leak, f.dark, f.leak);
}

} // namespace sun_experiment
