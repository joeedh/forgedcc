/* How long bounced light takes with copies that share their meshes, against the same copies written out in full
 * (docs/plans/2026-12-26-copies-in-bounced-light-prototype.md). A prototype's program: reported, not judged.
 *
 *   forgedcc_gathered_copies_times times <scene> <copies> <triangles> [options]
 *   forgedcc_gathered_copies_times check <scene> <copies> <triangles> [options]
 *
 * <scene> is `forest` (trees of scattered leaves), `apart` (round stones, far from each other), `poles` (the power line in
 * parts, <copies> poles) or `whole` (whole poles). Options:
 *   --depth D       how many trees' boxes are over a place of the forest's floor on average (default 4)
 *   --leaves A      a tree's leaf area over its crown's (default 3)
 *   --inside        the forest seen from among the trees
 *   --rounds N      5        --threads N  8        --size N  512
 *   --no-flat       only shared meshes
 *   --ways A,B      which ways of sharing: plan, any (any order), leaf4, leaf8, tightN, openN (N/10 boxes a copy, with
 *                   tight boxes), boxN (tight N, and the mesh's own box tested before the ray is got ready for its
 *                   tree), fastN (boxN, and getting it ready without frexp and ldexp), all others `plan`
 *   --wires-flat    the power line's wires as ordinary objects beside the poles' copies
 * "CPU ns a ray" is the processor time of all threads for one gathering with its trees kept, by its rays: other programs
 * that take cores away change it less than the time that passed.
 * Each round measures every way once, in turn: with new trees, again with them kept, and after one copy moved. */
#include "copies.h"
#include "power_line.h"

#include "forgedcc/render/gather/chunks.h"
#include "forgedcc/render/gather/gather.h"
#include "forgedcc/render/gather/sampling.h"
#include "forgedcc/render/gather/scene.h"
#include "forgedcc/render/testing/meshes.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#undef near
#undef far

using namespace copies;
using namespace forgedcc::render::gather;

namespace {

double now()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Busy {
  double all = 0.0, own = 0.0, clock = now();
  Busy()
  {
    const auto seconds = [](const FILETIME &t) { return 1e-7 * double(uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime); };
    FILETIME idle, kernel, user, created, ended;
    GetSystemTimes(&idle, &kernel, &user);
    all = seconds(kernel) + seconds(user) - seconds(idle);
    GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user);
    own = seconds(kernel) + seconds(user);
  }
};

struct Asked {
  std::string kind;
  int copies = 0, triangles = 0;
  double depth = 4.0, leaves = 3.0;
  bool inside = false, flat = true, wiresFlat = false;
  int rounds = 5, threads = 8;
  uint32_t size = 512;
  std::vector<std::string> ways{"plan"};
};

/* A crown of scattered triangles, 3 m in radius and 7 m high, on a trunk. */
RenderMesh treeMesh(uint64_t id, int triangles, double leaves)
{
  RenderMesh m;
  m.id = id;
  m.version = 1;
  Random random(17);
  const auto triangle = [&](const double3 &a, const double3 &b, const double3 &c) {
    double3 n = (b - a).cross(c - a);
    n.normalize();
    for (const double3 &p : {a, b, c}) {
      m.indices.append(m.vertexCount());
      for (int k = 0; k < 3; k++) {
        m.positions.append(float(p[k]));
        m.normals.append(float(n[k]));
      }
    }
  };
  constexpr int kSides = 5;
  for (int i = 0; i < kSides; i++) {
    const double a = 2.0 * kPi * i / kSides, b = 2.0 * kPi * (i + 1) / kSides;
    const double3 p(0.2 * std::cos(a), 0.2 * std::sin(a), 0.0), q(0.2 * std::cos(b), 0.2 * std::sin(b), 0.0), up(0, 0, 6.0);
    triangle(p, q, q + up);
    triangle(p, q + up, p + up);
  }
  const int count = triangles - 2 * kSides;
  const double side = std::sqrt(2.0 * leaves * kPi * 9.0 / count);
  for (int i = 0; i < count; i++) {
    double3 p;
    do {
      p = double3(2.0 * random.next() - 1.0, 2.0 * random.next() - 1.0, 2.0 * random.next() - 1.0);
    } while (p.dot(p) > 1.0);
    double3 n(2.0 * random.next() - 1.0, 2.0 * random.next() - 1.0, 2.0 * random.next() - 1.0), s, t;
    n.normalize();
    across(n, &s, &t);
    const double3 at(3.0 * p[0], 3.0 * p[1], 6.0 + 3.5 * p[2]);
    triangle(at - (s + t) * (side / 3.0), at + (s * 2.0 - t) * (side / 3.0), at + (t * 2.0 - s) * (side / 3.0));
  }
  m.computeBounds();
  return m;
}

RenderMesh stoneMesh(uint64_t id, int triangles)
{
  /* 2 * segments * (rings - 1) triangles, about twice as many segments as rings. */
  const int rings = (std::max)(3, int(std::sqrt(triangles / 4.0) + 1.0));
  const int segments = (std::max)(3, int(std::lround(triangles / 2.0 / (rings - 1))));
  return testing::makeUvSphere(id, 1.0f, segments, rings);
}

struct Model {
  Asked asked;
  CopyModel list;  /* the copies */
  CopyModel loose; /* always ordinary objects */
  PowerLine line;
  bool power = false;
  RenderWorld ground;
  uint64_t nextMesh = 1000000;

  /* One tree or pole, from the middle of the list, to and fro. */
  void move(int step)
  {
    if (power) {
      movePole(&line, asked.copies / 2, step % 2 == 0 ? 0.01 : -0.01, nextMesh);
      nextMesh += 6;
      split();
      return;
    }
    CopyModel::Copy &c = list.copies[list.copies.size() / 2];
    c.at = Mat4d::translation(double3(step % 2 == 0 ? 0.01 : -0.01, 0, 0)) * c.at;
  }
  /* The power line's wires apart, if asked. Meshes that no copy uses any more go. */
  void split()
  {
    list = CopyModel();
    loose = CopyModel();
    std::vector<int> to(line.model.meshes.size(), -1);
    const int poleMeshes = asked.kind == "whole" ? 1 : 3;
    for (const CopyModel::Copy &c : line.model.copies) {
      CopyModel &m = asked.wiresFlat && c.mesh >= poleMeshes ? loose : list;
      int &row = to[size_t(c.mesh)];
      if (row < 0) {
        row = m.addMesh(line.model.meshes[size_t(c.mesh)], line.model.materials[size_t(c.mesh)]);
      }
      m.add(row, c.at, c.material);
    }
  }
  RenderWorld world(bool shared, uint64_t version) const
  {
    RenderWorld w = ground;
    addObjects(&w, loose, 10000000, Mat4d());
    if (shared) {
      addCopies(&w, list, 2, Mat4d());
      w.placements.last().version = version;
    }
    else {
      addObjects(&w, list, 2, Mat4d());
    }
    return w;
  }
};

Mat4d placeOf(Random &random, double x, double y, double tilt, bool mirrored)
{
  const double size = 0.7 + 0.6 * random.next();
  return Mat4d::translation(double3(x, y, 0.0)) *
         Mat4d::rotation(double3(random.next() - 0.5, random.next() - 0.5, 0.0), tilt * random.next()) *
         Mat4d::rotation(double3(0, 0, 1), 2.0 * kPi * random.next()) *
         Mat4d::scaling(double3(mirrored ? -size : size, size, size * (0.8 + 0.4 * random.next())));
}

std::unique_ptr<Model> makeModel(const Asked &a)
{
  auto m = std::make_unique<Model>();
  m->asked = a;
  if (a.kind == "poles" || a.kind == "whole") {
    m->power = true;
    m->line = powerLine(a.copies, a.kind == "whole");
    m->split();
    m->ground = powerLineWorld(a.copies, true, a.size, a.size);
    if (a.inside) {
      /* Along the row, from below the wires of the middle of the line. */
      const Mat4d &pole = m->line.model.copies[size_t(m->line.poleAt[size_t(a.copies / 2)])].at;
      const double3 at = pole.point(double3(0, 0, 0));
      m->ground.camera.world = lookAt(at + double3(-14.0, -9.0, 3.0), at + double3(4.0, 0.0, 6.0), double3(0, 0, 1));
      m->ground.camera.fovY = 0.9;
      m->ground.camera.nearClip = 0.05;
    }
    return m;
  }
  const bool forest = a.kind == "forest";
  Random random(3);
  /* A tree's box is about 6 x 6 m, a stone's 2 x 2. */
  const double spacing = forest ? 6.0 / std::sqrt(a.depth) : 6.0;
  const int across = int(std::ceil(std::sqrt(double(a.copies))));
  const double wide = spacing * across;
  if (forest) {
    m->list.addMesh(treeMesh(1000, a.triangles, a.leaves), {material(float3(0.25f, 0.5f, 0.15f), 0.0f, 0.8f)});
  }
  else {
    m->list.addMesh(stoneMesh(1000, a.triangles), {material(float3(0.55f, 0.5f, 0.45f), 0.0f, 0.8f)});
  }
  for (int i = 0; i < a.copies; i++) {
    const double jitter = forest ? 0.8 * spacing : 0.0;
    const double x = (i % across + 0.5) * spacing - 0.5 * wide + jitter * (random.next() - 0.5);
    const double y = (i / across + 0.5) * spacing - 0.5 * wide + jitter * (random.next() - 0.5);
    m->list.add(0, placeOf(random, x, y, forest ? 0.15 : 1.0, i % 3 == 0));
  }
  RenderWorld &w = m->ground;
  w.meshes.append(testing::makePlane(1, float(0.5 * wide + 10.0), float(0.5 * wide + 10.0)));
  w.objects.append(rtest::object(1, 1, Mat4d(), float3(0.3f, 0.25f, 0.2f), 0.0f, 0.9f));
  w.lights.sun.direction = float3(0.5f, 0.45f, -0.7f);
  w.lights.sun.shadowed = true;
  w.lights.environment.color = float3(0.45f, 0.58f, 0.75f);
  /* About 30 trees across the picture, whatever their number. */
  const double seen = (std::min)(wide, 12.0 * (std::max)(spacing, 3.0));
  if (a.inside) {
    w.camera.world = lookAt(double3(0.0, -0.3 * wide, 1.7), double3(0.0, 0.0, 4.0), double3(0, 0, 1));
  }
  else {
    w.camera.world = lookAt(double3(-0.4 * seen, -seen, 0.8 * seen + 8.0), double3(0, 0, 2.0), double3(0, 0, 1));
  }
  w.camera.fovY = 0.9;
  w.camera.farClip = 10000.0;
  return m;
}

CopyOptions optionsOf(const std::string &way)
{
  CopyOptions o;
  if (way == "any") {
    o.nearFirst = false;
  }
  else if (way.rfind("leaf", 0) == 0) {
    o.topLeaf = atoi(way.c_str() + 4);
  }
  else if (way.rfind("tight", 0) == 0) {
    o.tight = atoi(way.c_str() + 5);
  }
  else if (way.rfind("box", 0) == 0) {
    o.quick = 1;
    o.tight = atoi(way.c_str() + 3);
  }
  else if (way.rfind("fast", 0) == 0) {
    o.quick = 2;
    o.tight = atoi(way.c_str() + 4);
  }
  else if (way.rfind("open", 0) == 0) {
    o.opened = atoi(way.c_str() + 4) / 10.0;
    o.tight = 32;
  }
  else if (way != "plan" && way != "flat") {
    fprintf(stderr, "no such way: %s\n", way.c_str());
    exit(2);
  }
  return o;
}

struct Column {
  std::vector<double> v;
  void add(double x)
  {
    v.push_back(x);
  }
  double best() const
  {
    return v.empty() ? 0.0 : *std::min_element(v.begin(), v.end());
  }
  double median() const
  {
    std::vector<double> s = v;
    std::sort(s.begin(), s.end());
    return s.empty() ? 0.0 : s[s.size() / 2];
  }
};

struct Way {
  std::string name;
  GatherSettings settings;
  LightGatherer gatherer;
  Column trees, meshTrees, topTree, gather, ns, cpu, movedTrees, movedAll, other;
  /* Milliseconds of camera, first, sort, walls, paths, sum and blur, and the rays that three of them sent. */
  Column phases[7];
  GatherCounts counts;
  double millionRays = 0.0;
  uint64_t hash = 0;
  size_t flatBytes = 0, meshBytes = 0, topBytes = 0;
};

bool run(Way *way, const RenderWorld &w, const Asked &a, Gathered *g)
{
  const coredcc::Status s = way->gatherer.gather(w, way->settings, a.size, a.size, g);
  if (!s.ok() || g->warning.size() > 0) {
    printf("%s: not gathered: %s%s\n", way->name.c_str(), s.toString().c_str(), g->warning.c_str());
    return false;
  }
  return true;
}

int times(const Asked &a)
{
  std::unique_ptr<Model> model = makeModel(a);
  std::vector<std::unique_ptr<Way>> ways;
  std::vector<std::string> names = a.ways;
  if (a.flat) {
    names.insert(names.begin(), "flat");
  }
  for (const std::string &n : names) {
    auto w = std::make_unique<Way>();
    w->name = n;
    w->settings.threads = a.threads;
    w->settings.copies = optionsOf(n);
    ways.push_back(std::move(w));
  }
  size_t all = 0;
  for (const CopyModel *m : {&model->list, &model->loose}) {
    for (const CopyModel::Copy &c : m->copies) {
      all += m->meshes[size_t(c.mesh)].triangleCount();
    }
  }
  printf("\n## %s, %d copies, %d triangles, depth %g, leaves %g%s: %zu copies in the list, %zu meshes, %.3f M triangles in full\n",
         a.kind.c_str(), a.copies, a.triangles, a.depth, a.leaves, a.inside ? ", inside" : "", model->list.copies.size(),
         model->list.meshes.size(), double(all) * 1e-6);
  Gathered g;
  uint64_t version = 1;
  for (int r = 0; r < a.rounds; r++) {
    RenderWorld shared = model->world(true, version++);
    RenderWorld flat;
    if (a.flat) {
      flat = model->world(false, 1);
    }
    for (size_t k = 0; k < ways.size(); k++) {
      Way &w = *ways[r % 2 == 0 ? k : ways.size() - 1 - k];
      w.gatherer.clear();
      const RenderWorld &world = w.name == "flat" ? flat : shared;
      const Busy before;
      if (!run(&w, world, a, &g)) {
        return 1;
      }
      w.trees.add((g.times.tree + g.times.copyTrees) * 1000.0);
      w.meshTrees.add(g.times.meshTrees * 1000.0);
      w.topTree.add(g.times.topTree * 1000.0);
      const uint64_t hash = g.hash();
      const Busy again;
      if (!run(&w, world, a, &g)) {
        return 1;
      }
      const Busy after;
      w.cpu.add((after.own - again.own) * 1e9 / double(g.counts.rays()));
      w.other.add(((after.all - before.all) - (after.own - before.own)) / (after.clock - before.clock));
      const GatherTimes &t = g.times;
      const double parts[7] = {t.camera, t.first, t.sort, t.walls, t.paths, t.sum, t.blur};
      for (int p = 0; p < 7; p++) {
        w.phases[p].add(parts[p] * 1000.0);
      }
      w.counts = g.counts;
      w.gather.add(g.times.gather * 1000.0);
      w.ns.add(g.times.gather * 1e9 / double(g.counts.rays()));
      w.millionRays = double(g.counts.rays()) * 1e-6;
      if (hash != g.hash()) {
        printf("%s: NOT THE SAME LIGHT\n", w.name.c_str());
      }
      if (r == 0) {
        w.hash = hash;
        w.flatBytes = w.gatherer.tree().bytes();
        w.meshBytes = w.gatherer.copies().empty() ? 0 : w.gatherer.copies().meshBytes();
        w.topBytes = w.gatherer.copies().empty() ? 0 : w.gatherer.copies().topBytes();
      }
    }
    model->move(r);
    shared = model->world(true, version++);
    if (a.flat) {
      flat = model->world(false, 1);
    }
    for (size_t k = 0; k < ways.size(); k++) {
      Way &w = *ways[r % 2 == 0 ? k : ways.size() - 1 - k];
      if (!run(&w, w.name == "flat" ? flat : shared, a, &g)) {
        return 1;
      }
      w.movedTrees.add((g.times.tree + g.times.copyTrees) * 1000.0);
      w.movedAll.add(g.times.total * 1000.0);
      w.gatherer.clear();
    }
  }
  printf("| Way | Trees, ms: best / median | of it meshes, top | Gather, ms: best / median | ns a ray | CPU ns a ray | M rays | After a move: trees "
         "| all | MB: flat, meshes, top | Other cores | Hash |\n|---|---|---|---|---|---|---|---|---|---|---|---|\n");
  for (const auto &w : ways) {
    printf("| %s | %.1f / %.1f | %.1f, %.1f | %.0f / %.0f | %.0f / %.0f | %.0f / %.0f | %.2f | %.1f / %.1f | %.0f / %.0f | %.1f, %.1f, %.1f | "
           "%.1f | %016llx |\n",
           w->name.c_str(), w->trees.best(), w->trees.median(), w->meshTrees.median(), w->topTree.median(), w->gather.best(),
           w->gather.median(), w->ns.best(), w->ns.median(), w->cpu.best(), w->cpu.median(), w->millionRays, w->movedTrees.best(), w->movedTrees.median(),
           w->movedAll.best(), w->movedAll.median(), double(w->flatBytes) * 1e-6, double(w->meshBytes) * 1e-6,
           double(w->topBytes) * 1e-6, w->other.median(), static_cast<unsigned long long>(w->hash));
  }
  printf("| Way, median ms (ns a ray) | camera | first hits | sort | walls | paths | sum | blur | boxes asked, k |\n"
         "|---|---|---|---|---|---|---|---|---|\n");
  for (const auto &w : ways) {
    const Column *p = w->phases;
    printf("| %s | %.1f | %.0f (%.0f) | %.1f | %.0f | %.0f (%.0f) | %.1f | %.1f | %.1f |\n", w->name.c_str(), p[0].median(),
           p[1].median(), p[1].median() * 1e6 / double(w->counts.firstRays), p[2].median(), p[3].median(), p[4].median(),
           p[4].median() * 1e6 / double(w->counts.pathRays), p[5].median(), p[6].median(), double(w->counts.cells) * 1e-3);
  }
#ifdef FORGEDCC_GATHER_COUNTS
  printf("| Way, for each ray | top nodes | copies entered | mesh's box met | mesh nodes | triangles in meshes | flat nodes | flat triangles |\n"
         "|---|---|---|---|---|---|---|---|\n");
  const RenderWorld shared = model->world(true, version++);
  const RenderWorld flat = a.flat ? model->world(false, 1) : RenderWorld();
  for (const auto &w : ways) {
    takeCounts();
    run(w.get(), w->name == "flat" ? flat : shared, a, &g);
    const RayCounts c = takeCounts();
    const double n = double(c.rays);
    printf("| %s | %.1f | %.2f | %.2f | %.1f | %.1f | %.1f | %.1f |\n", w->name.c_str(), c.topNodes / n, c.copies / n, c.met / n, c.meshNodes / n,
           c.meshTriangles / n, c.flatNodes / n, c.flatTriangles / n);
  }
#endif
  fflush(stdout);
  return 0;
}

/* The same rays through both scenes, and then the light of both. */
int check(const Asked &a)
{
  const std::unique_ptr<Model> model = makeModel(a);
  const RenderWorld flat = model->world(false, 1), shared = model->world(true, 1);
  Way old, plan;
  old.settings.threads = plan.settings.threads = a.threads;
  plan.settings.copies = optionsOf(a.ways[0]);
  Gathered go, gs;
  old.name = "flat";
  plan.name = a.ways[0];
  if (!run(&old, flat, a, &go) || !run(&plan, shared, a, &gs)) {
    return 1;
  }
  const MeshIndex flatMeshes(flat), sharedMeshes(shared);
  const EnvironmentPoints none;
  const Scene f(flat, flatMeshes, old.gatherer.tree(), none);
  const Scene s(shared, sharedMeshes, plan.gatherer.tree(), none, &plan.gatherer.copies());
  const double3 apart = f.centre() - s.centre();
  printf("%s, %d copies of %d: centres apart by %.3g, offsets %.3g and %.3g, %d flat copies left out\n", a.kind.c_str(),
         a.copies, a.triangles, apart.length(), f.offset(), s.offset(), plan.gatherer.copies().flatCopies());

  /* Rays between points in the scene's box, the nearest hits. */
  const Bounds3d box = flat.bounds();
  const int kRays = 2000000;
  struct Sums {
    int64_t hits = 0, onlyOne = 0, far = 0, sides = 0, normals = 0, smooth = 0, colors = 0, blocked = 0, open = 0, front = 0;
    double most = 0.0, mostNormal = 0.0;
  };
  litestl::util::Vector<Sums> parts;
  parts.resize(200);
  inChunks(kRays, kRays / 200, a.threads, [&](int first, int last) {
    Sums &sum = parts[first / (kRays / 200)];
    for (int i = first; i < last; i++) {
      Random random(uint64_t(i) + 99);
      double3 p;
      for (int k = 0; k < 3; k++) {
        p[k] = box.min[k] + (box.max[k] - box.min[k]) * random.next();
      }
      const double3 up(0.0, 0.0, i % 2 == 0 ? 1.0 : -1.0);
      const double3 dir = aroundNormal(up, random.next(), random.next());
      const double3 pf = p - f.centre(), ps = p - s.centre();
      const SurfaceHit x = f.closest(pf, dir), y = s.closest(ps, dir);
      const double3 to = dir * (random.next() * 20.0);
      sum.blocked += f.blocked(pf, to) != s.blocked(ps, to);
      sum.open += f.open(pf, dir) != s.open(ps, dir);
      const SurfaceHit xf = f.closestFront(pf, dir, 0.5, 50.0), yf = s.closestFront(ps, dir, 0.5, 50.0);
      sum.front += (xf.triangle < 0) != (yf.triangle < 0) || std::fabs(xf.t - yf.t) > 1e-4;
      sum.hits += x.triangle >= 0;
      if ((x.triangle < 0) != (y.triangle < 0)) {
        sum.onlyOne++;
        continue;
      }
      if (x.triangle < 0) {
        continue;
      }
      const double off = std::fabs(x.t - y.t);
      if (off > 1e-4) {
        sum.far++;
        continue;
      }
      sum.most = std::fmax(sum.most, off);
      sum.sides += x.back != y.back;
      const double3 nx = f.normal(x.triangle, x.copy), ny = s.normal(y.triangle, y.copy);
      sum.normals += (nx - ny).length() > 1e-4;
      const double turned = (f.smoothNormal(x) - s.smoothNormal(y)).length();
      sum.smooth += turned > 1e-3;
      sum.mostNormal = std::fmax(sum.mostNormal, turned);
      sum.colors += (f.surface(x.triangle, x.copy).reflects - s.surface(y.triangle, y.copy).reflects).length() > 0.0f;
    }
  });
  Sums all;
  for (const Sums &p : parts) {
    all.hits += p.hits;
    all.onlyOne += p.onlyOne;
    all.far += p.far;
    all.sides += p.sides;
    all.normals += p.normals;
    all.smooth += p.smooth;
    all.colors += p.colors;
    all.blocked += p.blocked;
    all.open += p.open;
    all.front += p.front;
    all.most = std::fmax(all.most, p.most);
    all.mostNormal = std::fmax(all.mostNormal, p.mostNormal);
  }
  printf("%d rays, %lld hits. Hit in one scene only: %lld; further apart than 0.1 mm: %lld; the others by at most %.3g m\n", kRays,
         (long long)all.hits, (long long)all.onlyOne, (long long)all.far, all.most);
  printf("Differing: side %lld, flat normal %lld, smooth normal %lld (most %.3g), color %lld, blocked %lld, open %lld, front %lld\n",
         (long long)all.sides, (long long)all.normals, (long long)all.smooth, all.mostNormal, (long long)all.colors,
         (long long)all.blocked, (long long)all.open, (long long)all.front);

  /* Small boxes: "empty" may be said only where the other says it or where it's certain. */
  int64_t emptyFlat = 0, emptyShared = 0, onlyShared = 0, onlyFlat = 0, wrong = 0;
  for (int i = 0; i < 200000; i++) {
    Random random(uint64_t(i) + 12345);
    double3 p, size;
    for (int k = 0; k < 3; k++) {
      p[k] = box.min[k] + (box.max[k] - box.min[k]) * random.next();
      size[k] = random.next() * (i % 2 == 0 ? 0.3 : 2.0);
    }
    Bounds3d bf, bs;
    bf.add(p - f.centre());
    bf.add(p + size - f.centre());
    bs.add(p - s.centre());
    bs.add(p + size - s.centre());
    const bool ef = f.empty(bf), es = s.empty(bs);
    emptyFlat += ef;
    emptyShared += es;
    onlyShared += es && !ef;
    onlyFlat += ef && !es;
    if (es) {
      /* Rays inside it must be free. */
      for (int r = 0; r < 20; r++) {
        double3 u, v;
        for (int k = 0; k < 3; k++) {
          u[k] = bf.min[k] + size[k] * random.next();
          v[k] = bf.min[k] + size[k] * random.next();
        }
        wrong += f.blocked(u, v - u);
      }
    }
  }
  printf("Of 200000 boxes: empty in full %lld, shared %lld, only shared %lld, only in full %lld; rays blocked in a box said to be empty %lld\n",
         (long long)emptyFlat, (long long)emptyShared, (long long)onlyShared, (long long)onlyFlat, (long long)wrong);

  /* The light, and next to it what a tiny change of the same flat scene does: the ground, and with it the centre, moves by
   * less than a millimetre. */
  RenderWorld nudged = flat;
  nudged.objects[0].world = Mat4d::translation(double3(3e-4, 2e-4, 0.0));
  Way third;
  third.settings.threads = a.threads;
  Gathered gn;
  run(&third, nudged, a, &gn);
  const auto compare = [&](const char *what, const Gathered &x, const Gathered &y) {
    std::vector<double> off;
    double sumX = 0.0, sumY = 0.0, position = 0.0;
    int seen = 0, notBoth = 0, exact = 0;
    for (int i = 0; i < int(x.points.size()); i++) {
      if ((x.points[i].triangle < 0) != (y.points[i].triangle < 0)) {
        notBoth++;
        continue;
      }
      if (x.points[i].triangle < 0) {
        continue;
      }
      seen++;
      position = std::fmax(position, (x.points[i].position + x.centre - y.points[i].position - y.centre).length());
      double lx = 0.0, ly = 0.0, d = 0.0;
      for (int c = 0; c < 3; c++) {
        lx += double(x.light[i][c]);
        ly += double(y.light[i][c]);
        d += std::fabs(double(x.light[i][c]) - double(y.light[i][c]));
      }
      exact += d == 0.0;
      sumX += lx;
      sumY += ly;
      off.push_back(d / std::fmax(lx, 1e-9));
    }
    std::sort(off.begin(), off.end());
    const auto at = [&](double share) { return off.empty() ? 0.0 : 100.0 * off[size_t(share * double(off.size() - 1))]; };
    printf("Light, %s: %d points, %d seen in one only, furthest apart %.3g m, %d equal; off by %.4f%% at the median, %.3f%% at 95%%, "
           "%.2f%% at most; all light %.4f%%; rays %lld and %lld, groups %lld and %lld\n",
           what, seen, notBoth, position, exact, at(0.5), at(0.95), at(1.0), 100.0 * (sumY / sumX - 1.0),
           (long long)x.counts.rays(), (long long)y.counts.rays(), (long long)x.counts.groups, (long long)y.counts.groups);
  };
  compare("full and shared", go, gs);
  compare("full and full with its centre moved", go, gn);
  Way one;
  one.settings = plan.settings;
  one.settings.threads = 1;
  Gathered g1;
  run(&one, shared, a, &g1);
  printf("One thread and %d give the same bytes: %s\n\n", a.threads, g1.hash() == gs.hash() ? "yes" : "NO");
  return 0;
}

/* What it costs to take a ray into a mesh's space and get it ready, without a tree. */
int entry()
{
  PlacedCopy c;
  const Mat4d m = Mat4d::rotation(double3(1, 2, 3), 0.7) * Mat4d::scaling(double3(1.1, -0.9, 1.3));
  for (int k = 0; k < 12; k++) {
    c.inverse[k] = m.at(k / 4, k % 4);
  }
  const int kTimes = 5000000;
  std::vector<coredcc::Ray> rays(1024);
  Random random(5);
  for (coredcc::Ray &r : rays) {
    r.origin = double3(random.next(), random.next(), random.next());
    r.dir = aroundNormal(double3(0, 0, 1), random.next(), random.next());
    r.tMax = 100.0 * random.next();
  }
  for (int round = 0; round < 5; round++) {
    double sum = 0.0;
    const double a = now();
    for (int i = 0; i < kTimes; i++) {
      const coredcc::Ray &r = rays[size_t(i & 1023)];
      const double3 p = c.point(r.origin), d = c.direction(r.dir);
      sum += p[0] + p[1] + p[2] + d[0] + d[1] + d[2];
    }
    const double b = now();
    for (int i = 0; i < kTimes; i++) {
      coredcc::Ray r = rays[size_t(i & 1023)];
      r.origin = c.point(r.origin);
      r.dir = c.direction(r.dir);
      const coredcc::bvh::RayQuery q(r);
      sum += q.shearX + q.tMax;
    }
    const double e = now();
    for (int i = 0; i < kTimes; i++) {
      coredcc::Ray r = rays[size_t(i & 1023)];
      r.origin = c.point(r.origin);
      r.dir = c.direction(r.dir);
      const coredcc::bvh::RayQuery q = quickQuery(r);
      sum += q.shearX + q.tMax;
    }
    const double f = now();
    printf("into the mesh's space %.1f ns; with a RayQuery made %.1f ns, a quick one %.1f ns (%g)\n", (b - a) * 1e9 / kTimes,
           (e - b) * 1e9 / kTimes, (f - e) * 1e9 / kTimes, sum);
  }
  return 0;
}

} // namespace

int main(int argc, char **argv)
{
  Asked a;
  if (argc == 2 && strcmp(argv[1], "entry") == 0) {
    return entry();
  }
  if (argc < 5) {
    fprintf(stderr, "see the top of gathered_copies_times.cc\n");
    return 2;
  }
  a.kind = argv[2];
  a.copies = atoi(argv[3]);
  a.triangles = atoi(argv[4]);
  for (int i = 5; i < argc; i++) {
    const std::string o = argv[i];
    const char *value = i + 1 < argc ? argv[i + 1] : "";
    if (o == "--inside") {
      a.inside = true;
      continue;
    }
    if (o == "--no-flat") {
      a.flat = false;
      continue;
    }
    if (o == "--wires-flat") {
      a.wiresFlat = true;
      continue;
    }
    i++;
    if (o == "--depth") {
      a.depth = atof(value);
    }
    else if (o == "--leaves") {
      a.leaves = atof(value);
    }
    else if (o == "--rounds") {
      a.rounds = atoi(value);
    }
    else if (o == "--threads") {
      a.threads = atoi(value);
    }
    else if (o == "--size") {
      a.size = uint32_t(atoi(value));
    }
    else if (o == "--ways") {
      a.ways.clear();
      for (std::string rest = value; !rest.empty();) {
        const size_t comma = rest.find(',');
        a.ways.push_back(rest.substr(0, comma));
        rest = comma == std::string::npos ? "" : rest.substr(comma + 1);
      }
    }
    else {
      fprintf(stderr, "unknown: %s\n", o.c_str());
      return 2;
    }
  }
  return strcmp(argv[1], "check") == 0 ? check(a) : times(a);
}
