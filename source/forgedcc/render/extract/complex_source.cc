/* The complex's geometry source (extract.h, newComplexSource): T(f) of every live face, flat shaded. Temporary,
 * until the render-geometry capability (A3, then UberTopo's render tessellation, B3).
 * `faces` holds each vertex's face row, which the face's own vertices share, so a triangle's three agree; a row
 * past kMaxFaceNumber gets -1, counted as unnumbered. faceRef turns a row back into a pointer to `.faces["<id_key>"]`. */
#include "forgedcc/render/extract/extract.h"

#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"

#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/topo/face_tess.h"
#include "ubertopo/topo/occupancy.h"
#include "ubertopo/topo/regions.h"
#include "ubertopo/uv/layout.h"

#include "litestl/util/alloc.h"

#include <cmath>
#include <optional>

namespace forgedcc::render::extract {

using coredcc::BlockHandle;
using coredcc::Library;
using coredcc::Status;
namespace dcc = ubertopo::dcc;
namespace topo = ubertopo::topo;
namespace geom = ubertopo::geom;
namespace uv = ubertopo::uv;
using litestl::util::string;

namespace {

static_assert(int(SpaceMark::Unknown) == int(topo::Occupancy::Unknown) &&
              int(SpaceMark::Solid) == int(topo::Occupancy::Solid) && int(SpaceMark::Empty) == int(topo::Occupancy::Empty));

/* The UVs of one face's points, whose coedges are @p owner: each point is a corner if it is the first of its coedge's run.
 * A face with another kind of point, or a corner without a UV, gets 0, 0 all over (coredcc docs/render-geometry.md). */
template <typename Owners>
void appendUvs(const Owners &owner, const uv::LayoutView &layout, litestl::util::Vector<float> *out,
               GeometrySource::BuildCounts::Uvs *counts)
{
  const int n = int(owner.size());
  bool corners = true, set = true;
  for (int i = 0; layout && i < n; i++) {
    corners = corners && uint32_t(owner[i]) != topo::NONE && (i == 0 || owner[i] != owner[i - 1]);
    set = set && corners && layout.has_uv(uint32_t(owner[i]));
  }
  counts->inner += corners ? 0 : 1;
  counts->unset += corners && !set ? 1 : 0;
  for (int i = 0; i < n; i++) {
    const bool drawn = layout && corners && set;
    out->append(drawn ? layout.uv(uint32_t(owner[i]))[0] : 0.0f);
    out->append(drawn ? layout.uv(uint32_t(owner[i]))[1] : 0.0f);
  }
}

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

  Status build(const Library &lib, BlockHandle block, std::span<const string> uvSets, RenderMesh *mesh,
               BuildCounts *counts) override
  {
    const topo::Complex<double> &k = blockOf(lib, block)->complex();
    topo::Skeleton<double> sk(k);
    topo::FaceTess<double> tess;
    *counts = BuildCounts();
    litestl::util::Vector<uv::LayoutView> layouts;
    bool missing = false;
    for (const string &name : uvSets) {
      layouts.append(uv::LayoutView::of(k, std::string_view(name.c_str(), name.size())));
      mesh->uvSets.append(RenderUvSet());
      mesh->uvSets.last().name = name;
      counts->uvs.append(BuildCounts::Uvs());
      counts->uvs.last().found = bool(layouts.last());
      missing = missing || !layouts.last();
    }
    if (missing) {
      counts->uvNames = uv::layouts(k);
    }
    /* The regions as spaces. An edit leaves them dirty, and `.f.region` out of date: then they come from a copy. */
    bool marked = topo::occupancy_column(k) != nullptr;
    std::optional<topo::Complex<double>> rebuilt;
    if (marked && k.regions_dirty) {
      rebuilt.emplace(k);
      topo::RegionReport report;
      marked = topo::build_regions(*rebuilt, report);
      mesh->spacesLost = !marked;
    }
    const topo::Complex<double> &spaces = rebuilt ? *rebuilt : k;
    for (uint32_t r = 0; marked && r < uint32_t(spaces.regions.capacity()); r++) {
      mesh->spaces.append(SpaceMark(topo::occupancy(spaces, topo::RegionRef(r))));
    }
    k.faces.for_each_live([&](uint32_t f) {
      if (tess.build(k, topo::FaceRef(f), sk) != topo::TessStatus::Ok || tess.triangles().empty()) {
        counts->skipped++;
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
        counts->skipped++;
        return;
      }
      const bool numbered = double(f) <= double(kMaxFaceNumber);
      counts->unnumbered += numbered ? 0 : 1;
      /* The face's own vertices: every point its triangles use, in the order of points(). */
      const uint32_t first = mesh->vertexCount();
      const auto &pts = tess.points().pts;
      for (uint32_t i = 0; i < uint32_t(pts.size()); i++) {
        const litestl::math::double3 p = geom::to_double3<double>(pts[int(i)]);
        for (int c = 0; c < 3; c++) {
          mesh->positions.append(float(p[c]));
          mesh->normals.append(float(n[c] / len));
        }
        mesh->faces.append(numbered ? float(f) : -1.0f);
        for (uint32_t side = 2; marked && side-- > 0;) { /* behind, then in front */
          mesh->sides.append(spaces.region(topo::FaceRef(f), side).i);
        }
      }
      counts->faces++;
      for (int s = 0; s < int(layouts.size()); s++) {
        appendUvs(tess.points().owner, layouts[s], &mesh->uvSets[s].uvs, &counts->uvs[s]);
      }
      for (const geom::Triangle &t : tess.triangles()) {
        for (int i = 0; i < 3; i++) {
          mesh->indices.append(first + uint32_t(t[i]));
        }
      }
    });
    return Status();
  }

  coredcc::StableRef faceRef(const Library &lib, BlockHandle block, uint32_t number) const override
  {
    const dcc::ComplexBlock<double> *b = blockOf(lib, block);
    if (b == nullptr || !b->complex().faces.live(number)) {
      return coredcc::StableRef();
    }
    const coredcc::PropValue pointer = coredcc::detail::pointerTo(lib, block);
    if (pointer.tryPointer() == nullptr) {
      return coredcc::StableRef();
    }
    coredcc::StableRef r = *pointer.tryPointer();
    r.key.append(coredcc::KeySegment::member("faces"));
    r.key.append(coredcc::KeySegment::stringKey(dcc::id_key(b->complex().face_id(topo::FaceRef(number)))));
    r.type = coredcc::StructId::of(dcc::kFaceStruct);
    return r;
  }
};

} // namespace

GeometrySource *newComplexSource()
{
  return litestl::alloc::New<ComplexSource>("forgedcc complex geometry source");
}

} // namespace forgedcc::render::extract
