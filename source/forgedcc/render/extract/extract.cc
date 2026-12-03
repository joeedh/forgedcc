#include "forgedcc/render/extract/extract.h"

#include "coredcc/lib/library.h"
#include "coredcc/scene/capabilities.h"
#include "coredcc/scene/evaluated.h"
#include "coredcc/scene/scene.h"

#include "litestl/util/alloc.h"

#include <cmath>

namespace forgedcc::render::extract {

using coredcc::BlockHandle;
using coredcc::Library;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Vector;

Extractor::Extractor()
{
  sources_.append(newComplexSource());
}

Extractor::~Extractor()
{
  for (GeometrySource *s : sources_) {
    litestl::alloc::Delete(s);
  }
}

BlockHandle Extractor::objectOf(uint32_t id) const
{
  const uint64_t *key = objects_.lookup_ptr(id);
  BlockHandle h;
  if (key != nullptr) {
    h.index = uint32_t(*key);
    h.generation = uint32_t(*key >> 32);
  }
  return h;
}

Status Extractor::extract(coredcc::Context &ctx, RenderWorld *world, ExtractCounts *counts)
{
  *counts = ExtractCounts();
  if (!ctx.scene()) {
    return Status::error(StatusCode::FailedPrecondition, "the document has no scene to render");
  }
  CDCC_TRY(coredcc::evaluateScene(ctx));
  const coredcc::Scene *scene = coredcc::activeScene(ctx);
  const Library &lib = *ctx.library();
  const std::span<const coredcc::ObjectEval> results = scene->results();
  const Vector<BlockHandle> &handles = scene->evaluatedObjects();

  litestl::util::Map<uint64_t, int> used;
  world->objects.clear();
  for (size_t i = 0; i < results.size(); i++) {
    const coredcc::ObjectEval &e = results[i];
    if (!e.member) {
      continue;
    }
    const bool hidden = (e.flags & uint32_t(coredcc::ObjectFlags::Hidden)) != 0;
    GeometrySource *source = nullptr;
    if (e.data && lib.get(e.data) != nullptr) {
      for (GeometrySource *s : sources_) {
        source = source == nullptr && s->handles(lib, e.data) ? s : source;
      }
    }
    if (hidden || e.status != coredcc::EvalStatus::Ok || source == nullptr) {
      counts->objectsSkipped++;
      continue;
    }

    /* The data's mesh, made again when its source's version moved. */
    const uint64_t meshId = e.data.computeHash();
    MeshEntry *entry = meshes_.lookup_ptr(meshId);
    const uint64_t version = source->version(lib, e.data);
    RenderMesh *mesh = const_cast<RenderMesh *>(world->findMesh(meshId));
    if (!used.contains(meshId) &&
        (mesh == nullptr || entry == nullptr || entry->source != source || entry->sourceVersion != version))
    {
      if (entry == nullptr) {
        meshes_.insert(meshId, MeshEntry());
        entry = meshes_.lookup_ptr(meshId);
      }
      if (mesh == nullptr) {
        world->meshes.append(RenderMesh());
        mesh = &world->meshes.last();
        mesh->id = meshId;
      }
      mesh->positions.clear();
      mesh->normals.clear();
      mesh->indices.clear();
      mesh->changedVertices.clear();
      mesh->changedIndices.clear();
      uint32_t skipped = 0;
      CDCC_TRY(source->build(lib, e.data, mesh, &skipped));
      mesh->computeBounds();
      mesh->version = ++entry->version;
      entry->source = source;
      entry->sourceVersion = version;
      counts->meshesBuilt++;
      counts->facesSkipped += skipped;
    }
    used.insert(meshId, 0);

    const uint64_t objectKey = handles[int(i)].computeHash();
    const uint32_t *have = ids_.lookup_ptr(objectKey);
    uint32_t id;
    if (have != nullptr) {
      id = *have;
    }
    else {
      id = nextId_++;
      ids_.insert(objectKey, id);
      objects_.insert(id, objectKey);
    }
    RenderObject o;
    o.id = id;
    o.mesh = meshId;
    o.world = Mat4d::fromColumns(static_cast<const double *>(e.dataWorld()));
    o.source = objectKey;
    world->objects.append(o);
    counts->objects++;
  }

  /* Meshes no object uses any more go, with what the extractor knew of them. */
  for (int i = int(world->meshes.size()) - 1; i >= 0; i--) {
    if (!used.contains(world->meshes[i].id)) {
      meshes_.remove(world->meshes[i].id);
      world->meshes.remove_at(i);
    }
  }
  return Status();
}

} // namespace forgedcc::render::extract
