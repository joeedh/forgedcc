/* render.MaterialSlot and `render.material.assign` (C3 step 3, the plan's §3.4 and §3.6). */
#include "renderkit/renderkit.h"

#include "kit_parts.h"

#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/command/attachment_commands.h"
#include "coredcc/command/command.h"
#include "coredcc/lib/attachment.h"
#include "coredcc/lib/block_io.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"

#include "litestl/binding/binding.h"
#include "litestl/util/alloc.h"

#include <string>

namespace renderkit {

using namespace coredcc;
namespace lbt = litestl::binding::types;

namespace {

const TypeId kSlotType = TypeId::of(kMaterialSlotType);
const StructId kSlotStruct = StructId::of(kMaterialSlotStruct);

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
  /* Payload version 1: one reference. Per-face slots will make it a list (version 2). */
  Status serialize(const Datablock &, const void *data, BlockWriter &out) const
  {
    out.ref(static_cast<const MaterialSlot *>(data)->material);
    return Status();
  }
  Status deserialize(const Datablock &, BlockReader &in)
  {
    MaterialSlot *s = litestl::alloc::New<MaterialSlot>("renderkit::MaterialSlot");
    in.setData(s);
    in.ref(s->material);
    return Status();
  }
  void forEachRef(const Datablock &, const void *data, RefVisitor &v) const
  {
    v.visit(const_cast<MaterialSlot *>(static_cast<const MaterialSlot *>(data))->material);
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
 * undo and redo are the whole of it. With a slot, it writes the slot's reference itself and keeps the old and
 * new ids for its undo and redo.
 */
struct AssignMaterial {
  BlockId target;
  BlockId before;
  BlockId after;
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
    const BlockId id = *m ? lib.get(*m)->id() : BlockId();
    MaterialSlot *slot = static_cast<MaterialSlot *>(lib.attachment(*t, kSlotType));
    if (slot == nullptr) {
      MaterialSlot *made = litestl::alloc::New<MaterialSlot>("renderkit::MaterialSlot");
      made->material.target = id;
      return attachUndo(ctx, *t, kSlotType, made);
    }
    target = lib.get(*t)->id();
    before = slot->material.target;
    after = id;
    wrote = true;
    return lib.writeRef(slot->material, after);
  }
  Status write(Context &ctx, BlockId to)
  {
    Library &lib = *ctx.library();
    MaterialSlot *slot = static_cast<MaterialSlot *>(lib.attachment(lib.find(target), kSlotType));
    if (slot == nullptr) {
      return Status::error(StatusCode::Internal, "render.material.assign: the slot it changed is gone");
    }
    return lib.writeRef(slot->material, to);
  }
  void undo(Context &ctx)
  {
    if (wrote) {
      write(ctx, before).ignore();
    }
  }
  Status redo(Context &ctx)
  {
    return wrote ? write(ctx, after) : Status();
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard()
  {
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

/* The material block a block's own slot holds: null without a slot, an empty one, or a material that isn't Live. */
BlockHandle slotMaterial(const Library &lib, BlockHandle h)
{
  if (!h) {
    return BlockHandle();
  }
  const MaterialSlot *slot = static_cast<const MaterialSlot *>(lib.attachment(h, kSlotType));
  const BlockHandle m = slot ? lib.resolveRef(slot->material) : BlockHandle();
  return materialOf(lib, m) ? m : BlockHandle();
}

} // namespace

BlockHandle assignedMaterial(const Library &lib, BlockHandle object, BlockHandle data)
{
  const BlockHandle m = slotMaterial(lib, object);
  return m ? m : slotMaterial(lib, data);
}

namespace detail {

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
  info.payloadVersion = 1;
  info.onDuplicate = DuplicatePolicy::Copy;
  info.storage = BlockStorage::Payload;
  CDCC_TRY(rt.ext<AttachmentTypeRegistry>().add(info, std::move(p).value()).status());

  /* The struct, for when coredcc puts attachments on the datapath (the plan's §9). The slot may be empty. */
  ApiStruct s(kMaterialSlotStruct);
  s.uiName("Material Slot").description("The material an object, or the mesh it uses, is drawn with.");
  PointerAccessor material;
  material.target = StructId::of(kMaterialStruct);
  material.get = [](const PointerRef &self, Context &ctx) {
    Library &lib = *ctx.library();
    const BlockHandle h = lib.resolveRef(static_cast<MaterialSlot *>(self.data)->material);
    return materialOf(lib, h) ? materialRef(lib, h) : PointerRef();
  };
  material.set = [](const PointerRef &self, Context &ctx, const PointerRef &to) {
    return ctx.library()->writeRef(static_cast<MaterialSlot *>(self.data)->material, to.owner.block);
  };
  material.cell = [](const PointerRef &self, Context &) { return &static_cast<MaterialSlot *>(self.data)->material; };
  s.addPointer(PropertyDef::pointerProp("material", StructId::of(kMaterialStruct))
                   .access(PropAccess::Optional)
                   .uiName("Material")
                   .description("Empty means the mesh's material, or else the default grey."),
               std::move(material));
  CDCC_TRY(rt.ext<ApiRegistry>().add(std::move(s)).status());

  CommandDef cmd(kAssignMaterialCommand);
  cmd.uiName("Assign Material")
      .description("Draws an object, or every object that uses a mesh, with a material. An object's own material "
                   "wins over its mesh's. Leave the material empty to remove the assignment.")
      .input(PropertyDef::pointerProp("target", StructId()).uiName("Object or Mesh"))
      .input(PropertyDef::pointerProp("material", StructId()).access(PropAccess::Optional).uiName("Material"));
  return addNativeCommand<AssignMaterial>(rt, std::move(cmd)).status();
}

} // namespace detail

} // namespace renderkit
