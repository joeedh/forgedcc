/* The kit `render` (kits/renderkit, C3: docs/plans/2026-12-03-c3-neutral-blocks.md), in a bare coredcc Runtime:
 * no forgedcc host and no UberTopo, which is what makes it loadable by another host.
 *
 *   forgedcc_renderkit_tests <case>
 *
 * Cases: kit, material, discard, save, assign, object_shadows, duplicate, light, light_v1 and light_alias
 * (test_light_units.cc), light_v2 and light_area (test_light_area.cc), camera, network, nodes, newNetwork, image,
 * nothing_to_do (test_nothing_to_do.cc). Exits 0 on success, 1 on a failure.
 *
 *   forgedcc_renderkit_tests write_lights <file>
 *
 * wrote tests/data/renderkit_lights_v2.coredcc, once, before the light block changed (see
 * docs/renderer/lights.md): the lights of tests/render/lights_v1.h alone, with
 * their unused members set too. An earlier build of this mode wrote renderkit_lights_v1.coredcc before stage 6a. */
#include "../render/lights_v1.h"
#include "bare.h"
#include "light_units.h"
#include "renderkit/renderkit.h"

#include "coredcc/api/library_io.h"
#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/graph/kind.h"
#include "coredcc/graph/node_type.h"
#include "coredcc/graph/provider.h"
#include "coredcc/graph/socket_type.h"
#include "coredcc/lib/block_list.h"
#include "coredcc/lib/io/library_io.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"
#include "coredcc/scene/scene_bvh.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

using namespace coredcc;
using namespace renderkitTests;

namespace {

void testKit()
{
  Bare b;
  const Kit *kit = b.rt.kits().find(renderkit::kKitId);
  CHECK(kit != nullptr && kit->state() == KitState::Loaded && b.rt.kits().strict());
  auto ownedByRender = [&](const Kit *k) { return k != nullptr && strcmp(k->name().c_str(), "render") == 0; };
  CHECK(ownedByRender(b.rt.kits().ownerOf<ApiRegistry>(renderkit::kMaterialStruct)));
  CHECK(ownedByRender(b.rt.kits().ownerOf<CommandRegistry>(renderkit::kNewMaterialCommand)));
}

/* Made by its command, edited through the datapath, undone and redone. */
void testMaterial()
{
  Bare b;
  Result<PropertyBag> out = invoke(b.ctx, "render.material.new(name='Steel' metallic=1.0 roughness=0.3)");
  if (!checkOk(out.status(), "render.material.new")) {
    return;
  }
  const BlockHandle h = b.only();
  const renderkit::Material *m = renderkit::materialOf(b.lib, h);
  CHECK(m != nullptr && m->metallic == 1.0f && near(m->roughness, 0.3) && m->baseColor[0] == 0.8f);
  CHECK(b.lib.get(h)->hasFlag(BlockFlags::FakeUser));
  const BlockId id = b.lib.get(h)->id();
  CHECK(near(b.number("materials[\"Steel\"].metallic"), 1.0));

  checkOk(setValueUndo(b.ctx, "materials[\"Steel\"].roughness", PropValue::ofFloat(0.8)), "setting roughness");
  CHECK(near(b.number("materials[\"Steel\"].roughness"), 0.8));
  checkOk(b.history.undo(b.ctx), "undoing the edit");
  CHECK(near(b.number("materials[\"Steel\"].roughness"), 0.3));
  checkOk(b.history.redo(b.ctx), "redoing the edit");
  CHECK(near(b.number("materials[\"Steel\"].roughness"), 0.8));

  /* Undo the edit and the making; redo brings the same block back. */
  checkOk(b.history.undo(b.ctx), "undoing the edit again");
  checkOk(b.history.undo(b.ctx), "undoing the material");
  CHECK(!b.only());
  checkOk(b.history.redo(b.ctx), "redoing the material");
  const BlockHandle again = b.only();
  CHECK(again && b.lib.get(again)->id() == id);
  CHECK(near(b.number("materials[\"Steel\"].roughness"), 0.3));
}

/* Undone, then pushed out of the history by a new command: the material is destroyed, not left behind. */
void testDiscard()
{
  Bare b;
  if (!checkOk(invoke(b.ctx, "render.material.new(name='Gone')").status(), "making")) {
    return;
  }
  const BlockId id = b.lib.get(b.only())->id();
  checkOk(b.history.undo(b.ctx), "undoing");
  CHECK(bool(b.lib.find(id)));
  checkOk(invoke(b.ctx, "render.material.new(name='Kept')").status(), "making another");
  CHECK(!b.lib.find(id));
  CHECK(b.only() && strcmp(b.lib.get(b.only())->name().c_str(), "Kept") == 0);
}

/* Saved without a user, loaded with its values, and an entry this build doesn't know kept. */
void testSave()
{
  litestl::util::Vector<uint8_t> bytes;
  {
    Bare b;
    if (!checkOk(invoke(b.ctx, "render.material.new(name='Glow' emissionStrength=500.0)").status(), "making")) {
      return;
    }
    renderkit::Material *m = const_cast<renderkit::Material *>(renderkit::materialOf(b.lib, b.only()));
    BlockEntry sheen;
    sheen.name = "sheen";
    sheen.value = PropValue::ofFloat(0.25);
    m->unread.append(sheen);
    Result<litestl::util::Vector<uint8_t>> saved = saveLibrary(b.lib);
    if (!checkOk(saved.status(), "saving")) {
      return;
    }
    bytes = std::move(saved).value();
  }
  Bare b(false);
  if (!checkOk(loadLibrary(b.ctx, std::span<const uint8_t>(bytes.data(), size_t(bytes.size()))).status(),
               "loading")) {
    return;
  }
  const renderkit::Material *m = renderkit::materialOf(b.lib, b.only());
  CHECK(m != nullptr && m->emissionStrength == 500.0f && m->roughness == 0.5f);
  CHECK(m != nullptr && m->unread.size() == 1 && strcmp(m->unread[0].name.c_str(), "sheen") == 0);
  printf("saved %lld bytes; unread entries after load: %lld\n", (long long)bytes.size(),
         m ? (long long)m->unread.size() : -1LL);
}

/* A material's shading network (C4 N1): the kind and the closure registered, the pointer set through the datapath,
 * undone and redone, a graph of another kind told apart, and the link saved and loaded. */
void testNetwork()
{
  litestl::util::Vector<uint8_t> bytes;
  {
    Bare b;
    CHECK(b.rt.ext<GraphKindRegistry>().has(renderkit::kShaderKind));
    CHECK(b.rt.ext<SocketTypeRegistry>().find("render.Closure") != nullptr);
    if (!checkOk(invoke(b.ctx, "render.material.new(name='M')").status(), "a material")) {
      return;
    }
    const BlockHandle m = b.only();
    Result<BlockHandle> net = newGraph(b.lib, "Net", renderkit::kShaderKind);
    Result<BlockHandle> driver = newGraph(b.lib, "Driver");
    if (!checkOk(net.status(), "a network") || !checkOk(driver.status(), "an evaluated graph")) {
      return;
    }
    renderkit::NetworkState state = renderkit::NetworkState::Network;
    CHECK(!renderkit::materialNetwork(b.lib, m, &state) && state == renderkit::NetworkState::None);

    const char *path = "materials[\"M\"].network";
    checkOk(setValueUndo(b.ctx, path, coredcc::detail::pointerTo(b.lib, *net)), "setting the network");
    CHECK(renderkit::materialNetwork(b.lib, m, &state) == *net && state == renderkit::NetworkState::Network);
    Result<PropValue> read = getValue(b.ctx, path);
    CHECK(read.ok() && read->type() == PropValue::Type::Pointer);
    checkOk(b.history.undo(b.ctx), "undoing it");
    CHECK(!renderkit::materialNetwork(b.lib, m, &state) && state == renderkit::NetworkState::None);
    checkOk(b.history.redo(b.ctx), "redoing it");
    CHECK(renderkit::materialNetwork(b.lib, m) == *net);

    checkOk(setValueUndo(b.ctx, path, coredcc::detail::pointerTo(b.lib, *driver)), "pointing at a driver graph");
    CHECK(!renderkit::materialNetwork(b.lib, m, &state) && state == renderkit::NetworkState::WrongKind);
    checkOk(b.history.undo(b.ctx), "undoing that");

    Result<litestl::util::Vector<uint8_t>> saved = saveLibrary(b.lib);
    if (!checkOk(saved.status(), "saving")) {
      return;
    }
    bytes = std::move(saved).value();
  }
  Bare b(false);
  if (!checkOk(loadLibrary(b.ctx, std::span<const uint8_t>(bytes.data(), size_t(bytes.size()))).status(),
               "loading")) {
    return;
  }
  renderkit::NetworkState state = renderkit::NetworkState::None;
  const BlockHandle net = renderkit::materialNetwork(b.lib, b.only(), &state);
  CHECK(state == renderkit::NetworkState::Network && net && strcmp(b.lib.get(net)->name().c_str(), "Net") == 0);
}

/* Each shader node type is of the kind render.shader, with no kernel; an evaluated graph refuses them. */
void testNodes()
{
  Bare b;
  const char *types[] = {renderkit::kShaderOutputNode,     renderkit::kShaderPrincipledNode,
                         renderkit::kShaderMixNode,        renderkit::kShaderMathNode,
                         renderkit::kShaderVectorMathNode, renderkit::kShaderMixColorNode,
                         renderkit::kShaderColorRampNode,  renderkit::kShaderGeometryNode,
                         renderkit::kShaderNoiseNode,      renderkit::kShaderUvMapNode,
                         renderkit::kShaderValueNode,      renderkit::kShaderNormalMapNode,
                         renderkit::kShaderBumpNode,
                         renderkit::kShaderRgbNode,        renderkit::kShaderImageTextureNode};
  for (const char *name : types) {
    const NodeType *t = b.rt.ext<NodeTypeRegistry>().find(name);
    CHECK(t != nullptr && strcmp(t->kind.c_str(), renderkit::kShaderKind) == 0 && !t->kernel);
    if (t == nullptr) {
      printf("missing: %s\n", name);
    }
  }
  Result<BlockHandle> net = newGraph(b.lib, "Net", renderkit::kShaderKind);
  Result<BlockHandle> driver = newGraph(b.lib, "Driver");
  if (!checkOk(net.status(), "a network") || !checkOk(driver.status(), "an evaluated graph")) {
    return;
  }
  CHECK(graphDefOf(b.lib, *net)->addNode(renderkit::kShaderPrincipledNode).ok());
  CHECK(!graphDefOf(b.lib, *driver)->addNode(renderkit::kShaderPrincipledNode).ok());
  /* A ramp's stops are a value: their count is capped at 32, not fixed by the program. */
  const NodeType *ramp = b.rt.ext<NodeTypeRegistry>().find(renderkit::kShaderColorRampNode);
  CHECK(ramp != nullptr && ramp->paramIndex("stops") >= 0 && ramp->paramIndex("interpolation") >= 0);
}

/* The output node of `def` with the lowest id whose `active` is `on`; 0 if none. */
int64_t outputWith(const GraphDef &def, bool on)
{
  int64_t found = 0;
  def.forEachNode([&](const GraphNode &n) {
    const NodeValue *v = n.param("isActive");
    if (strcmp(n.typeName().c_str(), renderkit::kShaderOutputNode) == 0 && (v != nullptr && v->value.asBool()) == on &&
        (found == 0 || n.id().value < found))
    {
      found = n.id().value;
    }
  });
  return found;
}

Status setActive(Bare &b, BlockHandle net, int64_t node)
{
  const CommandDef *def = b.rt.ext<CommandRegistry>().find(renderkit::kSetActiveOutputCommand);
  PropertyBag in = def->newInputs();
  CDCC_TRY(in.set("graph", coredcc::detail::pointerTo(b.lib, net)));
  CDCC_TRY(in.set("node", PropValue::ofInt(node)));
  return b.ex.run(b.ctx, *def, std::move(in)).status();
}

/* render.material.newNetwork: an Output and a Principled with the material's values, linked; one undo step takes
 * the network and the pointer back. Then render.shader.setActiveOutput, undone. */
void testNewNetwork()
{
  Bare b;
  if (!checkOk(invoke(b.ctx, "render.material.new(name='Red' baseColor=(1.0, 0.0, 0.0) metallic=1.0)").status(),
               "a material"))
  {
    return;
  }
  const BlockHandle m = b.only();
  if (!checkOk(b.run(renderkit::kNewNetworkCommand, {{"material", m}}), "a new network")) {
    return;
  }
  renderkit::NetworkState state = renderkit::NetworkState::None;
  const BlockHandle net = renderkit::materialNetwork(b.lib, m, &state);
  CHECK(net && state == renderkit::NetworkState::Network);
  const GraphDef *def = net ? graphDefOf(b.lib, net) : nullptr;
  if (def == nullptr) {
    return;
  }
  CHECK(def->nodeCount() == 2 && def->linkCount() == 1);
  CHECK(strcmp(b.lib.get(net)->name().c_str(), "Red Network") == 0);
  const int64_t output = outputWith(*def, true);
  CHECK(output != 0 && outputWith(*def, false) == 0);
  const SocketTypeRegistry &types = b.rt.ext<SocketTypeRegistry>();
  def->forEachNode([&](const GraphNode &n) {
    if (strcmp(n.typeName().c_str(), renderkit::kShaderPrincipledNode) != 0) {
      return;
    }
    const NodeValue *color = n.literal("baseColor", *types.find("color"));
    const NodeValue *metallic = n.literal("metallic", *types.find("float"));
    CHECK(color != nullptr && color->value.component(0) == 1.0 && color->value.component(1) == 0.0);
    CHECK(metallic != nullptr && metallic->value.asFloat() == 1.0);
    CHECK(!setActive(b, net, n.id().value).ok()); /* refused: Principled isn't an output */
  });

  checkOk(b.history.undo(b.ctx), "undoing the new network");
  CHECK(!renderkit::materialNetwork(b.lib, m) && !b.named(kGraphDefType, "Red Network"));
  checkOk(b.history.redo(b.ctx), "redoing it");
  const BlockHandle again = renderkit::materialNetwork(b.lib, m);
  CHECK(again && graphDefOf(b.lib, again)->nodeCount() == 2);

  /* A second output, then made the active one, as one undoable step. */
  GraphDef *d = graphDefOf(b.lib, again);
  Result<NodeId> second = d->addNode(renderkit::kShaderOutputNode);
  if (!checkOk(second.status(), "a second output")) {
    return;
  }
  CHECK(outputWith(*d, true) == output);
  checkOk(setActive(b, again, second->value), "making it active");
  CHECK(outputWith(*d, true) == second->value && outputWith(*d, false) == output);
  checkOk(b.history.undo(b.ctx), "undoing that");
  CHECK(outputWith(*d, true) == output && outputWith(*d, false) == second->value);
}

/* render.image.open and a network's image (C4b stage 1): the color space from the name or as asked, the name, undo, what
 * a purge keeps, and the link saved and loaded. */
void testImage()
{
  litestl::util::Vector<uint8_t> bytes;
  {
    Bare b;
    auto open = [&](const char *call) { return checkOk(invoke(b.ctx, call).status(), call); };
    auto space = [&](const char *name) {
      const renderkit::Image *m = renderkit::imageOf(b.lib, b.named(renderkit::kImageType, name));
      return m ? m->colorSpace : -2;
    };
    if (!open("render.image.open(path='walls/bricks.png')") || !open("render.image.open(path='C:\\\\sky\\\\Dusk.HDR')") ||
        !open("render.image.open(path='rough.png' colorSpace='data' name='Rough')"))
    {
      return;
    }
    CHECK(space("bricks.png") == int32_t(renderkit::ImageColorSpace::Srgb));
    CHECK(space("Dusk.HDR") == int32_t(renderkit::ImageColorSpace::Linear));
    CHECK(space("Rough") == int32_t(renderkit::ImageColorSpace::Data));
    CHECK(!invoke(b.ctx, "render.image.open(path='')").ok());

    Result<PropValue> path = getValue(b.ctx, "images[\"Rough\"].path");
    CHECK(path.ok() && strcmp(path->asString().c_str(), "rough.png") == 0);
    checkOk(setValueUndo(b.ctx, "images[\"Rough\"].path", PropValue::ofString("other.png")), "changing the path");
    checkOk(b.history.undo(b.ctx), "undoing it");
    CHECK(strcmp(getValue(b.ctx, "images[\"Rough\"].path")->asString().c_str(), "rough.png") == 0);
    checkOk(b.history.undo(b.ctx), "undoing the third image");
    CHECK(!b.named(renderkit::kImageType, "Rough"));
    checkOk(b.history.redo(b.ctx), "redoing it");
    CHECK(bool(b.named(renderkit::kImageType, "Rough")));

    /* A node points at one; the flag that keeps an opened image goes, and the network's link keeps it. */
    const BlockHandle bricks = b.named(renderkit::kImageType, "bricks.png");
    Result<BlockHandle> net = newGraph(b.lib, "Net", renderkit::kShaderKind);
    if (!checkOk(net.status(), "a network")) {
      return;
    }
    b.lib.setFlag(*net, BlockFlags::FakeUser, true);
    GraphDef *def = graphDefOf(b.lib, *net);
    Result<NodeId> node = def->addNode(renderkit::kShaderImageTextureNode);
    if (!checkOk(node.status(), "an image node") ||
        !checkOk(def->setParam(*node, "image", coredcc::detail::pointerTo(b.lib, bricks)), "its image"))
    {
      return;
    }
    CHECK(b.lib.get(bricks)->hasFlag(BlockFlags::FakeUser));
    b.lib.setFlag(bricks, BlockFlags::FakeUser, false);
    Result<litestl::util::Vector<uint8_t>> saved = saveLibrary(b.lib);
    if (!checkOk(saved.status(), "saving")) {
      return;
    }
    bytes = std::move(saved).value();
  }
  Bare b(false);
  if (!checkOk(loadLibrary(b.ctx, std::span<const uint8_t>(bytes.data(), size_t(bytes.size()))).status(), "loading")) {
    return;
  }
  const BlockHandle bricks = b.named(renderkit::kImageType, "bricks.png");
  const GraphDef *def = graphDefOf(b.lib, b.named(kGraphDefType, "Net"));
  CHECK(bool(bricks) && bool(b.named(renderkit::kImageType, "Rough")) && def != nullptr);
  int linked = 0;
  if (def != nullptr && bricks) {
    def->forEachNode([&](const GraphNode &n) {
      const BlockId target = n.blockTarget("image");
      linked += b.lib.find(target) == bricks ? 1 : 0;
    });
  }
  CHECK(linked == 1);
}

/* Assigned to an object, changed, undone and redone; refused for a block that isn't an object or object data; a
 * deleted material reads as empty until the delete is undone. */
void testAssign()
{
  Bare b;
  if (!checkOk(invoke(b.ctx, "core.object.new(name='A')").status(), "an object") ||
      !checkOk(invoke(b.ctx, "render.material.new(name='Red' baseColor=(1.0, 0.0, 0.0))").status(), "Red") ||
      !checkOk(invoke(b.ctx, "render.material.new(name='Steel' metallic=1.0)").status(), "Steel"))
  {
    return;
  }
  /* Inputs aren't remembered: Steel didn't get Red's color. */
  CHECK(renderkit::materialOf(b.lib, b.named(renderkit::kMaterialType, "Steel"))->baseColor[0] == 0.8f);
  const BlockHandle a = b.named(kObjectType, "A");
  const BlockHandle red = b.named(renderkit::kMaterialType, "Red");
  const BlockHandle steel = b.named(renderkit::kMaterialType, "Steel");
  const renderkit::Material *r = renderkit::materialOf(b.lib, red);
  const renderkit::Material *st = renderkit::materialOf(b.lib, steel);
  auto on = [&]() { return renderkit::materialOf(b.lib, renderkit::assignedMaterial(b.lib, a, BlockHandle())); };
  CHECK(on() == nullptr);

  checkOk(b.run(renderkit::kAssignMaterialCommand, {{"target", a}, {"material", red}}), "assigning Red");
  CHECK(on() == r && b.lib.hasAttachment(a, TypeId::of(renderkit::kMaterialSlotType)));
  checkOk(b.run(renderkit::kAssignMaterialCommand, {{"target", a}, {"material", steel}}), "assigning Steel");
  CHECK(on() == st);
  checkOk(b.history.undo(b.ctx), "undoing Steel");
  CHECK(on() == r);
  checkOk(b.history.undo(b.ctx), "undoing Red");
  CHECK(on() == nullptr && !b.lib.hasAttachment(a, TypeId::of(renderkit::kMaterialSlotType)));
  checkOk(b.history.redo(b.ctx), "redoing Red");
  CHECK(on() == r);
  checkOk(b.history.redo(b.ctx), "redoing Steel");
  CHECK(on() == st);

  /* A material isn't an object or object data. */
  const Status refused = b.run(renderkit::kAssignMaterialCommand, {{"target", red}, {"material", steel}});
  printf("assigning to a material: %s\n", refused.toString().c_str());
  CHECK(refused.code() == StatusCode::FailedPrecondition);

  /* Deleted, the slot reads empty; the delete undone, it is back. */
  checkOk(b.run(kDeleteBlockCommand, {{"block", steel}}), "deleting Steel");
  CHECK(on() == nullptr);
  checkOk(b.history.undo(b.ctx), "undoing the delete");
  CHECK(on() == st);

  /* An empty material empties the slot. */
  checkOk(b.run(renderkit::kAssignMaterialCommand, {{"target", a}, {"material", BlockHandle()}}), "emptying");
  CHECK(on() == nullptr);
}

/* The object's world matrix after an evaluation; column-major, translation in 12..14. */
const double *worldOf(Bare &b, BlockHandle object)
{
  CDCC_CHECK(evaluateScene(b.ctx).ok(), "evaluating");
  const Scene *scene = activeScene(b.ctx);
  for (int i = 0; i < int(scene->evaluatedObjects().size()); i++) {
    if (scene->evaluatedObjects()[i] == object) {
      return static_cast<const double *>(scene->results()[size_t(i)].state.world);
    }
  }
  return nullptr;
}

/* A sun made with its object, by path, undone and redone; turned to look at a point; refused without one. */
void testLight()
{
  Bare b;
  if (!checkOk(invoke(b.ctx, "render.light.newObject(name='Sun' kind='sun' location=(0.0, -5.0, 0.0))").status(),
               "a sun")) {
    return;
  }
  const BlockHandle light = b.named(renderkit::kLightType, "Sun");
  const BlockHandle object = b.named(kObjectType, "Sun");
  const renderkit::Light *l = renderkit::lightOf(b.lib, light);
  CHECK(l != nullptr && l->kind == int32_t(renderkit::LightKind::Sun) && l->illuminance == 100000.0f);
  CHECK(near(b.number("lights[\"Sun\"].intensity"), 100000.0));
  CHECK(near(b.number("scene.objects[0].data.intensity"), 100000.0));
  const double *w = worldOf(b, object);
  CHECK(w != nullptr && w[13] == -5.0);
  const BlockId lightId = b.lib.get(light)->id(), objectId = b.lib.get(object)->id();
  checkOk(b.history.undo(b.ctx), "undoing the sun");
  CHECK(!b.named(renderkit::kLightType, "Sun") && !b.named(kObjectType, "Sun"));
  checkOk(b.history.redo(b.ctx), "redoing the sun");
  const BlockHandle light2 = b.named(renderkit::kLightType, "Sun"), object2 = b.named(kObjectType, "Sun");
  CHECK(light2 && object2 && b.lib.get(light2)->id() == lightId && b.lib.get(object2)->id() == objectId);
  CHECK(near(b.number("scene.objects[0].data.intensity"), 100000.0));

  /* From (0, -5, 0) toward the origin: âˆ’z is +y, so z is âˆ’y, x is +x and y, the up, is +z. */
  auto look = [&](const char *target) {
    const CommandDef *def = b.rt.ext<CommandRegistry>().find(renderkit::kLookAtCommand);
    PropertyBag in = def->newInputs();
    CDCC_CHECK(in.set("object", coredcc::detail::pointerTo(b.lib, object2)).ok(), "object");
    if (target) {
      CDCC_CHECK(in.set("target", PropValue::ofVec3(0.0, 0.0, 0.0)).ok(), "target");
    }
    return b.ex.run(b.ctx, *def, std::move(in)).status();
  };
  checkOk(look("origin"), "looking at the origin");
  w = worldOf(b, object2);
  printf("columns: x (%.6f %.6f %.6f) y (%.6f %.6f %.6f) z (%.6f %.6f %.6f)\n", w[0], w[1], w[2], w[4], w[5], w[6],
         w[8], w[9], w[10]);
  CHECK(near(w[0], 1.0) && near(w[6], 1.0) && near(w[9], -1.0) && w[13] == -5.0);
  checkNothingToDo(b, "looking again", [&] { return look("origin"); });
  checkOk(b.history.undo(b.ctx), "undoing the turn");
  w = worldOf(b, object2);
  CHECK(near(w[0], 1.0) && near(w[5], 1.0) && near(w[10], 1.0));
  const Status none = look(nullptr);
  printf("without a target: %s\n", none.toString().c_str());
  CHECK(none.code() == StatusCode::FailedPrecondition && strstr(none.message(), "'target'") != nullptr);

  /* A block that isn't an object, the sun's light, is refused: isSceneObject takes objects of any type only. */
  const CommandDef *def = b.rt.ext<CommandRegistry>().find(renderkit::kLookAtCommand);
  PropertyBag in = def->newInputs();
  const Status set = in.set("object", coredcc::detail::pointerTo(b.lib, light2));
  CDCC_CHECK(in.set("target", PropValue::ofVec3(0.0, 0.0, 0.0)).ok(), "target");
  const Status notObject = set.ok() ? b.ex.run(b.ctx, *def, std::move(in)).status() : set;
  printf("turning the sun's light: %s\n", notObject.toString().c_str());
  CHECK(notObject.code() == StatusCode::FailedPrecondition &&
        strstr(notObject.message(), "Choose an object to turn") != nullptr);
}

/* An object's slot is copied with the object (onDuplicate Copy): the copy is drawn with the same material, and
 * changing the copy's leaves the original's alone. */
void testDuplicate()
{
  Bare b;
  if (!checkOk(invoke(b.ctx, "render.light.newObject(name='Lamp')").status(), "a light") ||
      !checkOk(invoke(b.ctx, "render.material.new(name='Red')").status(), "Red") ||
      !checkOk(invoke(b.ctx, "render.material.new(name='Blue')").status(), "Blue"))
  {
    return;
  }
  const BlockHandle lamp = b.named(kObjectType, "Lamp");
  const BlockHandle red = b.named(renderkit::kMaterialType, "Red"), blue = b.named(renderkit::kMaterialType, "Blue");
  checkOk(b.run(renderkit::kAssignMaterialCommand, {{"target", lamp}, {"material", red}}), "Red on the lamp");
  const BlockId id = b.lib.get(lamp)->id();
  const std::string objects = "core.object.duplicate(objects=" + refList(b.rt, id) + ")";
  if (!checkOk(invoke(b.ctx, objects.c_str()).status(), "duplicating the lamp")) {
    return;
  }
  BlockHandle copy;
  b.lib.forEach([&](BlockHandle h, const Datablock &d) {
    if (d.type() == TypeId::of(kObjectType) && d.state() == BlockState::Live && h != lamp) {
      copy = h;
    }
  });
  CHECK(bool(copy) && renderkit::assignedMaterial(b.lib, copy, BlockHandle()) == red);
  checkOk(b.run(renderkit::kAssignMaterialCommand, {{"target", copy}, {"material", blue}}), "Blue on the copy");
  CHECK(renderkit::assignedMaterial(b.lib, copy, BlockHandle()) == blue);
  CHECK(renderkit::assignedMaterial(b.lib, lamp, BlockHandle()) == red);
}

/* Stage 4b: render.ObjectShadows through `render.object.setCastShadows`: attached only to leave an object out,
 * written in place after that, undone and redone, copied with the object, saved and loaded. */
void testObjectShadows()
{
  const TypeId type = TypeId::of(renderkit::kObjectShadowsType);
  litestl::util::Vector<uint8_t> bytes;
  {
    Bare b;
    if (!checkOk(invoke(b.ctx, "core.object.new(name='A')").status(), "an object") ||
        !checkOk(invoke(b.ctx, "render.material.new(name='Red')").status(), "a material"))
    {
      return;
    }
    const BlockHandle a = b.named(kObjectType, "A");
    auto set = [&](BlockHandle h, bool casts) {
      const CommandDef *def = b.rt.ext<CommandRegistry>().find(renderkit::kSetCastShadowsCommand);
      PropertyBag in = def->newInputs();
      CDCC_TRY(in.set("object", coredcc::detail::pointerTo(b.lib, h)));
      CDCC_TRY(in.set("castShadows", PropValue::ofBool(casts)));
      return b.ex.run(b.ctx, *def, std::move(in)).status();
    };
    auto casts = [&]() { return renderkit::castsShadows(b.lib, a); };
    CHECK(casts() && !b.lib.hasAttachment(a, type));
    checkOk(set(a, true), "casting already");
    CHECK(casts() && !b.lib.hasAttachment(a, type));
    checkOk(set(a, false), "leaving it out");
    CHECK(!casts() && b.lib.hasAttachment(a, type));
    checkOk(set(a, true), "casting again");
    CHECK(casts() && b.lib.hasAttachment(a, type));
    checkOk(b.history.undo(b.ctx), "undoing casting again");
    CHECK(!casts());
    checkOk(b.history.undo(b.ctx), "undoing leaving it out");
    CHECK(casts() && !b.lib.hasAttachment(a, type));
    checkOk(b.history.redo(b.ctx), "redoing leaving it out");
    checkOk(b.history.redo(b.ctx), "redoing casting again");
    CHECK(casts() && b.lib.hasAttachment(a, type));
    checkOk(set(a, false), "leaving it out again");
    const Status refused = set(b.named(renderkit::kMaterialType, "Red"), false);
    printf("leaving a material out of shadows: %s\n", refused.toString().c_str());
    CHECK(refused.code() == StatusCode::FailedPrecondition);

    const std::string objects = "core.object.duplicate(objects=" + refList(b.rt, b.lib.get(a)->id()) + ")";
    checkOk(invoke(b.ctx, objects.c_str()).status(), "duplicating A");
    BlockHandle copy;
    b.lib.forEach([&](BlockHandle h, const Datablock &d) {
      if (d.type() == TypeId::of(kObjectType) && d.state() == BlockState::Live && h != a) {
        copy = h;
      }
    });
    CHECK(bool(copy) && !renderkit::castsShadows(b.lib, copy));
    Result<litestl::util::Vector<uint8_t>> saved = saveLibrary(b.lib);
    if (!checkOk(saved.status(), "saving")) {
      return;
    }
    bytes = std::move(saved).value();
  }
  Bare b(false);
  Result<LoadReport> loaded = loadLibrary(b.ctx, std::span<const uint8_t>(bytes.data(), size_t(bytes.size())));
  if (!checkOk(loaded.status(), "loading")) {
    return;
  }
  CHECK(loaded->issues.total == 0);
  const BlockHandle a = b.named(kObjectType, "A");
  CHECK(bool(a) && b.lib.hasAttachment(a, type) && !renderkit::castsShadows(b.lib, a));
}

/* The first camera becomes the scene's; setCamera changes it, empties it and is undone; it refuses what isn't a
 * camera in the scene; undoing the first camera empties the scene's camera and redoing brings it back. */
void testCamera()
{
  Bare b;
  if (!checkOk(invoke(b.ctx, "render.camera.newObject(name='Cam' location=(0.0, -10.0, 2.0))").status(), "a camera") ||
      !checkOk(invoke(b.ctx, "render.camera.newObject(name='Cam2')").status(), "a second camera") ||
      !checkOk(invoke(b.ctx, "render.light.newObject(name='Lamp')").status(), "a light"))
  {
    return;
  }
  const BlockHandle cam = b.named(kObjectType, "Cam"), cam2 = b.named(kObjectType, "Cam2");
  auto current = [&]() { return renderkit::sceneCamera(b.lib, b.ctx.scene()); };
  CHECK(current() == cam);
  CHECK(renderkit::cameraOf(b.lib, b.named(renderkit::kCameraType, "Cam"))->exposure == 15.0f);
  CHECK(near(b.number("cameras[\"Cam\"].fieldOfView"), 0.8));

  checkOk(b.run(renderkit::kSetCameraCommand, {{"camera", cam2}}), "Cam2 as the scene's camera");
  CHECK(current() == cam2);
  checkOk(b.history.undo(b.ctx), "undoing it");
  CHECK(current() == cam);
  checkOk(b.history.redo(b.ctx), "redoing it");
  CHECK(current() == cam2);
  checkOk(b.run(renderkit::kSetCameraCommand, {{"camera", BlockHandle()}}), "no camera");
  CHECK(!current());
  checkOk(b.history.undo(b.ctx), "undoing that");
  CHECK(current() == cam2);

  const Status light = b.run(renderkit::kSetCameraCommand, {{"camera", b.named(kObjectType, "Lamp")}});
  const Status data = b.run(renderkit::kSetCameraCommand, {{"camera", b.named(renderkit::kCameraType, "Cam")}});
  printf("a light: %s\nits data: %s\n", light.toString().c_str(), data.toString().c_str());
  CHECK(light.code() == StatusCode::FailedPrecondition && strstr(light.message(), "isn't a camera") != nullptr);
  CHECK(data.code() == StatusCode::FailedPrecondition && strstr(data.message(), "isn't an object") != nullptr);
  const BlockId cam2Id = b.lib.get(cam2)->id();
  checkOk(invoke(b.ctx, ("core.scene.unlink(objects=" + refList(b.rt, cam2Id) + ")").c_str()).status(),
          "taking Cam2 out of the scene");
  const Status outside = b.run(renderkit::kSetCameraCommand, {{"camera", cam2}});
  printf("outside the scene: %s\n", outside.toString().c_str());
  CHECK(outside.code() == StatusCode::FailedPrecondition && strstr(outside.message(), "isn't in this scene"));
  checkOk(b.history.undo(b.ctx), "putting Cam2 back");

  /* Undo everything back to before the first camera, then redo it: the same ids, and it is the scene's again. */
  const BlockId camId = b.lib.get(cam)->id();
  for (int i = 0; i < 3; i++) { // setCamera, the light, Cam2
    checkOk(b.history.undo(b.ctx), "undoing");
  }
  CHECK(!b.named(kObjectType, "Cam2") && b.named(kObjectType, "Cam") && current() == cam);
  checkOk(b.history.undo(b.ctx), "undoing the first camera");
  CHECK(!b.named(kObjectType, "Cam") && !current());
  checkOk(b.history.redo(b.ctx), "redoing the first camera");
  const BlockHandle back = b.named(kObjectType, "Cam");
  CHECK(back && b.lib.get(back)->id() == camId && current() == back);
}

} // namespace

int main(int argc, char **argv)
{
  const char *which = argc > 1 ? argv[1] : "";
  if (strcmp(which, "write_lights") == 0 && argc > 2) {
    {
      Bare b;
      if (!checkOk(lights_v1::addLights(b.ctx, true), "the lights") ||
          !checkOk(lights_v1::setUnusedMembers(b.ctx), "their unused members") ||
          !checkOk(lights_v1::save(b.ctx, argv[2],
                                   "renderkit_lights_v2.coredcc: written by forgedcc_renderkit_tests write_lights on "
                                   "2026-12-19, before stage 6b, in a bare Runtime with only the kit `render`. Lights: "
                                   "Sun at (3, -4, 6) looking at the origin, Bulb at (1.5, -2, 2.5), Lamp at (-2, 1, "
                                   "2), Sky and Studio at the origin."),
                   "saving"))
      {
        return 1;
      }
    }
    /* Read back in another bare Runtime: no issue, no placeholder. */
    FILE *f = fopen(argv[2], "rb");
    litestl::util::Vector<uint8_t> bytes;
    for (int c = f ? fgetc(f) : EOF; c != EOF; c = fgetc(f)) {
      bytes.append(uint8_t(c));
    }
    if (f) {
      fclose(f);
    }
    Bare b(false);
    Result<LoadReport> loaded = loadLibrary(b.ctx, std::span<const uint8_t>(bytes.data(), size_t(bytes.size())));
    if (checkOk(loaded.status(), "loading it again")) {
      printf("read back: %lld records, %lld issues, %lld placeholders\n", (long long)loaded->records,
             (long long)loaded->issues.total, (long long)loaded->missingType);
      CHECK(loaded->issues.total == 0 && loaded->missingType == 0 && loaded->records > 0);
    }
  }
  else if (strcmp(which, "kit") == 0) {
    testKit();
  }
  else if (strcmp(which, "material") == 0) {
    testMaterial();
  }
  else if (strcmp(which, "discard") == 0) {
    testDiscard();
  }
  else if (strcmp(which, "duplicate") == 0) {
    testDuplicate();
  }
  else if (strcmp(which, "camera") == 0) {
    testCamera();
  }
  else if (strcmp(which, "light") == 0) {
    testLight();
  }
  else if (strcmp(which, "light_v1") == 0) {
    testLightV1();
  }
  else if (strcmp(which, "light_alias") == 0) {
    testLightAlias();
  }
  else if (strcmp(which, "light_v2") == 0) {
    testLightV2();
  }
  else if (strcmp(which, "light_area") == 0) {
    testLightArea();
  }
  else if (strcmp(which, "assign") == 0) {
    testAssign();
  }
  else if (strcmp(which, "object_shadows") == 0) {
    testObjectShadows();
  }
  else if (strcmp(which, "save") == 0) {
    testSave();
  }
  else if (strcmp(which, "network") == 0) {
    testNetwork();
  }
  else if (strcmp(which, "nodes") == 0) {
    testNodes();
  }
  else if (strcmp(which, "newNetwork") == 0) {
    testNewNetwork();
  }
  else if (strcmp(which, "image") == 0) {
    testImage();
  }
  else if (strcmp(which, "nothing_to_do") == 0) {
    testNothingToDo();
  }
  else {
    printf("usage: forgedcc_renderkit_tests "
           "kit|material|discard|save|assign|duplicate|light|light_v1|light_alias|light_v2|light_area|camera|network|nodes|newNetwork|image|nothing_to_do\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
