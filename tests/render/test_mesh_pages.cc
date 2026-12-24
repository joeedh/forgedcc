/* Meshes as ranges of a few large pages, without a GPU (docs/plans/2026-12-24-mesh-gpu-packing.md): render/pages/ranges.h
 * against a plain list, render/pages/page_plan.h's rules, and how many pages some scenes need and how full they are.
 *
 *   forgedcc_mesh_pages_tests ranges|rules|random|counts */
#include "forgedcc/render/pages/page_plan.h"

#include <chrono>
#include <cstdio>
#include <cstring>

using namespace forgedcc::render;
using litestl::util::Vector;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    /* A random test that goes wrong fails at every step after it. */
    if (failures < 20) {
      printf("FAILED (line %d): %s\n", line, what);
    }
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

constexpr PageKind V = PageKind::Vertex, I = PageKind::Index;

/* A small generator of our own, so every run sees the same sizes. */
struct Random {
  uint64_t state = 0x2545f4914f6cdd1dull;
  double next()
  {
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    return double(state >> 11) / double(1ull << 53);
  }
  /* A whole number from a to b, both included. */
  uint32_t whole(uint32_t a, uint32_t b)
  {
    const uint32_t n = a + uint32_t(next() * (double(b - a) + 1.0));
    return n > b ? b : n;
  }
};

/* ---- ranges ---- */

/* The page as a plain list with a byte for each element: 1 for one that is taken. */
struct PlainPage {
  Vector<uint8_t> taken;

  uint32_t firstFit(uint32_t count) const
  {
    uint32_t run = 0;
    for (uint32_t i = 0; count > 0 && i < taken.size(); i++) {
      run = taken[i] ? 0 : run + 1;
      if (run == count) {
        return i + 1 - count;
      }
    }
    return RangeAllocator::kNone;
  }
  void set(uint32_t first, uint32_t count, uint8_t to)
  {
    for (uint32_t i = first; i < first + count; i++) {
      taken[i] = to;
    }
  }
  bool sameAs(const RangeAllocator &a) const
  {
    uint32_t free = 0;
    int runs = 0;
    for (uint32_t i = 0; i < taken.size(); i++) {
      if (taken[i]) {
        continue;
      }
      if (i == 0 || taken[i - 1]) {
        if (runs >= int(a.freeRanges().size()) || a.freeRanges()[runs].first != i) {
          return false;
        }
        runs++;
      }
      free++;
      const Range &r = a.freeRanges()[runs - 1];
      if (i >= r.first + r.count) {
        return false;
      }
    }
    uint32_t listed = 0;
    for (const Range &r : a.freeRanges()) {
      listed += r.count;
    }
    return runs == int(a.freeRanges().size()) && free == a.freeCount() && listed == free;
  }
};

void testRangesRandom()
{
  constexpr uint32_t kSize = 2000;
  Random r;
  RangeAllocator a(kSize);
  PlainPage plain;
  plain.taken.resize(kSize);
  plain.set(0, kSize, 0);
  Vector<Range> held;
  int refused = 0;
  size_t mostHeld = 0, mostFree = 0;
  for (int step = 0; step < 20000; step++) {
    if (r.next() < 0.55 || held.size() == 0) {
      const uint32_t count = r.next() < 0.9 ? r.whole(0, 20) : r.whole(0, 400);
      const uint32_t first = a.allocate(count);
      CHECK(first == plain.firstFit(count));
      if (first == RangeAllocator::kNone) {
        refused++;
      }
      else {
        plain.set(first, count, 1);
        held.append({first, count});
      }
    }
    else {
      const int at = int(r.whole(0, uint32_t(held.size()) - 1));
      Range f = held[at];
      if (f.count > 1 && r.next() < 0.1) {
        /* Only its second half. */
        const uint32_t keep = f.count / 2;
        held[at].count = keep;
        f = {f.first + keep, f.count - keep};
      }
      else {
        held.remove_at(at, true);
      }
      CHECK(a.free(f.first, f.count));
      plain.set(f.first, f.count, 0);
      CHECK(!a.free(f.first, f.count));
    }
    CHECK(plain.sameAs(a));
    mostHeld = held.size() > mostHeld ? held.size() : mostHeld;
    mostFree = a.freeRanges().size() > mostFree ? a.freeRanges().size() : mostFree;
  }
  while (held.size() > 0) {
    const int at = int(r.whole(0, uint32_t(held.size()) - 1));
    CHECK(a.free(held[at].first, held[at].count));
    held.remove_at(at, true);
  }
  CHECK(a.empty() && a.freeRanges().size() == 1 && a.freeRanges()[0].first == 0 && a.freeRanges()[0].count == kSize);
  printf("20,000 random steps: at most %d ranges held and %d free ones, %d requests refused\n", int(mostHeld),
         int(mostFree), refused);
}

void testRangesLimits()
{
  RangeAllocator none;
  CHECK(none.size() == 0 && none.empty() && none.allocate(1) == RangeAllocator::kNone);
  RangeAllocator a(100);
  CHECK(a.allocate(0) == RangeAllocator::kNone && a.empty());
  CHECK(a.allocate(101) == RangeAllocator::kNone && a.empty());
  CHECK(a.allocate(100) == 0 && a.freeCount() == 0 && a.freeRanges().size() == 0);
  CHECK(a.allocate(1) == RangeAllocator::kNone);
  CHECK(a.free(0, 100) && a.empty());
  /* Used up one at a time. */
  for (uint32_t i = 0; i < 100; i++) {
    CHECK(a.allocate(1) == i);
  }
  CHECK(a.allocate(1) == RangeAllocator::kNone);
  /* Two free elements that don't touch hold no range of 2. */
  CHECK(a.free(10, 1) && a.free(12, 1) && a.allocate(2) == RangeAllocator::kNone);
  CHECK(a.free(11, 1) && a.freeRanges().size() == 1 && a.allocate(3) == 10);
  /* What can't be freed changes nothing. */
  CHECK(a.free(50, 10));
  CHECK(!a.free(50, 10) && !a.free(45, 6) && !a.free(59, 2) && !a.free(40, 30) && !a.free(55, 1));
  CHECK(!a.free(99, 2) && !a.free(101, 0) && !a.free(5, 0xffffffffu));
  CHECK(a.free(100, 0) && a.freeCount() == 10 && a.freeRanges().size() == 1);
}

/* ---- the plan's rules ---- */

int alive(const PagePlan &p, PageKind kind)
{
  int n = 0;
  for (const PagePlan::Page &page : p.pages()) {
    n += page.size > 0 && page.kind == kind ? 1 : 0;
  }
  return n;
}

const PagePlan::Page &pageOf(const PagePlan &p, RangeId id)
{
  return p.pages()[p.range(id).page];
}

/* One range asked for in a sync of its own. */
RangeId add(PagePlan &p, PageKind kind, uint32_t count)
{
  RangeId id = 0;
  p.begin();
  CHECK(p.want(kind, count, &id).ok());
  p.place();
  p.end();
  return id;
}

void testSizes(PageKind kind)
{
  const PageRules &rules = kPageRules[int(kind)];
  {
    PagePlan p;
    CHECK(add(p, kind, 0) == 0 && p.pages().size() == 0 && p.made().size() == 0);
    const RangeId one = add(p, kind, 1);
    CHECK(one != 0 && p.moved(one) && p.range(one).first == 0 && p.range(one).capacity == 1);
    CHECK(p.made().size() == 1 && pageOf(p, one).size == rules.smallest && !pageOf(p, one).own);
    /* The rest of the page, then one more element: a page of twice the size. */
    const RangeId rest = add(p, kind, rules.smallest - 1);
    CHECK(p.made().size() == 0 && !p.moved(one) && p.range(rest).page == p.range(one).page);
    CHECK(pageOf(p, one).ranges.freeCount() == 0);
    const RangeId next = add(p, kind, 1);
    CHECK(p.made().size() == 1 && pageOf(p, next).size == 2 * rules.smallest);
  }
  {
    PagePlan p;
    CHECK(pageOf(p, add(p, kind, rules.smallest)).size == rules.smallest);
  }
  {
    PagePlan p;
    CHECK(pageOf(p, add(p, kind, rules.smallest + 1)).size == 2 * rules.smallest);
  }
  {
    /* The largest range that shares: 1/8 of the largest page. Such ranges fill pages that double up to the largest,
     * and then two more of the largest. */
    PagePlan p;
    const uint32_t most = rules.sharedMost();
    Vector<RangeId> ids;
    for (int i = 0; i < 1 + 2 + 4 + 8 + 8 + 1; i++) {
      ids.append(add(p, kind, most));
      CHECK(!pageOf(p, ids.last()).own && p.range(ids.last()).capacity == most);
    }
    CHECK(p.pages().size() == 6);
    for (int i = 0; i < 6 && i < int(p.pages().size()); i++) {
      CHECK(p.pages()[i].size == (i < 3 ? most << i : rules.largest));
    }
    /* Everything goes: one of the largest stays, and holds the next range. */
    p.begin();
    for (RangeId &id : ids) {
      p.release(&id);
      CHECK(id == 0);
    }
    CHECK(alive(p, kind) == 6);
    p.end();
    CHECK(p.released().size() == 5 && alive(p, kind) == 1 && p.pages()[3].size == rules.largest);
    const RangeId again = add(p, kind, 1);
    CHECK(p.made().size() == 0 && p.range(again).page == 3);
  }
  {
    /* One more element: a page of its own, a quarter larger. The mesh grows into it, and then gets another. */
    PagePlan p;
    const uint32_t count = rules.sharedMost() + 1, room = count + count / 4;
    RangeId id = add(p, kind, count);
    CHECK(pageOf(p, id).own && pageOf(p, id).size == room && p.range(id).capacity == room);
    const RangeId small = add(p, kind, 1);
    CHECK(p.range(small).page != p.range(id).page && pageOf(p, small).size == rules.smallest);
    p.begin();
    CHECK(p.want(kind, room, &id).ok());
    p.place();
    CHECK(!p.moved(id) && p.made().size() == 0);
    const int old = p.range(id).page;
    CHECK(p.want(kind, room + 1, &id).ok());
    p.place();
    CHECK(p.moved(id) && p.made().size() == 1 && p.range(id).page != old);
    CHECK(p.released().size() == 0);
    p.end();
    CHECK(p.released().size() == 1 && p.released()[0] == old && alive(p, kind) == 2);
    /* An empty page of its own doesn't stay, not even as the only empty one. */
    p.begin();
    p.release(&id);
    p.end();
    CHECK(p.released().size() == 1 && alive(p, kind) == 1);
  }
  {
    /* The most that a buffer holds. */
    PagePlan p;
    RangeId id = add(p, kind, rules.limit), none = 0;
    CHECK(p.range(id).capacity == rules.limit && pageOf(p, id).size == rules.limit);
    const RangeId near = add(p, kind, rules.limit - 1);
    CHECK(p.range(near).capacity == rules.limit);
    p.begin();
    CHECK(!p.want(kind, rules.limit + 1, &none).ok() && none == 0);
    CHECK(!p.want(kind, rules.limit + 1, &id).ok() && p.range(id).capacity == rules.limit);
    p.place();
    CHECK(!p.moved(id) && p.made().size() == 0);
    p.end();
  }
}

void testRules()
{
  testSizes(V);
  testSizes(I);
  CHECK(uint64_t(kPageRules[int(V)].limit) * 12 <= 256u << 20 && uint64_t(kPageRules[int(I)].limit) * 4 == 256u << 20);

  /* A mesh's three ranges, the turned indices in a second place() of the same sync. */
  PagePlan p;
  RangeId v = 0, i = 0, turned = 0;
  p.begin();
  CHECK(p.want(V, 24, &v).ok() && p.want(I, 36, &i).ok());
  p.place();
  CHECK(p.made().size() == 2);
  CHECK(p.want(I, 36, &turned).ok());
  p.place();
  p.end();
  CHECK(p.made().size() == 2 && p.moved(v) && p.moved(i) && p.moved(turned));
  CHECK(pageOf(p, v).kind == V && pageOf(p, i).kind == I && p.range(turned).page == p.range(i).page);
  CHECK(p.range(i).first == 0 && p.range(turned).first == 36);

  /* Shrunk to nothing and back: the range stays. */
  for (uint32_t count : {0u, 24u}) {
    p.begin();
    CHECK(p.want(V, count, &v).ok());
    p.place();
    p.end();
    CHECK(!p.moved(v) && p.range(v).capacity == 24);
  }

  /* Outgrown with room behind it: the same first element, and still counted as moved. Others don't move. */
  p.begin();
  CHECK(p.want(V, 30, &v).ok());
  p.place();
  p.end();
  CHECK(p.moved(v) && p.range(v).first == 0 && p.range(v).capacity == 30 && !p.moved(i) && !p.moved(turned));

  /* Freed first, whatever the order of the calls: a new range asked for before the release takes the old one's room. */
  p.begin();
  RangeId w = 0;
  CHECK(p.want(I, 36, &w).ok());
  p.release(&i);
  p.place();
  p.end();
  CHECK(i == 0 && p.range(w).first == 0 && p.made().size() == 0);

  /* Asked for twice before place(): the last count holds. Released before place(): nothing, and its number is free. */
  RangeId a = 0, b = 0, c = 0;
  p.begin();
  CHECK(p.want(V, 10, &a).ok() && p.want(V, 20, &a).ok() && p.want(V, 500, &b).ok());
  const RangeId was = b;
  p.release(&b);
  CHECK(p.want(I, 7, &c).ok());
  p.place();
  p.end();
  CHECK(p.range(a).capacity == 20 && c == was && pageOf(p, c).kind == I && p.range(c).capacity == 7);
  CHECK(p.pages()[p.range(v).page].ranges.freeCount() == kPageRules[int(V)].smallest - 30 - 20);
  CHECK(p.pages()[p.range(w).page].ranges.freeCount() == kPageRules[int(I)].smallest - 36 - 36 - 7);

  p.clear();
  CHECK(p.pages().size() == 0 && p.made().size() == 0 && p.released().size() == 0);
  CHECK(pageOf(p, add(p, V, 1)).size == kPageRules[int(V)].smallest);
}

/* ---- random syncs ---- */

struct Held {
  RangeId id = 0;
  PageKind kind = V;
  uint32_t count = 0;
  PageRange before;
};

/* No overlaps, everything inside its page, and each page's free elements are those that no range has. Only during a sync
 * may a page made for one range be empty. */
bool sound(const PagePlan &p, const Vector<Held> &held, bool ended)
{
  Vector<PageRange> ranges;
  bool ok = true;
  for (const Held &h : held) {
    if (h.id != 0) {
      ok = ok && p.range(h.id).page >= 0 && pageOf(p, h.id).kind == h.kind && p.range(h.id).capacity >= h.count;
      ranges.append(p.range(h.id));
    }
  }
  if (!ok) {
    return false;
  }
  ranges.sort([](const PageRange &a, const PageRange &b) {
    return a.page != b.page ? a.page - b.page : a.first < b.first ? -1 : a.first > b.first ? 1 : 0;
  });
  int at = 0;
  for (int page = 0; page < int(p.pages().size()); page++) {
    const PagePlan::Page &g = p.pages()[page];
    uint32_t end = 0, used = 0;
    int members = 0;
    for (; at < int(ranges.size()) && ranges[at].page == page; at++) {
      ok = ok && ranges[at].first >= end && ranges[at].capacity <= g.size - ranges[at].first;
      end = ranges[at].first + ranges[at].capacity;
      used += ranges[at].capacity;
      members++;
    }
    ok = ok && g.size - used == g.ranges.freeCount() && (!g.own || members == 1 || (members == 0 && !ended));
  }
  return ok && at == int(ranges.size());
}

void testRandom()
{
  Random r;
  PagePlan p;
  Vector<Held> held;
  /* The buffers that an owner would have, from made() and released() alone: the size by page number. */
  Vector<uint32_t> buffers;
  int made = 0, released = 0, moves = 0, large = 0;
  auto size = [&](PageKind kind) {
    const uint32_t most = kPageRules[int(kind)].sharedMost();
    const double pick = r.next();
    return pick < 0.05 ? 0 : pick < 0.8 ? r.whole(1, 300) : pick < 0.97 ? r.whole(1, most) : r.whole(most, 4 * most);
  };
  auto takeMade = [&]() {
    for (int page : p.made()) {
      while (int(buffers.size()) <= page) {
        buffers.append(0);
      }
      if (buffers[page] == 0) {
        buffers[page] = p.pages()[page].size;
        made++;
      }
    }
  };
  for (int sync = 0; sync < 4000; sync++) {
    p.begin();
    for (Held &h : held) {
      h.before = h.id != 0 ? p.range(h.id) : PageRange();
    }
    Vector<bool> outgrown;
    outgrown.resize(held.size());
    for (bool &o : outgrown) {
      o = false;
    }
    for (int phase = 0; phase < 2; phase++) {
      const int edits = int(r.whole(0, 12));
      for (int e = 0; e < edits; e++) {
        const double pick = r.next();
        /* Now and then nearly everything goes, so that pages empty. */
        if (pick < 0.002) {
          for (int k = int(held.size()) - 1; k >= 0; k--) {
            if (r.next() < 0.95) {
              p.release(&held[k].id);
              held.remove_at(k, true);
              outgrown.remove_at(k, true);
            }
          }
        }
        else if (pick < 0.4 || held.size() == 0) {
          Held h;
          h.kind = r.next() < 0.5 ? V : I;
          h.count = size(h.kind);
          CHECK(p.want(h.kind, h.count, &h.id).ok() && (h.id == 0) == (h.count == 0));
          large += h.count > kPageRules[int(h.kind)].sharedMost() ? 1 : 0;
          held.append(h);
          outgrown.append(true);
        }
        else {
          const int k = int(r.whole(0, uint32_t(held.size()) - 1));
          Held &h = held[k];
          if (pick < 0.65) {
            p.release(&h.id);
            CHECK(h.id == 0);
            held.remove_at(k, true);
            outgrown.remove_at(k, true);
          }
          else {
            h.count = r.next() < 0.5 ? h.count + r.whole(0, 20) : size(h.kind);
            const uint32_t room = h.id != 0 ? p.range(h.id).capacity : 0;
            CHECK(p.want(h.kind, h.count, &h.id).ok());
            outgrown[k] = outgrown[k] || h.count > room;
          }
        }
      }
      p.place();
      takeMade();
      /* A new range that was changed to 0 elements before place() has none; drop it, so that the checks see ranges. */
      for (Held &h : held) {
        if (h.id != 0 && p.range(h.id).page < 0) {
          CHECK(h.count == 0);
          p.release(&h.id);
        }
      }
      CHECK(sound(p, held, false));
    }
    for (int k = 0; k < int(held.size()); k++) {
      const Held &h = held[k];
      if (h.id == 0) {
        continue;
      }
      const PageRange &now = p.range(h.id);
      if (p.moved(h.id)) {
        moves++;
        CHECK(outgrown[k]);
      }
      else {
        CHECK(now.page == h.before.page && now.first == h.before.first && now.capacity == h.before.capacity);
      }
    }
    CHECK(p.released().size() == 0);
    p.end();
    for (int page : p.released()) {
      CHECK(buffers[page] > 0);
      buffers[page] = 0;
      released++;
    }
    CHECK(sound(p, held, true));
    int empty[kPageKinds] = {0, 0};
    CHECK(buffers.size() == p.pages().size());
    for (int i = 0; i < int(p.pages().size()) && i < int(buffers.size()); i++) {
      const PagePlan::Page &g = p.pages()[i];
      CHECK(buffers[i] == g.size);
      empty[int(g.kind)] += g.size > 0 && g.ranges.empty() ? 1 : 0;
    }
    CHECK(empty[0] <= 1 && empty[1] <= 1);
  }
  printf("4,000 random syncs: %d moves, %d large ranges asked for, %d pages made, %d released, %d ranges at the end\n",
         moves, large, made, released, int(held.size()));
  p.begin();
  for (Held &h : held) {
    p.release(&h.id);
  }
  p.end();
  CHECK(alive(p, V) <= 1 && alive(p, I) <= 1);
  for (const PagePlan::Page &g : p.pages()) {
    CHECK(g.size == 0 || (!g.own && g.ranges.empty() && g.ranges.freeRanges().size() == 1));
  }
}

/* ---- how many pages, and how full ---- */

struct MeshSize {
  uint32_t vertices = 0, indices = 0;
  RangeId v = 0, i = 0;
};

struct Counts {
  int alive = 0;
  int empty = 0;
  /* Of the elements of pages that aren't empty, the part that meshes asked for; 1 with no such page. */
  double fill = 1.0;
};

/* A scene's meshes through a PagePlan, one call of sync() a picture. */
struct Scene {
  PagePlan plan;
  Vector<MeshSize> meshes;
  /* A cut's: released by dropCut(). */
  Vector<MeshSize> cut;
  Vector<MeshSize> gone;
  int made[kPageKinds] = {0, 0};

  void sync()
  {
    plan.begin();
    for (MeshSize &m : gone) {
      plan.release(&m.v);
      plan.release(&m.i);
    }
    gone.clear();
    for (Vector<MeshSize> *list : {&meshes, &cut}) {
      for (MeshSize &m : *list) {
        CHECK(plan.want(V, m.vertices, &m.v).ok() && plan.want(I, m.indices, &m.i).ok());
      }
    }
    plan.place();
    made[0] = made[1] = 0;
    for (int page : plan.made()) {
      made[int(plan.pages()[page].kind)]++;
    }
    plan.end();
  }
  void dropCut()
  {
    for (MeshSize &m : cut) {
      gone.append(m);
    }
    cut.clear();
  }
  Counts counts(PageKind kind) const
  {
    Counts c;
    double wanted = 0.0, sizes = 0.0;
    for (const Vector<MeshSize> *list : {&meshes, &cut}) {
      for (const MeshSize &m : *list) {
        wanted += kind == V ? m.vertices : m.indices;
      }
    }
    for (const PagePlan::Page &p : plan.pages()) {
      if (p.size > 0 && p.kind == kind) {
        c.alive++;
        c.empty += p.ranges.empty() ? 1 : 0;
        sizes += p.ranges.empty() ? 0.0 : double(p.size);
      }
    }
    c.fill = sizes > 0.0 ? wanted / sizes : 1.0;
    return c;
  }
  void print(const char *what) const
  {
    const Counts v = counts(V), i = counts(I);
    printf("%-34s vertex: made %d, alive %d (%d empty), %2.0f%% full; index: made %d, alive %d (%d empty), %2.0f%% full\n",
           what, made[0], v.alive, v.empty, v.fill * 100.0, made[1], i.alive, i.empty, i.fill * 100.0);
  }
};

void addBoxes(Scene &s, int count)
{
  for (int k = 0; k < count; k++) {
    s.meshes.append({24, 36});
  }
}

/* A cut through every box: what is left of it, and its cut face. */
void addCut(Scene &s, Random &r)
{
  for (int k = 0; k < int(s.meshes.size()); k++) {
    s.cut.append({r.whole(24, 30), r.whole(12, 20) * 3});
    const uint32_t corners = r.whole(3, 6);
    s.cut.append({corners, (corners - 2) * 3});
  }
}

void testCuts()
{
  Random r;
  Scene s;
  addBoxes(s, 4000);
  s.sync();
  s.print("4,000 boxes");
  addCut(s, r);
  s.sync();
  s.print("  first cut");
  CHECK(s.made[0] <= 2 && s.made[1] <= 2);
  for (int cut = 0; cut < 3; cut++) {
    s.dropCut();
    addCut(s, r);
    const auto start = std::chrono::steady_clock::now();
    s.sync();
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
    s.print("  another cut");
    printf("    its sync took %.2f ms\n", took.count());
    CHECK(s.made[0] == 0 && s.made[1] == 0);
  }
  s.dropCut();
  s.sync();
  s.print("  no cut");
  CHECK(s.counts(V).empty <= 1 && s.counts(I).empty <= 1);
  addCut(s, r);
  s.sync();
  s.print("  a cut again");
  CHECK(s.made[0] == 0 && s.made[1] == 0);
  CHECK(s.counts(V).fill > 0.6 && s.counts(I).fill > 0.6);
}

void testLarge()
{
  Scene s;
  for (int k = 0; k < 10; k++) {
    s.meshes.append({530000, 3180000});
  }
  s.sync();
  s.print("10 meshes of 530,000 vertices");
  CHECK(s.made[0] == 10 && s.made[1] == 10 && s.counts(V).fill > 0.79 && s.counts(I).fill > 0.79);

  Scene first;
  first.meshes.append({900000, 5400000});
  first.sync();
  first.print("a first mesh of 900,000 vertices");
  CHECK(first.made[0] == 1 && first.made[1] == 1 && first.counts(V).fill > 0.79 && first.counts(I).fill > 0.79);
  addBoxes(first, 4000);
  first.sync();
  first.print("  and then 4,000 boxes");
  CHECK(first.made[0] == 3);
}

/* A mesh of 100,000 vertices beside 4,000 boxes that grows with every edit. */
void testGrowing(bool meshFirst, uint32_t vertices, uint32_t indices)
{
  Scene s;
  if (!meshFirst) {
    addBoxes(s, 4000);
  }
  s.meshes.append({100000, 150000});
  const int at = int(s.meshes.size()) - 1;
  if (meshFirst) {
    addBoxes(s, 4000);
  }
  s.sync();
  char title[80];
  snprintf(title, sizeof title, "growing by %u, %s the boxes", vertices, meshFirst ? "before" : "after");
  s.print(title);
  int made[kPageKinds] = {s.made[0], s.made[1]}, most[kPageKinds] = {0, 0};
  double lowest[kPageKinds] = {1.0, 1.0};
  for (int edit = 0; edit < 8000; edit++) {
    s.meshes[at].vertices += vertices;
    s.meshes[at].indices += indices;
    s.sync();
    for (int k = 0; k < kPageKinds; k++) {
      const Counts c = s.counts(PageKind(k));
      made[k] += s.made[k];
      most[k] = c.alive > most[k] ? c.alive : most[k];
      lowest[k] = c.fill < lowest[k] ? c.fill : lowest[k];
    }
  }
  s.print("  after 8,000 edits");
  printf("    in all: vertex pages made %d, at most %d alive, at least %.0f%% full; index %d, %d, %.0f%%\n", made[0], most[0],
         lowest[0] * 100.0, made[1], most[1], lowest[1] * 100.0);
  CHECK(made[0] <= 20 && made[1] <= 20 && most[0] <= 6 && most[1] <= 6);
  CHECK(lowest[0] > 0.3 && lowest[1] > 0.3);
}

/* Boxes extruded at random, one a picture: 16 vertices and 24 indices more. */
void testExtrusions()
{
  Random r;
  Scene s;
  addBoxes(s, 4000);
  s.sync();
  int made[kPageKinds] = {0, 0};
  double lowest[kPageKinds] = {1.0, 1.0};
  for (int edit = 0; edit < 40000; edit++) {
    MeshSize &m = s.meshes[int(r.whole(0, 3999))];
    m.vertices += 16;
    m.indices += 24;
    /* Only the edited mesh asks, as when the others' versions are the same. */
    s.plan.begin();
    CHECK(s.plan.want(V, m.vertices, &m.v).ok() && s.plan.want(I, m.indices, &m.i).ok());
    s.plan.place();
    for (int page : s.plan.made()) {
      made[int(s.plan.pages()[page].kind)]++;
    }
    s.plan.end();
    if (edit % 100 == 0 || edit == 39999) {
      for (int k = 0; k < kPageKinds; k++) {
        const double fill = s.counts(PageKind(k)).fill;
        lowest[k] = fill < lowest[k] ? fill : lowest[k];
      }
    }
  }
  s.made[0] = made[0];
  s.made[1] = made[1];
  s.print("40,000 extrusions of 4,000 boxes");
  printf("    at least %.0f%% and %.0f%% full\n", lowest[0] * 100.0, lowest[1] * 100.0);
  /* The lowest is just after a new page, which is larger than all the others together. */
  CHECK(lowest[0] > 0.35 && lowest[1] > 0.35 && made[0] <= 6 && made[1] <= 6);
}

void testCounts()
{
  testCuts();
  testLarge();
  for (bool meshFirst : {false, true}) {
    testGrowing(meshFirst, 16, 24);
    testGrowing(meshFirst, 160, 240);
  }
  testExtrusions();
}

} // namespace

int main(int argc, char **argv)
{
  const char *name = argc == 2 ? argv[1] : "";
  if (strcmp(name, "ranges") == 0) {
    testRangesLimits();
    testRangesRandom();
  }
  else if (strcmp(name, "rules") == 0) {
    testRules();
  }
  else if (strcmp(name, "random") == 0) {
    testRandom();
  }
  else if (strcmp(name, "counts") == 0) {
    testCounts();
  }
  else {
    printf("usage: forgedcc_mesh_pages_tests ranges|rules|random|counts\n");
    return 1;
  }
  printf("%s: %s\n", name, failures == 0 ? "passed" : "FAILED");
  return failures == 0 ? 0 : 1;
}
