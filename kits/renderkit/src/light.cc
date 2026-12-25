/* render.Light: the block, its struct and `render.light.newObject` (C3 step 4, the plan's §3.5 and §3.6). */
#include "renderkit/renderkit.h"

#include "fields.h"
#include "kit_parts.h"

#include "coredcc/api/change_bus.h"
#include "coredcc/base/iface/owned.h"
#include "coredcc/base/iface/registry.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/lib/pin.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/object.h"

#include "litestl/binding/binding.h"
#include "litestl/util/alloc.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <utility>

namespace renderkit {

using namespace coredcc;
namespace lbt = litestl::binding::types;

namespace {

const TypeId kType = TypeId::of(kLightType);
const StructId kStruct = StructId::of(kLightStruct);
/* Version 3 has area lights, spots and sizes; version 2 a member for each kind's unit; version 1 one `intensity`. */
constexpr uint32_t kPayloadVersion = 3;
constexpr const char *kIntensityV1 = "intensity";
constexpr double kMaxIntensity = 1e12;
constexpr double kPi = 3.14159265358979323846;
/* The longest width, height or radius, in metres. */
constexpr double kMaxSize = 1e6;

float *intensityMember(Light &l)
{
  switch (LightKind(l.kind)) {
    case LightKind::Sun:
      return &l.illuminance;
    case LightKind::Environment:
      return &l.luminance;
    case LightKind::Area:
      return BrightnessIn(l.brightnessIn) == BrightnessIn::Nits ? &l.luminance : &l.luminousIntensity;
    case LightKind::Point:
    case LightKind::Spot:
      break;
  }
  return &l.luminousIntensity;
}

PropertyDef kindDef()
{
  return PropertyDef::enumProp("kind")
      .item("sun", int64_t(LightKind::Sun), "Sun", "Parallel light from far away, along the object's −z, in lux.")
      .item("point", int64_t(LightKind::Point), "Point", "Light from the object's origin in every direction, in candela.")
      .item("environment", int64_t(LightKind::Environment), "Environment",
            "Light from every direction, as from the sky, in nits. The object's place doesn't matter.")
      .item("area", int64_t(LightKind::Area), "Area",
            "A panel or a disc that shines from one side, along the object's −z, in candela or nits (brightnessIn).")
      .item("spot", int64_t(LightKind::Spot), "Spot", "A cone of light along the object's −z, in candela.")
      .defaultValue(PropValue::ofEnum(int64_t(LightKind::Point)))
      .uiName("Kind")
      .description("Sun, point, environment, area or spot. Each kind has its own member, in its own unit: illuminance "
                   "(lux) for a sun, luminousIntensity (candela) for a point and a spot, luminance (nits) for an "
                   "environment, and one of the last two for an area light. Changing the kind keeps all three.");
}

PropertyDef brightnessInDef()
{
  return PropertyDef::enumProp("brightnessIn")
      .item("candela", int64_t(BrightnessIn::Candela), "Candela",
            "luminousIntensity counts: a bigger light is softer, and as bright from a distance.")
      .item("nits", int64_t(BrightnessIn::Nits), "Nits", "luminance counts: a bigger light gives more light, as a screen does.")
      .defaultValue(PropValue::ofEnum(int64_t(BrightnessIn::Candela)))
      .uiName("Brightness In")
      .description("For an area light: whether luminousIntensity (candela, straight ahead) or luminance (nits) says "
                   "how bright it is. Changing it converts the value by the light's area, so it stays as bright.");
}

/* A length, 0 and up. */
PropertyDef lengthDef(const char *name, const char *uiName, double value, const char *description)
{
  return PropertyDef::floatProp(name)
      .subtype(PropSubtype::Distance)
      .unit(UnitFamily::Length)
      .range(0.0, kMaxSize)
      .softRange(0.0, 10.0)
      .defaultValue(PropValue::ofFloat(value))
      .uiName(uiName)
      .description(description);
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
  f.append({PropertyDef::floatProp("illuminance")
                .unit(UnitFamily::Illuminance)
                .range(0.0, kMaxIntensity)
                .softRange(0.0, 200000.0)
                .defaultValue(PropValue::ofFloat(100000.0))
                .uiName("Illuminance")
                .description("A sun's light, in lux: direct sunlight is about 100 000, an overcast day about 1 000."),
            FieldType::Float, offsetof(Light, illuminance)});
  f.append({PropertyDef::floatProp("luminousIntensity")
                .unit(UnitFamily::LuminousIntensity)
                .range(0.0, kMaxIntensity)
                .softRange(0.0, 100000.0)
                .defaultValue(PropValue::ofFloat(1000.0))
                .uiName("Luminous Intensity")
                .description("A point light's, a spot's, and an area light's unless brightnessIn is nits; in candela: a 100 W "
                             "bulb is about 140. At the camera's default exposure (EV100 15, daylight), indoor lights "
                             "look dark."),
            FieldType::Float, offsetof(Light, luminousIntensity)});
  f.append({PropertyDef::floatProp("luminance")
                .unit(UnitFamily::Luminance)
                .range(0.0, kMaxIntensity)
                .softRange(0.0, 100000.0)
                .defaultValue(PropValue::ofFloat(5000.0))
                .uiName("Luminance")
                .description("An environment's, and an area light's when brightnessIn is nits, in nits (candela a square "
                             "metre): a clear sky is about 5 000, a screen about 300."),
            FieldType::Float, offsetof(Light, luminance)});
  f.append({PropertyDef::boolProp("castShadows")
                .defaultValue(PropValue::ofBool(true))
                .uiName("Cast Shadows")
                .description("Whether things in its light cast shadows."),
            FieldType::Bool, offsetof(Light, castShadows)});
  f.append({PropertyDef::stringProp("image")
                .subtype(PropSubtype::FilePath)
                .defaultValue(PropValue::ofString(""))
                .uiName("Image")
                .description("For an environment: an equirectangular .hdr file, relative to the working directory. "
                             "Empty means the color, the same in every direction."),
            FieldType::String, offsetof(Light, image)});
  f.append({brightnessInDef(), FieldType::Enum, offsetof(Light, brightnessIn)});
  f.append({PropertyDef::enumProp("shape")
                .item("rectangle", int64_t(AreaShape::Rectangle), "Rectangle", "width by height.")
                .item("disc", int64_t(AreaShape::Disc), "Disc", "width is its diameter.")
                .defaultValue(PropValue::ofEnum(int64_t(AreaShape::Rectangle)))
                .uiName("Shape")
                .description("An area light's shape."),
            FieldType::Enum, offsetof(Light, shape)});
  f.append({lengthDef("width", "Width", 1.0,
                      "An area light's width, along its object's x; a disc's diameter. The object's scale doesn't change it."),
            FieldType::Float, offsetof(Light, width)});
  f.append({lengthDef("height", "Height", 1.0,
                      "A rectangular area light's height, along its object's y. The object's scale doesn't change it."),
            FieldType::Float, offsetof(Light, height)});
  f.append({lengthDef("radius", "Radius", 0.0,
                      "A point light's or a spot's: above 0 it is a sphere, with softer highlights. 0 is a point."),
            FieldType::Float, offsetof(Light, radius)});
  f.append({PropertyDef::floatProp("spotAngle")
                .unit(UnitFamily::Angle)
                .range(0.001, kPi)
                .defaultValue(PropValue::ofFloat(0.8))
                .uiName("Spot Angle")
                .description("A spot's whole cone, from edge to edge, in radians."),
            FieldType::Float, offsetof(Light, spotAngle)});
  f.append({PropertyDef::floatProp("spotBlend")
                .range(0.0, 1.0)
                .defaultValue(PropValue::ofFloat(0.15))
                .uiName("Spot Blend")
                .description("The share of a spot's cone, from the edge inwards, where the light fades. 0 is a sharp edge."),
            FieldType::Float, offsetof(Light, spotBlend)});
  f.append({PropertyDef::floatProp("angle")
                .unit(UnitFamily::Angle)
                .range(0.0, 0.17)
                .defaultValue(PropValue::ofFloat(0.0))
                .uiName("Angle")
                .description("A sun's whole width in the sky: the real one's is about 0.0093 radians (half a degree). Above 0 its "
                             "shadows are soft when a render accumulates samples, and sharp in a single frame."),
            FieldType::Float, offsetof(Light, angle)});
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
    if (in.version() < 2) {
      takeIntensityV1(*l);
    }
    return Status();
  }
  /* Version 1's `intensity`, which bag() left in `unread`, into the member for the light's kind. A value its def
   * wouldn't have taken stays where it is, as bag() would have left it. */
  static void takeIntensityV1(Light &l)
  {
    for (int i = 0; i < int(l.unread.size()); i++) {
      const BlockEntry &e = l.unread[i];
      if (strcmp(e.name.c_str(), kIntensityV1) != 0 || e.unknownTag != 0) {
        continue;
      }
      const PropValue::Type t = e.value.type();
      const double v = t == PropValue::Type::Float || t == PropValue::Type::Int ? e.value.asFloat() : -1.0;
      if (std::isfinite(v) && v >= 0.0 && v <= kMaxIntensity) {
        *intensityMember(l) = float(v);
        l.unread.remove_at(i);
      }
      return;
    }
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

/* `intensity`: version 1's member, kept for scripts. It has no storage: it reads and writes the member for the
 * light's kind, and its `save` keeps all three, so undo is exact even if the kind changed in between. */
PropertyDef intensityDef()
{
  return PropertyDef::floatProp("intensity")
      .range(0.0, kMaxIntensity)
      .softRange(0.0, 200000.0)
      .defaultValue(PropValue::ofFloat(1000.0))
      .access(PropAccess::Private)
      .uiName("Intensity")
      .description("The member for the light's kind: illuminance for a sun, luminousIntensity for a point light and a "
                   "spot, luminance for an environment, and for an area light the one that brightnessIn names. Kept "
                   "for scripts written before those members.");
}

/*
 * `brightnessIn`: a write converts an area light's value, so it stays as bright: candela are nits times m². `save`
 * keeps both values, so undo gives back their bytes, whatever the size is by then. For another kind, or without an
 * area, there is nothing to convert: the two members are then a point's and an environment's own.
 */
ValueAccessor brightnessInAccessor()
{
  ValueAccessor a;
  a.get = [](const PointerRef &self, Context &) {
    return PropValue::ofEnum(static_cast<const Light *>(self.data)->brightnessIn);
  };
  a.set = [](const PointerRef &self, Context &, const PropValue &v) {
    Light &l = *static_cast<Light *>(self.data);
    const int32_t to = int32_t(v.asEnum());
    const double area = lightArea(l);
    if (to != l.brightnessIn && LightKind(l.kind) == LightKind::Area && area > 0.0) {
      if (BrightnessIn(to) == BrightnessIn::Nits) {
        l.luminance = float(std::fmin(double(l.luminousIntensity) / area, kMaxIntensity));
      }
      else {
        l.luminousIntensity = float(std::fmin(double(l.luminance) * area, kMaxIntensity));
      }
    }
    l.brightnessIn = to;
    return Status();
  };
  a.save = [](const PointerRef &self, Context &) {
    const Light &l = *static_cast<const Light *>(self.data);
    ValueAccessor::Stored stored;
    stored.restore = [brightnessIn = l.brightnessIn, luminousIntensity = l.luminousIntensity,
                      luminance = l.luminance](const PointerRef &at, Context &) {
      Light &to = *static_cast<Light *>(at.data);
      to.brightnessIn = brightnessIn;
      to.luminousIntensity = luminousIntensity;
      to.luminance = luminance;
      return Status();
    };
    stored.bytes = sizeof(l.brightnessIn) + sizeof(l.luminousIntensity) + sizeof(l.luminance);
    return stored;
  };
  return a;
}

ValueAccessor intensityAccessor()
{
  ValueAccessor a;
  a.get = [](const PointerRef &self, Context &) {
    return PropValue::ofFloat(*intensityMember(*static_cast<Light *>(self.data)));
  };
  a.set = [](const PointerRef &self, Context &, const PropValue &v) {
    *intensityMember(*static_cast<Light *>(self.data)) = float(v.asFloat());
    return Status();
  };
  a.save = [](const PointerRef &self, Context &) {
    const Light &l = *static_cast<const Light *>(self.data);
    const float kept[3] = {l.illuminance, l.luminousIntensity, l.luminance};
    ValueAccessor::Stored stored;
    stored.restore = [illuminance = kept[0], luminousIntensity = kept[1], luminance = kept[2]](const PointerRef &at,
                                                                                               Context &) {
      Light &to = *static_cast<Light *>(at.data);
      to.illuminance = illuminance;
      to.luminousIntensity = luminousIntensity;
      to.luminance = luminance;
      return Status();
    };
    stored.bytes = sizeof(kept);
    return stored;
  };
  return a;
}

} // namespace

float lightIntensity(const Light &light)
{
  return *intensityMember(const_cast<Light &>(light));
}

double lightArea(const Light &light)
{
  const double w = light.width, h = light.height;
  return AreaShape(light.shape) == AreaShape::Disc ? kPi * 0.25 * w * w : w * h;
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
  info.payloadVersion = kPayloadVersion;
  info.storage = BlockStorage::Payload;
  CDCC_TRY(rt.ext<BlockTypeRegistry>().add(info, std::move(p).value()).status());

  ApiStruct s(kLightStruct);
  s.parent(StructId::of(kObjectDataStruct))
      .uiName("Light")
      .description("A sun, a point light, the environment's light, an area light or a spot. Its object places it.");
  CDCC_TRY(addNameMember(s));
  const Fields fields = lightFields();
  auto def = [&](const char *name) -> const PropertyDef & {
    for (const Field &f : fields) {
      if (strcmp(f.def.apiName().c_str(), name) == 0) {
        return f.def;
      }
    }
    CDCC_CHECK(false, "renderkit: a light field");
    return fields[0].def;
  };
  /* A write to any of these changes what `intensity` or the kind's member reads: watchers of either hear it. */
  auto wholeBlock = [](const PointerRef &self, Context &ctx) { ctx.runtime().ext<ChangeBus>().notify(self.owner); };
  s.addField(def("kind"), &Light::kind).update(wholeBlock);
  s.addField(def("color"), &Light::color);
  s.addField(def("illuminance"), &Light::illuminance).update(wholeBlock);
  s.addField(def("luminousIntensity"), &Light::luminousIntensity).update(wholeBlock);
  s.addField(def("luminance"), &Light::luminance).update(wholeBlock);
  s.add(intensityDef(), intensityAccessor()).update(wholeBlock);
  s.addField(def("castShadows"), &Light::castShadows);
  s.addField(def("image"), &Light::image);
  s.add(brightnessInDef(), brightnessInAccessor()).update(wholeBlock);
  for (const auto &[name, member] : {std::pair{"width", &Light::width}, std::pair{"height", &Light::height},
                                     std::pair{"radius", &Light::radius}, std::pair{"spotAngle", &Light::spotAngle},
                                     std::pair{"spotBlend", &Light::spotBlend}, std::pair{"angle", &Light::angle}})
  {
    s.addField(def(name), member);
  }
  s.addField(def("shape"), &Light::shape);
  CDCC_TRY(rt.ext<ApiRegistry>().add(std::move(s)).status());

  CommandDef cmd(kNewLightObjectCommand);
  cmd.uiName("Add Light")
      .description("Adds a light to the scene: a sun (100 000 lux), a point light, a spot or an area light 1 m square "
                   "(1 000 candela each), or the environment (5 000 nits). Turn a sun, a spot or an area light with "
                   "render.lookAt.")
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
