/* The kit's commands that find everything as they ask: they add no undo step and keep what could be redone. Each is
 * also called with a change afterwards, which must be a step as ever. render.material.assign with a name is in
 * test_material_names.cc, render.object.setSmoothNormals in test_smooth_normals.cc. */
#include "bare.h"

namespace renderkitTests {
namespace {

/* Runs @p change, one undo step, then undoes and redoes it. @p state says what it changes, as a number. */
template <typename Fn, typename StateFn> void checkChanges(Bare &b, const char *what, Fn change, StateFn state)
{
  const double before = state();
  const uint64_t step = b.history.state().undoId;
  checkOk(change(), what);
  const double after = state();
  if (after == before || b.history.state().undoId == step) {
    printf("FAILED: %s is no step\n", what);
    failures++;
    return;
  }
  checkOk(b.history.undo(b.ctx), "undo");
  CHECK(state() == before && b.history.state().undoId == step);
  checkOk(b.history.redo(b.ctx), "redo");
  CHECK(state() == after);
}

struct Doc : Bare {
  BlockHandle a, red, blue;

  Doc()
  {
    checkOk(invoke(ctx, "core.object.new(name='A')").status(), "an object");
    checkOk(invoke(ctx, "render.material.new(name='Red')").status(), "Red");
    checkOk(invoke(ctx, "render.material.new(name='Blue')").status(), "Blue");
    a = named(kObjectType, "A");
    red = named(renderkit::kMaterialType, "Red");
    blue = named(renderkit::kMaterialType, "Blue");
  }
};

void testMaterials()
{
  Doc b;
  const TypeId type = TypeId::of(renderkit::kMaterialSlotType);
  const auto assign = [&](BlockHandle m) {
    return [&b, m] { return b.run(renderkit::kAssignMaterialCommand, {{"target", b.a}, {"material", m}}); };
  };
  const auto state = [&] {
    const BlockHandle m = renderkit::assignedMaterial(b.lib, b.a, BlockHandle());
    return double(m == b.red ? 1 : m == b.blue ? 2 : 0);
  };
  checkNothingToDo(b, "no material on an object without one", assign(BlockHandle()));
  CHECK(!b.lib.hasAttachment(b.a, type));
  checkChanges(b, "Red", assign(b.red), state);
  checkNothingToDo(b, "Red again", assign(b.red));
  checkChanges(b, "Blue", assign(b.blue), state);
  checkNothingToDo(b, "Blue again", assign(b.blue));
  checkChanges(b, "no material", assign(BlockHandle()), state);
  CHECK(b.lib.hasAttachment(b.a, type)); /* an empty slot */
  checkNothingToDo(b, "no material again", assign(BlockHandle()));

  /* A deleted material reads as none, but the slot still has it. Taking it away is a change: undone, and the material
   * brought back, the object has it. */
  checkOk(assign(b.red)(), "Red");
  checkOk(b.run(kDeleteBlockCommand, {{"block", b.red}}), "deleting Red");
  CHECK(state() == 0.0);
  const uint64_t step = b.history.state().undoId;
  checkOk(assign(BlockHandle())(), "taking the deleted material away");
  CHECK(b.history.state().undoId != step);
  checkOk(b.history.undo(b.ctx), "undoing that");
  checkOk(b.history.undo(b.ctx), "undoing the delete");
  CHECK(state() == 1.0);
}

void testShadows()
{
  Doc b;
  const auto set = [&](bool casts) {
    return [&b, casts] {
      PropertyBag in = b.rt.ext<CommandRegistry>().find(renderkit::kSetCastShadowsCommand)->newInputs();
      CDCC_TRY(in.set("object", coredcc::detail::pointerTo(b.lib, b.a)));
      CDCC_TRY(in.set("castShadows", PropValue::ofBool(casts)));
      return b.ex.run(b.ctx, *b.rt.ext<CommandRegistry>().find(renderkit::kSetCastShadowsCommand), std::move(in))
          .status();
    };
  };
  const auto state = [&] { return renderkit::castsShadows(b.lib, b.a) ? 1.0 : 0.0; };
  checkNothingToDo(b, "casting shadows already", set(true));
  CHECK(!b.lib.hasAttachment(b.a, TypeId::of(renderkit::kObjectShadowsType)));
  checkChanges(b, "left out of shadows", set(false), state);
  checkNothingToDo(b, "left out already", set(false));
  checkChanges(b, "casting again", set(true), state);
  checkNothingToDo(b, "casting already, with the attachment", set(true));
}

void testSceneCamera()
{
  Doc b;
  const auto set = [&](BlockHandle camera) {
    return [&b, camera] { return b.run(renderkit::kSetCameraCommand, {{"camera", camera}}); };
  };
  checkNothingToDo(b, "no camera in a scene without one", set(BlockHandle()));
  CHECK(!renderkit::sceneCamera(b.lib, b.ctx.scene()));
  checkOk(invoke(b.ctx, "render.camera.newObject(name='Cam')").status(), "a camera");
  checkOk(invoke(b.ctx, "render.camera.newObject(name='Cam2')").status(), "a second camera");
  const BlockHandle cam = b.named(kObjectType, "Cam"), cam2 = b.named(kObjectType, "Cam2");
  const auto state = [&] {
    const BlockHandle h = renderkit::sceneCamera(b.lib, b.ctx.scene());
    return double(h == cam ? 1 : h == cam2 ? 2 : 0);
  };
  CHECK(state() == 1.0);
  checkNothingToDo(b, "the camera that it has", set(cam));
  checkChanges(b, "another camera", set(cam2), state);
  checkNothingToDo(b, "the other camera again", set(cam2));
  checkChanges(b, "no camera", set(BlockHandle()), state);
  checkNothingToDo(b, "no camera again", set(BlockHandle()));
}

/* Looking again must not turn the object by what is left of rounding, from wherever it looks. */
void testLookAt()
{
  Doc b;
  const auto look = [&](double x, double y, double z) {
    return [&b, x, y, z] {
      const CommandDef *def = b.rt.ext<CommandRegistry>().find(renderkit::kLookAtCommand);
      PropertyBag in = def->newInputs();
      CDCC_TRY(in.set("object", coredcc::detail::pointerTo(b.lib, b.a)));
      CDCC_TRY(in.set("target", PropValue::ofVec3(x, y, z)));
      return b.ex.run(b.ctx, *def, std::move(in)).status();
    };
  };
  const auto state = [&] {
    CDCC_CHECK(evaluateScene(b.ctx).ok(), "evaluating");
    const Scene *scene = activeScene(b.ctx);
    CDCC_CHECK(scene->evaluatedObjects().size() == 1, "one object");
    const double *w = static_cast<const double *>(scene->results()[0].state.world);
    double sum = 0.0;
    for (int i = 0; i < 12; i++) {
      sum += w[i] * (i + 1);
    }
    return sum;
  };
  checkNothingToDo(b, "looking down, as a new object does", look(0.0, 0.0, -3.0));
  const double targets[][3] = {{0.0, 5.0, 0.0},  {1.0, 2.0, 3.0},     {-4.0, 0.3, -0.01}, {0.0, 0.0, 2.0},
                               {-1.0, -1.0, 0.0}, {0.001, 0.0, -90.0}, {7.0, -2.0, 0.6},   {0.0, 0.0, -2.0}};
  for (const double (&t)[3] : targets) {
    checkChanges(b, "turning", look(t[0], t[1], t[2]), state);
    checkNothingToDo(b, "looking at the same point", look(t[0], t[1], t[2]));
    checkNothingToDo(b, "looking at a point on the same ray", look(3.0 * t[0], 3.0 * t[1], 3.0 * t[2]));
  }
  /* A turn of a hundred millionth of a radian is still one. The arc cosine that this was made with couldn't tell it. */
  checkChanges(b, "a very small turn", look(2e-8, 0.0, -2.0), state);
  checkNothingToDo(b, "looking there again", look(2e-8, 0.0, -2.0));
}

void testActiveOutput()
{
  Doc b;
  if (!checkOk(b.run(renderkit::kNewNetworkCommand, {{"material", b.red}}), "a network")) {
    return;
  }
  const BlockHandle net = renderkit::materialNetwork(b.lib, b.red);
  GraphDef *def = net ? graphDefOf(b.lib, net) : nullptr;
  CDCC_CHECK(def != nullptr, "the network");
  const auto active = [&] {
    int64_t found = 0;
    def->forEachNode([&](const GraphNode &n) {
      const NodeValue *v = n.param("isActive");
      found = v != nullptr && v->value.asBool() ? n.id().value : found;
    });
    return double(found);
  };
  const int64_t first = int64_t(active());
  Result<NodeId> second = def->addNode(renderkit::kShaderOutputNode);
  if (!checkOk(second.status(), "a second output")) {
    return;
  }
  const auto set = [&](int64_t node) {
    return [&b, net, node] {
      const CommandDef *cmd = b.rt.ext<CommandRegistry>().find(renderkit::kSetActiveOutputCommand);
      PropertyBag in = cmd->newInputs();
      CDCC_TRY(in.set("graph", coredcc::detail::pointerTo(b.lib, net)));
      CDCC_TRY(in.set("node", PropValue::ofInt(node)));
      return b.ex.run(b.ctx, *cmd, std::move(in)).status();
    };
  };
  checkNothingToDo(b, "the output that is active", set(first));
  checkChanges(b, "the second output", set(second->value), active);
  checkNothingToDo(b, "the second output again", set(second->value));
}

} // namespace

void testNothingToDo()
{
  testMaterials();
  testShadows();
  testSceneCamera();
  testLookAt();
  testActiveOutput();
}

} // namespace renderkitTests
