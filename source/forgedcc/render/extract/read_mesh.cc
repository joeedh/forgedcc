#include "forgedcc/render/extract/read_mesh.h"

#include "coredcc/lib/library.h"
#include "coredcc/scene/geometry_buffers.h"
#include "coredcc/scene/render_geometry.h"

#include "litestl/util/map.h"

#include <algorithm>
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

double triangleArea(const RenderMesh &m, size_t first)
{
  const float3 a = m.position(m.indices[int(first)]);
  const float3 u = m.position(m.indices[int(first + 1)]) - a, v = m.position(m.indices[int(first + 2)]) - a;
  const double3 n = double3(u[0], u[1], u[2]).cross(double3(v[0], v[1], v[2]));
  return 0.5 * std::sqrt(n.dot(n));
}

/* The mesh's parts from the groups of its triangles, which are by number: neighbours that end at one name, or at none, are one
 * part. A mesh without names has one part, which isn't listed. */
std::shared_ptr<const NamedMesh> partsOf(std::span<const coredcc::MaterialGroup> groups, const Vector<string> &stated,
                                         RenderMesh *mesh)
{
  MeshNames names;
  names.set(stated);
  if (names.names.size() == 0) {
    return nullptr;
  }
  auto named = std::make_shared<NamedMesh>();
  named->names = std::move(names);
  Vector<MeshPart> parts;
  for (const coredcc::MaterialGroup &g : groups) {
    const int name = named->names.nameOf(g.material);
    if (parts.size() > 0 && named->parts.last().name == name) {
      parts.last().indexCount += g.indexCount;
      continue;
    }
    parts.append({g.firstIndex, g.indexCount});
    named->parts.append({name, 0.0});
  }
  if (parts.size() > size_t(kMaxMeshParts)) {
    named->tooMany = uint32_t(parts.size());
    named->parts.clear();
    return named;
  }
  if (parts.size() > 1) {
    for (int i = 0; i < int(parts.size()); i++) {
      for (size_t t = 0; t < parts[i].indexCount; t += 3) {
        named->parts[i].area += triangleArea(*mesh, parts[i].firstIndex + t);
      }
    }
    mesh->parts = std::move(parts);
  }
  return named;
}

} // namespace

void MeshNames::set(const Vector<string> &stated)
{
  byNumber = stated;
  names.clear();
  placeOf.clear();
  litestl::util::Map<string, int> places;
  for (const string &name : stated) {
    const int *had = name.size() == 0 ? nullptr : places.lookup_ptr(name);
    placeOf.append(name.size() == 0 ? -1 : had != nullptr ? *had : int(names.size()));
    if (name.size() > 0 && had == nullptr) {
      places.insert(name, int(names.size()));
      names.append(name);
    }
  }
}

Status geometryNames(coredcc::Context &ctx, BlockHandle data, MeshNames *out)
{
  *out = MeshNames();
  const coredcc::RenderGeometry geometry = ctx.library()->query<coredcc::RenderGeometry>(data);
  if (!geometry || !geometry.hasMaterialNames()) {
    return Status();
  }
  coredcc::MaterialNames stated;
  CDCC_TRY(coredcc::geometryMaterialNames(ctx.runtime(), geometry, stated));
  out->set(stated.names());
  return Status();
}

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
  const coredcc::GroupedIndices grouped = buffers.groupedIndices();
  out.indices.resize(grouped.indices.size());
  std::copy(grouped.indices.begin(), grouped.indices.end(), out.indices.data());
  facts->named = partsOf(grouped.groups, buffers.materialNames(), &out);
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
