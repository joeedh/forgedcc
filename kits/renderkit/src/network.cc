/* Shading networks' data (C4, docs/plans/2026-12-13-c4-shading-networks.md §2 and §3): the kind, the closure, the
 * node types (nodes.cc), and the commands that make a material's network and pick its active output. */
#include "renderkit/renderkit.h"

#include "kit_parts.h"

#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/graph/commands.h"
#include "coredcc/graph/kind.h"
#include "coredcc/graph/ops.h"
#include "coredcc/graph/provider.h"
#include "coredcc/graph/socket_type.h"
#include "coredcc/lib/registry.h"
#include "coredcc/scene/commands.h"

#include "litestl/binding/binding.h"

#include <cstring>
#include <string>

namespace renderkit::detail {

using namespace coredcc;
namespace lbt = litestl::binding::types;

namespace {

Status refusedWith(const std::string &text)
{
  return Status::error(StatusCode::FailedPrecondition, text.c_str());
}

/* The `material` input's material block; null if it isn't one. */
BlockHandle materialInput(Context &ctx)
{
  Result<BlockHandle> h = coredcc::detail::blockOf(ctx, "material");
  return h.ok() && materialOf(*ctx.library(), *h) ? *h : BlockHandle();
}

/* The `graph` input's block, when it is a network: a graph of kind render.shader. */
BlockHandle networkInput(Context &ctx)
{
  Result<BlockHandle> h = coredcc::detail::blockOf(ctx, "graph");
  if (!h.ok() || !*h) {
    return BlockHandle();
  }
  const GraphDef *def = graphDefOf(*ctx.library(), *h);
  return def && strcmp(def->kind().c_str(), kShaderKind) == 0 ? *h : BlockHandle();
}

/* `materials["<name>"].network`, for setValueUndo. */
Path networkPath(const Library &lib, BlockHandle material)
{
  Path p = Path::root();
  PathSegment s;
  s.text = "materials";
  p.segments.append(s);
  s.kind = SegmentKind::StringKey;
  s.text = lib.get(material)->name();
  p.segments.append(s);
  s.kind = SegmentKind::Member;
  s.text = "network";
  p.segments.append(s);
  return p;
}

/* Principled's literals from the material's fields, so the network first draws as the material did. */
Status copyMaterial(GraphEdit &e, NodeId principled, const Material &m)
{
  CDCC_TRY(e.setLiteral(principled, "baseColor", PropValue::ofVec3(m.baseColor[0], m.baseColor[1], m.baseColor[2])));
  CDCC_TRY(e.setLiteral(principled, "metallic", PropValue::ofFloat(m.metallic)));
  CDCC_TRY(e.setLiteral(principled, "roughness", PropValue::ofFloat(m.roughness)));
  CDCC_TRY(e.setLiteral(principled, "emission", PropValue::ofVec3(m.emission[0], m.emission[1], m.emission[2])));
  return e.setLiteral(principled, "emissionStrength", PropValue::ofFloat(m.emissionStrength));
}

/*
 * `render.material.newNetwork`: `core.graph.new` of kind render.shader, an Output and a Principled node linked (one
 * graph edit), and the material's `network` set with setValueUndo. All three are sub-commands, which undo and redo
 * themselves, so this one keeps nothing.
 */
struct NewNetwork {
  Status canRun(Context &ctx) const
  {
    return ctx.library() && materialInput(ctx) ? Status() : refusedWith("material: that isn't a material.");
  }
  Status exec(Context &ctx)
  {
    Library &lib = *ctx.library();
    const BlockHandle material = materialInput(ctx);
    const Material copy = *materialOf(lib, material);
    const CommandDef *def = ctx.runtime().ext<CommandRegistry>().find(kNewGraphCommand);
    PropertyBag sub = def->newInputs();
    CDCC_TRY(sub.set("name", PropValue::ofString((std::string(lib.get(material)->name().c_str()) + " Network"))));
    CDCC_TRY(sub.set("kind", PropValue::ofString(kShaderKind)));
    Result<PropertyBag> made = ctx.executor()->runSub(ctx, *def, std::move(sub));
    CDCC_TRY(made.status());
    const PropValue graph = *made->get("graph");
    const BlockId graphId = graph.tryPointer()->owner.block;
    CDCC_TRY(runGraphEdit(ctx, graphId, "New Shading Network", [&](GraphEdit &e) -> Status {
      Result<NodeId> output = e.addNode(kShaderOutputNode);
      CDCC_TRY(output.status());
      Result<NodeId> principled = e.addNode(kShaderPrincipledNode);
      CDCC_TRY(principled.status());
      CDCC_TRY(e.setPosition(*principled, 0.0, 0.0));
      CDCC_TRY(e.setPosition(*output, 300.0, 0.0));
      CDCC_TRY(e.setParam(*output, "isActive", PropValue::ofBool(true)));
      CDCC_TRY(copyMaterial(e, *principled, copy));
      return e.link({*principled, "bsdf"}, {*output, "surface"}).status();
    }));
    CDCC_TRY(setValueUndo(ctx, networkPath(lib, material), graph));
    return ctx.outputs()->set("network", graph);
  }
  void undo(Context &) {}
  Status redo(Context &)
  {
    return Status();
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard() {}
  static lbt::Struct<NewNetwork> *defineBindings()
  {
    auto *st = new lbt::Struct<NewNetwork>("renderkit::NewNetwork", sizeof(NewNetwork));
    BIND_STRUCT_METHOD(st, canRun, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, exec, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, undo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, redo, MARGS("ctx"));
    BIND_STRUCT_METHOD(st, byteSize, MARGS());
    BIND_STRUCT_METHOD(st, discard, MARGS());
    return st;
  }
};

/* `render.shader.setActiveOutput`: `active` on one Output node, cleared on the others, as one graph edit. It changes
 * nothing when they are that way already. */
struct SetActiveOutput {
  GraphEditRecord record;

  Status canRun(Context &ctx) const
  {
    if (!ctx.library() || !networkInput(ctx)) {
      return refusedWith("graph: that isn't a shading network.");
    }
    const GraphDef *def = graphDefOf(*ctx.library(), networkInput(ctx));
    const GraphNode *n = def->node(NodeId{ctx.inputs()->get("node")->asInt()});
    return n && strcmp(n->typeName().c_str(), kShaderOutputNode) == 0 ? Status()
                                                    : refusedWith("node: that isn't a Material Output of this network.");
  }
  Status exec(Context &ctx)
  {
    const BlockHandle h = networkInput(ctx);
    Result<GraphEdit> edit = GraphEdit::begin(ctx, ctx.library()->get(h)->id(), record);
    CDCC_TRY(edit.status());
    const int64_t chosen = ctx.inputs()->get("node")->asInt();
    litestl::util::Vector<NodeId> outputs;
    edit->def().forEachNode([&](const GraphNode &n) {
      if (strcmp(n.typeName().c_str(), kShaderOutputNode) == 0) {
        outputs.append(n.id());
      }
    });
    bool changed = false;
    for (NodeId id : outputs) {
      const NodeValue *v = edit->def().node(id)->param("isActive");
      const bool want = id.value == chosen, is = v != nullptr && v->value.asBool();
      if (want != is) {
        Status s = edit->setParam(id, "isActive", PropValue::ofBool(want));
        if (!s.ok()) {
          CDCC_TRY(edit->revert());
          return s;
        }
        changed = true;
      }
    }
    ctx.setChangedNothing(!changed);
    return Status();
  }
  void undo(Context &ctx)
  {
    record.undo(ctx);
  }
  Status redo(Context &ctx)
  {
    return record.redo(ctx);
  }
  uint64_t byteSize() const
  {
    return sizeof(*this) + record.byteSize();
  }
  void discard()
  {
    record.discard();
  }
  static lbt::Struct<SetActiveOutput> *defineBindings()
  {
    auto *st = new lbt::Struct<SetActiveOutput>("renderkit::SetActiveOutput", sizeof(SetActiveOutput));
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

Status registerNetwork(Runtime &rt)
{
  /* coredcc's graph block and commands, in a scope of coredcc's own; a host may have registered them already. */
  CDCC_TRY(registerGraphCommands(rt));
  CDCC_TRY(rt.ext<GraphKindRegistry>().add(kShaderKind));
  CDCC_TRY(rt.ext<SocketTypeRegistry>().addPayloadType<Closure>().status());
  CDCC_TRY(registerNodes(rt));

  CommandDef make(kNewNetworkCommand);
  make.uiName("New Shading Network")
      .description("Gives a material a shading network: a Principled BSDF node with the material's values, linked to "
                   "a Material Output. The material is then drawn by the network instead of its own values.")
      .input(PropertyDef::pointerProp("material", StructId()).uiName("Material"))
      .output(PropertyDef::pointerProp("network", StructId()).uiName("Network"));
  CDCC_TRY(addNativeCommand<NewNetwork>(rt, std::move(make)).status());

  CommandDef active(kSetActiveOutputCommand);
  active.uiName("Set Active Output")
      .description("Makes one Material Output the one that draws the material. The network's other outputs stop "
                   "drawing it.")
      .input(PropertyDef::pointerProp("graph", StructId()).uiName("Network"))
      .input(PropertyDef::intProp("node").uiName("Output Node").description("The Material Output's node id."));
  return addNativeCommand<SetActiveOutput>(rt, std::move(active)).status();
}

} // namespace renderkit::detail
