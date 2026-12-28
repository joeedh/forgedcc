/* render.ObjectShadows and `render.object.setCastShadows` (see
 * docs/renderer/shadows.md), on slot.cc's pattern. */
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

const TypeId kShadowsType = TypeId::of(kObjectShadowsType);
const StructId kShadowsStruct = StructId::of(kObjectShadowsStruct);

struct ShadowsProvider {
  void destroy(void *data)
  {
    litestl::alloc::Delete(static_cast<ObjectShadows *>(data));
  }
  void *create(const Datablock &)
  {
    return litestl::alloc::New<ObjectShadows>("renderkit::ObjectShadows");
  }
  void *copy(const Datablock &, const void *data, const Datablock &)
  {
    return litestl::alloc::New<ObjectShadows>("renderkit::ObjectShadows", *static_cast<const ObjectShadows *>(data));
  }
  /* Payload version 1: the one flag. */
  Status serialize(const Datablock &, const void *data, BlockWriter &out) const
  {
    out.bytes().boolean(static_cast<const ObjectShadows *>(data)->castShadows);
    return Status();
  }
  Status deserialize(const Datablock &, BlockReader &in)
  {
    ObjectShadows *s = litestl::alloc::New<ObjectShadows>("renderkit::ObjectShadows");
    in.setData(s);
    s->castShadows = in.bytes().boolean();
    return Status();
  }
  void forEachRef(const Datablock &, const void *, RefVisitor &) const
  {
  }
  static lbt::Struct<ShadowsProvider> *defineBindings()
  {
    auto *st = new lbt::Struct<ShadowsProvider>("renderkit::ShadowsProvider", sizeof(ShadowsProvider));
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

/*
 * `render.object.setCastShadows`. Without an attachment, leaving the object out attaches one through
 * `core.block.attachData`, whose undo and redo are the whole of it; letting it cast changes nothing. With one, it
 * writes the flag itself and keeps the old and new values for its undo and redo.
 */
struct SetCastShadows {
  BlockId target;
  bool before = true, after = true;
  bool wrote = false;

  Status canRun(Context &ctx) const
  {
    return ctx.library() ? Status() : refused("There is no document open.");
  }
  Status exec(Context &ctx)
  {
    Library &lib = *ctx.library();
    Result<BlockHandle> t = coredcc::detail::blockOf(ctx, "object");
    CDCC_TRY(t.status());
    const Datablock *b = *t ? lib.get(*t) : nullptr;
    if (b == nullptr || b->state() != BlockState::Live) {
      return refused("Choose the object to leave out of shadows, or to let cast them again.");
    }
    if (!detail::isSceneObject(ctx.runtime(), *b)) {
      return refused(std::string("'") + b->name().c_str() + "' isn't an object. Choose an object.");
    }
    const PropValue *in = ctx.inputs()->get("castShadows");
    const bool casts = in == nullptr || in->asBool();
    ObjectShadows *s = static_cast<ObjectShadows *>(lib.attachment(*t, kShadowsType));
    if (s == nullptr) {
      if (casts) {
        ctx.setChangedNothing(true); /* an object without the attachment casts */
        return Status();
      }
      ObjectShadows *made = litestl::alloc::New<ObjectShadows>("renderkit::ObjectShadows");
      made->castShadows = false;
      return attachUndo(ctx, *t, kShadowsType, made);
    }
    if (s->castShadows == casts) {
      ctx.setChangedNothing(true);
      return Status();
    }
    target = b->id();
    before = s->castShadows;
    after = casts;
    wrote = true;
    s->castShadows = after;
    return Status();
  }
  void write(Context &ctx, bool to)
  {
    Library &lib = *ctx.library();
    const BlockHandle h = lib.find(target);
    ObjectShadows *s = static_cast<ObjectShadows *>(lib.attachment(h, kShadowsType));
    if (s != nullptr) {
      s->castShadows = to;
    }
  }
  void undo(Context &ctx)
  {
    if (wrote) {
      write(ctx, before);
    }
  }
  Status redo(Context &ctx)
  {
    if (wrote) {
      write(ctx, after);
    }
    return Status();
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard()
  {
  }
  static lbt::Struct<SetCastShadows> *defineBindings()
  {
    auto *st = new lbt::Struct<SetCastShadows>("renderkit::SetCastShadows", sizeof(SetCastShadows));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

} // namespace

bool castsShadows(const Library &lib, BlockHandle object)
{
  const ObjectShadows *s =
      object ? static_cast<const ObjectShadows *>(lib.attachment(object, kShadowsType)) : nullptr;
  return s == nullptr || s->castShadows;
}

namespace detail {

Status registerObjectShadows(Runtime &rt)
{
  const char *impl = "render.ObjectShadows#provider";
  CDCC_TRY((registerImpl<AttachmentProvider, ShadowsProvider>(rt, impl)));
  Result<Owned<AttachmentProvider>> p =
      own<AttachmentProvider>(rt, impl, litestl::alloc::New<ShadowsProvider>("renderkit::ShadowsProvider"));
  CDCC_TRY(p.status());
  AttachmentTypeInfo info;
  info.name = kObjectShadowsType;
  info.dataStruct = kShadowsStruct;
  info.payloadVersion = 1;
  info.onDuplicate = DuplicatePolicy::Copy;
  info.storage = BlockStorage::Payload;
  CDCC_TRY(rt.ext<AttachmentTypeRegistry>().add(info, std::move(p).value()).status());

  ApiStruct s(kObjectShadowsStruct);
  s.uiName("Object Shadows").description("Whether an object casts shadows. It still receives them.");
  s.addField(PropertyDef::boolProp("castShadows")
                 .defaultValue(PropValue::ofBool(true))
                 .uiName("Cast Shadows")
                 .description("False leaves the object out of every light's shadows, the sun's too."),
             &ObjectShadows::castShadows);
  CDCC_TRY(rt.ext<ApiRegistry>().add(std::move(s)).status());

  CommandDef cmd(kSetCastShadowsCommand);
  cmd.uiName("Set Cast Shadows")
      .description("Leaves an object out of every light's shadows, the sun's too, or lets it cast them again. The "
                   "object still receives shadows.")
      .input(PropertyDef::pointerProp("object", StructId()).uiName("Object"))
      .input(PropertyDef::boolProp("castShadows").defaultValue(PropValue::ofBool(true)).uiName("Cast Shadows"));
  return addNativeCommand<SetCastShadows>(rt, std::move(cmd)).status();
}

} // namespace detail

} // namespace renderkit
