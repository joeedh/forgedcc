/* render.SmoothNormals through `render.object.setSmoothNormals`, in a bare coredcc Runtime.
 *
 *   forgedcc_renderkit_smooth_tests <case>
 *
 * Cases: command, refused, save. Exits 0 on success, 1 on a failure. */
#include "bare.h"

using namespace renderkitTests;

namespace {

const TypeId kType = TypeId::of(renderkit::kSmoothNormalsType);
constexpr double kDegree = 3.14159265358979323846 / 180.0;

struct SmoothDoc : Bare {
  BlockHandle a;

  SmoothDoc()
  {
    checkOk(invoke(ctx, "core.object.new(name='A')").status(), "an object");
    checkOk(invoke(ctx, "render.material.new(name='Red')").status(), "a material");
    a = named(kObjectType, "A");
  }
  Status set(BlockHandle h, double angle)
  {
    const CommandDef *def = rt.ext<CommandRegistry>().find(renderkit::kSetSmoothNormalsCommand);
    PropertyBag in = def->newInputs();
    CDCC_TRY(in.set("object", h ? coredcc::detail::pointerTo(lib, h) : PropValue()));
    CDCC_TRY(in.set("angle", PropValue::ofFloat(angle)));
    return ex.run(ctx, *def, std::move(in)).status();
  }
  float angle()
  {
    return renderkit::smoothNormalsAngle(lib, a);
  }
  bool has()
  {
    return lib.hasAttachment(a, kType);
  }
  size_t steps()
  {
    return size_t(history.size());
  }
};

void testCommand()
{
  SmoothDoc d;
  const size_t none = d.steps();
  const float at25 = float(25.0 * kDegree), at40 = float(40.0 * kDegree);
  CHECK(d.angle() == 0.0f && !d.has());
  checkOk(d.set(d.a, 0.0), "flat already");
  CHECK(!d.has() && d.steps() == none);
  /* Without an angle it is 25 degrees, also after a call that gave another. */
  const std::string bare = std::string(renderkit::kSetSmoothNormalsCommand) + "(object=\"" +
                           formatRef(d.rt, coredcc::detail::pointerTo(d.lib, d.a).asPointer()) + "\")";
  checkOk(invoke(d.ctx, bare.c_str()).status(), "without an angle");
  CHECK(d.angle() == at25 && d.has() && d.steps() == none + 1);
  checkOk(d.set(d.a, 25.0 * kDegree), "the same again");
  CHECK(d.steps() == none + 1);
  checkOk(d.set(d.a, 40.0 * kDegree), "another");
  CHECK(d.angle() == at40 && d.steps() == none + 2);
  checkOk(d.set(d.a, 0.0), "taking it away");
  CHECK(d.angle() == 0.0f && !d.has() && d.steps() == none + 3);
  const float undone[] = {at40, at25, 0.0f};
  for (const float want : undone) {
    checkOk(d.history.undo(d.ctx), "undo");
    CHECK(d.angle() == want && d.has() == (want > 0.0f));
  }
  const float redone[] = {at25, at40, 0.0f};
  for (const float want : redone) {
    checkOk(d.history.redo(d.ctx), "redo");
    CHECK(d.angle() == want && d.has() == (want > 0.0f));
  }
  checkNothingToDo(d, "flat again", [&] { return d.set(d.a, 0.0); });
  checkOk(invoke(d.ctx, bare.c_str()).status(), "without an angle, after 0");
  CHECK(d.angle() == at25);
  checkNothingToDo(d, "25 degrees again", [&] { return d.set(d.a, 25.0 * kDegree); });
}

void testRefused()
{
  SmoothDoc d;
  const size_t none = d.steps();
  const auto refused = [&](BlockHandle h, double angle, const char *what) {
    const Status s = d.set(h, angle);
    printf("%s: %s\n", what, s.toString().c_str());
    CHECK(!s.ok());
  };
  refused(d.named(renderkit::kMaterialType, "Red"), 0.4, "a material");
  refused(BlockHandle(), 0.4, "nothing");
  refused(d.a, -0.1, "a negative angle");
  refused(d.a, 25.0, "degrees");
  refused(d.a, NAN, "no number");
  CHECK(d.steps() == none && !d.has());
}

void testSave()
{
  litestl::util::Vector<uint8_t> bytes;
  {
    SmoothDoc d;
    checkOk(d.set(d.a, 0.5), "a limit");
    const std::string call = "core.object.duplicate(objects=" + refList(d.rt, d.lib.get(d.a)->id()) + ")";
    checkOk(invoke(d.ctx, call.c_str()).status(), "duplicating A");
    int copies = 0;
    d.lib.forEach([&](BlockHandle h, const Datablock &b) {
      copies += b.type() == TypeId::of(kObjectType) && h != d.a && renderkit::smoothNormalsAngle(d.lib, h) == 0.5f ? 1 : 0;
    });
    CHECK(copies == 1);
    Result<litestl::util::Vector<uint8_t>> saved = saveLibrary(d.lib);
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
  CHECK(bool(a) && renderkit::smoothNormalsAngle(b.lib, a) == 0.5f);
  /* What a damaged file could hold. */
  auto *s = static_cast<renderkit::SmoothNormals *>(b.lib.attachment(a, kType));
  for (const float bad : {NAN, -1.0f, 0.0f}) {
    s->angle = bad;
    CHECK(renderkit::smoothNormalsAngle(b.lib, a) == 0.0f);
  }
  s->angle = INFINITY;
  CHECK(renderkit::smoothNormalsAngle(b.lib, a) == 3.14159274f);
}

} // namespace

int main(int argc, char **argv)
{
  const char *which = argc > 1 ? argv[1] : "";
  if (strcmp(which, "command") == 0) {
    testCommand();
  }
  else if (strcmp(which, "refused") == 0) {
    testRefused();
  }
  else if (strcmp(which, "save") == 0) {
    testSave();
  }
  else {
    printf("usage: forgedcc_renderkit_smooth_tests command|refused|save\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
