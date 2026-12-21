#pragma once

/* A data block that isn't a complex, for the tests of render geometry: `testmesh.Mesh`, whose triangles a test sets, in a kit
 * of its own, as the host takes nothing from outside a kit (docs/plans/2026-12-21-render-geometry-source.md). */

#include "forgedcc/host/host.h"

#include "coredcc/api/struct.h"
#include "coredcc/api/resolve.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/base/kit.h"
#include "coredcc/command/executor.h"
#include "coredcc/lib/registry.h"
#include "coredcc/lib/library.h"
#include "coredcc/lib/provider.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/render_geometry.h"

#include "litestl/binding/binding.h"
#include "litestl/util/alloc.h"

#include <cstdio>
#include <span>
#include <string>
#include <vector>

namespace meshblock {

namespace lbt = litestl::binding::types;
using coredcc::Status;

inline constexpr const char *kType = "testmesh.Mesh";

struct Mesh {
  std::vector<float> positions;
  std::vector<uint32_t> indices;
  /* Empty: it gives none. */
  std::vector<float> normals;
  double current = 1.0;
  /* Its fill fails with this. */
  std::string refuses;
  mutable int fills = 0;

  double version() const
  {
    return current;
  }
  Status fill(coredcc::GeometrySink &sink) const
  {
    fills++;
    if (!refuses.empty()) {
      return Status::error(coredcc::StatusCode::Unsupported, refuses.c_str());
    }
    CDCC_TRY(sink.begin(uint32_t(positions.size() / 3), uint32_t(indices.size())));
    CDCC_TRY(sink.writePositions(0, positions));
    CDCC_TRY(sink.writeIndices(0, indices));
    for (int a = 0; a < sink.attributeCount(); a++) {
      if (sink.attributeName(a) == "normal" && !normals.empty()) {
        CDCC_TRY(sink.writeAttribute(a, 0, normals));
      }
    }
    return Status();
  }
  static lbt::Struct<Mesh> *defineBindings()
  {
    auto *st = new lbt::Struct<Mesh>("testmesh::Mesh", sizeof(Mesh));
    BIND_STRUCT_METHOD(st, version, MARGS());
    BIND_STRUCT_METHOD(st, fill, MARGS("sink"));
    return st;
  }
};

struct Provider {
  void *data(const coredcc::Datablock &b) const
  {
    return b.clientData();
  }
  void forEachRef(const coredcc::Datablock &, coredcc::RefVisitor &) const
  {
  }
  void destroy(const coredcc::Datablock &b)
  {
    litestl::alloc::Delete(static_cast<Mesh *>(b.clientData()));
  }
  static lbt::Struct<Provider> *defineBindings()
  {
    auto *st = new lbt::Struct<Provider>("testmesh::Provider", sizeof(Provider));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    return st;
  }
};

inline Status registerMesh(coredcc::Runtime &rt)
{
  using namespace coredcc;
  CDCC_TRY((registerImpl<BlockProvider, Provider>(rt, "testmesh.Mesh#provider")));
  Result<Owned<BlockProvider>> owned =
      own<BlockProvider>(rt, "testmesh.Mesh#provider", litestl::alloc::New<Provider>("testmesh provider"));
  CDCC_TRY(owned.status());
  BlockTypeInfo info;
  info.name = kType;
  info.client = ClientId::of(kCoredccClient);
  info.dataStruct = StructId::of(kType);
  info.storage = BlockStorage::Transient;
  CDCC_TRY(rt.ext<BlockTypeRegistry>().add(info, std::move(owned).value()).status());
  CDCC_TRY((registerImpl<RenderGeometry, Mesh>(rt, kType)));
  ApiStruct st(kType);
  st.parent(StructId::of(kObjectDataStruct));
  return rt.ext<ApiRegistry>().add(std::move(st)).status();
}

/** Loads the kit into the document. */
inline Status addKit(forgedcc::Host &h)
{
  coredcc::KitDef def("testmesh");
  def.version(1).uiName("Test mesh").description("Triangles that a test sets.").registerFn(registerMesh);
  return h.context().runtime().kits().add(std::move(def)).status();
}

/** An object in the scene that has @p data. */
inline Status addObject(forgedcc::Host &h, const char *name, coredcc::BlockHandle data)
{
  coredcc::Context &ctx = h.context();
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(coredcc::kNewObjectCommand);
  coredcc::PropertyBag in = def->newInputs();
  CDCC_TRY(in.set("name", coredcc::PropValue::ofString(name)));
  CDCC_TRY(in.set("data", coredcc::detail::pointerTo(*ctx.library(), data)));
  return ctx.executor()->run(ctx, *def, std::move(in)).status();
}

/** A new block, and an object of its name in the scene. Null when that failed. */
inline Mesh *addMesh(forgedcc::Host &h, const char *name, coredcc::BlockHandle *data)
{
  Mesh *m = litestl::alloc::New<Mesh>("testmesh");
  coredcc::Result<coredcc::BlockHandle> b = h.context().library()->create(coredcc::TypeId::of(kType), name, m);
  if (!b.ok()) {
    printf("%s: %s\n", name, b.status().message());
    return nullptr;
  }
  *data = *b;
  const Status s = addObject(h, name, *b);
  printf("%s", s.ok() ? "" : (std::string(name) + ": " + s.message() + "\n").c_str());
  return s.ok() ? m : nullptr;
}

/** A right triangle in z = 0 that faces up, with legs @p a in x and @p b in y. */
inline void triangle(Mesh *m, float a, float b)
{
  m->positions = {0, 0, 0, a, 0, 0, 0, b, 0};
  m->indices = {0, 1, 2};
}

} // namespace meshblock
