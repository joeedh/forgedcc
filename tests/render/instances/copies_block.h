#pragma once

/* Blocks that give lists of copies (coredcc's RenderInstances), for the tests: `testcopies.Placed`, which has only copies, and
 * `testcopies.Both`, which has a mesh of its own too. A test sets the list and the meshes. No kit of UberTopo's or coredcc's
 * has such a block yet, but the one of coredcc's test app. Both can be picked (coredcc's Spatial). */

#include "../mesh_block.h"

#include "coredcc/scene/capabilities.h"
#include "coredcc/scene/instance_index.h"
#include "coredcc/scene/pick.h"
#include "coredcc/scene/render_instances.h"

#include <cmath>
#include <map>

namespace copiesblock {

namespace lbt = litestl::binding::types;
using coredcc::Hash128;
using coredcc::Status;

inline constexpr const char *kPlaced = "testcopies.Placed";
inline constexpr const char *kBoth = "testcopies.Both";

struct Shape {
  std::vector<float> positions, normals;
  std::vector<uint32_t> indices, materials;
  /* A face for each vertex; empty: it gives none. */
  std::vector<float> faces;
  /* The UV sets, by name, with one value for all vertices. */
  std::map<std::string, float> uvs;
  /* The same with two values for each vertex. */
  std::map<std::string, std::vector<float>> uvEach;
  /* Its fill fails with this. */
  std::string refuses;

  Status fill(coredcc::GeometrySink &sink) const
  {
    if (!refuses.empty()) {
      return Status::error(coredcc::StatusCode::Unsupported, refuses.c_str());
    }
    CDCC_TRY(sink.begin(uint32_t(positions.size() / 3), uint32_t(indices.size())));
    CDCC_TRY(sink.writePositions(0, positions));
    CDCC_TRY(sink.writeIndices(0, indices));
    if (!materials.empty()) {
      CDCC_TRY(sink.writeMaterials(0, materials));
    }
    for (int a = 0; a < sink.attributeCount(); a++) {
      const std::string name(sink.attributeName(a));
      if (name == "normal" && !normals.empty()) {
        CDCC_TRY(sink.writeAttribute(a, 0, normals));
      }
      if (name == "face" && !faces.empty()) {
        CDCC_TRY(sink.writeAttribute(a, 0, faces));
      }
      const auto uv = name.rfind("uv:", 0) == 0 ? uvs.find(name.substr(3)) : uvs.end();
      if (uv != uvs.end()) {
        CDCC_TRY(sink.writeAttribute(a, 0, std::vector<float>(positions.size() / 3 * 2, uv->second)));
      }
      const auto each = name.rfind("uv:", 0) == 0 ? uvEach.find(name.substr(3)) : uvEach.end();
      if (each != uvEach.end()) {
        CDCC_TRY(sink.writeAttribute(a, 0, each->second));
      }
    }
    return Status();
  }
  coredcc::double3 corner(uint32_t vertex) const
  {
    const float *p = positions.data() + size_t(vertex) * 3;
    return coredcc::double3(p[0], p[1], p[2]);
  }
  coredcc::Box3d bounds() const
  {
    coredcc::Box3d box;
    for (size_t v = 0; v < positions.size() / 3; v++) {
      const coredcc::double3 p = corner(uint32_t(v));
      box.include(p[0], p[1], p[2]);
    }
    return box;
  }
  void pick(coredcc::PickSink &sink) const
  {
    for (size_t i = 0; i < indices.size(); i += 3) {
      sink.element(coredcc::ElementDomain::Face, faces.empty() ? -1 : int32_t(faces[indices[i]]));
      sink.triangle(corner(indices[i]), corner(indices[i + 1]), corner(indices[i + 2]));
    }
  }
};

/* A box from @p lo to @p hi, a face for each side, with the material number @p number for all or -1 for the side's. */
inline void addBox(Shape *s, const float (&lo)[3], const float (&hi)[3], int number = 0)
{
  for (int axis = 0; axis < 3; axis++) {
    const int u = (axis + 1) % 3, v = (axis + 2) % 3;
    for (int side = 0; side < 2; side++) {
      const uint32_t first = uint32_t(s->positions.size() / 3);
      const float face = s->faces.empty() ? 0.0f : s->faces.back() + 1.0f;
      for (int corner = 0; corner < 4; corner++) {
        float p[3], n[3] = {0, 0, 0};
        p[axis] = side == 1 ? hi[axis] : lo[axis];
        p[u] = corner == 1 || corner == 2 ? hi[u] : lo[u];
        p[v] = corner >= 2 ? hi[v] : lo[v];
        n[axis] = side == 1 ? 1.0f : -1.0f;
        s->positions.insert(s->positions.end(), p, p + 3);
        s->normals.insert(s->normals.end(), n, n + 3);
        s->faces.push_back(face);
      }
      const uint32_t out[6] = {0, 1, 2, 0, 2, 3}, in[6] = {0, 2, 1, 0, 3, 2};
      for (const uint32_t i : side == 1 ? out : in) {
        s->indices.push_back(first + i);
      }
      s->materials.insert(s->materials.end(), 2, uint32_t(number < 0 ? int(face) : number));
    }
  }
}

/* A right triangle for each number, in z = 0, beside each other. */
inline Shape triangles(const std::vector<uint32_t> &numbers)
{
  Shape s;
  for (size_t i = 0; i < numbers.size(); i++) {
    const uint32_t first = uint32_t(i * 3);
    const float x = float(i);
    s.positions.insert(s.positions.end(), {x, 0, 0, x + 1, 0, 0, x, 1, 0});
    s.indices.insert(s.indices.end(), {first, first + 1, first + 2});
    s.faces.insert(s.faces.end(), 3, float(i));
  }
  s.materials = numbers;
  return s;
}

struct Copies {
  coredcc::InstanceList list;
  /* The prototypes' meshes, by the lower half of their keys. */
  std::map<uint64_t, Shape> shapes;
  double current = 1.0;
  /* readInstances fails with this. */
  std::string refuses;
  /* Of a Both alone. */
  Shape own;
  std::vector<std::string> ownNames;
  double ownVersion = 1.0;
  mutable int reads = 0, fills = 0, ownFills = 0;

  double instancesVersion() const
  {
    return current;
  }
  Status readInstances(coredcc::InstanceList &out) const
  {
    reads++;
    out = list;
    return refuses.empty() ? Status() : Status::error(coredcc::StatusCode::Unsupported, refuses.c_str());
  }
  Status fillPrototype(int32_t prototype, coredcc::GeometrySink &sink) const
  {
    fills++;
    return shapes.at(list.prototypes[prototype].key.lo).fill(sink);
  }
  Hash128 instanceKey(int32_t place) const
  {
    return place >= 0 && size_t(place) < list.count() ? list.keys[place] : Hash128();
  }
  double version() const
  {
    return ownVersion;
  }
  Status fill(coredcc::GeometrySink &sink) const
  {
    ownFills++;
    return own.fill(sink);
  }
  void materialNames(coredcc::MaterialNames &out) const
  {
    for (const std::string &name : ownNames) {
      (void)out.add(name);
    }
  }
  /* coredcc's Spatial. The index is made for each pick: these lists are short. */
  coredcc::InstanceList withBounds() const
  {
    coredcc::InstanceList l = list;
    for (coredcc::InstancePrototype &p : l.prototypes) {
      const auto shape = shapes.find(p.key.lo);
      p.bounds = shape == shapes.end() ? coredcc::Box3d() : shape->second.bounds();
    }
    return l;
  }
  /* Each evaluation of the scene asks, so it is worked out once a version, or the times would count it. */
  mutable coredcc::Box3d bounds;
  mutable double boundsOf[2] = {0.0, 0.0};
  coredcc::Box3d localBounds() const
  {
    if (boundsOf[0] != current || boundsOf[1] != ownVersion) {
      bounds = coredcc::instanceBounds(withBounds());
      if (!own.positions.empty()) {
        bounds.include(own.bounds());
      }
      boundsOf[0] = current;
      boundsOf[1] = ownVersion;
    }
    return bounds;
  }
  uint32_t domains() const
  {
    return 1u << uint32_t(coredcc::ElementDomain::Face);
  }
  void closestElements(const coredcc::NearQuery &, coredcc::NearSink &) const {}
  void pick(const coredcc::PickQuery &query, coredcc::PickSink &sink) const
  {
    own.pick(sink);
    coredcc::InstanceIndex index;
    index.build(withBounds()).ignore();
    index.pick(query, sink, [this](int32_t prototype, const coredcc::PickQuery &, coredcc::PickSink &found) {
      shapes.at(list.prototypes[prototype].key.lo).pick(found);
    });
  }
  static lbt::Struct<Copies> *defineBindings()
  {
    auto *st = new lbt::Struct<Copies>("testcopies::Copies", sizeof(Copies));
    BIND_STRUCT_METHOD(st, instancesVersion, MARGS());
    BIND_STRUCT_METHOD(st, readInstances, MARGS("out"));
    BIND_STRUCT_METHOD(st, fillPrototype, MARGS("prototype", "sink"));
    BIND_STRUCT_METHOD(st, instanceKey, MARGS("place"));
    BIND_STRUCT_METHOD(st, version, MARGS());
    BIND_STRUCT_METHOD(st, fill, MARGS("sink"));
    BIND_STRUCT_METHOD(st, materialNames, MARGS("out"));
    BIND_STRUCT_METHOD(st, localBounds, MARGS());
    BIND_STRUCT_METHOD(st, domains, MARGS());
    BIND_STRUCT_METHOD(st, closestElements, MARGS("query", "sink"));
    BIND_STRUCT_METHOD(st, pick, MARGS("query", "sink"));
    return st;
  }

  /* The row of the name @p name in the list's materials. */
  int32_t material(const char *name)
  {
    for (int i = 0; i < int(list.materials.size()); i++) {
      if (list.materials[i] == litestl::util::string(name)) {
        return i;
      }
    }
    list.materials.append(name);
    return int32_t(list.materials.size()) - 1;
  }
  /* A prototype of the mesh @p key, whose material numbers mean @p names; "" is none. */
  uint32_t prototype(uint64_t key, const std::vector<const char *> &names = {})
  {
    coredcc::InstancePrototype p;
    p.key = Hash128{key, 9};
    for (const char *name : names) {
      p.materials.append(name[0] == 0 ? -1 : material(name));
    }
    list.prototypes.append(p);
    return uint32_t(list.prototypes.size()) - 1;
  }
  void add(uint32_t prototype, const float (&rows)[12], const char *ownMaterial = nullptr)
  {
    for (const float v : rows) {
      list.transforms.append(v);
    }
    if (ownMaterial != nullptr) {
      const int32_t m = material(ownMaterial);
      while (list.material.size() < list.prototype.size()) {
        list.material.append(-1);
      }
      list.material.append(m);
    }
    else if (list.material.size() > 0) {
      list.material.append(-1);
    }
    list.prototype.append(prototype);
    list.keys.append(Hash128{uint64_t(list.keys.size()) + 1, 3});
  }
  void addAt(uint32_t prototype, float x, float y = 0.0f, const char *ownMaterial = nullptr)
  {
    add(prototype, {1, 0, 0, x, 0, 1, 0, y, 0, 0, 1, 0}, ownMaterial);
  }
  /* The list is another one now. */
  void changed()
  {
    current += 1.0;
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
    litestl::alloc::Delete(static_cast<Copies *>(b.clientData()));
  }
  static lbt::Struct<Provider> *defineBindings()
  {
    auto *st = new lbt::Struct<Provider>("testcopies::Provider", sizeof(Provider));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    return st;
  }
};

inline Status registerType(coredcc::Runtime &rt, const char *type, bool ownMesh)
{
  using namespace coredcc;
  const std::string provider = std::string(type) + "#provider";
  CDCC_TRY((registerImpl<BlockProvider, Provider>(rt, provider.c_str())));
  Result<Owned<BlockProvider>> owned =
      coredcc::own<BlockProvider>(rt, provider.c_str(), litestl::alloc::New<Provider>("testcopies provider"));
  CDCC_TRY(owned.status());
  BlockTypeInfo info;
  info.name = type;
  info.client = ClientId::of(kCoredccClient);
  info.dataStruct = StructId::of(type);
  info.storage = BlockStorage::Transient;
  CDCC_TRY(rt.ext<BlockTypeRegistry>().add(info, std::move(owned).value()).status());
  CDCC_TRY((registerImpl<RenderInstances, Copies>(rt, type)));
  CDCC_TRY((registerImpl<Spatial, Copies>(rt, type)));
  if (ownMesh) {
    CDCC_TRY((registerImpl<RenderGeometry, Copies>(rt, type)));
  }
  ApiStruct st(type);
  st.parent(StructId::of(kObjectDataStruct));
  return rt.ext<ApiRegistry>().add(std::move(st)).status();
}

inline Status registerTypes(coredcc::Runtime &rt)
{
  CDCC_TRY(registerType(rt, kPlaced, false));
  return registerType(rt, kBoth, true);
}

/** Loads the kit into the document. */
inline Status addKit(forgedcc::Host &h)
{
  coredcc::KitDef def("testcopies");
  def.version(1).uiName("Test copies").description("Lists of copies that a test sets.").registerFn(registerTypes);
  return h.context().runtime().kits().add(std::move(def)).status();
}

/** A new block of type @p type, and an object of its name in the scene. Null when that failed. */
inline Copies *addCopies(forgedcc::Host &h, const char *type, const char *name, coredcc::BlockHandle *data)
{
  Copies *c = litestl::alloc::New<Copies>("testcopies");
  coredcc::Result<coredcc::BlockHandle> b = h.context().library()->create(coredcc::TypeId::of(type), name, c);
  if (!b.ok()) {
    printf("%s: %s\n", name, b.status().message());
    return nullptr;
  }
  *data = *b;
  const Status s = meshblock::addObject(h, name, *b);
  printf("%s", s.ok() ? "" : (std::string(name) + ": " + s.message() + "\n").c_str());
  return s.ok() ? c : nullptr;
}

} // namespace copiesblock
