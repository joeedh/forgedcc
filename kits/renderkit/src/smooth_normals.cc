/* render.SmoothNormals and `render.object.setSmoothNormals` (docs/rendering/smooth-shading.md), on
 * object_shadows.cc's pattern. */
#include "renderkit/renderkit.h"

#include "kit_parts.h"

#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/command/attachment_commands.h"
#include "coredcc/command/command.h"
#include "coredcc/command/executor.h"
#include "coredcc/lib/attachment.h"
#include "coredcc/lib/block_io.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/commands.h"

#include "litestl/binding/binding.h"
#include "litestl/util/alloc.h"

#include <algorithm>
#include <string>

namespace renderkit {

using namespace coredcc;
namespace lbt = litestl::binding::types;

namespace {

const TypeId kSmoothType = TypeId::of(kSmoothNormalsType);
const StructId kSmoothStruct = StructId::of(kSmoothNormalsStruct);
constexpr float kLargestAngle = 3.14159265358979323846f;

SmoothNormals *newSmoothNormals(float angle)
{
  SmoothNormals *s = litestl::alloc::New<SmoothNormals>("renderkit::SmoothNormals");
  s->angle = angle;
  return s;
}

struct SmoothProvider {
  void destroy(void *data)
  {
    litestl::alloc::Delete(static_cast<SmoothNormals *>(data));
  }
  void *create(const Datablock &)
  {
    return newSmoothNormals(kSmoothNormalsAngle);
  }
  void *copy(const Datablock &, const void *data, const Datablock &)
  {
    return newSmoothNormals(static_cast<const SmoothNormals *>(data)->angle);
  }
  /* Payload version 1: the angle. */
  Status serialize(const Datablock &, const void *data, BlockWriter &out) const
  {
    out.bytes().f32(static_cast<const SmoothNormals *>(data)->angle);
    return Status();
  }
  Status deserialize(const Datablock &, BlockReader &in)
  {
    SmoothNormals *s = newSmoothNormals(0.0f);
    in.setData(s);
    s->angle = in.bytes().f32();
    return Status();
  }
  void forEachRef(const Datablock &, const void *, RefVisitor &) const
  {
  }
  static lbt::Struct<SmoothProvider> *defineBindings()
  {
    auto *st = new lbt::Struct<SmoothProvider>("renderkit::SmoothProvider", sizeof(SmoothProvider));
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

Status detachSmooth(Context &ctx, BlockHandle object)
{
  const CommandDef *def = ctx.runtime().ext<CommandRegistry>().find(kDetachBlockCommand);
  if (def == nullptr) {
    return refused("This host has no core.block.detach, so it can't take the limit away.");
  }
  PropertyBag sub = def->newInputs();
  CDCC_TRY(sub.set("block", coredcc::detail::pointerTo(*ctx.library(), object)));
  CDCC_TRY(sub.set("type", PropValue::ofString(kSmoothNormalsType)));
  return ctx.executor()->runSub(ctx, *def, std::move(sub)).status();
}

/*
 * `render.object.setSmoothNormals`. The first limit attaches the data and an angle of 0 detaches it, both through coredcc's
 * commands, whose undo and redo are the whole of it. Another limit is written in place, with the old and new values kept.
 */
struct SetSmoothNormals {
  BlockId target;
  float before = 0.0f, after = 0.0f;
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
      return refused("Choose the object to draw with averaged normals, or to draw flat again.");
    }
    if (!detail::isSceneObject(ctx.runtime(), *b)) {
      return refused(std::string("'") + b->name().c_str() + "' isn't an object. Choose an object.");
    }
    const PropValue *in = ctx.inputs()->get("angle");
    const float angle = in == nullptr ? kSmoothNormalsAngle : float(in->asFloat());
    if (!(angle >= 0.0f && angle <= kLargestAngle)) {
      return Status::error(StatusCode::OutOfRange, "The angle is in radians, from 0 to pi. 25 degrees are 0.436.");
    }
    SmoothNormals *s = static_cast<SmoothNormals *>(lib.attachment(*t, kSmoothType));
    if (angle == 0.0f) {
      if (!lib.hasAttachment(*t, kSmoothType)) {
        ctx.setChangedNothing(true); /* an object without the attachment is flat */
        return Status();
      }
      return detachSmooth(ctx, *t);
    }
    if (s == nullptr) {
      return attachUndo(ctx, *t, kSmoothType, newSmoothNormals(angle));
    }
    if (s->angle == angle) {
      ctx.setChangedNothing(true);
      return Status();
    }
    target = b->id();
    before = s->angle;
    after = angle;
    wrote = true;
    s->angle = after;
    return Status();
  }
  void write(Context &ctx, float to)
  {
    Library &lib = *ctx.library();
    SmoothNormals *s = static_cast<SmoothNormals *>(lib.attachment(lib.find(target), kSmoothType));
    if (s != nullptr) {
      s->angle = to;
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
  static lbt::Struct<SetSmoothNormals> *defineBindings()
  {
    auto *st = new lbt::Struct<SetSmoothNormals>("renderkit::SetSmoothNormals", sizeof(SetSmoothNormals));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

PropertyDef angleDef()
{
  return PropertyDef::floatProp("angle")
      .subtype(PropSubtype::Angle)
      .unit(UnitFamily::Angle)
      .defaultValue(PropValue::ofFloat(double(kSmoothNormalsAngle)))
      .uiName("Angle");
}

} // namespace

float smoothNormalsAngle(const Library &lib, BlockHandle object)
{
  const SmoothNormals *s = object ? static_cast<const SmoothNormals *>(lib.attachment(object, kSmoothType)) : nullptr;
  /* A damaged file can hold anything: no number is flat. */
  return s != nullptr && s->angle > 0.0f ? std::min(s->angle, kLargestAngle) : 0.0f;
}

namespace detail {

Status registerSmoothNormals(Runtime &rt)
{
  const char *impl = "render.SmoothNormals#provider";
  CDCC_TRY((registerImpl<AttachmentProvider, SmoothProvider>(rt, impl)));
  Result<Owned<AttachmentProvider>> p =
      own<AttachmentProvider>(rt, impl, litestl::alloc::New<SmoothProvider>("renderkit::SmoothProvider"));
  CDCC_TRY(p.status());
  AttachmentTypeInfo info;
  info.name = kSmoothNormalsType;
  info.dataStruct = kSmoothStruct;
  info.payloadVersion = 1;
  info.onDuplicate = DuplicatePolicy::Copy;
  info.storage = BlockStorage::Payload;
  CDCC_TRY(rt.ext<AttachmentTypeRegistry>().add(info, std::move(p).value()).status());

  ApiStruct s(kSmoothNormalsStruct);
  s.uiName("Smooth Normals").description("Faces of the object that meet at a small angle are shaded as one smooth surface.");
  s.addField(angleDef().range(0.0, double(kLargestAngle)).description("Edges up to this angle are shaded smooth, and sharper ones stay edges. 0 is flat."),
             &SmoothNormals::angle);
  CDCC_TRY(rt.ext<ApiRegistry>().add(std::move(s)).status());

  CommandDef cmd(kSetSmoothNormalsCommand);
  cmd.uiName("Set Smooth Normals")
      .description("Shades the faces of an object that meet at a small angle as one smooth surface, for shapes that were bent, "
                   "twisted or smoothed. An angle of 0 draws each face flat again.")
      .input(PropertyDef::pointerProp("object", StructId()).uiName("Object"))
      /* Not remembered: 0, given to one object, isn't meant for the next. Without a range, which would take an angle given in
       * degrees as 180 of them and say nothing. */
      .input(angleDef()
                 .access(PropAccess::NotRemembered)
                 .description("Edges up to this angle are shaded smooth, real ones too, and sharper ones stay edges. In radians; "
                              "0 draws the object flat."));
  return addNativeCommand<SetSmoothNormals>(rt, std::move(cmd)).status();
}

} // namespace detail

} // namespace renderkit
