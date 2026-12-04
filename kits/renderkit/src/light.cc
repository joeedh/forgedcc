/* render.Light: the block, its struct and `render.light.newObject` (C3 step 4, the plan's §3.5 and §3.6). */
#include "renderkit/renderkit.h"

#include "fields.h"
#include "kit_parts.h"

#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/lib/pin.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/object.h"

#include "litestl/binding/binding.h"
#include "litestl/util/alloc.h"

#include <cstddef>

namespace renderkit {

using namespace coredcc;
namespace lbt = litestl::binding::types;

namespace {

const TypeId kType = TypeId::of(kLightType);
const StructId kStruct = StructId::of(kLightStruct);

PropertyDef kindDef()
{
  return PropertyDef::enumProp("kind")
      .item("sun", int64_t(LightKind::Sun), "Sun", "Parallel light from far away, along the object's −z, in lux.")
      .item("point", int64_t(LightKind::Point), "Point", "Light from the object's origin in every direction, in candela.")
      .item("environment", int64_t(LightKind::Environment), "Environment",
            "Light from every direction, as from the sky, in nits. The object's place doesn't matter.")
      .defaultValue(PropValue::ofEnum(int64_t(LightKind::Point)))
      .uiName("Kind")
      .description("Sun, point or environment. Changing it keeps the intensity's number, which then means another "
                   "unit (lux, candela or nits).");
}

detail::Fields lightFields()
{
  using detail::FieldType;
  detail::Fields f;
  f.append({kindDef(), FieldType::Enum, offsetof(Light, kind)});
  f.append({PropertyDef::vecProp("color", 3)
                .subtype(PropSubtype::Color)
                .range(0.0, 1.0)
                .defaultValue(PropValue::ofVec3(1.0, 1.0, 1.0))
                .uiName("Color")
                .description("The light's color. Linear."),
            FieldType::Vec3, offsetof(Light, color)});
  f.append({PropertyDef::floatProp("intensity")
                .range(0.0, 1e12)
                .softRange(0.0, 200000.0)
                .defaultValue(PropValue::ofFloat(1000.0))
                .uiName("Intensity")
                .description("For a sun, in lux: direct sunlight is about 100 000, an overcast day about 1 000. For a "
                             "point light, in candela: a 100 W bulb is about 140. For an environment, in nits: a clear "
                             "sky is about 5 000. At the camera's default exposure (EV100 15, daylight), indoor "
                             "lights look dark."),
            FieldType::Float, offsetof(Light, intensity)});
  f.append({PropertyDef::boolProp("castShadows")
                .defaultValue(PropValue::ofBool(true))
                .uiName("Cast Shadows")
                .description("Whether it casts shadows. forgedcc draws shadows only from the sun it draws, the brightest."),
            FieldType::Bool, offsetof(Light, castShadows)});
  f.append({PropertyDef::stringProp("image")
                .subtype(PropSubtype::FilePath)
                .defaultValue(PropValue::ofString(""))
                .uiName("Image")
                .description("For an environment: an equirectangular .hdr file, relative to the working directory. "
                             "Empty means the color, the same in every direction."),
            FieldType::String, offsetof(Light, image)});
  return f;
}

struct LightProvider {
  void *data(const Datablock &b) const
  {
    return b.clientData();
  }
  void forEachRef(const Datablock &b, RefVisitor &v) const
  {
    if (Light *l = static_cast<Light *>(b.clientData())) {
      for (BlockEntry &e : l->unread) {
        for (RefCell &cell : e.refs) {
          v.visit(cell);
        }
      }
    }
  }
  void destroy(const Datablock &b)
  {
    litestl::alloc::Delete(static_cast<Light *>(b.clientData()));
  }
  Status serialize(const Datablock &b, BlockWriter &out) const
  {
    const Light *l = static_cast<const Light *>(b.clientData());
    detail::writeFields(lightFields(), l, out, l->unread);
    return Status();
  }
  Status deserialize(const Datablock &, BlockReader &in)
  {
    Light *l = litestl::alloc::New<Light>("renderkit::Light");
    in.setData(l);
    detail::readFields(lightFields(), l, in, l->unread);
    return Status();
  }
  Status duplicate(const Datablock &src, BlockCopy &out)
  {
    out.setData(litestl::alloc::New<Light>("renderkit::Light", *static_cast<const Light *>(src.clientData())));
    return Status();
  }
  static lbt::Struct<LightProvider> *defineBindings()
  {
    auto *st = new lbt::Struct<LightProvider>("renderkit::LightProvider", sizeof(LightProvider));
    BIND_STRUCT_METHOD(st, data, MARGS("block"));
    BIND_STRUCT_METHOD(st, forEachRef, MARGS("block", "visitor"));
    BIND_STRUCT_METHOD(st, destroy, MARGS("block"));
    BIND_STRUCT_METHOD(st, serialize, MARGS("block", "out"));
    BIND_STRUCT_METHOD(st, deserialize, MARGS("block", "in"));
    BIND_STRUCT_METHOD(st, duplicate, MARGS("src", "out"));
    return st;
  }
};

/*
 * `render.light.newObject`: a light block with its kind's intensity, and an object for it through
 * `core.object.new`, whose undo and redo are its own. The block is this command's: redo brings it back under
 * the same id, after the sub-command's redo has brought the object back.
 */
struct NewLightObject {
  LibraryRef lib;
  CreatedBlocks created;

  Status canRun(Context &ctx) const
  {
    return ctx.library() && ctx.scene() ? Status()
                                        : Status::error(StatusCode::FailedPrecondition, "There is no scene to add a light to.");
  }
  Status exec(Context &ctx)
  {
    Library &l = *ctx.library();
    lib = l.ref();
    const PropertyBag &in = *ctx.inputs();
    Light *light = litestl::alloc::New<Light>("renderkit::Light");
    light->kind = int32_t(in.get("kind")->asEnum());
    light->intensity = defaultIntensity(LightKind(light->kind));
    Result<BlockHandle> h = l.create(kType, in.get("name")->asString().c_str(), light);
    if (!h.ok()) {
      litestl::alloc::Delete(light);
      return h.status();
    }
    created.add(l, *h);
    Result<PropValue> object = detail::newObjectFor(ctx, *h, *in.get("name"), *in.get("location"));
    CDCC_TRY(object.status());
    return ctx.outputs()->set("object", *object);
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
  void discard()
  {
    if (Library *l = lib.get()) {
      created.discard(*l);
    }
  }
  static lbt::Struct<NewLightObject> *defineBindings()
  {
    auto *st = new lbt::Struct<NewLightObject>("renderkit::NewLightObject", sizeof(NewLightObject));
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

float defaultIntensity(LightKind kind)
{
  switch (kind) {
    case LightKind::Sun:
      return 100000.0f;
    case LightKind::Environment:
      return 5000.0f;
    case LightKind::Point:
      break;
  }
  return 1000.0f;
}

const Light *lightOf(const Library &lib, BlockHandle h)
{
  const Datablock *b = lib.get(h);
  return b && b->type() == kType && b->state() == BlockState::Live ? static_cast<const Light *>(b->clientData())
                                                                     : nullptr;
}

namespace detail {

Status registerLight(Runtime &rt)
{
  const char *impl = "render.Light#provider";
  CDCC_TRY((registerImpl<BlockProvider, LightProvider>(rt, impl)));
  Result<Owned<BlockProvider>> p =
      own<BlockProvider>(rt, impl, litestl::alloc::New<LightProvider>("renderkit::LightProvider"));
  CDCC_TRY(p.status());
  BlockTypeInfo info;
  info.name = kLightType;
  info.client = ClientId::of(kClient);
  info.dataStruct = kStruct;
  info.payloadVersion = 1;
  info.storage = BlockStorage::Payload;
  CDCC_TRY(rt.ext<BlockTypeRegistry>().add(info, std::move(p).value()).status());

  ApiStruct s(kLightStruct);
  s.parent(StructId::of(kObjectDataStruct))
      .uiName("Light")
      .description("A sun, a point light or the environment's light. Its object places it.");
  CDCC_TRY(addNameMember(s));
  const Fields fields = lightFields();
  s.addField(fields[0].def, &Light::kind);
  s.addField(fields[1].def, &Light::color);
  s.addField(fields[2].def, &Light::intensity);
  s.addField(fields[3].def, &Light::castShadows);
  s.addField(fields[4].def, &Light::image);
  CDCC_TRY(rt.ext<ApiRegistry>().add(std::move(s)).status());

  CommandDef cmd(kNewLightObjectCommand);
  cmd.uiName("Add Light")
      .description("Adds a light to the scene: a sun (100 000 lux), a point light (1 000 candela) or the environment "
                   "(5 000 nits). Turn a sun with render.lookAt.")
      .input(PropertyDef::stringProp("name")
                 .defaultValue(PropValue::ofString("Light"))
                 .uiName("Name")
                 .access(PropAccess::NotRemembered))
      .input(kindDef().access(PropAccess::NotRemembered))
      .input(PropertyDef::vecProp("location", 3)
                 .subtype(PropSubtype::Distance)
                 .unit(UnitFamily::Length)
                 .defaultValue(PropValue::ofVec3(0.0, 0.0, 0.0))
                 .uiName("Location")
                 .access(PropAccess::NotRemembered))
      .output(PropertyDef::pointerProp("object", StructId()).uiName("Object"));
  return addNativeCommand<NewLightObject>(rt, std::move(cmd)).status();
}

} // namespace detail

} // namespace renderkit
