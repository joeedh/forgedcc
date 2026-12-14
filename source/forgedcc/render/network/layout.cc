/* The values a compiled network reads (C4 §5): unlinked inputs, defaults of the root's interface, and the value
 * params that nodes read (Value's, RGB's, a ramp's stops). They are laid out in the order of FlatGraph::values(),
 * so two views with one structure key get one layout: C4 N7 refills a program from values() without compiling. */
#include "forgedcc/render/network/internal.h"

#include "coredcc/graph/socket_type.h"

#include <cstring>

namespace forgedcc::render::network::detail {

using coredcc::FlatValue;
using coredcc::GraphValue;
using coredcc::PropValue;

namespace {

/* Floats of the values buffer, packed: a float3 never crosses a float4; a block starts one. */
struct Packer {
  int cursor = 0;
  int take(int count)
  {
    if ((count == 3 && cursor % 4 > 1) || count > 4) {
      cursor = (cursor + 3) & ~3;
    }
    const int at = cursor;
    cursor += count;
    return at;
  }
};

/* How many floats value param @p p of node @p n takes; 0 for a param no program reads. */
int paramFloats(const FlatNode &n, const coredcc::FlatParam &p)
{
  const char *type = n.typeName.c_str(), *name = p.name.c_str();
  if (strcmp(type, renderkit::kShaderValueNode) == 0 && strcmp(name, "value") == 0) {
    return 1;
  }
  if (strcmp(type, renderkit::kShaderRgbNode) == 0 && strcmp(name, "color") == 0) {
    return 3;
  }
  if (strcmp(type, renderkit::kShaderColorRampNode) == 0 && strcmp(name, "stops") == 0) {
    return kRampFloat4s * 4;
  }
  return 0;
}

Status writeInput(const GraphValue &v, Repr r, float *out)
{
  switch (v.type()) {
  case GraphValue::Type::Bool:
    out[0] = v.asBool() ? 1.0f : 0.0f;
    return Status();
  case GraphValue::Type::Int:
    out[0] = float(v.asInt());
    return Status();
  case GraphValue::Type::Float:
    out[0] = float(v.asFloat());
    return Status();
  case GraphValue::Type::Vec3:
    for (int c = 0; c < 3 && r == Repr::Float3; c++) {
      out[c] = float(v.components()[c]);
    }
    return Status();
  default:
    return refused("a value of a type a shader can't hold");
  }
}

double fieldOr(const PropValue &item, const char *name, int component, double fallback)
{
  const std::optional<PropValue> f = item.field(name);
  if (!f) {
    return fallback;
  }
  return component < 0 ? f->asFloat() : f->component(component);
}

/* A ramp's block (nodes.slang, colorRamp): the stops sorted by position, at most kMaxRampStops. */
void writeRamp(const FlatNode &n, const PropValue &stops, float *out, Vector<string> *notes)
{
  struct Stop {
    float position, r, g, b, alpha;
  };
  Vector<Stop> sorted;
  for (size_t i = 0; i < stops.listSize(); i++) {
    const PropValue item = stops.listItem(i);
    sorted.append({float(fieldOr(item, "position", -1, 0.0)), float(fieldOr(item, "color", 0, 0.0)),
                   float(fieldOr(item, "color", 1, 0.0)), float(fieldOr(item, "color", 2, 0.0)),
                   float(fieldOr(item, "alpha", -1, 1.0))});
  }
  if (sorted.size() == 0) {
    sorted.append({0.0f, 0.0f, 0.0f, 0.0f, 1.0f});
  }
  /* Insertion sort: stable, and a ramp is short. */
  for (int i = 1; i < int(sorted.size()); i++) {
    for (int j = i; j > 0 && sorted[j].position < sorted[j - 1].position; j--) {
      const Stop t = sorted[j];
      sorted[j] = sorted[j - 1];
      sorted[j - 1] = t;
    }
  }
  int count = int(sorted.size());
  if (count > renderkit::kMaxRampStops) {
    notes->append(format("%s has %d stops; drew the first %d by position.", describe(n).c_str(), count,
                         renderkit::kMaxRampStops));
    count = renderkit::kMaxRampStops;
  }
  out[0] = float(count);
  for (int k = 0; k < count; k++) {
    float *stop = out + 4 * (1 + k);
    stop[0] = sorted[k].position;
    stop[1] = sorted[k].r;
    stop[2] = sorted[k].g;
    stop[3] = sorted[k].b;
    out[4 * (1 + renderkit::kMaxRampStops) + k] = sorted[k].alpha;
  }
}

} // namespace

Status layOut(const FlatGraph &view, Layout *layout, CompiledNetwork *out)
{
  for (const FlatNode &n : view.nodes) {
    layout->inputAt.append(Vector<int>());
    layout->paramAt.append(Vector<int>());
    for (int k = 0; k < int(n.inputs.size()); k++) {
      layout->inputAt.last().append(-1);
    }
    for (int k = 0; k < int(n.params.size()); k++) {
      layout->paramAt.last().append(-1);
    }
  }
  /* Where each goes first, then the writes, as the buffer's size is known only at the end. */
  Packer packer;
  const Vector<FlatValue> values = view.values();
  Vector<int> at;
  for (const FlatValue &v : values) {
    const FlatNode &n = view.nodes[v.node];
    int where = -1;
    if (v.kind == FlatValue::Kind::Input || v.kind == FlatValue::Kind::RootInterface) {
      const FlatInput &in = n.inputs[v.index];
      const Repr r = reprOf(v.kind == FlatValue::Kind::Input ? in.type : in.chain[0]);
      if (r == Repr::None || r == Repr::Closure) {
        return refused(format("%s's input '%s' is of a type a shader can't hold", describe(n).c_str(), in.key.c_str()));
      }
      where = packer.take(componentsOf(r));
      layout->inputAt[v.node][v.index] = where;
    }
    else if (v.kind == FlatValue::Kind::ValueParam) {
      const int floats = paramFloats(n, n.params[v.index]);
      where = floats > 0 ? packer.take(floats) : -1;
      layout->paramAt[v.node][v.index] = where;
    }
    at.append(where);
  }
  out->values.resize((packer.cursor + 3) & ~3);
  for (int i = 0; i < int(out->values.size()); i++) {
    out->values[i] = 0.0f;
  }
  for (int i = 0; i < int(values.size()); i++) {
    const FlatValue &v = values[i];
    if (at[i] < 0) {
      continue;
    }
    const FlatNode &n = view.nodes[v.node];
    float *dst = &out->values[at[i]];
    if (v.kind != FlatValue::Kind::ValueParam) {
      const FlatInput &in = n.inputs[v.index];
      CDCC_TRY(writeInput(v.value, reprOf(v.kind == FlatValue::Kind::Input ? in.type : in.chain[0]), dst));
      /* A note that depends on a value is made here, so a refill (updateNetwork) makes it again. */
      if (v.kind == FlatValue::Kind::Input && strcmp(n.typeName.c_str(), renderkit::kShaderNoiseNode) == 0 &&
          strcmp(in.key.c_str(), "detail") == 0 && v.value.asFloat() > 15.0) {
        out->notes.append(format("%s's Detail, %g, is more than 15; drew it as 15.", describe(n).c_str(),
                                 v.value.asFloat()));
      }
    }
    else if (strcmp(n.typeName.c_str(), renderkit::kShaderColorRampNode) == 0) {
      writeRamp(n, v.param, dst, &out->notes);
    }
    else {
      const int floats = paramFloats(n, n.params[v.index]);
      for (int c = 0; c < floats; c++) {
        dst[c] = float(floats == 1 ? v.param.asFloat() : v.param.component(c));
      }
    }
  }
  return Status();
}

} // namespace forgedcc::render::network::detail
