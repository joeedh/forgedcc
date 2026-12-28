/* render.MaterialSlot and `render.material.assign` (docs/plans/2026-12-24-object-materials.md, section 3). What a
 * name means is material_names.cc's. */
#include "renderkit/renderkit.h"

#include "kit_parts.h"

#include "coredcc/api/change_bus.h"
#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/base/invalidate.h"
#include "coredcc/command/attachment_commands.h"
#include "coredcc/command/command.h"
#include "coredcc/command/history_block.h"
#include "coredcc/lib/attachment.h"
#include "coredcc/lib/block_io.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"

#include "litestl/binding/binding.h"
#include "litestl/util/alloc.h"

#include <string>
#include <string_view>
#include <utility>

namespace renderkit {

using namespace coredcc;
namespace lbt = litestl::binding::types;

namespace {

const TypeId kSlotType = TypeId::of(kMaterialSlotType);
const StructId kSlotStruct = StructId::of(kMaterialSlotStruct);
const StructId kNamedStruct = StructId::of(kNamedMaterialStruct);

std::string_view textOf(const NamedMaterial &pair)
{
  return std::string_view(pair.name.c_str(), size_t(pair.name.size()));
}

/* Where the pair of @p name is, or would go: names are in the order of their bytes. */
int placeOf(const MaterialSlot &slot, std::string_view name)
{
  int from = 0, to = int(slot.named.size());
  while (from < to) {
    const int middle = (from + to) / 2;
    if (textOf(slot.named[middle]) < name) {
      from = middle + 1;
    }
    else {
      to = middle;
    }
  }
  return from;
}

struct SlotProvider {
  void destroy(void *data)
  {
    litestl::alloc::Delete(static_cast<MaterialSlot *>(data));
  }
  void *create(const Datablock &)
  {
    return litestl::alloc::New<MaterialSlot>("renderkit::MaterialSlot");
  }
  void *copy(const Datablock &, const void *data, const Datablock &)
  {
    return litestl::alloc::New<MaterialSlot>("renderkit::MaterialSlot", *static_cast<const MaterialSlot *>(data));
  }
  /* Payload version 2: the single reference, which is all version 1 had, then the number of pairs, and each pair's
   * name and reference. */
  Status serialize(const Datablock &, const void *data, BlockWriter &out) const
  {
    const MaterialSlot &s = *static_cast<const MaterialSlot *>(data);
    out.ref(s.material);
    out.bytes().u32(uint32_t(s.named.size()));
    for (const NamedMaterial &pair : s.named) {
      out.bytes().str(pair.name);
      out.ref(pair.material);
    }
    return Status();
  }
  Status deserialize(const Datablock &, BlockReader &in)
  {
    MaterialSlot *s = litestl::alloc::New<MaterialSlot>("renderkit::MaterialSlot");
    in.setData(s);
    in.ref(s->material);
    if (in.version() < 2) {
      return Status();
    }
    const uint32_t pairs = in.bytes().count(8); /* a name's length and a reference's index */
    if (!in.charge(uint64_t(pairs) * sizeof(NamedMaterial))) {
      return Status(); /* the reader has the failure, and the library destroys the slot */
    }
    for (uint32_t i = 0; i < pairs; i++) {
      NamedMaterial pair;
      pair.name = std::string(in.bytes().str()).c_str();
      in.ref(pair.material);
      if (pair.name.size() == 0 || (i > 0 && !(textOf(s->named.last()) < textOf(pair)))) {
        in.bytes().fail(StatusCode::InvalidArgument,
                        "a material slot's names must be in order, each once, and none empty");
        return Status();
      }
      s->named.append(std::move(pair));
    }
    return Status();
  }
  void forEachRef(const Datablock &, const void *data, RefVisitor &v) const
  {
    MaterialSlot &s = *const_cast<MaterialSlot *>(static_cast<const MaterialSlot *>(data));
    v.visit(s.material);
    for (NamedMaterial &pair : s.named) {
      v.visit(pair.material);
    }
  }
  static lbt::Struct<SlotProvider> *defineBindings()
  {
    auto *st = new lbt::Struct<SlotProvider>("renderkit::SlotProvider", sizeof(SlotProvider));
    BIND_STRUCT_METHOD(st, destroy, MARGS("data"));
    BIND_STRUCT_METHOD(st, create, MARGS("block"));
    BIND_STRUCT_METHOD(st, copy, MARGS("from", "data", "to"));
    BIND_STRUCT_METHOD(st, serialize, MARGS("block", "data", "out"));
    BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "data", "visitor"));
    return st;
  }
};

Status refused(const std::string &text)
{
  return Status::error(StatusCode::FailedPrecondition, text.c_str());
}

/* An object, or object data: the blocks a material can be assigned to. */
bool canHoldMaterial(Context &ctx, BlockHandle h)
{
  const Datablock *b = ctx.library()->get(h);
  if (b == nullptr || b->state() != BlockState::Live) {
    return false;
  }
  if (detail::isSceneObject(ctx.runtime(), *b)) {
    return true;
  }
  const BlockTypeRegistry::Entry *t = ctx.runtime().ext<BlockTypeRegistry>().find(b->type());
  return t != nullptr && ctx.runtime().ext<ApiRegistry>().isA(t->info.dataStruct, StructId::of(kObjectDataStruct));
}

/*
 * `render.material.assign`. With no slot on the target, it attaches one through `core.block.attachData`, whose
 * undo and redo are the whole of it. With a slot, it writes the slot itself, and keeps what the reference or the
 * pair was and became for its undo and redo. An assignment that is there already, and one taken away that isn't there,
 * change nothing, not even a slot is attached: an empty slot means the same as none.
 */
struct AssignMaterial {
  /* The slot's single reference, or the pair of `name`, which may not be there. */
  struct State {
    bool there = true;
    BlockId material;
  };
  BlockId target;
  std::string name; /* empty: the single material */
  State before, after;
  HistoryBlock kept[2]; /* a purge must not free what undo and redo write */
  bool wrote = false;

  Status canRun(Context &ctx) const
  {
    return ctx.library() ? Status() : refused("There is no document open.");
  }
  Status exec(Context &ctx)
  {
    Library &lib = *ctx.library();
    Result<BlockHandle> t = coredcc::detail::blockOf(ctx, "target");
    CDCC_TRY(t.status());
    if (!*t) {
      return refused("Choose an object, or the mesh it uses, to assign the material to.");
    }
    if (!canHoldMaterial(ctx, *t)) {
      return refused(std::string("'") + lib.get(*t)->name().c_str() +
                     "' can't hold a material. Choose an object, or the mesh it uses.");
    }
    Result<BlockHandle> m = coredcc::detail::blockOf(ctx, "material");
    CDCC_TRY(m.status());
    if (*m && materialOf(lib, *m) == nullptr) {
      return refused(std::string("'") + lib.get(*m)->name().c_str() + "' isn't a material. Choose a material.");
    }
    const PropValue *given = ctx.inputs()->get("name");
    name = given ? given->asString().c_str() : "";
    after.material = *m ? lib.get(*m)->id() : BlockId();
    after.there = name.empty() || *m;
    const MaterialSlot *slot = materialSlotOf(lib, *t);
    before = slot ? stateOf(*slot) : State{name.empty(), BlockId()};
    if (before.there == after.there && before.material == after.material) {
      ctx.setChangedNothing(true);
      return Status();
    }
    if (slot == nullptr) {
      return attachUndo(ctx, *t, kSlotType, newSlot());
    }
    target = lib.get(*t)->id();
    kept[0] = HistoryBlock(lib, lib.find(before.material));
    kept[1] = HistoryBlock(lib, *m);
    wrote = true;
    return write(ctx, after);
  }
  MaterialSlot *newSlot() const
  {
    MaterialSlot *made = litestl::alloc::New<MaterialSlot>("renderkit::MaterialSlot");
    if (name.empty()) {
      made->material.target = after.material;
      return made;
    }
    NamedMaterial pair;
    pair.name = name.c_str();
    pair.material.target = after.material;
    made->named.append(std::move(pair));
    return made;
  }
  State stateOf(const MaterialSlot &slot) const
  {
    if (name.empty()) {
      return State{true, slot.material.target};
    }
    const NamedMaterial *pair = detail::pairOf(slot, name);
    return pair ? State{true, pair->material.target} : State{false, BlockId()};
  }
  Status write(Context &ctx, const State &to)
  {
    CDCC_TRY(change(*ctx.library(), to));
    /* As core.block.attachData does, for listeners: the block's materials changed. */
    ctx.runtime().ext<ChangeBus>().notify(OwnerKey::ofBlock(target), "attachments",
                                          ChangeAspects(InvalidateKinds::Materials));
    return Status();
  }
  Status change(Library &lib, const State &to)
  {
    const BlockHandle owner = lib.find(target);
    MaterialSlot *slot = static_cast<MaterialSlot *>(lib.attachment(owner, kSlotType));
    if (slot == nullptr) {
      return Status::error(StatusCode::Internal, "render.material.assign: the slot it changed is gone");
    }
    if (name.empty()) {
      return lib.writeRef(owner, slot->material, to.material);
    }
    const int at = placeOf(*slot, name);
    const bool there = detail::pairOf(*slot, name) != nullptr;
    if (there && to.there) {
      return lib.writeRef(owner, slot->named[at].material, to.material);
    }
    if (there) {
      const RefCell gone = slot->named[at].material;
      slot->named.remove_at(at);
      lib.noteRefRemoved(owner, gone);
    }
    else if (to.there) {
      NamedMaterial pair;
      pair.name = name.c_str();
      CDCC_TRY(lib.initRef(pair.material, to.material));
      slot->named.append(std::move(pair));
      for (int i = int(slot->named.size()) - 1; i > at; i--) {
        std::swap(slot->named[i], slot->named[i - 1]);
      }
      lib.noteRefAdded(owner, slot->named[at].material);
    }
    return Status();
  }
  void undo(Context &ctx)
  {
    if (Status s = wrote ? write(ctx, before) : Status(); !s.ok()) {
      ctx.runtime().setStickyError(std::move(s));
    }
  }
  Status redo(Context &ctx)
  {
    return wrote ? write(ctx, after) : Status();
  }
  uint64_t byteSize() const
  {
    return sizeof(*this) + name.size();
  }
  void discard()
  {
    kept[0].release();
    kept[1].release();
  }
  static lbt::Struct<AssignMaterial> *defineBindings()
  {
    auto *st = new lbt::Struct<AssignMaterial>("renderkit::AssignMaterial", sizeof(AssignMaterial));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/* A pointer to a material stored in a RefCell of the slot, written with the slot's block as its owner. */
PointerAccessor materialAccessor(RefCell *(*cellOf)(void *data))
{
  PointerAccessor a;
  a.target = StructId::of(kMaterialStruct);
  a.get = [cellOf](const PointerRef &self, Context &ctx) {
    const Library &lib = *ctx.library();
    return detail::materialRef(lib, lib.resolveRef(*cellOf(self.data)));
  };
  a.set = [cellOf](const PointerRef &self, Context &ctx, const PointerRef &to) {
    Library &lib = *ctx.library();
    return lib.writeRef(lib.find(self.owner.block), *cellOf(self.data), to.owner.block);
  };
  a.cell = [cellOf](const PointerRef &self, Context &) { return cellOf(self.data); };
  return a;
}

/* `named`: the slot's pairs, by name. */
CollectionAccessor namedAccessor()
{
  CollectionAccessor c;
  c.itemStruct = kNamedStruct;
  c.length = [](const PointerRef &self, Context &) {
    return int64_t(static_cast<const MaterialSlot *>(self.data)->named.size());
  };
  c.at = [](const PointerRef &self, Context &, int64_t i) {
    MaterialSlot &slot = *static_cast<MaterialSlot *>(self.data);
    return i >= 0 && i < int64_t(slot.named.size()) ? PointerRef{&slot.named[int(i)], kNamedStruct, self.owner}
                                                    : PointerRef();
  };
  c.lookup = [](const PointerRef &self, Context &, const KeySegment &key) {
    const NamedMaterial *pair = key.kind == KeySegment::Kind::StringKey
                                    ? detail::pairOf(*static_cast<const MaterialSlot *>(self.data), key.text.c_str())
                                    : nullptr;
    return pair ? PointerRef{const_cast<NamedMaterial *>(pair), kNamedStruct, self.owner} : PointerRef();
  };
  c.keyOf = [](const PointerRef &, Context &, const PointerRef &item) {
    return KeySegment::stringKey(static_cast<const NamedMaterial *>(item.data)->name.c_str());
  };
  return c;
}

} // namespace

const MaterialSlot *materialSlotOf(const Library &lib, BlockHandle h)
{
  return h ? static_cast<const MaterialSlot *>(lib.attachment(h, kSlotType)) : nullptr;
}

namespace detail {

const NamedMaterial *pairOf(const MaterialSlot &slot, std::string_view name)
{
  const int at = placeOf(slot, name);
  return at < int(slot.named.size()) && textOf(slot.named[at]) == name ? &slot.named[at] : nullptr;
}

Status registerSlot(Runtime &rt)
{
  const char *impl = "render.MaterialSlot#provider";
  CDCC_TRY((registerImpl<AttachmentProvider, SlotProvider>(rt, impl)));
  Result<Owned<AttachmentProvider>> p =
      own<AttachmentProvider>(rt, impl, litestl::alloc::New<SlotProvider>("renderkit::SlotProvider"));
  CDCC_TRY(p.status());
  AttachmentTypeInfo info;
  info.name = kMaterialSlotType;
  info.dataStruct = kSlotStruct;
  info.payloadVersion = 2;
  info.onDuplicate = DuplicatePolicy::Copy;
  info.storage = BlockStorage::Payload;
  CDCC_TRY(rt.ext<AttachmentTypeRegistry>().add(info, std::move(p).value()).status());

  ApiStruct n(kNamedMaterialStruct);
  n.uiName("Named Material").description("The material that the parts of a mesh with one name are drawn with.");
  ValueAccessor name;
  name.get = [](const PointerRef &self, Context &) {
    return PropValue::ofString(static_cast<const NamedMaterial *>(self.data)->name.c_str());
  };
  n.add(PropertyDef::stringProp("name").access(PropAccess::ReadOnly).uiName("Name"), std::move(name));
  n.addPointer(PropertyDef::pointerProp("material", StructId::of(kMaterialStruct))
                   .access(PropAccess::Optional)
                   .uiName("Material")
                   .description("Empty is the same as no material for this name."),
               materialAccessor([](void *data) { return &static_cast<NamedMaterial *>(data)->material; }));
  CDCC_TRY(rt.ext<ApiRegistry>().add(std::move(n)).status());

  ApiStruct s(kMaterialSlotStruct);
  s.uiName("Material Slot").description("The materials an object, or the mesh it uses, is drawn with.");
  s.addPointer(PropertyDef::pointerProp("material", StructId::of(kMaterialStruct))
                   .access(PropAccess::Optional)
                   .uiName("Material")
                   .description("For the parts without a material of their own. Empty means the mesh's material, or "
                                "else the default grey."),
               materialAccessor([](void *data) { return &static_cast<MaterialSlot *>(data)->material; }));
  s.addCollection(PropertyDef::collectionProp("named", kNamedStruct)
                      .uiName("Named Materials")
                      .description("Materials for the parts of the mesh with a name, such as 'brick', by that name. "
                                   "render.material.assign adds and removes them."),
                  namedAccessor());
  CDCC_TRY(rt.ext<ApiRegistry>().add(std::move(s)).status());

  CommandDef cmd(kAssignMaterialCommand);
  cmd.uiName("Assign Material")
      .description("Draws an object, or every object that uses a mesh, with a material. An object's own material "
                   "wins over its mesh's. With a name, the material is for the parts of the mesh with that name. "
                   "Leave the material empty to remove the assignment.")
      .input(PropertyDef::pointerProp("target", StructId()).uiName("Object or Mesh"))
      .input(PropertyDef::pointerProp("material", StructId()).access(PropAccess::Optional).uiName("Material"))
      /* Not remembered: 'roof', given for a house, isn't meant for the table that comes next. */
      .input(PropertyDef::stringProp("name")
                 .defaultValue(PropValue::ofString(""))
                 .access(PropAccess::NotRemembered)
                 .uiName("Name")
                 .description("The name of the parts to draw with it, such as 'brick'. Empty means the parts without "
                              "a material of their own."));
  return addNativeCommand<AssignMaterial>(rt, std::move(cmd)).status();
}

} // namespace detail

} // namespace renderkit
