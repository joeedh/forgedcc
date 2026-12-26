#include "forgedcc/render/lights/triangle_groups.h"

namespace forgedcc::render {

using litestl::util::Vector;

namespace {

/* Whether one of @p ranges has a place from @p first to @p last. */
bool reaches(const Vector<Range> &ranges, uint32_t first, uint32_t last)
{
  for (const Range &r : ranges) {
    if (r.count > 0 && r.first <= last && uint64_t(r.first) + r.count > first) {
      return true;
    }
  }
  return false;
}

} // namespace

const Vector<TriangleGroup> &TriangleGroups::of(const RenderMesh &m)
{
  Kept *k = kept_.lookup_ptr(m.id);
  if (k != nullptr && k->version == m.version) {
    return k->groups;
  }
  if (k == nullptr) {
    kept_.insert(m.id, Kept());
    k = kept_.lookup_ptr(m.id);
  }
  const uint32_t triangles = m.triangleCount();
  /* The ranges say what changed since the last version, so they serve only for the groups of exactly that one. */
  const bool some = k->triangles == triangles && k->version + 1 == m.version &&
                    (m.changedVertices.size() > 0 || m.changedIndices.size() > 0);
  k->version = m.version;
  k->triangles = triangles;
  k->groups.resize((triangles + kTriangleGroup - 1) / kTriangleGroup);
  for (uint32_t i = 0; i < uint32_t(k->groups.size()); i++) {
    TriangleGroup &g = k->groups[int(i)];
    const uint32_t first = i * kTriangleGroup * 3;
    if (!some || reaches(m.changedVertices, g.lowest, g.highest) ||
        reaches(m.changedIndices, first, first + kTriangleGroup * 3 - 1))
    {
      make(m, i, &g);
    }
  }
  return k->groups;
}

void TriangleGroups::make(const RenderMesh &m, uint32_t group, TriangleGroup *out)
{
  const uint32_t first = group * kTriangleGroup * 3, all = uint32_t(m.indices.size());
  const uint32_t last = all - first < kTriangleGroup * 3 ? all : first + kTriangleGroup * 3;
  const uint32_t *indices = m.indices.data();
  const float *positions = m.positions.data();
  TriangleGroup g;
  g.lowest = g.highest = indices[first];
  for (uint32_t i = first; i < last; i++) {
    const uint32_t v = indices[i];
    g.lowest = v < g.lowest ? v : g.lowest;
    g.highest = v > g.highest ? v : g.highest;
    const float *p = positions + size_t(v) * 3;
    for (int k = 0; k < 3; k++) {
      g.box.min[k] = p[k] < g.box.min[k] ? p[k] : g.box.min[k];
      g.box.max[k] = p[k] > g.box.max[k] ? p[k] : g.box.max[k];
    }
  }
  *out = g;
  made_++;
}

void TriangleGroups::forget(uint64_t mesh)
{
  kept_.remove(mesh);
}

void TriangleGroups::clear()
{
  kept_.clear();
}

} // namespace forgedcc::render
