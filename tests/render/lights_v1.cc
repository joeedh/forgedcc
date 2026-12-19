#include "lights_v1.h"

#include "renderkit/renderkit.h"

#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/io/library_io.h"
#include "coredcc/props/value.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"

#include <cstdio>
#include <cstring>
#include <string>

using coredcc::BlockHandle;
using coredcc::Context;
using coredcc::PropValue;
using coredcc::Status;

namespace lights_v1 {

namespace {

const char *const kNames[] = {"Sun", "Bulb", "Lamp", "Sky", "Studio"};

BlockHandle named(Context &ctx, const char *type, const char *name)
{
  BlockHandle found;
  ctx.library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
    if (!found && d.type() == coredcc::TypeId::of(type) && d.state() == coredcc::BlockState::Live &&
        strcmp(d.name().c_str(), name) == 0)
    {
      found = b;
    }
  });
  return found;
}

Status lookAt(Context &ctx, const char *object, double x, double y, double z)
{
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(renderkit::kLookAtCommand);
  coredcc::PropertyBag in = def->newInputs();
  CDCC_TRY(in.set("object", coredcc::detail::pointerTo(*ctx.library(), named(ctx, coredcc::kObjectType, object))));
  CDCC_TRY(in.set("target", PropValue::ofVec3(x, y, z)));
  return ctx.executor()->run(ctx, *def, std::move(in)).status();
}

Status set(Context &ctx, const char *light, const char *member, const PropValue &v)
{
  char path[96];
  snprintf(path, sizeof(path), "lights[\"%s\"].%s", light, member);
  return coredcc::setValueUndo(ctx, path, v);
}

} // namespace

Status addLights(Context &ctx, bool memberNames)
{
  /* `intensity` as scripts set it before stage 6a, or each kind's own member. */
  const char *lux = memberNames ? "illuminance" : "intensity";
  const char *candela = memberNames ? "luminousIntensity" : "intensity";
  const char *nits = memberNames ? "luminance" : "intensity";
  CDCC_TRY(coredcc::invoke(ctx, "render.light.newObject(name='Sun' kind='sun' location=(3.0, -4.0, 6.0))").status());
  CDCC_TRY(lookAt(ctx, "Sun", 0.0, 0.0, 0.0));
  CDCC_TRY(set(ctx, "Sun", lux, PropValue::ofFloat(50000.0)));
  CDCC_TRY(set(ctx, "Sun", "color", PropValue::ofVec3(1.0, 0.95, 0.9)));

  CDCC_TRY(coredcc::invoke(ctx, "render.light.newObject(name='Bulb' kind='point' location=(1.5, -2.0, 2.5))").status());
  CDCC_TRY(set(ctx, "Bulb", candela, PropValue::ofFloat(140.0)));

  CDCC_TRY(coredcc::invoke(ctx, "render.light.newObject(name='Lamp' kind='point' location=(-2.0, 1.0, 2.0))").status());
  CDCC_TRY(set(ctx, "Lamp", candela, PropValue::ofFloat(300.0)));
  CDCC_TRY(set(ctx, "Lamp", "color", PropValue::ofVec3(1.0, 0.8, 0.6)));
  CDCC_TRY(set(ctx, "Lamp", "castShadows", PropValue::ofBool(false)));

  CDCC_TRY(coredcc::invoke(ctx, "render.light.newObject(name='Sky' kind='environment')").status());
  CDCC_TRY(set(ctx, "Sky", nits, PropValue::ofFloat(3000.0)));
  CDCC_TRY(set(ctx, "Sky", "color", PropValue::ofVec3(0.6, 0.7, 1.0)));

  CDCC_TRY(coredcc::invoke(ctx, "render.light.newObject(name='Studio' kind='environment')").status());
  CDCC_TRY(set(ctx, "Studio", nits, PropValue::ofFloat(1000.0)));
  return set(ctx, "Studio", "image", PropValue::ofString("studio.hdr"));
}

Status setUnusedMembers(Context &ctx)
{
  static const char *const members[] = {"illuminance", "luminousIntensity", "luminance"};
  /* Which of them each light of kNames uses. */
  static const int used[] = {0, 1, 1, 2, 2};
  for (int i = 0; i < 5; i++) {
    for (int m = 0; m < 3; m++) {
      if (m != used[i]) {
        CDCC_TRY(set(ctx, kNames[i], members[m], PropValue::ofFloat(100.0 * (m + 1) + i + 1)));
      }
    }
  }
  return Status();
}

litestl::util::string describe(Context &ctx)
{
  static const char *const kinds[] = {"sun", "point", "environment"};
  litestl::util::string text;
  for (const char *name : kNames) {
    const renderkit::Light *l = renderkit::lightOf(*ctx.library(), named(ctx, renderkit::kLightType, name));
    char line[320];
    if (l == nullptr) {
      snprintf(line, sizeof(line), "%s: missing\n", name);
    }
    else {
      const char *kind = l->kind >= 0 && l->kind < 3 ? kinds[l->kind] : "?";
      snprintf(line, sizeof(line),
               "%s: kind %s, color (%.9g, %.9g, %.9g), illuminance %.9g, luminousIntensity %.9g, luminance %.9g, "
               "castShadows %s, image '%s'\n",
               name, kind, l->color[0], l->color[1], l->color[2], l->illuminance, l->luminousIntensity, l->luminance,
               l->castShadows ? "true" : "false", l->image.c_str());
    }
    text += line;
  }
  return text;
}

Status save(Context &ctx, const char *path, const char *heading)
{
  coredcc::Result<litestl::util::Vector<uint8_t>> bytes = coredcc::saveLibrary(*ctx.library());
  CDCC_TRY(bytes.status());
  FILE *f = fopen(path, "wb");
  if (f == nullptr || fwrite(bytes->data(), 1, size_t(bytes->size()), f) != size_t(bytes->size())) {
    if (f != nullptr) {
      fclose(f);
    }
    return Status::error(coredcc::StatusCode::Internal, (std::string("can't write ") + path).c_str());
  }
  fclose(f);
  const std::string textPath = std::string(path) + ".txt";
  f = fopen(textPath.c_str(), "wb");
  if (f == nullptr) {
    return Status::error(coredcc::StatusCode::Internal, ("can't write " + textPath).c_str());
  }
  const litestl::util::string values = describe(ctx);
  fprintf(f, "%s\n\n%s", heading, values.c_str());
  fclose(f);
  return Status();
}

} // namespace lights_v1
