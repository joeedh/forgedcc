/* The groups of casters without a GPU (stage 4a of docs/plans/2026-12-17-renderer-pipeline-implementation.md,
 * "Tests"): render/lights/cast_groups.h's rules on random boxes and a floor.
 *
 *   forgedcc_cast_groups_tests cast_groups */
#include "forgedcc/render/lights/cast_groups.h"

#include "litestl/util/map.h"

#include <cstdio>
#include <cstring>
#include <span>

using namespace forgedcc::render;
using litestl::util::Vector;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

/* A small generator of our own, so every run sees the same boxes. */
struct Random {
  uint64_t state = 0x2545f4914f6cdd1dull;
  double next()
  {
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    return double(state >> 11) / double(1ull << 53);
  }
  double between(double a, double b)
  {
    return a + (b - a) * next();
  }
};

Bounds3d box(double3 centre, double3 half)
{
  Bounds3d b;
  b.add(centre - half);
  b.add(centre + half);
  return b;
}

Caster randomBox(Random &r, uint32_t id)
{
  const double3 c(r.between(-50, 50), r.between(-50, 50), r.between(0.5, 5));
  const double3 h(r.between(0.1, 1), r.between(0.1, 1), r.between(0.1, 1));
  return {id, box(c, h)};
}

Caster floorCaster(uint32_t id)
{
  return {id, box(double3(0, 0, -0.05), double3(60, 60, 0.05))};
}

std::span<const Caster> spanOf(const Vector<Caster> &v)
{
  return std::span<const Caster>(v.data(), v.size());
}

double summed(const Vector<CastMembers> &groups)
{
  double s = 0.0;
  for (const CastMembers &g : groups) {
    s += boundsSurface(g.bounds);
  }
  return s;
}

bool holds(const Bounds3d &outer, const Bounds3d &inner)
{
  return outer.contains(inner.min) && outer.contains(inner.max);
}

/* Every caster in exactly one group, none over the size, each group's bounds hold its members, and each member's place
 * in the casters is right. */
bool valid(const Vector<Caster> &casters, const Vector<CastMembers> &groups)
{
  litestl::util::Map<uint32_t, int> index, seen;
  for (int i = 0; i < int(casters.size()); i++) {
    index.insert(casters[i].id, i);
  }
  bool ok = true;
  size_t members = 0;
  for (const CastMembers &g : groups) {
    ok = ok && g.ids.size() > 0 && int(g.ids.size()) <= kCastGroupSize && g.at.size() == g.ids.size();
    for (int k = 0; k < int(g.ids.size()) && ok; k++) {
      const uint32_t id = g.ids[k];
      const int *at = index.lookup_ptr(id);
      ok = ok && at != nullptr && !seen.contains(id) && holds(g.bounds, casters[*at].bounds) &&
           g.at[k] == uint32_t(*at);
      seen.insert(id, 0);
      members++;
    }
  }
  return ok && members == casters.size();
}

/* The limits that hold after members change: against a fresh grouping, the groups and their surface. */
bool withinLimits(const Vector<Caster> &casters, const Vector<CastMembers> &groups)
{
  const Vector<CastMembers> fresh = groupCasters(spanOf(casters));
  return groups.size() <= 2 * fresh.size() + 1 && summed(groups) <= 2.0 * summed(fresh) * (1.0 + 1e-12);
}

const CastMembers *groupOf(const Vector<CastMembers> &groups, uint32_t id)
{
  for (const CastMembers &g : groups) {
    for (uint32_t m : g.ids) {
      if (m == id) {
        return &g;
      }
    }
  }
  return nullptr;
}

bool sameGroups(const Vector<CastMembers> &a, const Vector<CastMembers> &b)
{
  if (a.size() != b.size()) {
    return false;
  }
  for (int i = 0; i < int(a.size()); i++) {
    if (a[i].ids.size() != b[i].ids.size()) {
      return false;
    }
    for (int k = 0; k < int(a[i].ids.size()); k++) {
      if (a[i].ids[k] != b[i].ids[k]) {
        return false;
      }
    }
  }
  return true;
}

void testAfresh()
{
  Random r;
  Vector<Caster> casters;
  for (uint32_t i = 0; i < 1000; i++) {
    casters.append(randomBox(r, 10 + i));
  }
  casters.append(floorCaster(1));
  const Vector<CastMembers> groups = groupCasters(spanOf(casters));
  printf("1,000 boxes and a floor: %d groups\n", int(groups.size()));
  CHECK(valid(casters, groups));
  const CastMembers *floor = groupOf(groups, 1);
  CHECK(floor != nullptr && floor->ids.size() == 1);
  CHECK(groups.size() <= 1000 / kCastGroupSize + 2);
  /* The same casters in another order: the same groups. */
  Vector<Caster> reversed;
  for (int i = int(casters.size()) - 1; i >= 0; i--) {
    reversed.append(casters[i]);
  }
  CHECK(sameGroups(groups, groupCasters(spanOf(reversed))));
  CHECK(sameGroups(groups, groupCasters(spanOf(casters))));
}

void testEdits()
{
  Random r;
  Vector<Caster> casters;
  for (uint32_t i = 0; i < 1000; i++) {
    casters.append(randomBox(r, 10 + i));
  }
  casters.append(floorCaster(1));
  Vector<CastMembers> groups;
  CHECK(updateCastGroups(spanOf(casters), &groups));
  CHECK(sameGroups(groups, groupCasters(spanOf(casters))));
  uint32_t nextId = 5000;
  int moves = 0, additions = 0, removals = 0, fresh = 0;
  for (int edit = 0; edit < 500; edit++) {
    const double pick = r.next();
    bool membership = true;
    if (pick < 0.4) {
      /* Moved: anywhere, up to the scene's size. */
      Caster &c = casters[int(r.next() * double(casters.size())) % int(casters.size())];
      const double3 by(r.between(-20, 20), r.between(-20, 20), r.between(-1, 1));
      c.bounds.min += by;
      c.bounds.max += by;
      membership = false;
      moves++;
    }
    else if (pick < 0.7 || casters.size() < 10) {
      casters.append(randomBox(r, nextId++));
      additions++;
    }
    else {
      casters.remove_at(int(r.next() * double(casters.size())) % int(casters.size()));
      removals++;
    }
    const bool changed = updateCastGroups(spanOf(casters), &groups);
    CHECK(changed == membership);
    CHECK(valid(casters, groups));
    if (membership) {
      CHECK(withinLimits(casters, groups));
      fresh += sameGroups(groups, groupCasters(spanOf(casters))) ? 1 : 0;
    }
  }
  printf("500 edits: %d moves, %d additions, %d removals; a fresh grouping after %d; %d groups at the end, %d afresh\n",
         moves, additions, removals, fresh, int(groups.size()), int(groupCasters(spanOf(casters)).size()));
}

void testTakeover()
{
  /* Three of every four boxes removed: 63 groups of about 4 are more than twice 16 plus one, so the fresh grouping
   * takes over. One removed of every four leaves them. */
  Random r;
  Vector<Caster> casters;
  for (uint32_t i = 0; i < 1000; i++) {
    casters.append(randomBox(r, 10 + i));
  }
  Vector<CastMembers> groups;
  updateCastGroups(spanOf(casters), &groups);
  Vector<Caster> fewer;
  for (int i = 0; i < int(casters.size()); i++) {
    if (i % 4 != 0) {
      fewer.append(casters[i]);
    }
  }
  CHECK(updateCastGroups(spanOf(fewer), &groups));
  CHECK(valid(fewer, groups) && !sameGroups(groups, groupCasters(spanOf(fewer))));
  const size_t kept = groups.size();
  Vector<Caster> few;
  for (int i = 0; i < int(casters.size()); i++) {
    if (i % 4 == 1) {
      few.append(casters[i]);
    }
  }
  CHECK(updateCastGroups(spanOf(few), &groups));
  CHECK(valid(few, groups) && sameGroups(groups, groupCasters(spanOf(few))));
  printf("takeover: %d groups after a quarter went, %d after three quarters\n", int(kept), int(groups.size()));
}

void testFloorLast()
{
  Random r;
  Vector<Caster> casters;
  for (uint32_t i = 0; i < 100; i++) {
    casters.append(randomBox(r, 10 + i));
  }
  Vector<CastMembers> groups;
  updateCastGroups(spanOf(casters), &groups);
  casters.append(floorCaster(1));
  CHECK(updateCastGroups(spanOf(casters), &groups));
  CHECK(valid(casters, groups));
  const CastMembers *floor = groupOf(groups, 1);
  CHECK(floor != nullptr && floor->ids.size() == 1);
  /* A box added after the floor doesn't join it. */
  casters.append({2, box(double3(0, 0, 1), double3(0.5, 0.5, 0.5))});
  updateCastGroups(spanOf(casters), &groups);
  floor = groupOf(groups, 1);
  CHECK(floor != nullptr && floor->ids.size() == 1);
}

void testReplaced()
{
  /* Two clusters of 12, 40 apart, as two groups. The casters' list is the world's order, so a replacement takes
   * the place, and the slot, of the one it replaces. */
  Vector<Caster> casters;
  Vector<CastMembers> groups;
  groups.append(CastMembers());
  groups.append(CastMembers());
  for (uint32_t i = 0; i < 24; i++) {
    const double x = (i < 12 ? 0.0 : 40.0) + double(i % 4), y = double((i % 12) / 4);
    casters.append({100 + i, box(double3(x, y, 0.5), double3(0.4, 0.4, 0.4))});
    groups[i < 12 ? 0 : 1].ids.append(100 + i);
  }
  CHECK(!updateCastGroups(spanOf(casters), &groups));
  CHECK(groups.size() == 2 && valid(casters, groups));
  /* Box 103, in the first cluster, replaced by box 200 in the second: it joins the second's group. */
  casters[3] = {200, box(double3(42.0, 1.5, 0.5), double3(0.4, 0.4, 0.4))};
  CHECK(updateCastGroups(spanOf(casters), &groups));
  CHECK(valid(casters, groups) && groups.size() == 2);
  const CastMembers *a = groupOf(groups, 100), *b = groupOf(groups, 200);
  CHECK(a != nullptr && b != nullptr && a != b && a->ids.size() == 11 && b->ids.size() == 13);
  CHECK(b != nullptr && groupOf(groups, 112) == b);
}

} // namespace

int main(int argc, char **argv)
{
  if (argc != 2 || strcmp(argv[1], "cast_groups") != 0) {
    printf("usage: forgedcc_cast_groups_tests cast_groups\n");
    return 1;
  }
  testAfresh();
  testEdits();
  testTakeover();
  testFloorLast();
  testReplaced();
  printf("cast_groups: %s\n", failures == 0 ? "passed" : "FAILED");
  return failures == 0 ? 0 : 1;
}
