#include "forgedcc/render/lights/cast_groups.h"

#include "litestl/util/map.h"

namespace forgedcc::render {

using litestl::util::Map;
using litestl::util::Vector;

namespace {

void addBounds(Bounds3d *to, const Bounds3d &b)
{
  if (!b.empty()) {
    to->add(b.min);
    to->add(b.max);
  }
}

Bounds3d allBounds(std::span<const Caster> casters)
{
  Bounds3d all;
  for (const Caster &c : casters) {
    addBounds(&all, c.bounds);
  }
  return all;
}

/* The bits of @p v (10 of them) spread to every third bit. */
uint32_t spread(uint32_t v)
{
  v &= 0x3ff;
  v = (v | (v << 16)) & 0x030000ff;
  v = (v | (v << 8)) & 0x0300f00f;
  v = (v | (v << 4)) & 0x030c30c3;
  v = (v | (v << 2)) & 0x09249249;
  return v;
}

uint32_t mortonCode(const Bounds3d &b, const Bounds3d &all)
{
  uint32_t code = 0;
  for (int i = 0; i < 3; i++) {
    const double extent = all.max[i] - all.min[i];
    const double centre = 0.5 * (b.min[i] + b.max[i]);
    double q = extent > 0.0 ? (centre - all.min[i]) / extent * 1024.0 : 0.0;
    q = q < 0.0 ? 0.0 : (q > 1023.0 ? 1023.0 : q);
    code |= spread(uint32_t(q)) << i;
  }
  return code;
}

double summedSurface(const Vector<CastMembers> &groups)
{
  double s = 0.0;
  for (const CastMembers &g : groups) {
    s += boundsSurface(g.bounds);
  }
  return s;
}

} // namespace

double boundsSurface(const Bounds3d &b)
{
  if (b.empty()) {
    return 0.0;
  }
  const double x = b.max[0] - b.min[0], y = b.max[1] - b.min[1], z = b.max[2] - b.min[2];
  return 2.0 * (x * y + y * z + z * x);
}

double longestSide(const Bounds3d &b)
{
  if (b.empty()) {
    return 0.0;
  }
  double l = 0.0;
  for (int i = 0; i < 3; i++) {
    l = b.max[i] - b.min[i] > l ? b.max[i] - b.min[i] : l;
  }
  return l;
}

Vector<CastMembers> groupCasters(std::span<const Caster> casters)
{
  const Bounds3d all = allBounds(casters);
  const double limit = 0.5 * longestSide(all);
  struct Keyed {
    uint32_t code;
    uint32_t id;
    int at;
  };
  Vector<Keyed> large, rest;
  for (int i = 0; i < int(casters.size()); i++) {
    const Caster &c = casters[size_t(i)];
    if (longestSide(c.bounds) > limit) {
      large.append({0, c.id, i});
    }
    else {
      rest.append({mortonCode(c.bounds, all), c.id, i});
    }
  }
  /* litestl's sort takes a three-way comparison. */
  auto before = [](const Keyed &a, const Keyed &b) -> int32_t {
    if (a.code != b.code) {
      return a.code < b.code ? -1 : 1;
    }
    return a.id < b.id ? -1 : (a.id > b.id ? 1 : 0);
  };
  large.sort(before);
  rest.sort(before);
  Vector<CastMembers> groups;
  for (const Keyed &k : large) {
    CastMembers g;
    g.ids.append(k.id);
    g.at.append(uint32_t(k.at));
    addBounds(&g.bounds, casters[size_t(k.at)].bounds);
    groups.append(static_cast<CastMembers &&>(g));
  }
  for (int i = 0; i < int(rest.size()); i++) {
    if (i % kCastGroupSize == 0) {
      groups.append(CastMembers());
    }
    CastMembers &g = groups.last();
    g.ids.append(rest[i].id);
    g.at.append(uint32_t(rest[i].at));
    addBounds(&g.bounds, casters[size_t(rest[i].at)].bounds);
  }
  return groups;
}

bool updateCastGroups(std::span<const Caster> casters, Vector<CastMembers> *groups)
{
  if (groups->size() == 0) {
    *groups = groupCasters(casters);
    return casters.size() > 0;
  }
  Map<uint32_t, int> index;
  index.reserve(casters.size());
  for (int i = 0; i < int(casters.size()); i++) {
    index.insert(casters[size_t(i)].id, i);
  }
  /* The usual frame: the same members, perhaps moved. Their places and the bounds are updated where they are. */
  size_t found = 0;
  bool missing = false;
  for (CastMembers &g : *groups) {
    g.at.resize(g.ids.size()); /* a caller's groups may come without places */
    for (int k = 0; k < int(g.ids.size()) && !missing; k++) {
      const int *at = index.lookup_ptr(g.ids[k]);
      missing = at == nullptr;
      g.at[k] = at != nullptr ? uint32_t(*at) : 0;
      found++;
    }
  }
  if (!missing && found == casters.size()) {
    for (CastMembers &g : *groups) {
      g.bounds = Bounds3d();
      for (uint32_t at : g.at) {
        addBounds(&g.bounds, casters[at].bounds);
      }
    }
    return false;
  }
  /* Who stays, with the bounds worked out again; whoever is gone leaves. */
  Vector<uint8_t> placed;
  placed.resize(casters.size());
  for (size_t i = 0; i < casters.size(); i++) {
    placed[int(i)] = 0;
  }
  bool changed = false;
  Vector<CastMembers> kept;
  for (CastMembers &g : *groups) {
    CastMembers next;
    for (uint32_t id : g.ids) {
      const int *at = index.lookup_ptr(id);
      if (at == nullptr) {
        changed = true;
        continue;
      }
      next.ids.append(id);
      next.at.append(uint32_t(*at));
      addBounds(&next.bounds, casters[size_t(*at)].bounds);
      placed[*at] = 1;
    }
    if (next.ids.size() > 0) {
      kept.append(static_cast<CastMembers &&>(next));
    }
  }
  /* Newcomers, in the casters' order: where the surface grows least, within the limit. */
  const double limit = 0.5 * longestSide(allBounds(casters));
  for (int i = 0; i < int(casters.size()); i++) {
    if (placed[i] != 0) {
      continue;
    }
    changed = true;
    const Caster &c = casters[size_t(i)];
    int best = -1;
    double bestGrowth = 0.0;
    for (int k = 0; k < int(kept.size()); k++) {
      const CastMembers &g = kept[k];
      if (int(g.ids.size()) >= kCastGroupSize) {
        continue;
      }
      Bounds3d joined = g.bounds;
      addBounds(&joined, c.bounds);
      const double growth = boundsSurface(joined) - boundsSurface(g.bounds);
      if (longestSide(joined) <= limit && (best < 0 || growth < bestGrowth)) {
        best = k;
        bestGrowth = growth;
      }
    }
    if (best < 0) {
      kept.append(CastMembers());
      best = int(kept.size()) - 1;
    }
    kept[best].ids.append(c.id);
    kept[best].at.append(uint32_t(i));
    addBounds(&kept[best].bounds, c.bounds);
  }
  if (changed) {
    Vector<CastMembers> fresh = groupCasters(casters);
    if (kept.size() > 2 * fresh.size() + 1 || summedSurface(kept) > 2.0 * summedSurface(fresh)) {
      kept = static_cast<Vector<CastMembers> &&>(fresh);
    }
  }
  *groups = static_cast<Vector<CastMembers> &&>(kept);
  return changed;
}

} // namespace forgedcc::render
