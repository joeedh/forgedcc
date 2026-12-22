/* render.Material: the block, its struct, its payload and `render.material.new` (C3 step 2). */
#include "renderkit/renderkit.h"

#include "kit_parts.h"

#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/command/command.h"
#include "coredcc/graph/provider.h"
#include "coredcc/lib/block_io.h"
#include "coredcc/lib/pin.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"

#include "litestl/binding/binding.h"
#include "litestl/util/alloc.h"

#include <cstring>

namespace renderkit {

using namespace coredcc;
namespace lbt = litestl::binding::types;

namespace {

const TypeId kType = TypeId::of(kMaterialType);
const StructId kStruct = StructId::of(kMaterialStruct);

/* The members, in order: the struct's, the command's inputs and the payload's entries. */
litestl::util::Vector<PropertyDef> memberDefs()
{
  litestl::util::Vector<PropertyDef> d;
  d.append(PropertyDef::vecProp("baseColor", 3)
               .subtype(PropSubtype::Color)
               .range(0.0, 1.0)
               .defaultValue(PropValue::ofVec3(0.8, 0.8, 0.8))
               .uiName("Base Color")
               .description("The surface's color, or a metal's tint. Linear."));
  d.append(PropertyDef::floatProp("metallic")
               .subtype(PropSubtype::Factor)
               .range(0.0, 1.0)
               .defaultValue(PropValue::ofFloat(0.0))
               .uiName("Metallic")
               .description("0 for plastic, wood, stone or paint; 1 for bare metal."));
  d.append(PropertyDef::floatProp("roughness")
               .subtype(PropSubtype::Factor)
               .range(0.0, 1.0)
               .defaultValue(PropValue::ofFloat(0.5))
               .uiName("Roughness")
               .description("0 is mirror-smooth; 1 is fully matte."));
  d.append(PropertyDef::vecProp("emission", 3)
               .subtype(PropSubtype::Color)
               .range(0.0, 1.0)
               .defaultValue(PropValue::ofVec3(1.0, 1.0, 1.0))
               .uiName("Emission Color")
               .description("The color of the light the surface gives off. Linear."));
  d.append(PropertyDef::floatProp("emissionStrength")
               .range(0.0, 1e12)
               .softRange(0.0, 10000.0)
               .defaultValue(PropValue::ofFloat(0.0))
               .uiName("Emission (nits)")
               .description("How bright the surface glows, in nits (cd/m²); 0 is off. A phone screen is about 500 "
                            "nits, which looks dim at the camera's default exposure (EV100 15, daylight)."));
  d.append(PropertyDef::floatProp("subsurface")
               .subtype(PropSubtype::Factor)
               .range(0.0, 1.0)
               .defaultValue(PropValue::ofFloat(0.0))
               .uiName("Subsurface")
               .description("How much light spreads under the surface before it leaves, as in skin, wax or marble. 0 "
                            "is off. Drawn only when the render's scattering setting is on."));
  d.append(PropertyDef::vecProp("subsurfaceRadius", 3)
               .range(0.0, 1e6)
               .softRange(0.0, 10.0)
               .defaultValue(PropValue::ofVec3(1.0, 0.2, 0.1))
               .uiName("Subsurface Radius")
               .description("How far red, green and blue light spread, as multiples of Subsurface Scale."));
  d.append(PropertyDef::floatProp("subsurfaceScale")
               .subtype(PropSubtype::Distance)
               .unit(UnitFamily::Length)
               .range(0.0, 1e6)
               .softRange(0.0, 1.0)
               .defaultValue(PropValue::ofFloat(0.05))
               .uiName("Subsurface Scale")
               .description("The distance Subsurface Radius is measured in."));
  return d;
}

/* The pointer to the material's shading network (C4), kept in Material::refs. Not a command input. */
PropertyDef networkDef()
{
  return PropertyDef::pointerProp("network", StructId::of(kGraphDefType))
      .access(PropAccess::Optional)
      .uiName("Shading Network")
      .description("A node network that computes the surface. Empty means the values above.");
}

PropValue valueOf(const Material &m, const char *name)
{
  if (strcmp(name, "baseColor") == 0) {
    return PropValue::ofVec3(m.baseColor[0], m.baseColor[1], m.baseColor[2]);
  }
  if (strcmp(name, "metallic") == 0) {
    return PropValue::ofFloat(m.metallic);
  }
  if (strcmp(name, "roughness") == 0) {
    return PropValue::ofFloat(m.roughness);
  }
  if (strcmp(name, "emission") == 0) {
    return PropValue::ofVec3(m.emission[0], m.emission[1], m.emission[2]);
  }
  if (strcmp(name, "subsurface") == 0) {
    return PropValue::ofFloat(m.subsurface);
  }
  if (strcmp(name, "subsurfaceRadius") == 0) {
    return PropValue::ofVec3(m.subsurfaceRadius[0], m.subsurfaceRadius[1], m.subsurfaceRadius[2]);
  }
  if (strcmp(name, "subsurfaceScale") == 0) {
    return PropValue::ofFloat(m.subsurfaceScale);
  }
  CDCC_CHECK(strcmp(name, "emissionStrength") == 0, "renderkit: a material member without a branch");
  return PropValue::ofFloat(m.emissionStrength);
}

void setValue(Material &m, const char *name, const PropValue &v)
{
  auto vec = [&v](float *out) {
    for (int i = 0; i < 3; i++) {
      out[i] = float(v.component(i));
    }
  };
  if (strcmp(name, "baseColor") == 0) {
    vec(m.baseColor);
  }
  else if (strcmp(name, "metallic") == 0) {
    m.metallic = float(v.asFloat());
  }
  else if (strcmp(name, "roughness") == 0) {
    m.roughness = float(v.asFloat());
  }
  else if (strcmp(name, "emission") == 0) {
    vec(m.emission);
  }
  else if (strcmp(name, "subsurface") == 0) {
    m.subsurface = float(v.asFloat());
  }
  else if (strcmp(name, "subsurfaceRadius") == 0) {
    vec(m.subsurfaceRadius);
  }
  else if (strcmp(name, "subsurfaceScale") == 0) {
    m.subsurfaceScale = float(v.asFloat());
  }
  else {
    CDCC_CHECK(strcmp(name, "emissionStrength") == 0, "renderkit: a material member without a branch");
    m.emissionStrength = float(v.asFloat());
  }
}

/*
 * A bag with every member's def; with `m`, every value set, so a file says what each was. `network` comes last
 * and is never set in the bag: Material::refs holds it, and the writer and reader take it from there.
 */
PropertyBag bagOf(const Material *m)
{
  PropertyBag bag;
  for (const PropertyDef &d : memberDefs()) {
    CDCC_CHECK(bag.add(d).ok(), "renderkit: a material member's def");
    if (m) {
      CDCC_CHECK(bag.set(d.apiName().c_str(), valueOf(*m, d.apiName().c_str())).ok(), "renderkit: a material value");
    }
  }
  CDCC_CHECK(bag.add(networkDef()).ok(), "renderkit: the material's network def");
  return bag;
}

struct MaterialProvider {
  void *data(const Datablock &b) const
  {
    return b.clientData();
  }
  void forEachRef(const Datablock &b, RefVisitor &v) const
  {
    if (Material *m = static_cast<Material *>(b.clientData())) {
      m->refs.forEachRef(v);
      for (BlockEntry &e : m->unread) {
        for (RefCell &cell : e.refs) {
          v.visit(cell);
        }
      }
    }
  }
  void destroy(const Datablock &b)
  {
    litestl::alloc::Delete(static_cast<Material *>(b.clientData()));
  }
  Status serialize(const Datablock &b, BlockWriter &out) const
  {
    const Material *m = static_cast<const Material *>(b.clientData());
    out.bag(bagOf(m), m->refs, std::span<const BlockEntry>(m->unread.data(), size_t(m->unread.size())));
    return Status();
  }
  Status deserialize(const Datablock &, BlockReader &in)
  {
    Material *m = litestl::alloc::New<Material>("renderkit::Material");
    in.setData(m);
    PropertyBag bag = bagOf(nullptr);
    in.bag(bag, m->refs, m->unread);
    for (int i = 0; i < bag.size(); i++) {
      if (bag.def(i).kind() != PropKind::Pointer) {
        setValue(*m, bag.def(i).apiName().c_str(), bag.value(i));
      }
    }
    return Status();
  }
  Status duplicate(const Datablock &src, BlockCopy &out)
  {
    out.setData(litestl::alloc::New<Material>("renderkit::Material",
                                               *static_cast<const Material *>(src.clientData())));
    return Status();
  }
  static lbt::Struct<MaterialProvider> *defineBindings()
  {
    auto *st = new lbt::Struct<MaterialProvider>("renderkit::MaterialProvider", sizeof(MaterialProvider));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    BIND_STRUCT_METHOD(st, serialize, MARGS("block", "out"));
    BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"));
    BIND_STRUCT_METHOD(st, duplicate, MARGS("src", "out"));
    return st;
  }
};

/* `render.material.new`: a material block, kept (FakeUser) until it is deleted. */
struct NewMaterial {
  LibraryRef lib;
  CreatedBlocks created;

  Status canRun(Context &ctx) const
  {
    return ctx.library() ? Status() : Status::error(StatusCode::FailedPrecondition, "There is no document open.");
  }
  Status exec(Context &ctx)
  {
    Library &l = *ctx.library();
    lib = l.ref();
    const PropertyBag &in = *ctx.inputs();
    Material *m = litestl::alloc::New<Material>("renderkit::Material");
    for (const PropertyDef &d : memberDefs()) {
      setValue(*m, d.apiName().c_str(), *in.get(d.apiName().c_str()));
    }
    Result<BlockHandle> h = l.create(kType, in.get("name")->asString().c_str(), m);
    if (!h.ok()) {
      litestl::alloc::Delete(m);
      return h.status();
    }
    l.setFlag(*h, BlockFlags::FakeUser, true);
    created.add(l, *h);
    return ctx.outputs()->set("material", coredcc::detail::pointerTo(l, *h));
  }
  void undo(Context &ctx)
  {
    created.undo(*ctx.library());
  }
  Status redo(Context &ctx)
  {
    return created.redo(*ctx.library());
  }
  uint64_t byteSize() const
  {
    return sizeof(*this) + created.byteSize();
  }
  /* Leaving the history: a material that is undone then is destroyed. */
  void discard()
  {
    if (Library *l = lib.get()) {
      created.discard(*l);
    }
  }
  static lbt::Struct<NewMaterial> *defineBindings()
  {
    auto *st = new lbt::Struct<NewMaterial>("renderkit::NewMaterial", sizeof(NewMaterial));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

const Datablock *blockOf(const PointerRef &self, Context &ctx)
{
  return ctx.library()->get(ctx.library()->find(self.owner.block));
}

/* `network`: undoable through its cell, which keeps a link to a deleted network for undo. */
PointerAccessor networkAccessor()
{
  PointerAccessor a;
  a.target = StructId::of(kGraphDefType);
  a.get = [](const PointerRef &self, Context &ctx) {
    const RefCell *cell = static_cast<Material *>(self.data)->refs.find("network");
    return cell ? coredcc::detail::blockRoot(ctx, ctx.library()->resolveRef(*cell)) : PointerRef();
  };
  a.set = [](const PointerRef &self, Context &ctx, const PointerRef &to) {
    return ctx.library()->writeRef(static_cast<Material *>(self.data)->refs.cell("network"), to.owner.block);
  };
  a.cell = [](const PointerRef &self, Context &) { return &static_cast<Material *>(self.data)->refs.cell("network"); };
  return a;
}

} // namespace

const Material *materialOf(const Library &lib, BlockHandle h)
{
  const Datablock *b = lib.get(h);
  return b && b->type() == kType && b->state() == BlockState::Live ? static_cast<const Material *>(b->clientData())
                                                                     : nullptr;
}

BlockHandle materialNetwork(const Library &lib, BlockHandle material, NetworkState *state)
{
  NetworkState s = NetworkState::None;
  BlockHandle out;
  const Material *m = materialOf(lib, material);
  const RefCell *cell = m ? m->refs.find("network") : nullptr;
  const BlockHandle h = cell ? lib.resolveRef(*cell) : BlockHandle();
  if (h) {
    const GraphDef *def = graphDefOf(lib, h);
    s = def && strcmp(def->kind().c_str(), kShaderKind) == 0 ? NetworkState::Network : NetworkState::WrongKind;
    out = s == NetworkState::Network ? h : BlockHandle();
  }
  if (state) {
    *state = s;
  }
  return out;
}

namespace detail {

PointerRef materialRef(const Library &lib, BlockHandle h)
{
  const Material *m = materialOf(lib, h);
  return m ? PointerRef{const_cast<Material *>(m), kStruct, OwnerKey::ofBlock(lib.get(h)->id())} : PointerRef();
}

bool isMaterial(const Library &lib, BlockHandle h)
{
  return materialOf(lib, h) != nullptr;
}

Status registerMaterial(Runtime &rt)
{
  const char *impl = "render.Material#provider";
  CDCC_TRY((registerImpl<BlockProvider, MaterialProvider>(rt, impl)));
  Result<Owned<BlockProvider>> p =
      own<BlockProvider>(rt, impl, litestl::alloc::New<MaterialProvider>("renderkit::MaterialProvider"));
  CDCC_TRY(p.status());
  BlockTypeInfo info;
  info.name = kMaterialType;
  info.client = ClientId::of(kClient);
  info.dataStruct = kStruct;
  info.payloadVersion = 1;
  info.storage = BlockStorage::Payload;
  CDCC_TRY(rt.ext<BlockTypeRegistry>().add(info, std::move(p).value()).status());

  ApiStruct s(kMaterialStruct);
  s.uiName("Material").description("How a surface looks: its color, how metallic and rough it is, and its glow.");
  ValueAccessor name;
  name.get = [](const PointerRef &self, Context &ctx) {
    return PropValue::ofString(blockOf(self, ctx)->name().c_str());
  };
  name.set = [](const PointerRef &self, Context &ctx, const PropValue &v) {
    return ctx.library()->rename(ctx.library()->find(self.owner.block), v.asString().c_str());
  };
  s.add(PropertyDef::stringProp("name").maxLength(64).uiName("Name"), std::move(name));
  litestl::util::Vector<PropertyDef> defs = memberDefs();
  s.addField(defs[0], &Material::baseColor);
  s.addField(defs[1], &Material::metallic);
  s.addField(defs[2], &Material::roughness);
  s.addField(defs[3], &Material::emission);
  s.addField(defs[4], &Material::emissionStrength);
  s.addField(defs[5], &Material::subsurface);
  s.addField(defs[6], &Material::subsurfaceRadius);
  s.addField(defs[7], &Material::subsurfaceScale);
  s.addPointer(networkDef(), networkAccessor());
  CDCC_TRY(rt.ext<ApiRegistry>().add(std::move(s)).status());

  CommandDef cmd(kNewMaterialCommand);
  cmd.uiName("New Material")
      .description("Makes a material. It is kept, and saved, until you delete it, whether or not anything uses it.")
      .input(PropertyDef::stringProp("name")
                 .defaultValue(PropValue::ofString("Material"))
                 .uiName("Name")
                 .access(PropAccess::NotRemembered));
  /* Not remembered: a material made without a color is the default grey, not the last material's color. */
  for (PropertyDef d : memberDefs()) {
    cmd.input(std::move(d.access(PropAccess::NotRemembered)));
  }
  cmd.output(PropertyDef::pointerProp("material", StructId()).uiName("Material"));
  return addNativeCommand<NewMaterial>(rt, std::move(cmd)).status();
}

/* The library's materials, in its order. */
static litestl::util::Vector<BlockHandle> materialsIn(const Library &lib)
{
  litestl::util::Vector<BlockHandle> out;
  lib.forEach([&](BlockHandle h, const Datablock &) {
    if (isMaterial(lib, h)) {
      out.append(h);
    }
  });
  return out;
}

CollectionAccessor materialsAccessor()
{
  CollectionAccessor c;
  c.itemStruct = kStruct;
  c.length = [](const PointerRef &, Context &ctx) { return int64_t(materialsIn(*ctx.library()).size()); };
  c.at = [](const PointerRef &, Context &ctx, int64_t i) {
    litestl::util::Vector<BlockHandle> all = materialsIn(*ctx.library());
    return i >= 0 && i < int64_t(all.size()) ? materialRef(*ctx.library(), all[int(i)]) : PointerRef();
  };
  c.lookup = [](const PointerRef &, Context &ctx, const KeySegment &key) {
    const Library &lib = *ctx.library();
    for (BlockHandle h : materialsIn(lib)) {
      if (key.kind == KeySegment::Kind::StringKey && strcmp(lib.get(h)->name().c_str(), key.text.c_str()) == 0) {
        return materialRef(lib, h);
      }
    }
    return PointerRef();
  };
  c.keyOf = [](const PointerRef &, Context &ctx, const PointerRef &item) {
    return KeySegment::stringKey(blockOf(item, ctx)->name().c_str());
  };
  return c;
}

} // namespace detail

} // namespace renderkit
