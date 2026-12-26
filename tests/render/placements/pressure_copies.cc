/* Tries to prove docs/plans/2026-12-26-copies-in-bounced-light.md wrong (its section 8). Run by hand: reported, not judged.
 *
 *   forgedcc_pressure_copies centre | glow | flat | parents | million <copies> <objects> | mistakes | cut |
 *                            cutheavy <copies> <triangles> | glowlist <copies> | meshes <count> <triangles> | thin | bytes */
#define main times_main
#include "gathered_copies_times.cc"
#undef main

#include "forgedcc/host/render/cut.h"
#include "forgedcc/host/render/settings.h"

#include <psapi.h>
#undef near
#undef far

namespace {

struct Off {
  int points = 0, notBoth = 0;
  double median = 0.0, most95 = 0.0, all = 0.0, max = 0.0;
};

/* Light of two gatherings of one picture, in %. */
Off offBetween(const Gathered &x, const Gathered &y)
{
  Off o;
  std::vector<double> off;
  double sumX = 0.0, sumY = 0.0;
  for (int i = 0; i < int(x.points.size()); i++) {
    if ((x.points[i].triangle < 0) != (y.points[i].triangle < 0)) {
      o.notBoth++;
      continue;
    }
    if (x.points[i].triangle < 0) {
      continue;
    }
    double lx = 0.0, ly = 0.0, d = 0.0;
    for (int c = 0; c < 3; c++) {
      lx += double(x.light[i][c]);
      ly += double(y.light[i][c]);
      d += std::fabs(double(x.light[i][c]) - double(y.light[i][c]));
    }
    sumX += lx;
    sumY += ly;
    off.push_back(100.0 * d / std::fmax(lx, 1e-9));
  }
  std::sort(off.begin(), off.end());
  o.points = int(off.size());
  if (o.points > 0) {
    o.median = off[off.size() / 2];
    o.most95 = off[size_t(0.95 * double(off.size() - 1))];
    o.max = off.back();
    o.all = 100.0 * (sumY / sumX - 1.0);
  }
  return o;
}

void say(const char *what, const Off &o)
{
  printf("%-64s %6d points, %3d in one only; off %.4f%% median, %.3f%% at 95%%, %.1f%% most; all light %+.4f%%\n", what, o.points, o.notBoth,
         o.median, o.most95, o.max, o.all);
  fflush(stdout);
}

Gathered lightOf(const RenderWorld &w, uint32_t size, GatherSettings s = GatherSettings())
{
  s.copies.tight = 32;
  LightGatherer gatherer;
  Gathered g;
  const coredcc::Status st = gatherer.gather(w, s, size, size, &g);
  if (!st.ok() || g.warning.size() > 0) {
    printf("NOT GATHERED: %s %s\n", st.toString().c_str(), g.warning.c_str());
  }
  return g;
}

RenderWorld moved(RenderWorld w, const double3 &by)
{
  for (RenderObject &o : w.objects) {
    o.world = Mat4d::translation(by) * o.world;
  }
  w.camera.world = Mat4d::translation(by) * w.camera.world;
  return w;
}

/* ---- The scene's centre ---- */
int centre()
{
  Asked a;
  a.kind = "forest";
  a.copies = 400;
  a.triangles = 1000;
  const std::unique_ptr<Model> model = makeModel(a);
  const double3 by(3.7, -2.1, 0.4);
  const RenderWorld flat = moved(model->world(false, 1), by), shared = moved(model->world(true, 1), by);
  for (const uint32_t size : {128u, 256u, 512u}) {
    printf("forest of 400 x 1000, moved by (3.7, -2.1, 0.4), %u x %u\n", size, size);
    pressure.centre = 0;
    const Gathered objects = lightOf(flat, size), exact = lightOf(shared, size);
    pressure.centre = 1;
    const Gathered rounded = lightOf(shared, size);
    pressure.centre = 2;
    const Gathered roundedExactOffset = lightOf(shared, size);
    pressure.centre = 1 | 8;
    const Gathered objectsRounded = lightOf(flat, size);
    printf("  centres: exact (%.4g %.4g %.4g), rounded (%.4g %.4g %.4g)\n", exact.centre[0], exact.centre[1], exact.centre[2], rounded.centre[0],
           rounded.centre[1], rounded.centre[2]);
    say("  objects and copies, both with the exact centre", offBetween(objects, exact));
    say("  objects (exact) and copies (rounded): the plan as written", offBetween(objects, rounded));
    say("  objects and copies, both rounded", offBetween(objectsRounded, rounded));
    say("  copies: rounded offset and exact offset", offBetween(rounded, roundedExactOffset));

    /* One tree at the edge, out of the picture, moves out: a little, and over a border of the grid. */
    for (const int way : {0, 1}) {
      pressure.centre = way;
      for (const double out : {0.05, 40.0}) {
        RenderWorld w = shared;
        CopyModel lone;
        lone.addMesh(testing::makeBox(5000, float3(0.01f, 0.01f, 0.01f)), {material(float3(0.5f, 0.5f, 0.5f), 0.0f, 0.8f)});
        lone.add(0, Mat4d::translation(double3(45.0 + out, 0.0, -0.5)));
        addCopies(&w, lone, 900, Mat4d());
        RenderWorld at = shared;
        CopyModel start = lone;
        start.copies[0].at = Mat4d::translation(double3(45.0, 0.0, -0.5));
        addCopies(&at, start, 900, Mat4d());
        const Gathered g0 = lightOf(at, size), g1 = lightOf(w, size);
        char text[160];
        snprintf(text, sizeof(text), "  %s: a far speck moved by %g m, centre by %.3g", way == 0 ? "exact" : "rounded", out,
                 (g1.centre - g0.centre).length());
        say(text, offBetween(g0, g1));
      }
    }
  }
  pressure.centre = 0;
  return 0;
}

/* ---- A scene with everything that section 5 asks for ---- */
struct Mixed {
  CopyModel plain, lamps, unshadowed;
  RenderWorld ground;
};

RenderMesh inTwoParts(RenderMesh m)
{
  const uint32_t half = m.triangleCount() / 2 * 3;
  m.parts.append({0, half});
  m.parts.append({half, uint32_t(m.indices.size()) - half});
  return m;
}

Mixed mixed(float radiance, int lamps = 40, int stones = 300)
{
  Mixed m;
  Random random(11);
  const RenderMaterial red = material(float3(0.7f, 0.15f, 0.1f), 0.0f, 0.8f), white = material(float3(0.8f, 0.8f, 0.75f), 0.0f, 0.8f),
                       green = material(float3(0.15f, 0.5f, 0.2f), 0.0f, 0.8f);
  RenderMaterial glow = white;
  glow.emission = float3(radiance, 0.8f * radiance, 0.5f * radiance);
  m.plain.addMesh(inTwoParts(testing::makeUvSphere(100, 0.7f, 16, 9)), {red, white});
  m.plain.addMesh(testing::makeBox(101, float3(0.5f, 0.4f, 0.7f)), {green});
  m.lamps.addMesh(inTwoParts(testing::makeBox(102, float3(0.15f, 0.15f, 0.1f))), {glow, white});
  m.unshadowed.addMesh(testing::makeBox(103, float3(0.4f, 0.4f, 0.4f)), {red});
  const auto place = [&](int i, double low, double high) {
    const double x = 20.0 * random.next() - 10.0, y = 20.0 * random.next() - 10.0, z = low + (high - low) * random.next();
    const double3 axis(random.next() - 0.5, random.next() - 0.5, random.next() - 0.5);
    return Mat4d::translation(double3(x, y, z)) * Mat4d::rotation(axis, 6.0 * random.next()) *
           Mat4d::scaling(double3((i % 3 == 0 ? -1.0 : 1.0) * (0.4 + random.next()), 0.4 + random.next(), 0.4 + random.next()));
  };
  for (int i = 0; i < stones; i++) {
    m.plain.add(i % 2, place(i, 0.2, 2.0));
  }
  for (int i = 0; i < lamps; i++) {
    m.lamps.add(0, place(i, 1.5, 3.0));
  }
  for (int i = 0; i < 40; i++) {
    m.unshadowed.add(0, place(i, 0.2, 2.0));
  }
  RenderWorld &w = m.ground;
  w.meshes.append(testing::makePlane(1, 14, 14));
  w.objects.append(rtest::object(1, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.9f));
  w.lights.sun.direction = float3(0.5f, 0.45f, -0.7f);
  w.lights.sun.intensity = 1.0f;
  w.lights.environment.color = float3(0.2f, 0.25f, 0.3f);
  w.camera.world = lookAt(double3(-5.0, -16.0, 10.0), double3(0, 0, 0.5), double3(0, 0, 1));
  w.camera.fovY = 0.9;
  return m;
}

RenderWorld worldOf(const Mixed &m, bool shared, const Mat4d &parent = Mat4d())
{
  RenderWorld w = m.ground;
  const CopyModel *lists[3] = {&m.plain, &m.lamps, &m.unshadowed};
  for (int k = 0; k < 3; k++) {
    const int from = int(w.objects.size());
    if (shared) {
      addCopies(&w, *lists[k], uint32_t(10 + k), parent);
    }
    else {
      addObjects(&w, *lists[k], uint32_t(10000 * (k + 1)), parent);
    }
    for (int i = from; k == 2 && i < int(w.objects.size()); i++) {
      w.objects[i].castsShadows = false;
    }
  }
  return w;
}

/* Rays through a scene of objects and one of copies, about a camera's view of the box. In shares of all rays that hit. */
struct RaySums {
  int64_t hits = 0, one = 0, apart = 0, side = 0, normal = 0, smooth = 0, color = 0, front = 0, blocked = 0, emptyWrong = 0;
};

RaySums rays(const RenderWorld &flat, const RenderWorld &shared, int count, const char *what, double nearly = 20.0)
{
  LightGatherer a, b;
  Gathered g;
  GatherSettings s;
  s.copies.tight = 32;
  if (!a.gather(flat, s, 32, 32, &g).ok() || !b.gather(shared, s, 32, 32, &g).ok()) {
    printf("%s: NOT GATHERED\n", what);
    return {};
  }
  const MeshIndex fm(flat), sm(shared);
  const EnvironmentPoints none;
  const Scene f(flat, fm, a.tree(), none), c(shared, sm, b.tree(), none, &b.copies());
  const Bounds3d box = flat.bounds();
  const double size = (box.max - box.min).length(), close = nearly * f.offset();
  litestl::util::Vector<RaySums> parts;
  parts.resize(200);
  inChunks(count, count / 200, 8, [&](int first, int last) {
    RaySums &sum = parts[first / (count / 200)];
    for (int i = first; i < last; i++) {
      Random random(uint64_t(i) + 99);
      double3 p;
      for (int k = 0; k < 3; k++) {
        p[k] = box.min[k] + (box.max[k] - box.min[k]) * random.next();
      }
      const double3 dir = aroundNormal(double3(0, 0, i % 2 == 0 ? 1 : -1), random.next(), random.next());
      const double3 pf = p - f.centre(), pc = p - c.centre();
      const double3 to = dir * (random.next() * 0.3 * size);
      sum.blocked += f.blocked(pf, to) != c.blocked(pc, to);
      const SurfaceHit xf = f.closestFront(pf, dir, 0.0, size), yf = c.closestFront(pc, dir, 0.0, size);
      sum.front += (xf.triangle < 0) != (yf.triangle < 0) || std::fabs(xf.t - yf.t) > close;
      const SurfaceHit x = f.closest(pf, dir), y = c.closest(pc, dir);
      sum.hits += x.triangle >= 0;
      if ((x.triangle < 0) != (y.triangle < 0)) {
        sum.one++;
        continue;
      }
      if (x.triangle < 0) {
        continue;
      }
      if (std::fabs(x.t - y.t) > close) {
        sum.apart++;
        continue;
      }
      sum.side += x.back != y.back;
      sum.normal += (f.normal(x.triangle, x.copy) - c.normal(y.triangle, y.copy)).length() > 1e-3;
      sum.smooth += (f.smoothNormal(x) - c.smoothNormal(y)).length() > 1e-2;
      sum.color += (f.surface(x.triangle, x.copy).reflects - c.surface(y.triangle, y.copy).reflects).length() > 0.0f;
      if (i % 20 == 0) {
        Bounds3d bc;
        const double3 extent = double3(random.next(), random.next(), random.next()) * (0.03 * size);
        bc.add(pc);
        bc.add(pc + extent);
        if (c.empty(bc)) {
          for (int r = 0; r < 10; r++) {
            double3 u, v;
            for (int k = 0; k < 3; k++) {
              u[k] = pf[k] + extent[k] * random.next();
              v[k] = pf[k] + extent[k] * random.next();
            }
            sum.emptyWrong += f.blocked(u, v - u);
          }
        }
      }
    }
  });
  RaySums t;
  for (const RaySums &p : parts) {
    t.hits += p.hits;
    t.one += p.one;
    t.apart += p.apart;
    t.side += p.side;
    t.normal += p.normal;
    t.smooth += p.smooth;
    t.color += p.color;
    t.front += p.front;
    t.blocked += p.blocked;
    t.emptyWrong += p.emptyWrong;
  }
  printf("%-46s of %lld hits: one only %lld, apart %lld, side %lld, normal %lld, smooth %lld, color %lld; front %lld, blocked %lld, "
         "empty wrong %lld; %d flat left out\n",
         what, (long long)t.hits, (long long)t.one, (long long)t.apart, (long long)t.side, (long long)t.normal, (long long)t.smooth,
         (long long)t.color, (long long)t.front, (long long)t.blocked, (long long)t.emptyWrong, b.copies().flatCopies());
  fflush(stdout);
  return t;
}

/* ---- Glowing copies ---- */
int glow()
{
  for (const float radiance : {5.0f, 200.0f}) {
    const Mixed m = mixed(radiance, radiance > 100.0f ? 6 : 40);
    const RenderWorld flat = worldOf(m, false), shared = worldOf(m, true);
    pressure.centre = 1 | 8;
    GatherSettings s;
    for (const int r : {32, 256}) {
      s.rays = r;
      printf("lamps of radiance %g, %d rays a point\n", double(radiance), r);
      pressure.glow = 1;
      const Gathered objects = lightOf(flat, 256, s), listed = lightOf(shared, 256, s);
      say("  objects, and copies in the list", offBetween(objects, listed));
      pressure.glow = 0;
      say("  objects, and copies met by chance, weighed as the prototype", offBetween(objects, lightOf(shared, 256, s)));
      pressure.glow = 2;
      say("  objects, and copies met by chance at full weight", offBetween(objects, lightOf(shared, 256, s)));
      pressure.glow = 3;
      say("  objects, and copies that don't glow", offBetween(objects, lightOf(shared, 256, s)));
    }
    /* A flat lamp beside them, so that something is aimed at. */
    RenderWorld flatLamp = flat, sharedLamp = shared;
    for (RenderWorld *w : {&flatLamp, &sharedLamp}) {
      w->meshes.append(testing::makeBox(700, float3(0.3f, 0.3f, 0.3f)));
      RenderObject o = rtest::object(7, 700, Mat4d::translation(double3(0, 0, 4)), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.9f);
      o.material.emission = float3(radiance, radiance, radiance);
      w->objects.append(o);
    }
    s.rays = 256;
    printf("the same with an ordinary glowing box as well, 256 rays\n");
    pressure.glow = 1;
    const Gathered objects = lightOf(flatLamp, 256, s);
    say("  copies in the list", offBetween(objects, lightOf(sharedLamp, 256, s)));
    pressure.glow = 0;
    say("  met by chance, weighed as if aimed at", offBetween(objects, lightOf(sharedLamp, 256, s)));
    pressure.glow = 2;
    say("  met by chance at full weight", offBetween(objects, lightOf(sharedLamp, 256, s)));
    pressure.glow = 3;
    say("  not glowing", offBetween(objects, lightOf(sharedLamp, 256, s)));
  }
  pressure = Pressure();
  return 0;
}

/* ---- Flat copies, and odd matrices ---- */
int flat()
{
  int singular = 0, share = 0;
  double leastInverse = 1e300, mostInverse = 0.0;
  Random random(5);
  constexpr int kTimes = 100000;
  for (int i = 0; i < kTimes; i++) {
    const double3 axis(random.next() - 0.5, random.next() - 0.5, random.next() - 0.5);
    const Mat4d m = Mat4d::rotation(axis, 6.0 * random.next()) * Mat4d::scaling(double3(1.0 + random.next(), 1.0, 0.0)) *
                    Mat4d::rotation(double3(random.next(), 1, 0), i % 2 == 0 ? 0.0 : 1.0);
    float rows[12];
    for (int k = 0; k < 12; k++) {
      rows[k] = float(m.at(k / 4, k % 4));
    }
    Mat4d inverse;
    const Mat4d f = copyMatrix(rows);
    if (!f.inverted(&inverse)) {
      singular++;
    }
    else {
      double most = 0.0;
      for (int k = 0; k < 12; k++) {
        most = std::fmax(most, std::fabs(inverse.at(k / 4, k % 4)));
      }
      leastInverse = std::fmin(leastInverse, most);
      mostInverse = std::fmax(mostInverse, most);
    }
    share += forgedcc::render::cut::flattens(f);
  }
  printf("%d turned transforms with one scale of 0, as floats: %d can't be inverted, %d are flat by the cut view's rule; the others' inverses "
         "have numbers up to %.3g to %.3g\n",
         kTimes, singular, share, leastInverse, mostInverse);
  for (const double thin : {0.0, 1e-9, 1e-7, 1e-5, 1e-3}) {
    for (const bool turned : {false, true}) {
      Mixed m = mixed(0.0f, 0, 300);
      m.unshadowed.copies.clear();
      m.unshadowed.add(0, Mat4d());
      Random r(3);
      for (CopyModel::Copy &c : m.plain.copies) {
        const double3 at = c.at.point(double3(0, 0, 0));
        const double3 axis(r.next() - 0.5, r.next() - 0.5, r.next() - 0.5);
        c.at = Mat4d::translation(at) * (turned ? Mat4d::rotation(axis, 6.0 * r.next()) : Mat4d()) * Mat4d::scaling(double3(1, 1, thin));
      }
      char text[100];
      snprintf(text, sizeof(text), "thickness times %g%s", thin, turned ? ", turned" : "");
      rays(worldOf(m, false), worldOf(m, true), 1000000, text);
    }
  }
  return 0;
}

int parents()
{
  const Mixed m = mixed(0.0f, 40, 300);
  const auto one = [&](const char *what, const Mat4d &parent, bool ground = true) {
    Mixed x = m;
    if (!ground) {
      x.ground.objects[0].world = parent;
    }
    rays(worldOf(x, false, parent), worldOf(x, true, parent), 1000000, what);
  };
  one("no parent", Mat4d());
  one("mirrored parent", Mat4d::scaling(double3(-1, 1, 1)));
  one("mirrored in all three", Mat4d::scaling(double3(-1, -1, -1)), false);
  one("sheared parent", Mat4d::rotation(double3(1, 2, 3), 1.0) * Mat4d::scaling(double3(2, 1, 0.5)) * Mat4d::rotation(double3(3, 1, 1), 0.7), false);
  one("parent times 1e6", Mat4d::scaling(double3(1e6, 1e6, 1e6)), false);
  one("parent times 1e-6", Mat4d::scaling(double3(1e-6, 1e-6, 1e-6)), false);
  one("parent times 1000, 1, 1", Mat4d::scaling(double3(1000, 1, 1)), false);
  one("parent times 1, 1, 1e-4", Mat4d::scaling(double3(1, 1, 1e-4)), false);
  one("parent 1e7 m away", Mat4d::translation(double3(1e7, 1e7, 0)), false);
  one("a flat parent", Mat4d::scaling(double3(1, 1, 0)), false);
  one("a flat parent, turned", Mat4d::rotation(double3(1, 2, 3), 1.0) * Mat4d::scaling(double3(1, 1, 0)), false);
  Mixed tiny = m;
  for (CopyModel *l : {&tiny.plain, &tiny.lamps, &tiny.unshadowed}) {
    for (CopyModel::Copy &c : l->copies) {
      c.at = Mat4d::scaling(double3(1e-6, 1e-6, 1e-6)) * c.at;
    }
  }
  const Mat4d big = Mat4d::scaling(double3(1e6, 1e6, 1e6));
  rays(worldOf(tiny, false, big), worldOf(tiny, true, big), 1000000, "copies times 1e-6 under a parent times 1e6");
  /* A mesh and copies in one object. */
  RenderWorld both = worldOf(m, true), apart = both;
  for (int i = 0; i < int(both.objects.size()); i++) {
    if (both.objects[i].placements == 10) {
      both.objects[i].mesh = 101;
      both.objects[i].material = material(float3(0.1f, 0.2f, 0.9f), 0.0f, 0.5f);
      RenderObject o = both.objects[i];
      o.id = 99999;
      o.placements = 0;
      o.placementMaterials = -1;
      apart.objects.append(o);
    }
  }
  RenderWorld full = worldOf(m, false);
  full.objects.append(apart.objects.last());
  rays(full, both, 1000000, "an object with a mesh and copies");
  say("  its light against a mesh apart, both shared", offBetween(lightOf(apart, 256), lightOf(both, 256)));
  return 0;
}

/* ---- Many copies ---- */
double peakMb()
{
  PROCESS_MEMORY_COUNTERS c;
  GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof(c));
  return double(c.PeakPagefileUsage) * 1e-6;
}
double nowMb()
{
  PROCESS_MEMORY_COUNTERS c;
  GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof(c));
  return double(c.PagefileUsage) * 1e-6;
}

int million(int copies, int objects)
{
  Asked a;
  a.kind = "apart";
  a.copies = copies;
  a.triangles = 50;
  const std::unique_ptr<Model> model = makeModel(a);
  RenderWorld w = model->world(true, 1);
  const RenderObject list = w.objects.last();
  const double wide = 6.0 * std::ceil(std::sqrt(double(copies)));
  for (int i = 1; i < objects; i++) {
    RenderObject o = list;
    o.id = uint32_t(100 + i);
    o.world = Mat4d::translation(double3(wide * i, 0, 0));
    w.objects.append(o);
  }
  const coredcc::Status valid = w.validate();
  printf("%d objects that share a list of %d copies: valid %s, %.0f MB before\n", objects, copies, valid.ok() ? "yes" : valid.message(), nowMb());
  for (int round = 0; round < 3; round++) {
    LightGatherer gatherer;
    GatherSettings s;
    s.copies.tight = 32;
    Gathered g;
    const double before = nowMb();
    const coredcc::Status st = gatherer.gather(w, s, 1024, 1024, &g);
    if (!st.ok() || g.warning.size() > 0) {
      printf("not gathered: %s%s\n", st.toString().c_str(), g.warning.c_str());
      return 1;
    }
    printf("  top tree %.0f ms, gathering %.0f ms (%.0f ns a ray); kept: %.0f MB counted, %.0f MB more than before; the process's peak %.0f MB\n",
           g.times.topTree * 1e3, g.times.gather * 1e3, g.times.gather * 1e9 / double(g.counts.rays()), double(gatherer.copies().topBytes()) * 1e-6,
           nowMb() - before, peakMb());
    fflush(stdout);
  }
  return 0;
}

int glowList(int copies)
{
  Mixed m = mixed(5.0f, copies, 10);
  const RenderWorld w = worldOf(m, true);
  for (const int way : {0, 1}) {
    pressure.glow = way;
    LightGatherer gatherer;
    GatherSettings s;
    s.copies.tight = 32;
    Gathered g;
    for (int r = 0; r < 5; r++) {
      if (!gatherer.gather(w, s, 256, 256, &g).ok()) {
        return 1;
      }
      printf("%s: %d copies with 6 glowing triangles each: reading lights and materials %.1f ms, gathering %.0f ms, %.0f ns a ray, peak %.0f MB\n",
             way == 0 ? "not listed" : "listed", copies, g.times.scene * 1e3, g.times.gather * 1e3,
             g.times.gather * 1e9 / double(g.counts.rays()), peakMb());
    }
  }
  return 0;
}

/* As many meshes as copies, like cut copies. */
int meshes(int count, int triangles)
{
  CopyModel model;
  Random random(3);
  const int across = int(std::ceil(std::sqrt(double(count))));
  for (int i = 0; i < count; i++) {
    RenderMesh m = treeMesh(uint64_t(1000 + i), triangles, 3.0);
    const int row = model.addMesh(m, {material(float3(0.25f, 0.5f, 0.15f), 0.0f, 0.8f)});
    model.add(row, placeOf(random, (i % across) * 3.0, (i / across) * 3.0, 0.15, false));
  }
  Asked a;
  a.kind = "forest";
  a.copies = count;
  a.triangles = 100;
  RenderWorld shared = makeModel(a)->ground, flat = shared;
  addCopies(&shared, model, 2, Mat4d());
  addObjects(&flat, model, 2, Mat4d());
  for (int round = 0; round < 5; round++) {
    for (const bool full : {round % 2 == 0, round % 2 != 0}) {
      LightGatherer gatherer;
      GatherSettings s;
      s.copies.tight = 32;
      Gathered g;
      if (!gatherer.gather(full ? flat : shared, s, 256, 256, &g).ok()) {
        return 1;
      }
      printf("%s: %d meshes of %d triangles: %strees %.0f ms (meshes %.0f, top %.0f), gathering %.0f ms\n", full ? "full  " : "shared", count,
             triangles, g.warning.size() > 0 ? "REFUSED " : "", (g.times.tree + g.times.copyTrees) * 1e3, g.times.meshTrees * 1e3,
             g.times.topTree * 1e3, g.times.gather * 1e3);
      fflush(stdout);
    }
  }
  return 0;
}

/* ---- What the limits of the tests notice ---- */
int mistakes()
{
  const Mixed m = mixed(5.0f);
  const RenderWorld flat = worldOf(m, false), shared = worldOf(m, true);
  pressure.centre = 1 | 8;
  pressure.glow = 1;
  const Gathered objects = lightOf(flat, 256);
  const char *names[] = {"no mistake",
                         "mirrored copies' normals turned",
                         "every triangle has its mesh's first material",
                         "1 copy in 200 is missing",
                         "an object left out of shadows blocks light",
                         "the camera sees backs of copies",
                         "empty() doesn't ask the copies",
                         "smooth normals through the wrong matrix",
                         "glow met by chance counts twice"};
  for (int k = 0; k <= 8; k++) {
    pressure.mistake = k;
    const Off o = offBetween(objects, lightOf(shared, 256));
    char text[120];
    snprintf(text, sizeof(text), "%s: %s", names[k], std::fabs(o.all) <= 0.1 && o.most95 <= 0.5 ? "PASSES" : "fails");
    say(text, o);
    rays(flat, shared, 1000000, "    rays");
  }
  GatherSettings many;
  many.rays = 256;
  pressure.mistake = 0;
  const Gathered objectsMany = lightOf(flat, 256, many);
  printf("256 rays a point\n");
  for (int k = 0; k <= 8; k++) {
    pressure.mistake = k;
    say(names[k], offBetween(objectsMany, lightOf(shared, 256, many)));
  }
  pressure = Pressure();
  /* How much a correct build differs from scene to scene. */
  pressure.centre = 1 | 8;
  pressure.glow = 1;
  for (const uint32_t size : {128u, 256u, 512u}) {
    for (const float radiance : {0.0f, 5.0f, 50.0f}) {
      const Mixed x = mixed(radiance);
      char text[100];
      snprintf(text, sizeof(text), "correct, radiance %g, %u x %u", double(radiance), size, size);
      say(text, offBetween(lightOf(worldOf(x, false), size), lightOf(worldOf(x, true), size)));
    }
  }
  pressure = Pressure();
  return 0;
}

/* ---- A rounded centre with the exact offset, and threads ---- */
int bytes()
{
  for (const float radiance : {0.0f, 5.0f}) {
    const Mixed m = mixed(radiance);
    for (const double at : {0.0, 777.0}) {
      const Mat4d parent = Mat4d::translation(double3(at, -at, 0));
      Mixed x = m;
      x.ground.objects[0].world = parent;
      x.ground.camera.world = parent * x.ground.camera.world;
      const RenderWorld flat = worldOf(x, false, parent), shared = worldOf(x, true, parent);
      for (const int way : {1, 2}) {
        pressure.centre = way | 8;
        pressure.glow = 1;
        rays(flat, shared, 2000000, way == 1 ? "rounded centre and offset" : "rounded centre, exact offset");
        GatherSettings s;
        s.threads = 1;
        const Gathered one = lightOf(shared, 256, s);
        for (const int threads : {3, 8, 12}) {
          s.threads = threads;
          const Gathered many = lightOf(shared, 256, s);
          bool same = one.light.size() == many.light.size();
          for (int i = 0; same && i < int(one.light.size()); i++) {
            same = std::memcmp(&one.light[i], &many.light[i], sizeof(one.light[i])) == 0;
          }
          printf("  1 thread and %d: %s\n", threads, same ? "the same bytes" : "OTHER BYTES");
        }
      }
    }
  }
  /* Copies at one place, so that every hit is a tie. */
  Mixed m = mixed(5.0f);
  for (CopyModel *l : {&m.plain, &m.lamps}) {
    const int n = int(l->copies.size());
    for (int i = 0; i < n; i++) {
      l->copies.push_back(CopyModel::Copy(l->copies[i]));
    }
  }
  const RenderWorld twice = worldOf(m, true);
  GatherSettings s;
  s.threads = 1;
  const Gathered one = lightOf(twice, 256, s);
  s.threads = 12;
  const Gathered many = lightOf(twice, 256, s);
  int other = 0;
  for (int i = 0; i < int(one.light.size()); i++) {
    other += std::memcmp(&one.light[i], &many.light[i], sizeof(one.light[i])) != 0;
  }
  printf("every copy twice at the same place, 1 thread and 12: %d points of %d differ\n", other, int(one.light.size()));
  pressure = Pressure();
  return 0;
}

/* ---- The cut view ---- */
int cutting(int copies, int triangles, bool heavy)
{
  Asked a;
  a.kind = "forest";
  a.copies = copies;
  a.triangles = triangles;
  a.depth = 1.0;
  const std::unique_ptr<Model> model = makeModel(a);
  for (const int way : {0, 1, 1 | 4}) {
    pressure.centre = way;
    RenderWorld w = model->world(true, 1);
    forgedcc::SceneCut scene;
    LightGatherer gatherer;
    GatherSettings s;
    s.copies.tight = 32;
    int built = 0, centres = 0;
    double3 centre(1e30, 0, 0);
    double flatMs = 0.0, meshMs = 0.0, topMs = 0.0, most = 0.0;
    int trees = 0;
    uint64_t most3 = 0;
    const int planes = heavy ? 2 : 30;
    for (int k = 0; k < planes; k++) {
      forgedcc::RenderCutSettings c;
      c.on = true;
      /* From the side, and for the heavy one level, through all crowns. */
      c.point = heavy ? double3(0, 0, 5.0 + 0.1 * k) : double3(0, 0.37 * k - 5.0, 0);
      c.normal = heavy ? double3(0, 0, 1) : double3(0, -1, 0);
      if (!scene.apply(c, &w).ok()) {
        printf("can't cut\n");
        return 1;
      }
      const MeshIndex index(w);
      most3 = (std::max)(most3, sharedTriangles(w, index));
      Gathered g;
      const coredcc::Status st = gatherer.gather(w, s, 64, 64, &g);
      if (!st.ok() || g.warning.size() > 0) {
        printf("  plane %d: %s%s\n", k, st.toString().c_str(), g.warning.c_str());
      }
      else {
        centres += (g.centre - centre).length() > 0.0;
        centre = g.centre;
        flatMs += g.times.tree * 1e3;
        meshMs += g.times.meshTrees * 1e3;
        topMs += g.times.topTree * 1e3;
        trees = (std::max)(trees, gatherer.copies().treeCount());
      }
      built = gatherer.treesBuilt();
      most = (std::max)(most, nowMb());
      scene.restore(&w);
    }
    printf("%s: forest of %d x %d, %d planes: flat trees made %d, other centres %d, at most %d mesh trees; ms a plane: flat %.1f, meshes %.1f, "
           "top %.1f; copied meshes have up to %.2f M triangles; %.0f MB\n",
           way == 0 ? "exact centre" : way == 1 ? "rounded     " : "rounded, whole scene's", copies, triangles, planes, built, centres, trees,
           flatMs / planes, meshMs / planes, topMs / planes, double(most3) * 1e-6, most);
    fflush(stdout);
  }
  pressure = Pressure();
  return 0;
}

/* ---- A thin gap between a sheet and the ground, in scenes with a diagonal just above a power of two ---- */
int thin()
{
  for (const double gap : {0.6, 0.9, 1.1, 1.5}) {
    for (const int way : {0, 1, 2}) {
      pressure.centre = way;
      /* 1100 m across, so the exact offset is about 0.55 mm and the rounded one 1.02 mm. */
      RenderWorld w;
      w.meshes.append(testing::makePlane(1, 389.0f, 389.0f));
      w.objects.append(rtest::object(1, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.9f));
      CopyModel boards;
      boards.addMesh(testing::makeBox(2, float3(2.0f, 2.0f, 0.05f)), {material(float3(0.9f, 0.1f, 0.1f), 0.0f, 0.9f)});
      boards.add(0, Mat4d::translation(double3(0, 0, 0.05 + gap * 1e-3)));
      addCopies(&w, boards, 2, Mat4d());
      w.lights.environment.color = float3(1.0f, 1.0f, 1.0f);
      w.lights.sun.intensity = 0.0f;
      w.camera.world = lookAt(double3(0, -6, 3), double3(0, 0, 0), double3(0, 0, 1));
      w.camera.fovY = 0.9;
      LightGatherer gatherer;
      GatherSettings s;
      Gathered g;
      if (!gatherer.gather(w, s, 64, 64, &g).ok()) {
        return 1;
      }
      const MeshIndex index(w);
      const EnvironmentPoints none;
      const Scene scene(w, index, gatherer.tree(), none, &gatherer.copies());
      /* From the ground under the board: does the offset step through the board's underside? */
      const double3 p = double3(0.3, 0.2, 0.0) - scene.centre() + double3(0, 0, scene.offset());
      const SurfaceHit up = scene.closest(p, double3(0, 0, 1));
      printf("gap %.1f mm, %s: offset %.3f mm; the first thing above the ground is %.3f mm away, its %s\n", gap,
             way == 0 ? "exact" : way == 1 ? "rounded" : "rounded centre, exact offset", scene.offset() * 1e3, up.t * 1e3,
             up.triangle < 0 ? "nothing" : up.back ? "back (inside the board)" : "front");
    }
  }
  pressure = Pressure();
  return 0;
}

} // namespace

int main(int argc, char **argv)
{
  const std::string what = argc > 1 ? argv[1] : "";
  const int x = argc > 2 ? atoi(argv[2]) : 0, y = argc > 3 ? atoi(argv[3]) : 0;
  return what == "centre"     ? centre() :
         what == "glow"       ? glow() :
         what == "flat"       ? flat() :
         what == "parents"    ? parents() :
         what == "million"    ? million(x, y) :
         what == "glowlist"   ? glowList(x) :
         what == "meshes"     ? meshes(x, y) :
         what == "mistakes"   ? mistakes() :
         what == "cut"        ? cutting(4000, 1000, false) :
         what == "cutheavy"   ? cutting(x, y, true) :
         what == "thin"       ? thin() :
         what == "bytes"      ? bytes() :
                                2;
}
