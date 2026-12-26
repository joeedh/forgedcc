/* The fixes against each other: errors, moving cameras, thin casters, accumulated frames and the environment's shadows. */

#include "bench.h"

#include "forgedcc/render/lights/light_points.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace forgedcc::render;

namespace sun_experiment {

namespace {

void head(const char *first)
{
  printf("  %-34s %7s %7s %7s %8s  %s\n", "", "dark", "leak", "mean", "visible", first);
}

void line(const std::string &name, const Errors &e, const std::string &more)
{
  printf("  %-34s %7.2f %7.2f %7.2f %8.2f  %s\n", name.c_str(), e.dark, e.leak, e.mean, e.visible, more.c_str());
}

std::string texels(const ShadowView &s)
{
  char t[64];
  if (s.maps == 0) {
    snprintf(t, sizeof(t), "%.3f", s.texelWorld);
    return t;
  }
  std::string all;
  for (uint32_t i = 0; i < s.maps; i++) {
    snprintf(t, sizeof(t), "%s%.3f x %.3f", i ? ", " : "", s.texels[i][0], s.texels[i][1]);
    all += t;
    if (s.maps > 1) {
      snprintf(t, sizeof(t), " to %.0f m", s.ends[i]);
      all += t;
    }
  }
  return all;
}

} // namespace

void runFixes(Bench &b, const std::string &folder)
{
  for (const View view : {View::Bend, View::Down, View::All}) {
    for (const double elevation : {5.0, 10.0, 20.0}) {
      TileOptions o;
      o.elevation = elevation;
      Ground g;
      b.prepare(o, view, false, &g);
      printf("2 km, %s, sun at %.0f degrees\n", view == View::Bend ? "at the bend" : (view == View::Down ? "from above" : "all of it"), elevation);
      head("a texel's sides in m");
      for (const Mode &m : fixes()) {
        FrameOutputs out;
        const std::vector<float> v = visibilityOf(b.radiance(g.world, b.settings(m), m.slope, &out), g.open, g.sky);
        line(m.name, compare(v, g.seen.truth, g.seen, g.open, g.sky), texels(out.shadow));
        if (!folder.empty() && elevation == 10.0) {
          std::string file = m.name;
          std::replace(file.begin(), file.end(), ' ', '_');
          b.picture(folder + "/fix_" + (view == View::Bend ? "bend_" : (view == View::Down ? "down_" : "all_")) + file + ".png", g, v);
        }
      }
      fflush(stdout);
    }
  }
}

void runMoving(Bench &b)
{
  TileOptions o;
  o.poles = true;
  Ground g;
  b.prepare(o, View::Bend, false, &g);
  /* Places in the world, seen by the first frame, whose light shouldn't change while the camera goes past. */
  std::vector<size_t> places;
  for (size_t i = 0; i < g.seen.hit.size(); i += 23) {
    if (g.seen.hit[i] && g.open[i * 3 + 1] - g.sky[i * 3 + 1] > 0.01f) {
      places.push_back(i);
    }
  }
  const Mat4d start = g.world.camera.world;
  constexpr int kSteps = 24;
  printf("%zu places, the camera moves %d times by 0.10 m along the road and turns by 0.1 degrees\n", places.size(), kSteps);
  printf("  %-34s %14s %18s %16s\n", "", "mean change %", "jumps over 0.25 %", "off the GPU's %");
  std::vector<Mode> modes = fixes();
  modes.push_back(fitted("1 map, steady + offset", ClipTo::Triangles, true, 1, 2.0f, true));
  for (const Mode &m : modes) {
    std::vector<double> last(places.size(), -1.0);
    double change = 0, jumps = 0, off = 0;
    for (int step = 0; step <= kSteps; step++) {
      g.world.camera.world = Mat4d::translation(double3(0.08 * step, 0.06 * step, 0.0)) * start *
                             Mat4d::rotation(double3(0, 1, 0), 0.001745 * step);
      FrameSettings s = b.settings(m);
      s.outputs.sunMap = true;
      FrameOutputs out;
      const Image picture = b.radiance(g.world, s, m.slope, &out);
      const ViewMatrices view = viewMatrices(g.world.camera, s.width, s.height);
      const Lookup lookup(out.shadow, out.sunMap, m.size, view.origin);
      std::vector<double> now(places.size());
      eachRow(int(places.size()), [&](int i) {
        now[size_t(i)] = lookup.at(g.seen.point[places[size_t(i)]], g.seen.normal[places[size_t(i)]]);
      });
      if (step == 0) {
        const std::vector<float> v = visibilityOf(picture, g.open, g.sky);
        for (size_t i = 0; i < places.size(); i++) {
          off += std::fabs(now[i] - v[places[i]]) > 0.1 ? 1 : 0;
        }
      }
      else {
        for (size_t i = 0; i < places.size(); i++) {
          change += std::fabs(now[i] - last[i]);
          jumps += std::fabs(now[i] - last[i]) > 0.25 ? 1 : 0;
        }
      }
      last = now;
    }
    const double n = double(places.size()) / 100.0;
    printf("  %-34s %14.3f %18.3f %16.2f\n", m.name.c_str(), change / kSteps / n, jumps / kSteps / n, off / n);
    fflush(stdout);
  }
  g.world.camera.world = start;
}

void runPoles(Bench &b, const std::string &folder)
{
  for (const double elevation : {10.0, 20.0}) {
    TileOptions o;
    o.poles = true;
    o.elevation = elevation;
    Ground g;
    b.prepare(o, View::Bend, false, &g);
    /* A pole is in view when a part of it is in front of the camera and inside the picture. */
    const ViewMatrices view = viewMatrices(g.world.camera, uint32_t(b.size), uint32_t(b.size));
    std::vector<char> inView(g.world.objects.size(), 0);
    for (size_t i = 1; i < inView.size(); i++) {
      for (double z = -4.0; z <= 4.0; z += 0.25) {
        const double3 p = g.world.objects[int(i)].world.point(double3(0, 0, z)) - view.origin;
        const Mat4d &m = view.viewProjection;
        double c[4];
        for (int r = 0; r < 4; r++) {
          c[r] = m.at(r, 0) * p[0] + m.at(r, 1) * p[1] + m.at(r, 2) * p[2] + m.at(r, 3);
        }
        inView[i] = inView[i] || (c[3] > 0.1 && std::fabs(c[0]) < c[3] && std::fabs(c[1]) < c[3]) ? 1 : 0;
      }
    }
    printf("poles 0.15 m thick, sun at %.0f degrees: how dark their shadows on the ground are, 100%% by rays\n", elevation);
    printf("  %-34s %16s %22s\n", "", "poles in view", "poles out of the view");
    for (const Mode &m : fixes()) {
      const std::vector<float> v = b.visibility(g, m);
      double sum[2] = {0, 0};
      int n[2] = {0, 0};
      for (size_t i = 0; i < v.size(); i++) {
        const int by = g.seen.shadedBy[i];
        if (by > 0 && v[i] >= 0.0f && g.seen.truth[i] == 0.0f) {
          const int which = inView[size_t(by)] ? 0 : 1;
          sum[which] += 1.0 - v[i];
          n[which]++;
        }
      }
      printf("  %-34s %14.1f%% %20.1f%%   (%d and %d pixels)\n", m.name.c_str(), 100.0 * sum[0] / std::max(1, n[0]),
             100.0 * sum[1] / std::max(1, n[1]), n[0], n[1]);
      if (!folder.empty() && elevation == 20.0) {
        std::string file = m.name;
        std::replace(file.begin(), file.end(), ' ', '_');
        b.picture(folder + "/poles_" + file + ".png", g, v);
      }
    }
    if (!folder.empty() && elevation == 20.0) {
      b.picture(folder + "/poles_rays.png", g, g.seen.truth);
    }
    fflush(stdout);
  }
}

void runSamples(Bench &b)
{
  constexpr uint32_t kSamples = 16;
  for (const double degrees : {0.53, 5.0}) {
    TileOptions o;
    o.poles = true;
    Ground g;
    b.prepare(o, View::Bend, false, &g);
    g.world.lights.sun.angle = float(degrees * 0.017453292519943295);
    std::vector<float> truth(g.seen.hit.size(), -1.0f);
    eachRow(b.size, [&](int y) {
      for (size_t i = size_t(y) * size_t(b.size); i < size_t(y + 1) * size_t(b.size); i++) {
        if (!g.seen.hit[i]) {
          continue;
        }
        float sum = 0.0f;
        for (uint32_t s = 0; s < kSamples; s++) {
          sum += g.rays->reaches(g.seen.point[i], g.seen.flat[i], sunPlace(g.world.lights.sun, s)) ? 1.0f : 0.0f;
        }
        truth[i] = sum / float(kSamples);
      }
    });
    printf("%u samples, a sun %.2f degrees wide at 10 degrees, with poles\n", kSamples, degrees);
    head("");
    for (const Mode &m : fixes()) {
      FrameSettings s = b.settings(m);
      s.accumulate = kSamples;
      const std::vector<float> v = visibilityOf(b.radiance(g.world, s, m.slope), g.open, g.sky);
      line(m.name, compare(v, truth, g.seen, g.open, g.sky), "");
    }
    fflush(stdout);
  }
}

void runSky(Bench &b)
{
  constexpr uint32_t kSamples = 32;
  TileOptions o;
  o.poles = true;
  Ground g;
  b.prepare(o, View::Bend, false, &g);
  g.world.lights.sun.intensity = 0.0f;
  EnvironmentPoints points;
  points.build(g.world.lights.environment);
  /* The share of a matt surface's light that is left: over the samples' directions, by the cosine. */
  std::vector<float> truth(g.seen.hit.size(), -1.0f);
  eachRow(b.size, [&](int y) {
    for (size_t i = size_t(y) * size_t(b.size); i < size_t(y + 1) * size_t(b.size); i++) {
      if (!g.seen.hit[i]) {
        continue;
      }
      double sum = 0.0, all = 0.0;
      for (uint32_t s = 0; s < kSamples; s++) {
        const double3 to = points.place(s).toward;
        const double cosine = g.seen.normal[i].dot(to);
        if (cosine > 0.0) {
          all += cosine;
          const float3 along(-float(to[0]), -float(to[1]), -float(to[2]));
          sum += g.rays->reaches(g.seen.point[i], g.seen.flat[i], along) ? cosine : 0.0;
        }
      }
      truth[i] = all > 0.0 ? float(sum / all) : -1.0f;
    }
  });
  const Image black(g.sky.size(), 0.0f);
  printf("shadows from an even environment, %u samples, no sun\n", kSamples);
  head("");
  std::vector<Mode> modes{today(2048), today(4096), today(8192)};
  modes.push_back(fitted("clip boxes", ClipTo::Boxes, false, 1, 0.0f));
  modes.push_back(fitted("clip boxes, rect", ClipTo::Boxes, true, 1, 0.0f));
  modes.push_back(fitted("clip triangles, rect", ClipTo::Triangles, true, 1, 0.0f));
  modes.push_back(fitted("clip triangles, rect 8192", ClipTo::Triangles, true, 1, 0.0f, false, 8192));
  for (const Mode &m : modes) {
    FrameSettings s = b.settings(today(2048));
    s.accumulate = kSamples;
    s.environmentShadows = true;
    s.environmentShadowSize = m.size;
    s.environmentFit = m.fit;
    const std::vector<float> v = visibilityOf(b.radiance(g.world, s), g.sky, black);
    line(m.name, compare(v, truth, g.seen, g.sky, black), "");
    fflush(stdout);
  }
}

} // namespace sun_experiment
