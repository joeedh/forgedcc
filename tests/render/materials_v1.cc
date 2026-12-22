#include "materials_v1.h"

#include "renderkit/renderkit.h"

#include "coredcc/command/executor.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"
#include "coredcc/props/value.h"
#include "coredcc/scene/commands.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <utility>

using coredcc::BlockHandle;
using coredcc::NodeId;
using coredcc::PropValue;
using coredcc::Status;

namespace materials_v1 {

namespace {

BlockHandle named(forgedcc::Host &h, const char *type, const char *name)
{
  BlockHandle found;
  h.context().library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
    if (!found && d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0) {
      found = b;
    }
  });
  return found;
}

Status runWith(forgedcc::Host &h, const char *id, std::initializer_list<std::pair<const char *, PropValue>> inputs)
{
  coredcc::Context &ctx = h.context();
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(id);
  coredcc::PropertyBag in = def->newInputs();
  for (const auto &[name, v] : inputs) {
    CDCC_TRY(in.set(name, v));
  }
  return ctx.executor()->run(ctx, *def, std::move(in)).status();
}

PropValue pointer(forgedcc::Host &h, const char *type, const char *name)
{
  return coredcc::detail::pointerTo(*h.context().library(), named(h, type, name));
}

coredcc::GraphDef *networkOf(forgedcc::Host &h, const char *material)
{
  const coredcc::Library &lib = *h.context().library();
  return coredcc::graphDefOf(lib, renderkit::materialNetwork(lib, named(h, renderkit::kMaterialType, material)));
}

NodeId nodeOf(const coredcc::GraphDef &d, const char *type)
{
  NodeId found;
  d.forEachNode([&](const coredcc::GraphNode &n) {
    found = found.isNull() && strcmp(n.typeName().c_str(), type) == 0 ? n.id() : found;
  });
  return found;
}

Status network(forgedcc::Host &h)
{
  CDCC_TRY(runWith(h, renderkit::kNewNetworkCommand, {{"material", pointer(h, renderkit::kMaterialType, "Net")}}));
  coredcc::GraphDef *d = networkOf(h, "Net");
  if (d == nullptr) {
    return Status::error(coredcc::StatusCode::Internal, "Net has no network");
  }
  const NodeId out = nodeOf(*d, renderkit::kShaderOutputNode), p = nodeOf(*d, renderkit::kShaderPrincipledNode);
  coredcc::Result<NodeId> q = d->addNode(renderkit::kShaderPrincipledNode);
  coredcc::Result<NodeId> mix = d->addNode(renderkit::kShaderMixNode);
  coredcc::Result<NodeId> rgb = d->addNode(renderkit::kShaderRgbNode);
  coredcc::Result<NodeId> value = d->addNode(renderkit::kShaderValueNode);
  CDCC_TRY(q.status());
  CDCC_TRY(mix.status());
  CDCC_TRY(rgb.status());
  CDCC_TRY(value.status());
  CDCC_TRY(d->setLiteral(p, "metallic", PropValue::ofFloat(0.2)));
  CDCC_TRY(d->setLiteral(p, "roughness", PropValue::ofFloat(0.35)));
  CDCC_TRY(d->setLiteral(*q, "metallic", PropValue::ofFloat(1.0)));
  CDCC_TRY(d->setLiteral(*q, "roughness", PropValue::ofFloat(0.3)));
  CDCC_TRY(d->setParam(*rgb, "color", PropValue::ofVec3(0.2, 0.6, 0.3)));
  CDCC_TRY(d->setParam(*value, "value", PropValue::ofFloat(0.3)));
  CDCC_TRY(d->link({*rgb, "color"}, {p, "baseColor"}).status());
  CDCC_TRY(d->link({*value, "value"}, {*mix, "factor"}).status());
  CDCC_TRY(d->link({p, "bsdf"}, {*mix, "a"}).status());
  CDCC_TRY(d->link({*q, "bsdf"}, {*mix, "b"}).status());
  return d->link({*mix, "shader"}, {out, "surface"}).status();
}

} // namespace

Status makeScene(forgedcc::Host &h)
{
  coredcc::Context &ctx = h.context();
  CDCC_TRY(forgedcc::addBoxAt(h, "floor", 8.0, -4.0, -4.0, -8.0));
  CDCC_TRY(forgedcc::addBoxAt(h, "fixed", 1.0, -1.4, -0.5, 0.0));
  CDCC_TRY(forgedcc::addBoxAt(h, "net", 1.0, 0.4, -0.5, 0.0));
  CDCC_TRY(coredcc::invoke(ctx, "render.material.new(name='Fixed' baseColor=(0.8, 0.3, 0.2) metallic=0.1 "
                                "roughness=0.45 emission=(0.1, 0.05, 0.0) emissionStrength=2.0)")
               .status());
  CDCC_TRY(coredcc::invoke(ctx, "render.material.new(name='Net' baseColor=(0.3, 0.3, 0.7) roughness=0.6)").status());
  CDCC_TRY(runWith(h, renderkit::kAssignMaterialCommand,
                   {{"target", pointer(h, coredcc::kObjectType, "fixed")},
                    {"material", pointer(h, renderkit::kMaterialType, "Fixed")}}));
  CDCC_TRY(runWith(h, renderkit::kAssignMaterialCommand,
                   {{"target", pointer(h, coredcc::kObjectType, "net")},
                    {"material", pointer(h, renderkit::kMaterialType, "Net")}}));
  CDCC_TRY(network(h));
  CDCC_TRY(coredcc::invoke(ctx, "render.camera.newObject(name='Cam' location=(4.0, -6.0, 3.5))").status());
  return runWith(h, renderkit::kLookAtCommand,
                 {{"object", pointer(h, coredcc::kObjectType, "Cam")}, {"target", PropValue::ofVec3(0.0, 0.0, 0.5)}});
}

litestl::util::string describe(forgedcc::Host &h)
{
  litestl::util::string text;
  for (const char *name : {"Fixed", "Net"}) {
    const renderkit::Material *m =
        renderkit::materialOf(*h.context().library(), named(h, renderkit::kMaterialType, name));
    char line[320];
    if (m == nullptr) {
      snprintf(line, sizeof(line), "%s: missing\n", name);
    }
    else {
      snprintf(line, sizeof(line),
               "%s: baseColor (%.9g, %.9g, %.9g), metallic %.9g, roughness %.9g, emission (%.9g, %.9g, %.9g), "
               "emissionStrength %.9g\n",
               name, m->baseColor[0], m->baseColor[1], m->baseColor[2], m->metallic, m->roughness, m->emission[0],
               m->emission[1], m->emission[2], m->emissionStrength);
    }
    text += line;
  }
  const coredcc::GraphDef *d = networkOf(h, "Net");
  text += "Net's network:";
  if (d != nullptr) {
    d->forEachNode([&](const coredcc::GraphNode &n) {
      text += " ";
      text += n.typeName().c_str();
    });
  }
  text += "\n";
  return text;
}

} // namespace materials_v1
