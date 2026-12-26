/* How long bounced light takes with copies, against the same scene with an object for each copy
 * (docs/plans/2026-12-26-copies-in-bounced-light.md, section 9). Reported, not judged. Run by hand; not a test.
 *
 *   forgedcc_gathered_copies_times <scene> <copies> <triangles> [options]
 *
 * <scene> is `forest` (trees of scattered leaves), `apart` (round stones, far from each other), `poles` (the power line in
 * parts, <copies> poles) or `whole` (whole poles). Options:
 *   --depth D       how many trees' boxes are over a place of the forest's floor on average (default 4)
 *   --leaves A      a tree's leaf area over its crown's (default 3)
 *   --inside        the forest seen from among the trees
 *   --rounds N      5        --threads N  8        --size N  512
 *   --no-flat       only copies
 *   --wires-flat    the power line's wires as ordinary objects beside the poles' copies
 * "CPU ns a ray" is the processor time of all threads for one gathering with its trees kept, by its rays: other programs
 * that take cores away change it less than the time that passed.
 * Each round measures both once, in turn: with new trees, again with them kept, and after one copy moved. */
#include "scenes.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

using namespace forgedcc::render;
using namespace forgedcc::render::gather;

namespace {

double now()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/* Seconds of processor time since the start: all programs', and this one's. */
struct Busy {
  double all = 0.0, own = 0.0, clock = now();
  Busy()
  {
#ifdef _WIN32
    const auto seconds = [](const FILETIME &t) { return 1e-7 * double(uint64_t(t.dwHighDateTime) << 32 | t.dwLowDateTime); };
    FILETIME idle, kernel, user, created, ended;
    GetSystemTimes(&idle, &kernel, &user);
    all = seconds(kernel) + seconds(user) - seconds(idle);
    GetProcessTimes(GetCurrentProcess(), &created, &ended, &kernel, &user);
    own = seconds(kernel) + seconds(user);
#endif
  }
};

struct Options : Asked {
  int rounds = 5, threads = 8;
  bool objects = true;
};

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
  const char *name = "";
  bool shared = false;
  LightGatherer gatherer;
  /* Milliseconds, but for the two of nanoseconds a ray. */
  Column trees, copies, scene, gather, ns, cpu, movedTrees, movedAll, other;
  double millionRays = 0.0;
  uint64_t hash = 0;
};

bool run(Way *way, const RenderWorld &w, const Options &o, Gathered *g)
{
  GatherSettings s;
  s.threads = o.threads;
  const coredcc::Status status = way->gatherer.gather(w, s, o.size, o.size, g);
  if (!status.ok() || g->warning.size() > 0) {
    printf("%s: not gathered: %s%s\n", way->name, status.toString().c_str(), g->warning.c_str());
    return false;
  }
  return true;
}

/* With new trees, and again with them kept. */
bool measure(Way *w, const RenderWorld &world, const Options &o)
{
  Gathered g;
  w->gatherer.clear();
  const Busy before;
  if (!run(w, world, o, &g)) {
    return false;
  }
  w->trees.add((g.times.tree + g.times.copies) * 1000.0);
  w->copies.add(g.times.copies * 1000.0);
  w->scene.add(g.times.scene * 1000.0);
  const uint64_t hash = g.hash();
  const Busy again;
  if (!run(w, world, o, &g)) {
    return false;
  }
  const Busy after;
  w->cpu.add((after.own - again.own) * 1e9 / double(g.counts.rays()));
  w->other.add(((after.all - before.all) - (after.own - before.own)) / (after.clock - before.clock));
  w->gather.add(g.times.gather * 1000.0);
  w->ns.add(g.times.gather * 1e9 / double(g.counts.rays()));
  w->millionRays = double(g.counts.rays()) * 1e-6;
  if (hash != g.hash()) {
    printf("%s: NOT THE SAME LIGHT\n", w->name);
  }
  if (w->hash == 0) {
    w->hash = hash;
  }
  return true;
}

int times(const Options &o)
{
  const std::unique_ptr<Model> model = makeModel(o);
  Way ways[2];
  ways[0].name = "objects";
  ways[1].name = "copies";
  ways[1].shared = true;
  printf("\n## %s, %d copies, %d triangles, depth %g, leaves %g%s: %zu copies in the list, %zu meshes, %.3f M triangles in full\n",
         o.kind.c_str(), o.copies, o.triangles, o.depth, o.leaves, o.inside ? ", inside" : "", model->list.copies.size(),
         model->list.meshes.size(), double(model->triangles()) * 1e-6);
  uint64_t version = 1;
  for (int r = 0; r < o.rounds; r++) {
    for (const bool moved : {false, true}) {
      if (moved) {
        model->move(r);
      }
      const RenderWorld shared = model->world(true, version++);
      const RenderWorld flat = o.objects ? model->world(false, 1) : RenderWorld();
      for (int k = 0; k < 2; k++) {
        Way &w = ways[r % 2 == 0 ? k : 1 - k];
        if (!w.shared && !o.objects) {
          continue;
        }
        const RenderWorld &world = w.shared ? shared : flat;
        if (!moved) {
          if (!measure(&w, world, o)) {
            return 1;
          }
          continue;
        }
        Gathered g;
        if (!run(&w, world, o, &g)) {
          return 1;
        }
        w.movedTrees.add((g.times.tree + g.times.copies) * 1000.0);
        w.movedAll.add(g.times.total * 1000.0);
        w.gatherer.clear();
      }
    }
  }
  printf("| Way | Trees, ms: best / median | of it copies | Reading materials, ms | Gather, ms: best / median | ns a ray | CPU ns a ray "
         "| M rays | After a move: trees | all | Other cores | Hash |\n|---|---|---|---|---|---|---|---|---|---|---|---|\n");
  for (const Way &w : ways) {
    if (w.gather.v.empty()) {
      continue;
    }
    printf("| %s | %.1f / %.1f | %.1f | %.1f | %.0f / %.0f | %.0f / %.0f | %.0f / %.0f | %.2f | %.1f / %.1f | %.0f / %.0f | %.1f | %016llx |\n",
           w.name, w.trees.best(), w.trees.median(), w.copies.median(), w.scene.median(), w.gather.best(), w.gather.median(),
           w.ns.best(), w.ns.median(), w.cpu.best(), w.cpu.median(), w.millionRays, w.movedTrees.best(), w.movedTrees.median(),
           w.movedAll.best(), w.movedAll.median(), w.other.median(), static_cast<unsigned long long>(w.hash));
  }
  fflush(stdout);
  return 0;
}

} // namespace

int main(int argc, char **argv)
{
  Options o;
  if (argc < 4) {
    fprintf(stderr, "see the top of times.cc\n");
    return 2;
  }
  o.kind = argv[1];
  o.copies = atoi(argv[2]);
  o.triangles = atoi(argv[3]);
  for (int i = 4; i < argc; i++) {
    const std::string name = argv[i];
    if (name == "--inside") {
      o.inside = true;
      continue;
    }
    if (name == "--no-flat") {
      o.objects = false;
      continue;
    }
    if (name == "--wires-flat") {
      o.wiresFlat = true;
      continue;
    }
    const char *value = ++i < argc ? argv[i] : "";
    if (name == "--depth") {
      o.depth = atof(value);
    }
    else if (name == "--leaves") {
      o.leaves = atof(value);
    }
    else if (name == "--rounds") {
      o.rounds = atoi(value);
    }
    else if (name == "--threads") {
      o.threads = atoi(value);
    }
    else if (name == "--size") {
      o.size = uint32_t(atoi(value));
    }
    else {
      fprintf(stderr, "unknown: %s\n", name.c_str());
      return 2;
    }
  }
  return times(o);
}
