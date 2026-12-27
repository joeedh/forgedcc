#pragma once

/* Copies of a few meshes as one object with a list, and as an object for each copy, for the tests of the cut. */

#include "cut_cases.h"

#include "forgedcc/render/cut/overlap.h"
#include "forgedcc/render/placements.h"

#include <cmath>

namespace cuttest {

struct Copied {
  struct One {
    int mesh = 0;
    Mat4d at;
  };
  std::vector<RenderMesh> meshes;
  std::vector<One> copies;
  double3 origin{0.0, 0.0, 0.0};
  /* The matrix of the object with the list. */
  Mat4d object;

  /* @p at is rounded to floats, as a list has it. */
  void add(int mesh, const Mat4d &at)
  {
    One c{mesh, Mat4d()};
    for (int r = 0; r < 3; r++) {
      for (int k = 0; k < 4; k++) {
        c.at.at(r, k) = double(float(at.at(r, k)));
      }
    }
    copies.push_back(c);
  }
  Mat4d worldOf(size_t copy) const
  {
    return object * Mat4d::translation(origin) * copies[copy].at;
  }
  /* The list again, as after a change. */
  void place(RenderPlacements *list) const
  {
    std::vector<CopiedMesh> kinds;
    for (size_t i = 0; i < meshes.size(); i++) {
      kinds.push_back({100 + i, 100 + i, meshes[i].bounds, 1});
    }
    std::vector<float> rows;
    std::vector<int32_t> of;
    for (const One &c : copies) {
      for (int k = 0; k < 12; k++) {
        rows.push_back(float(c.at.at(k / 4, k % 4)));
      }
      of.push_back(c.mesh);
    }
    CHECK(makePlacements({rows, of, {}, kinds, origin}, list).ok());
  }
  /* Adds to @p w one object with a list, or an object for each copy. The meshes' ids start at 100. */
  void addList(RenderWorld *w, uint32_t id) const
  {
    addMeshes(w);
    RenderPlacements list;
    place(&list);
    list.id = id;
    list.version = 1;
    w->placements.append(list);
    RenderObject o;
    o.id = id;
    o.placements = id;
    o.world = object;
    w->objects.append(o);
  }
  void addObjects(RenderWorld *w, uint32_t id) const
  {
    addMeshes(w);
    for (size_t i = 0; i < copies.size(); i++) {
      RenderObject o;
      o.id = id + uint32_t(i);
      o.mesh = 100 + uint64_t(copies[i].mesh);
      o.world = worldOf(i);
      w->objects.append(o);
    }
  }

private:
  void addMeshes(RenderWorld *w) const
  {
    for (size_t i = 0; i < meshes.size(); i++) {
      if (w->findMesh(100 + i) == nullptr) {
        w->meshes.append(meshes[i]);
        w->meshes.last().id = 100 + i;
        w->meshes.last().version = 1;
      }
    }
  }
};

inline const RenderPlacements *listOf(const WorldCut &cut, uint64_t id)
{
  for (const RenderPlacements &p : cut.copies.lists) {
    if (p.id == id) {
      return &p;
    }
  }
  return nullptr;
}

/* The area of the triangles of @p cut's mesh @p id in the world. */
inline double areaOf(const WorldCut &cut, uint64_t id, const Mat4d &w)
{
  const RenderMesh *m = cut.find(id);
  CHECK(m != nullptr);
  double sum = 0.0;
  for (int t = 0; m != nullptr && t < int(m->indices.size()); t += 3) {
    double3 p[3];
    for (int i = 0; i < 3; i++) {
      const float3 at = m->position(m->indices[t + i]);
      p[i] = w.direction({at[0], at[1], at[2]});
    }
    const double3 n = (p[1] - p[0]).cross(p[2] - p[0]);
    sum += 0.5 * std::sqrt(n.dot(n));
  }
  return sum;
}

/* Calls @p each with the place of every copy that the list @p id of @p cut draws, and the area of its triangles in the
 * world. */
template <typename F> void drawnAreas(const WorldCut &cut, uint64_t id, const Mat4d &object, const F &each)
{
  const RenderPlacements *list = listOf(cut, id);
  CHECK(id == 0 || list != nullptr);
  for (int k = 0; list != nullptr && k < int(list->clumps.size()); k++) {
    const RenderPlacements::Clump &c = list->clumps[k];
    CHECK(c.count == 1);
    each(list->places[int(c.first)],
         areaOf(cut, list->groups[int(c.group)].mesh,
                object * Mat4d::translation(c.centre) * copyMatrix(&list->rows[int(c.first * 12)])));
  }
}

/* The sum of drawnAreas(). */
inline double drawnArea(const WorldCut &cut, uint64_t id, const Mat4d &object)
{
  double sum = 0.0;
  drawnAreas(cut, id, object, [&sum](uint32_t, double area) { sum += area; });
  return sum;
}

} // namespace cuttest
