/* The complex's geometry source (extract.h, newComplexSource): T(f) of every live face, flat shaded. Temporary,
 * until the render-geometry capability (A3, then UberTopo's render tessellation, B3). */
#include "forgedcc/render/extract/extract.h"

#include "coredcc/lib/library.h"

#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/topo/face_tess.h"

#include "litestl/util/alloc.h"

#include <cmath>

namespace forgedcc::render::extract {

using coredcc::BlockHandle;
using coredcc::Library;
using coredcc::Status;
namespace dcc = ubertopo::dcc;
namespace topo = ubertopo::topo;
namespace geom = ubertopo::geom;

namespace {

class ComplexSource : public GeometrySource {
public:
  static const dcc::ComplexBlock<double> *blockOf(const Library &lib, BlockHandle h)
  {
    const coredcc::Datablock *d = lib.get(h);
    if (d == nullptr || d->type() != dcc::complex_type<double>() || d->clientData() == nullptr) {
      return nullptr;
    }
    return static_cast<const dcc::ComplexBlock<double> *>(d->clientData());
  }

  bool handles(const Library &lib, BlockHandle block) const override
  {
    return blockOf(lib, block) != nullptr;
  }

  uint64_t version(const Library &lib, BlockHandle block) const override
  {
    return blockOf(lib, block)->complex().version();
  }

  Status build(const Library &lib, BlockHandle block, RenderMesh *mesh, uint32_t *skipped) override
  {
    const topo::Complex<double> &k = blockOf(lib, block)->complex();
    topo::Skeleton<double> sk(k);
    topo::FaceTess<double> tess;
    *skipped = 0;
    k.faces.for_each_live([&](uint32_t f) {
      if (tess.build(k, topo::FaceRef(f), sk) != topo::TessStatus::Ok || tess.triangles().empty()) {
        (*skipped)++;
        return;
      }
      /* The face's normal: the sum of its triangles' cross products, which are wound with its front. */
      double n[3] = {0.0, 0.0, 0.0};
      for (const geom::Triangle &t : tess.triangles()) {
        const litestl::math::double3 a = geom::to_double3<double>(tess.corner(t, 0));
        const litestl::math::double3 b = geom::to_double3<double>(tess.corner(t, 1));
        const litestl::math::double3 c = geom::to_double3<double>(tess.corner(t, 2));
        const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const double v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        n[0] += u[1] * v[2] - u[2] * v[1];
        n[1] += u[2] * v[0] - u[0] * v[2];
        n[2] += u[0] * v[1] - u[1] * v[0];
      }
      const double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
      if (!(len > 0.0) || !std::isfinite(len)) {
        (*skipped)++;
        return;
      }
      /* The face's own vertices: every point its triangles use, in the order of points(). */
      const uint32_t first = mesh->vertexCount();
      const auto &pts = tess.points().pts;
      for (uint32_t i = 0; i < uint32_t(pts.size()); i++) {
        const litestl::math::double3 p = geom::to_double3<double>(pts[int(i)]);
        for (int c = 0; c < 3; c++) {
          mesh->positions.append(float(p[c]));
          mesh->normals.append(float(n[c] / len));
        }
      }
      for (const geom::Triangle &t : tess.triangles()) {
        for (int i = 0; i < 3; i++) {
          mesh->indices.append(first + uint32_t(t[i]));
        }
      }
    });
    return Status();
  }
};

} // namespace

GeometrySource *newComplexSource()
{
  return litestl::alloc::New<ComplexSource>("forgedcc complex geometry source");
}

} // namespace forgedcc::render::extract
