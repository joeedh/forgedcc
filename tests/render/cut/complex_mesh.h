#pragma once

/* A UberTopo complex as a render mesh, for the cut view's tests that use its test builders. */

#include "cut_cases.h"

#include "ut_test.h"

#include "support/topo_fixtures.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/occupancy.h"

#include <cmath>

namespace cuttest {

namespace ut = ubertopo::test;
namespace topo = ubertopo::topo;
namespace geom = ubertopo::geom;

/* As the extractor makes it (render/extract/complex_source.cc): each face has vertices of its own. */
template <geom::CoordType C> RenderMesh meshOf(const topo::Complex<C> &k)
{
  RenderMesh m;
  topo::Skeleton<C> skeleton(k);
  topo::FaceTess<C> tess;
  const bool marked = !k.regions_dirty && topo::occupancy_column(k) != nullptr; /* the extractor rebuilds dirty ones */
  for (uint32_t r = 0; marked && r < uint32_t(k.regions.capacity()); r++) {
    m.spaces.append(SpaceMark(topo::occupancy(k, topo::RegionRef(r))));
  }
  k.faces.for_each_live([&](uint32_t f) {
    CHECK(tess.build(k, topo::FaceRef(f), skeleton) == topo::TessStatus::Ok);
    double3 n(0, 0, 0);
    for (const geom::Triangle &t : tess.triangles()) {
      const double3 a = geom::to_double3<C>(tess.corner(t, 0)), b = geom::to_double3<C>(tess.corner(t, 1)),
                    c = geom::to_double3<C>(tess.corner(t, 2));
      n = n + (b - a).cross(c - a);
    }
    const double length = std::sqrt(n.dot(n));
    const uint32_t first = m.vertexCount();
    for (const auto &q : tess.points().pts) {
      const double3 p = geom::to_double3<C>(q);
      for (int i = 0; i < 3; i++) {
        m.positions.append(float(p[i]));
        m.normals.append(float(n[i] / length));
      }
      if (marked) {
        m.sides.append(k.region(topo::FaceRef(f), 1).i);
        m.sides.append(k.region(topo::FaceRef(f), 0).i);
      }
    }
    for (const geom::Triangle &t : tess.triangles()) {
      for (int i = 0; i < 3; i++) {
        m.indices.append(first + uint32_t(t[i]));
      }
    }
  });
  m.computeBounds();
  return m;
}

inline RenderMesh meshOf(const ut::GridBuilder<double> &g, const topo::BuildPolicy &policy = {})
{
  topo::Complex<double> k;
  topo::BuildReport report;
  CHECK(g.b.build(k, report, policy));
  return meshOf(k);
}

} // namespace cuttest
