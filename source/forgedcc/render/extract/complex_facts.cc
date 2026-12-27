#include "forgedcc/render/extract/complex_facts.h"

#include "coredcc/lib/library.h"

#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/dcc/complex_block.h"
#include "ubertopo/dcc/complex_render.h"
#include "ubertopo/dcc/proc/generated_faces.h"
#include "ubertopo/uv/layout.h"

#include <optional>
#include <string_view>

namespace forgedcc::render::extract {

using coredcc::BlockHandle;
using coredcc::Library;
using litestl::util::string;
using litestl::util::Vector;
namespace dcc = ubertopo::dcc;
namespace topo = ubertopo::topo;

static_assert(int(SpaceMark::Unknown) == int(topo::Occupancy::Unknown) &&
              int(SpaceMark::Solid) == int(topo::Occupancy::Solid) && int(SpaceMark::Empty) == int(topo::Occupancy::Empty));

/* The spaces of a block that UberTopo knows. */
static std::optional<dcc::RenderSpaces> spacesOf(const Library &lib, BlockHandle data)
{
  if (const dcc::Generated *g = dcc::generated_of(lib, data)) {
    return dcc::generated_spaces(*g);
  }
  if (const dcc::ComplexBlock<double> *b = dcc::complex_block<double>(lib, data)) {
    return dcc::render_spaces(*b);
  }
  return std::nullopt;
}

coredcc::StableRef faceRef(const Library &lib, BlockHandle data, double version, uint32_t number)
{
  if (double(number) > double(kMaxFaceNumber)) {
    return coredcc::StableRef();
  }
  return dcc::generated_of(lib, data) != nullptr ? dcc::generated_face_ref(lib, data, version, float(number))
                                                 : dcc::render_face_ref(lib, data, version, float(number));
}

coredcc::StableRef shownFaceRef(const Library &lib, BlockHandle block, uint32_t number)
{
  const dcc::Generated *g = dcc::generated_of(lib, block);
  return g == nullptr ? coredcc::StableRef() : faceRef(lib, block, g->version(), number);
}

void readSpaces(const Library &lib, BlockHandle data, RenderMesh *mesh)
{
  mesh->sides.clear();
  mesh->spaces.clear();
  mesh->spacesLost = false;
  const std::optional<dcc::RenderSpaces> stated = spacesOf(lib, data);
  if (!stated) {
    return;
  }
  const dcc::RenderSpaces &known = *stated;
  mesh->spacesLost = known.state == dcc::RenderSpaces::State::Lost;
  if (known.state != dcc::RenderSpaces::State::Known) {
    return;
  }
  mesh->sides.resize(mesh->faces.size() * 2);
  for (int v = 0; v < int(mesh->faces.size()); v++) {
    /* A face without a number has no sides to look up, and the cut needs every face's. */
    if (mesh->faces[v] < 0.0f) {
      mesh->sides.clear();
      mesh->spacesLost = true;
      return;
    }
    const int row = int(mesh->faces[v]) * 2;
    mesh->sides[v * 2] = known.sides[row];
    mesh->sides[v * 2 + 1] = known.sides[row + 1];
  }
  for (topo::Occupancy o : known.occupancy) {
    mesh->spaces.append(SpaceMark(o));
  }
}

bool copiesAreAttached(const Library &lib, BlockHandle block)
{
  return dcc::generated_of(lib, block) != nullptr;
}

bool copyIsBody(const Library &lib, BlockHandle block, uint32_t place)
{
  const dcc::Generated *g = dcc::generated_of(lib, block);
  return g != nullptr && dcc::generated_copy(*g, int32_t(place)).kind == dcc::GeneratedCopy::Kind::Body;
}

uint32_t firstFaceOfCopy(const Library &lib, BlockHandle block, uint32_t place)
{
  const dcc::Generated *g = dcc::generated_of(lib, block);
  static_assert(ubertopo::shape::PlacedMesh::kNoFace == UINT32_MAX);
  return g == nullptr ? UINT32_MAX : dcc::generated_copy_face(*g, g->version(), int32_t(place), 0);
}

bool readFaceFacts(const Library &lib, BlockHandle data, std::span<const string> uvSets, FaceFacts *out)
{
  *out = FaceFacts();
  const dcc::ComplexBlock<double> *b = dcc::complex_block<double>(lib, data);
  if (b == nullptr) {
    return false;
  }
  dcc::RenderReport report;
  if (uvSets.empty()) {
    report = dcc::render_report(*b, std::string_view());
  }
  for (const string &name : uvSets) {
    report = dcc::render_report(*b, std::string_view(name.c_str(), name.size()));
    out->uvs.append({report.uv_unset, report.uv_inner});
  }
  out->drawn = report.drawn;
  out->unnumbered = report.unnumbered;
  return true;
}

bool readUvNames(const Library &lib, BlockHandle data, Vector<string> *out)
{
  const dcc::ComplexBlock<double> *b = dcc::complex_block<double>(lib, data);
  if (b == nullptr) {
    return false;
  }
  *out = ubertopo::uv::layouts(b->complex());
  return true;
}

} // namespace forgedcc::render::extract
