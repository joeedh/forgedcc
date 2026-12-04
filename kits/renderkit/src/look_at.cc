/* `render.lookAt`: turns an object so its −z points at a point (C3 step 4, the plan's §3.6). */
#include "renderkit/renderkit.h"

#include "kit_parts.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/command/executor.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/evaluated.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"

#include "litestl/binding/binding.h"

#include <cmath>
#include <string>

namespace renderkit {

using namespace coredcc;
namespace lbt = litestl::binding::types;

namespace {

struct V3 {
  double x, y, z;
};
V3 sub(V3 a, V3 b)
{
  return {a.x - b.x, a.y - b.y, a.z - b.z};
}
V3 cross(V3 a, V3 b)
{
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double length(V3 a)
{
  return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
}
V3 scaled(V3 a, double s)
{
  return {a.x * s, a.y * s, a.z * s};
}

/* x, y, z, w. */
struct Q {
  double v[4];
};

/*
 * The quaternion of the rotation whose columns are x, y, z (Shepperd's method: take the largest of the four
 * squared components from the trace, so the division is by the biggest one).
 */
Q fromColumns(V3 x, V3 y, V3 z)
{
  const double m00 = x.x, m11 = y.y, m22 = z.z;
  const double tr = m00 + m11 + m22;
  Q q;
  if (tr > 0.0) {
    const double s = std::sqrt(tr + 1.0) * 2.0;
    q = {{(y.z - z.y) / s, (z.x - x.z) / s, (x.y - y.x) / s, 0.25 * s}};
  }
  else if (m00 > m11 && m00 > m22) {
    const double s = std::sqrt(1.0 + m00 - m11 - m22) * 2.0;
    q = {{0.25 * s, (y.x + x.y) / s, (z.x + x.z) / s, (y.z - z.y) / s}};
  }
  else if (m11 > m22) {
    const double s = std::sqrt(1.0 + m11 - m00 - m22) * 2.0;
    q = {{(y.x + x.y) / s, 0.25 * s, (z.y + y.z) / s, (z.x - x.z) / s}};
  }
  else {
    const double s = std::sqrt(1.0 + m22 - m00 - m11) * 2.0;
    q = {{(z.x + x.z) / s, (z.y + y.z) / s, 0.25 * s, (x.y - y.x) / s}};
  }
  return q;
}

/* The product a b: it turns by b, then by a. */
Q multiply(const Q &a, const Q &b)
{
  const double ax = a.v[0], ay = a.v[1], az = a.v[2], aw = a.v[3];
  const double bx = b.v[0], by = b.v[1], bz = b.v[2], bw = b.v[3];
  return {{aw * bx + ax * bw + ay * bz - az * by, aw * by - ax * bz + ay * bw + az * bx,
           aw * bz + ax * by - ay * bx + az * bw, aw * bw - ax * bx - ay * by - az * bz}};
}

Status refused(const std::string &text)
{
  return Status::error(StatusCode::FailedPrecondition, text.c_str());
}

struct LookAt {
  Status canRun(Context &ctx) const
  {
    return ctx.library() && ctx.scene() ? Status() : refused("There is no scene.");
  }
  Status exec(Context &ctx)
  {
    Library &lib = *ctx.library();
    Result<BlockHandle> h = coredcc::detail::blockOf(ctx, "object");
    CDCC_TRY(h.status());
    if (!*h || lib.get(*h)->type() != TypeId::of(kObjectType)) {
      return refused("Choose an object to turn.");
    }
    const std::string name = lib.get(*h)->name().c_str();
    CDCC_TRY(evaluateScene(ctx));
    const Scene *scene = activeScene(ctx);
    const ObjectEval *e = nullptr;
    for (int i = 0; scene && i < int(scene->evaluatedObjects().size()); i++) {
      e = scene->evaluatedObjects()[i] == *h ? &scene->results()[size_t(i)] : e;
    }
    if (e == nullptr || !e->member) {
      return refused("'" + name + "' isn't in this scene. Add it to the scene first.");
    }
    const double *m = static_cast<const double *>(e->state.world);
    const V3 at{m[12], m[13], m[14]};
    const PropertyBag &args = *ctx.inputs();
    if (!args.wasSet(args.indexOf("target"))) {
      return refused("Give the point for '" + name + "' to look at (target).");
    }
    const PropValue t = *args.get("target");
    const V3 forward = sub(V3{t.component(0), t.component(1), t.component(2)}, at);
    const double distance = length(forward);
    if (!(distance > 1e-9)) {
      return refused("'" + name + "' is already at that point, so it can't look at it. Choose a point elsewhere.");
    }
    /* −z toward the target; +y as near to the world's +z as it can be (the world's +y when looking straight
     * up or down). */
    const V3 z = scaled(forward, -1.0 / distance);
    V3 side = cross(V3{0.0, 0.0, 1.0}, z);
    if (length(side) < 1e-6) {
      side = cross(V3{0.0, 1.0, 0.0}, z);
    }
    const V3 x = scaled(side, 1.0 / length(side));
    const V3 y = cross(z, x);
    const Q want = fromColumns(x, y, z);
    const quatd &r = e->state.rotation;
    const Q inverse = {{-r[0], -r[1], -r[2], r[3]}};
    Q turn = multiply(want, inverse);
    if (turn.v[3] < 0.0) {
      turn = {{-turn.v[0], -turn.v[1], -turn.v[2], -turn.v[3]}};
    }
    const double half = std::acos(std::fmin(1.0, turn.v[3]));
    const double s = std::sin(half);
    if (!(s > 1e-12)) {
      return Status(); /* already facing it */
    }

    const CommandDef *def = ctx.runtime().ext<CommandRegistry>().find(kApplyObjectDeltaCommand);
    if (def == nullptr) {
      return refused("This host has no core.object.applyDelta, so it can't turn objects.");
    }
    PropertyBag in = def->newInputs();
    CDCC_TRY(in.set("kind", PropValue::ofEnum(int64_t(DeltaKind::Rotate))));
    CDCC_TRY(in.set("pivot", PropValue::ofVec3(at.x, at.y, at.z)));
    CDCC_TRY(in.set("axis", PropValue::ofVec3(turn.v[0] / s, turn.v[1] / s, turn.v[2] / s)));
    CDCC_TRY(in.set("angle", PropValue::ofFloat(2.0 * half)));
    const BlockId id = lib.get(*h)->id();
    CDCC_TRY(in.set("objects", PropValue::ofString(formatBlockIds(ctx.runtime(), std::span<const BlockId>(&id, 1)))));
    Result<PropertyBag> out = ctx.executor()->runSub(ctx, *def, std::move(in));
    CDCC_TRY(out.status());
    if (out->get("skipped")->asInt() + out->get("locked")->asInt() + out->get("driven")->asInt() > 0) {
      return refused("'" + name + "' can't be turned: its rotation is locked or driven.");
    }
    return Status();
  }
  /* The sub-command's undo and redo are the whole of it. */
  void undo(Context &)
  {
  }
  Status redo(Context &)
  {
    return Status();
  }
  uint64_t byteSize() const
  {
    return sizeof(*this);
  }
  void discard()
  {
  }
  static lbt::Struct<LookAt> *defineBindings()
  {
    auto *st = new lbt::Struct<LookAt>("renderkit::LookAt", sizeof(LookAt));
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

namespace detail {

Status registerLookAt(Runtime &rt)
{
  CommandDef cmd(kLookAtCommand);
  cmd.uiName("Look At")
      .description("Turns an object so it faces a point: a camera looks at it, a sun shines toward it. Its up stays "
                   "as near to the world's up as it can.")
      .input(PropertyDef::pointerProp("object", StructId()).uiName("Object"))
      .input(PropertyDef::vecProp("target", 3)
                 .subtype(PropSubtype::Distance)
                 .unit(UnitFamily::Length)
                 .uiName("Point")
                 .access(PropAccess::NotRemembered));
  return addNativeCommand<LookAt>(rt, std::move(cmd)).status();
}

} // namespace detail

} // namespace renderkit
