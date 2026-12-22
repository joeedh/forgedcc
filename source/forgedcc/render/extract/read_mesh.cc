#include "forgedcc/render/extract/read_mesh.h"

#include "coredcc/lib/library.h"
#include "coredcc/scene/geometry_buffers.h"
#include "coredcc/scene/render_geometry.h"

#include <cmath>
#include <cstdio>
#include <utility>

namespace forgedcc::render::extract {

using coredcc::AttributeSource;
using coredcc::BlockHandle;
using coredcc::Library;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

static_assert(kMaxFaceNumber == coredcc::kGeometryMaxFace);

namespace {

/* A block's normal may be off unit length by up to 1e-4 (GeometryBuffers::update), which is more than RenderMesh allows. One
 * as near as rounding leaves it stays as it is. */
void makeUnit(Vector<float> *normals)
{
  for (size_t i = 0; i + 2 < normals->size(); i += 3) {
    float *n = normals->data() + i;
    const float len2 = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
    if (std::fabs(len2 - 1.0f) > 1e-5f) {
      const float scale = 1.0f / std::sqrt(len2);
      for (int c = 0; c < 3; c++) {
        n[c] *= scale;
      }
    }
  }
}

} // namespace

std::optional<double> geometryVersion(const Library &lib, BlockHandle data)
{
  const coredcc::RenderGeometry geometry = lib.query<coredcc::RenderGeometry>(data);
  return geometry ? std::optional<double>(geometry.version()) : std::nullopt;
}

Status fitsBuffers(uint64_t vertices, uint64_t indices)
{
  /* Positions and normals are the largest of a vertex's buffers. */
  if (vertices * 12 <= kMaxBufferBytes && indices * 4 <= kMaxBufferBytes) {
    return Status();
  }
  char text[160];
  snprintf(text, sizeof(text), "it has %llu vertices and %llu triangles, and at most %llu and %llu can be drawn",
           (unsigned long long)vertices, (unsigned long long)(indices / 3), (unsigned long long)(kMaxBufferBytes / 12),
           (unsigned long long)(kMaxBufferBytes / 12));
  return Status::error(StatusCode::OutOfRange, text);
}

Status readMesh(coredcc::Context &ctx, BlockHandle data, std::span<const string> uvSets, const string &active,
                RenderMesh *mesh, MeshFacts *facts)
{
  *facts = MeshFacts();
  enum { kNormal, kFace, kFirstUv };
  Vector<coredcc::GeometryAttribute> wanted;
  wanted.append({string("normal"), 3});
  wanted.append({string("face"), 1});
  /* Each set's layout, and the attribute that reads it: GeometryBuffers refuses a name twice. */
  Vector<string> layouts;
  Vector<int> attribute;
  for (const string &name : uvSets) {
    const string layout = name.size() == 0 ? active : name;
    const string asked = layout.size() == 0 ? string("uv") : string("uv:") + layout;
    int at = -1;
    for (int k = kFirstUv; k < int(wanted.size()); k++) {
      at = wanted[k].name == asked ? k : at;
    }
    if (at < 0) {
      at = int(wanted.size());
      wanted.append({asked, 2});
    }
    layouts.append(layout);
    attribute.append(at);
  }
  coredcc::GeometryBuffers buffers;
  CDCC_TRY(buffers.init(std::span<const coredcc::GeometryAttribute>(wanted.data(), wanted.size())));
  CDCC_TRY(buffers.update(ctx, data));
  CDCC_TRY(fitsBuffers(buffers.vertexCount(), buffers.indexCount()));

  const Library &lib = *ctx.library();
  RenderMesh out;
  out.id = mesh->id;
  out.version = mesh->version;
  out.positions = buffers.positions();
  out.indices = buffers.indices();
  out.normals = buffers.attribute(kNormal);
  makeUnit(&out.normals);
  out.faces = buffers.attribute(kFace);
  bool lacks = false;
  for (int i = 0; i < int(uvSets.size()); i++) {
    out.uvSets.append(RenderUvSet());
    out.uvSets.last().name = uvSets[size_t(i)];
    out.uvSets.last().uvs = buffers.attribute(attribute[i]);
    /* Without vertices every attribute counts as defaulted. */
    const bool found = out.vertexCount() == 0 || buffers.attributeSource(attribute[i]) == AttributeSource::Given;
    facts->uvFound.append(found);
    lacks = lacks || !found;
  }
  readSpaces(lib, data, &out);
  out.computeBounds();
  facts->skipped = buffers.skipped();
  facts->complex = readFaceFacts(lib, data, std::span<const string>(layouts.data(), layouts.size()), &facts->faces);
  if (lacks) {
    readUvNames(lib, data, &facts->uvNames);
  }
  *mesh = std::move(out);
  return Status();
}

} // namespace forgedcc::render::extract
