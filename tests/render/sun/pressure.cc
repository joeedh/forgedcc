/* The pressure test of docs/plans/2026-12-26-sun-shadows-on-large-objects.md: where the switch is wrong, and what odd scenes do. */

#include "scenes.h"

#include "forgedcc/render/testing/meshes.h"
#include "forgedcc/render/view.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>

using namespace forgedcc::render;

namespace sun_experiment {

namespace {

Mode maps(const char *name, uint32_t n, uint32_t size = 2048, float offset = 0.0f, double ratio = 0.85)
{
  Mode m = fitted(name, ClipTo::Boxes, true, n, offset, true, size);
  m.fit.ratio = ratio;
  return m;
}

std::vector<Mode> candidates()
{
  Mode offset = today(2048);
  offset.name = "today + offset 2";
  offset.fit.normalOffset = 2.0f;
  return {today(2048), offset, maps("4 maps, draft 1", 4), maps("4 of 2048", 4, 2048, 0.0f, 1.0), maps("3 of 2048", 3, 2048, 0.0f, 1.0),
          maps("4 of 1024", 4, 1024, 0.0f, 1.0), maps("4 of 1024 + offset 1", 4, 1024, 1.0f, 1.0),
          maps("1 of 2048", 1)};
}

/* Other places for the maps' ends. */
std::vector<Mode> splits()
{
  std::vector<Mode> all{today(2048)};
  for (const uint32_t n : {4u, 3u}) {
    for (const double ratio : {0.85, 0.95, 0.99, 1.0}) {
      char name[40];
      snprintf(name, sizeof(name), "%u maps, ratio %.2f", n, ratio);
      Mode m = maps(name, n);
      m.fit.ratio = ratio;
      all.push_back(m);
    }
  }
  Mode small = maps("4 of 1024, ratio 0.99", 4, 1024);
  small.fit.ratio = 0.99;
  all.push_back(small);
  return all;
}

/* Pixels in % whose color differs by more than @p limit of 255 between two frames of one view. */
double changed(const std::vector<float> &a, const std::vector<float> &b, const Ground &g, double limit)
{
  const auto srgb = [](double v) { return 255.0 * std::pow(std::clamp(v, 0.0, 1.0), 1.0 / 2.2); };
  int n = 0, all = 0;
  for (size_t i = 0; i < a.size(); i++) {
    if (!g.seen.hit[i]) {
      continue;
    }
    all++;
    if (a[i] >= 0.0f && b[i] >= 0.0f) {
      const double s = g.sky[i * 3 + 1], l = g.open[i * 3 + 1] - s;
      n += std::fabs(srgb(s + l * a[i]) - srgb(s + l * b[i])) > limit ? 1 : 0;
    }
  }
  return 100.0 * n / std::max(1, all);
}

} // namespace

void runSwitch(Bench &b, const std::string &folder, const std::string &only, bool split)
{
  struct Case {
    std::string name;
    std::function<RenderWorld()> make;
    int size = 900;
  };
  std::vector<Case> cases;
  const auto add = [&](const std::string &name, std::function<RenderWorld()> make, int size = 900) {
    cases.push_back({name, std::move(make), size});
  };
  for (const double ground : {0.0, 40.0, 400.0}) {
    for (const double off : {3.0, 1.0, 0.3}) {
      char name[120];
      snprintf(name, sizeof(name), "room, ground %.0f m, %.1f m from a wall", ground, off);
      add(name, [=] {
        RenderWorld w = makeRoom(ground);
        look(&w, double3(-4.0, 4.0 - off, 1.6), double3(1.0, 1.0 - 0.5 * off, 0.4));
        return w;
      });
    }
  }
  for (const double size : {20.0, 100.0, 1000.0, 10000.0, 100000.0}) {
    char name[120];
    snprintf(name, sizeof(name), "box of 1 m on a plane of %.0f m", size);
    add(name, [=] { return makePlaneAndBox(size); });
  }
  const auto tile = [](double size, double elevation, double height, double fov) {
    TileOptions o;
    o.size = size;
    o.elevation = elevation;
    o.poles = true;
    RenderWorld w = makeTileWorld(o);
    placeCamera(&w, o, View::Bend);
    const double3 at(100.0, 40.0, groundHeight(o, 100.0, 40.0));
    look(&w, at + double3(-0.6, -0.5, 1.0) * height, at, fov);
    w.camera.nearClip = 0.1;
    w.camera.farClip = 8000.0;
    return w;
  };
  for (const double elevation : {5.0, 10.0}) {
    for (const double size : {500.0, 2000.0}) {
      for (const double height : {30.0, 100.0, 300.0, 1000.0}) {
        char name[120];
        snprintf(name, sizeof(name), "tile %.0f m, sun %.0f, from %.0f m", size, elevation, height);
        add(name, [=] { return tile(size, elevation, height, 0.8); });
      }
    }
  }
  for (const double fov : {0.02, 0.1, 2.2, 2.9}) {
    char name[120];
    snprintf(name, sizeof(name), "tile 2000 m, sun 10, from %.0f m, fov %.2f", fov < 1 ? 300.0 : 30.0, fov);
    add(name, [=] { return tile(2000.0, 10.0, fov < 1 ? 300.0 : 30.0, fov); });
  }
  for (const int size : {256, 2048, 4096}) {
    add("tile 2000 m, sun 10, from 300 m, " + std::to_string(size) + " px", [=] { return tile(2000.0, 10.0, 300.0, 0.8); }, size);
    add("box on a plane of 100 m, " + std::to_string(size) + " px", [=] { return makePlaneAndBox(100.0); }, size);
  }
  for (const double elevation : {2.0, 5.0, 25.0}) {
    for (const bool one : {true, false}) {
      add(std::string("city, ") + (one ? "one mesh" : "an object each") + ", sun " + std::to_string(int(elevation)), [=] {
        RenderWorld w = makeCity(one);
        setSun(&w, elevation, 60.0);
        return w;
      });
    }
    add("towers behind the camera, sun " + std::to_string(int(elevation) == 25 ? 3 : int(elevation)), [=] {
      RenderWorld w = makeTowers();
      setSun(&w, elevation == 25.0 ? 3.0 : elevation, 90.0);
      return w;
    });
    add("ridge before the sun, sun " + std::to_string(int(elevation) == 25 ? 8 : int(elevation)), [=] {
      RenderWorld w = makeRidge();
      setSun(&w, elevation == 25.0 ? 8.0 : elevation, 90.0);
      return w;
    });
  }
  for (const double elevation : {60.0, 80.0}) {
    add("tower of 100 m from above its roof, sun " + std::to_string(int(elevation)), [=] {
      RenderWorld w = makePlaneAndBox(400.0);
      w.objects[1].world = Mat4d::translation(double3(0, 0, 50)) * Mat4d::scaling(double3(20, 20, 100));
      look(&w, double3(-18, -22, 125), double3(4, 4, 80));
      setSun(&w, elevation, 200.0);
      return w;
    });
  }
  for (const double off : {0.3, 0.1}) {
    char name[120];
    snprintf(name, sizeof(name), "room, ground 0 m, along a wall %.1f m away", off);
    add(name, [=] {
      RenderWorld w = makeRoom(0.0);
      look(&w, double3(4.0, 4.0 - off, 1.6), double3(-4.0, 3.6 - off, 0.8));
      return w;
    });
  }
  for (const double height : {15.0, 150.0, 1500.0}) {
    add("orthographic, tile 2000 m, " + std::to_string(int(height)) + " m high", [=] {
      RenderWorld w = tile(2000.0, 10.0, 300.0, 0.8);
      w.camera.projection = Projection::Orthographic;
      w.camera.orthoHeight = height;
      return w;
    });
  }
  add("tile and camera moved by 10,000 km", [=] {
    RenderWorld w = tile(2000.0, 10.0, 30.0, 0.8);
    const Mat4d away = Mat4d::translation(double3(1e7, -1e7, 0));
    for (RenderObject &o : w.objects) {
      o.world = away * o.world;
    }
    w.camera.world = away * w.camera.world;
    return w;
  });
  const int size = b.size;
  int number = 0;
  for (const Case &c : cases) {
    if (c.name.find(only) == std::string::npos) {
      continue;
    }
    b.size = c.size;
    Ground g;
    g.world = c.make();
    b.prepareWorld(&g);
    printf("%s: ratio %.2f\n", c.name.c_str(), ratioOf(g.world, uint32_t(b.size), uint32_t(b.size)));
    std::vector<float> first;
    std::string texel;
    for (const Mode &m : split ? splits() : candidates()) {
      const std::vector<float> v = b.visibility(g, m);
      const Errors e = compare(v, g.seen.truth, g.seen, g.open, g.sky);
      if (first.empty()) {
        first = v;
      }
      printf("  %-24s dark %6.2f  leak %6.2f  mean %6.2f  visible %6.2f  unlike today %6.2f\n", m.name.c_str(), e.dark, e.leak, e.mean,
             e.visible, changed(v, first, g, 5.0));
      if (!folder.empty() && (m.name == "4 of 1024" || m.name == "today, 2048")) {
        b.picture(folder + "/case" + std::to_string(number) + (m.name == "4 of 1024" ? "_4maps.png" : "_today.png"), g, v);
      }
    }
    if (!folder.empty()) {
      b.picture(folder + "/case" + std::to_string(number) + "_rays.png", g, g.seen.truth);
    }
    number++;
    fflush(stdout);
  }
  b.size = size;
}

/* Today's errors and those of 4 maps over many places, by what a switch could look at. */
void runGrid(Bench &b)
{
  const int size = b.size;
  b.size = 700;
  printf("%-34s %8s %8s | %6s %6s %6s | %6s %6s %6s\n", "", "ratio", "level", "dark", "leak", "seen", "dark", "leak", "seen");
  const auto one = [&](const std::string &name, RenderWorld w) {
    Ground g;
    g.world = std::move(w);
    b.prepareWorld(&g);
    const double ratio = ratioOf(g.world, uint32_t(b.size), uint32_t(b.size));
    const Errors e = compare(b.visibility(g, today(2048)), g.seen.truth, g.seen, g.open, g.sky);
    const Errors f = compare(b.visibility(g, maps("", 4, 1024, 0.0f, 1.0)), g.seen.truth, g.seen, g.open, g.sky);
    const float3 d = g.world.lights.sun.direction;
    printf("%-34s %8.2f %8.2f | %6.2f %6.2f %6.2f | %6.2f %6.2f %6.2f\n", name.c_str(), ratio,
           ratio * std::sqrt(d.dot(d)) / std::fabs(d[2]), e.dark, e.leak, e.visible, f.dark, f.leak, f.visible);
    fflush(stdout);
  };
  for (const double elevation : {3.0, 5.0, 10.0, 20.0, 40.0, 60.0}) {
    for (const double tileSize : {100.0, 300.0, 1000.0}) {
      TileOptions o;
      o.size = tileSize;
      o.elevation = elevation;
      const RenderWorld w = makeTileWorld(o);
      for (const double far : {0.1, 0.4, 1.5}) {
        RenderWorld v = w;
        placeCamera(&v, o, View::Bend);
        const double x = std::fmin(tileSize / 4, 100.0), y = roadCentre(x);
        const double3 at(x, y, groundHeight(o, x, y));
        look(&v, at + double3(-0.6, -0.5, 1.0) * (far * tileSize), at);
        char name[80];
        snprintf(name, sizeof(name), "sun %2.0f, tile %4.0f m, from %4.0f m", elevation, tileSize, far * tileSize);
        one(name, std::move(v));
      }
    }
    for (const double ground : {0.0, 15.0, 40.0}) {
      RenderWorld v = makeRoom(ground);
      look(&v, double3(-4.0, 1.0, 1.6), double3(1.0, -0.5, 0.4));
      setSun(&v, elevation, -70.0);
      char name[80];
      snprintf(name, sizeof(name), "sun %2.0f, room, ground %2.0f m", elevation, ground);
      one(name, std::move(v));
    }
    for (const double plane : {5.0, 20.0, 60.0}) {
      RenderWorld v = makePlaneAndBox(plane);
      setSun(&v, elevation, 200.0);
      char name[80];
      snprintf(name, sizeof(name), "sun %2.0f, box, plane %2.0f m", elevation, plane);
      one(name, std::move(v));
    }
  }
  b.size = size;
}

namespace {

/* The lookup through one map, chosen or the first that holds the point: 9 taps of 4 texels. */
struct Read {
  double visible = 1.0;
  int map = 0;
  bool inside = true;
};

Read readMap(const ShadowView &s, const forgedcc::gpu::Readback &map, uint32_t size, const double3 &rel, int force = -1)
{
  Read r;
  const int count = std::max(1, int(s.maps));
  for (int i = force < 0 ? 0 : force; i < count; i++) {
    const double3 p = (s.maps > 0 ? s.matrices[i] : s.viewProjection).point(rel);
    r.map = i;
    r.inside = std::fabs(p[0]) < 1.0 - 6.0 / size && std::fabs(p[1]) < 1.0 - 6.0 / size && p[2] >= 0.0;
    if (r.inside || force >= 0) {
      break;
    }
  }
  const double3 p = (s.maps > 0 ? s.matrices[r.map] : s.viewProjection).point(rel);
  const double u = (p[0] * 0.5 + 0.5) * size - 0.5, v = (0.5 - p[1] * 0.5) * size - 0.5;
  const int left = (r.map % 2) * int(size), top = (r.map / 2) * int(size);
  const auto lit = [&](int x, int y) {
    x = std::clamp(x, 0, int(size) - 1) + left;
    y = std::clamp(y, 0, int(size) - 1) + top;
    float d = 0.0f;
    std::memcpy(&d, map.data.data() + (size_t(y) * map.width + size_t(x)) * 4, 4);
    return float(p[2]) >= d ? 1.0 : 0.0;
  };
  const int x0 = int(std::floor(u)), y0 = int(std::floor(v));
  const double fx = u - x0, fy = v - y0;
  double sum = 0.0;
  for (int j = -1; j <= 1; j++) {
    for (int i = -1; i <= 1; i++) {
      sum += (1 - fy) * ((1 - fx) * lit(x0 + i, y0 + j) + fx * lit(x0 + i + 1, y0 + j)) +
             fy * ((1 - fx) * lit(x0 + i, y0 + j + 1) + fx * lit(x0 + i + 1, y0 + j + 1));
    }
  }
  r.visible = sum / 9.0;
  return r;
}

/* A camera's way, and how the light at fixed places changes from each step to the next, seen in both. */
void fly(Bench &b, const char *name, RenderWorld &world, int steps, const std::function<Mat4d(int)> &camera,
         const std::vector<Mode> &modes)
{
  const Rays rays(world);
  const double3 to(-world.lights.sun.direction[0], -world.lights.sun.direction[1], -world.lights.sun.direction[2]);
  constexpr int kAcross = 180;
  std::vector<std::vector<double3>> places(static_cast<size_t>(steps));
  TileOptions unused;
  int on = 0, flips = 0;
  bool was = false;
  double lowest = 1e30, highest = 0.0;
  for (int step = 0; step <= steps; step++) {
    world.camera.world = camera(step);
    const double ratio = ratioOf(world, uint32_t(b.size), uint32_t(b.size));
    lowest = std::min(lowest, ratio);
    highest = std::max(highest, ratio);
    const bool now = ratio > 8.0;
    on += now ? 1 : 0;
    flips += step > 0 && now != was ? 1 : 0;
    was = now;
    if (step == steps) {
      break;
    }
    Seen seen;
    rays.see(unused, kAcross, kAcross, false, &seen);
    RenderCamera next = world.camera;
    next.world = camera(step + 1);
    const ViewMatrices v = viewMatrices(next, uint32_t(b.size), uint32_t(b.size));
    for (size_t i = 0; i < seen.hit.size(); i++) {
      const double3 p = seen.point[i] - v.origin;
      const Mat4d &m = v.viewProjection;
      double c[4];
      for (int r = 0; r < 4; r++) {
        c[r] = m.at(r, 0) * p[0] + m.at(r, 1) * p[1] + m.at(r, 2) * p[2] + m.at(r, 3);
      }
      if (seen.hit[i] && seen.flat[i].dot(to) > 0.0 && c[3] > 0.1 && std::fabs(c[0]) < c[3] && std::fabs(c[1]) < c[3]) {
        places[size_t(step)].push_back(seen.point[i]);
      }
    }
  }
  printf("%s: %d steps; ratio %.1f to %.1f, the switch on in %d and flipping %d times\n", name, steps, lowest, highest, on, flips);
  printf("  %-22s %10s %12s | %8s %12s %12s | %12s\n", "", "mean %", "jumps %", "refits", "mean then %", "quiet mean %", "worst jumps %");
  for (const Mode &m : modes) {
    ShadowView last;
    std::vector<double> before;
    double sum = 0, jumps = 0, refitSum = 0, quietSum = 0, worst = 0;
    int refits = 0;
    double3 lastOrigin;
    forgedcc::gpu::Readback lastMap;
    for (int step = 0; step <= steps; step++) {
      world.camera.world = camera(step);
      FrameSettings s = b.settings(m);
      s.outputs.sunMap = true;
      FrameOutputs out;
      b.draw(world, s, &out);
      const double3 origin = viewMatrices(world.camera, s.width, s.height).origin;
      if (step > 0) {
        const std::vector<double3> &at = places[size_t(step - 1)];
        std::vector<double> difference(at.size());
        eachRow(int(at.size()), [&](int i) {
          const double was = readMap(last, lastMap, m.size, at[size_t(i)] - lastOrigin).visible;
          difference[size_t(i)] = std::fabs(was - readMap(out.shadow, out.sunMap, m.size, at[size_t(i)] - origin).visible);
        });
        double mean = 0, big = 0;
        for (const double d : difference) {
          mean += d;
          big += d > 0.25 ? 1 : 0;
        }
        const double n = std::max<size_t>(1, at.size()) / 100.0;
        bool refit = false;
        for (uint32_t i = 0; i < std::max(1u, out.shadow.maps); i++) {
          refit = refit || std::fabs(out.shadow.texels[i][0] - last.texels[i][0]) > 1e-9 ||
                  std::fabs(out.shadow.texels[i][1] - last.texels[i][1]) > 1e-9;
        }
        refits += refit ? 1 : 0;
        (refit ? refitSum : quietSum) += mean / n;
        sum += mean / n;
        jumps += big / n;
        worst = std::max(worst, big / n);
      }
      last = out.shadow;
      lastOrigin = origin;
      lastMap = out.sunMap;
    }
    printf("  %-22s %10.3f %12.3f | %8d %12.3f %12.3f | %12.2f\n", m.name.c_str(), sum / steps, jumps / steps, refits,
           refitSum / std::max(1, refits), quietSum / std::max(1, steps - refits), worst);
    fflush(stdout);
  }
}

} // namespace

void runFlight(Bench &b)
{
  b.size = 512;
  const std::vector<Mode> modes{today(2048), maps("4 maps, draft 1", 4), maps("4 of 2048", 4, 2048, 0.0f, 1.0), maps("4 of 1024", 4, 1024, 0.0f, 1.0),
                                maps("3 of 2048", 3, 2048, 0.0f, 1.0)};
  TileOptions o;
  o.poles = true;
  RenderWorld tile = makeTileWorld(o);
  placeCamera(&tile, o, View::Bend);
  const auto along = [&](double x, double up) {
    const double3 eye(x, roadCentre(x), groundHeight(o, x, roadCentre(x)) + up);
    return lookAt(eye, double3(x + 54, roadCentre(x + 54), groundHeight(o, x + 54, roadCentre(x + 54)) + 0.5), double3(0, 0, 1));
  };
  fly(b, "300 m along the road, 2 m a step", tile, 150, [&](int i) { return along(-100 + 2.0 * i, 4.0); }, modes);
  const double3 eye(58, roadCentre(58), groundHeight(o, 58, roadCentre(58)) + 4.0);
  fly(b, "a whole turn, 3 degrees a step", tile, 120, [&](int i) {
    const double a = i * 0.05235987755982989;
    return lookAt(eye, eye + double3(std::cos(a), std::sin(a), -0.1), double3(0, 0, 1));
  }, modes);
  fly(b, "down from 1500 m to 5 m", tile, 100, [&](int i) {
    const double h = 1500.0 * std::pow(5.0 / 1500.0, i / 100.0);
    const double3 at(100.0, 40.0, groundHeight(o, 100.0, 40.0));
    return lookAt(at + double3(-0.6, -0.5, 1.0) * h, at, double3(0, 0, 1));
  }, {today(2048), maps("4 of 2048", 4, 2048, 0.0f, 1.0), maps("4 of 1024", 4, 1024, 0.0f, 1.0)});
  RenderWorld city = makeCity(false);
  fly(b, "200 m through the city, 2 m a step", city, 100, [&](int i) {
    const double3 e(0.5, -100 + 2.0 * i, 1.7);
    return lookAt(e, e + double3(-0.2, 1.0, 0.05), double3(0, 0, 1));
  }, modes);
  RenderWorld room = makeRoom(40.0);
  fly(b, "9 m through the room", room, 90, [&](int i) {
    const double3 e(-4.6 + 0.1 * i, 2.0 + 1.6 * std::sin(i / 7.5), 1.6);
    return lookAt(e, e + double3(1.0, -0.6 + std::sin(i / 10.0), -0.4), double3(0, 0, 1));
  }, {today(2048), maps("4 of 2048", 4, 2048, 0.0f, 1.0), maps("4 of 1024", 4, 1024, 0.0f, 1.0)});
}

/* The borders between maps, and the flip of the switch. */
void runBorders(Bench &b)
{
  const auto borders = [&](const char *name, RenderWorld w) {
    Ground g;
    g.world = std::move(w);
    b.prepareWorld(&g);
    printf("%s\n", name);
    for (const Mode &m : {maps("draft 1", 4), maps("4 of 2048", 4, 2048, 0.0f, 1.0), maps("4 of 1024", 4, 1024, 0.0f, 1.0),
                          maps("3 of 2048", 3, 2048, 0.0f, 1.0)}) {
      FrameOutputs out;
      const std::vector<float> v = b.visibility(g, m, &out);
      const double3 origin = viewMatrices(g.world.camera, uint32_t(b.size), uint32_t(b.size)).origin;
      std::vector<Read> reads(v.size());
      for (size_t i = 0; i < v.size(); i++) {
        if (v[i] >= 0.0f) {
          reads[i] = readMap(out.shadow, out.sunMap, m.size, g.seen.point[i] - origin);
        }
      }
      int count = 0, differs = 0, jumps = 0, outside = 0;
      int shares[4] = {0, 0, 0, 0};
      for (int y = 0; y + 1 < b.size; y++) {
        for (int x = 0; x + 1 < b.size; x++) {
          const size_t i = size_t(y) * size_t(b.size) + size_t(x);
          if (v[i] < 0.0f) {
            continue;
          }
          shares[reads[i].map]++;
          outside += reads[i].inside ? 0 : 1;
          for (const size_t j : {i + 1, i + size_t(b.size)}) {
            if (v[j] < 0.0f || reads[j].map == reads[i].map) {
              continue;
            }
            const size_t near = reads[i].map < reads[j].map ? i : j;
            const Read other = readMap(out.shadow, out.sunMap, m.size, g.seen.point[near] - origin, std::max(reads[i].map, reads[j].map));
            if (!other.inside) {
              continue;
            }
            const double d = std::fabs(other.visible - reads[near].visible);
            count++;
            differs += d > 0.1 ? 1 : 0;
            jumps += d > 0.25 ? 1 : 0;
          }
        }
      }
      const double all = std::max(1, shares[0] + shares[1] + shares[2] + shares[3]) / 100.0;
      printf("  %-12s border pixels %5d, off by over 0.1: %5.1f%%, over 0.25: %5.1f%%; outside every map %d; pixels by map %.0f %.0f %.0f %.0f%%; texels",
             m.name.c_str(), count, 100.0 * differs / std::max(1, count), 100.0 * jumps / std::max(1, count), outside, shares[0] / all,
             shares[1] / all, shares[2] / all, shares[3] / all);
      for (uint32_t i = 0; i < out.shadow.maps; i++) {
        printf(" %.3fx%.3f to %.0f", out.shadow.texels[i][0], out.shadow.texels[i][1], out.shadow.ends[i]);
      }
      printf("\n");
      fflush(stdout);
    }
  };
  TileOptions o;
  o.poles = true;
  RenderWorld w = makeTileWorld(o);
  placeCamera(&w, o, View::Bend);
  borders("the bend, poles", w);
  o.elevation = 5.0;
  w = makeTileWorld(o);
  placeCamera(&w, o, View::Bend);
  borders("the bend, poles, sun at 5", w);
  borders("city, one mesh", makeCity(true));
  borders("forest of 2,500 trees", makeForest(2500, false));
  borders("ridge", makeRidge());

  printf("the flip: the same view with today's map and with 4, pixels in %% off by over 5 and over 25 of 255\n");
  for (const double elevation : {5.0, 10.0, 25.0, 50.0}) {
    for (const double size : {500.0, 2000.0}) {
      TileOptions t;
      t.poles = true;
      t.size = size;
      t.elevation = elevation;
      Ground g;
      g.world = makeTileWorld(t);
      placeCamera(&g.world, t, View::Bend);
      const double3 at(100.0, 40.0, groundHeight(t, 100.0, 40.0));
      /* Where the texel on level ground is 6 pixels. */
      const double limit = 6.0 * std::sin(elevation * 0.017453292519943295);
      double low = 1.0, high = 3000.0;
      for (int i = 0; i < 30; i++) {
        const double h = std::sqrt(low * high);
        look(&g.world, at + double3(-0.6, -0.5, 1.0) * h, at);
        (ratioOf(g.world, uint32_t(b.size), uint32_t(b.size)) > limit ? low : high) = h;
      }
      b.prepareWorld(&g);
      const std::vector<float> a = b.visibility(g, today(2048)), c = b.visibility(g, maps("", 4, 1024, 0.0f, 1.0));
      const Errors e = compare(a, g.seen.truth, g.seen, g.open, g.sky), f = compare(c, g.seen.truth, g.seen, g.open, g.sky);
      printf("  tile %4.0f m, sun %2.0f: at %4.0f m; changed %5.2f, strongly %5.2f; visible errors today %5.2f, 4 maps %5.2f\n", size, elevation,
             low, changed(a, c, g, 5.0), changed(a, c, g, 25.0), e.visible, f.visible);
      fflush(stdout);
    }
  }
}

} // namespace sun_experiment
