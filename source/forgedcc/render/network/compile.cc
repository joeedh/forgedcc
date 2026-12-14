/* The shading network compiler (C4 §5). A flattened view (coredcc graph/flat.h) of the active output becomes
 * one Slang function: each node, in the view's order, a call to its code in nodes.slang; each link a local;
 * each value a read from the values buffer, at an offset given in the order of FlatGraph::values(), so two
 * views with one structure key get one layout (what C4 N7 needs to refill without compiling). */
#include "forgedcc/render/network/compile.h"

#include "renderkit/renderkit.h"

#include "coredcc/graph/def.h"
#include "coredcc/graph/flat.h"
#include "coredcc/graph/socket_type.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace forgedcc::render::network {

using coredcc::FlatGraph;
using coredcc::FlatInput;
using coredcc::FlatNode;
using coredcc::FlatValue;
using coredcc::GraphValue;
using coredcc::NodeId;
using coredcc::Result;
using coredcc::SocketType;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;
using litestl::util::Vector;

namespace {

string format(const char *fmt, ...)
{
  char text[512];
  va_list args;
  va_start(args, fmt);
  vsnprintf(text, sizeof(text), fmt, args);
  va_end(args);
  return string(text);
}

Status refused(const string &text)
{
  return Status::error(StatusCode::Unsupported, text);
}

/* How a socket type's values live in the program: numbers as a float, vec3 and color as a float3. */
enum class Repr { None, Float, Float3, Closure };

Repr reprOf(const SocketType *t)
{
  if (t == nullptr) {
    return Repr::None;
  }
  switch (t->valueType) {
  case GraphValue::Type::Bool:
  case GraphValue::Type::Int:
  case GraphValue::Type::Float:
    return Repr::Float;
  case GraphValue::Type::Vec3:
    return Repr::Float3;
  case GraphValue::Type::Payload:
    return strcmp(t->name.c_str(), renderkit::kClosureType) == 0 ? Repr::Closure : Repr::None;
  default:
    return Repr::None;
  }
}

int componentsOf(Repr r)
{
  return r == Repr::Float3 ? 3 : 1;
}

bool isColor(const SocketType *t)
{
  return t->valueType == GraphValue::Type::Vec3 && t->subtype == coredcc::PropSubtype::Color;
}

/* `node 12 (Principled BSDF)`, for messages. */
string describe(const FlatNode &n)
{
  const char *name = n.type ? n.type->uiName.c_str() : n.typeName.c_str();
  return format("node %s (%s)", n.at.toString().c_str(), name);
}

/* @p e, a value of type @p from, as @p to: coredcc's conversion table (graph/socket_type.cc) in Slang. */
Result<string> cast(const string &e, const SocketType *from, const SocketType *to)
{
  if (from == to) {
    return e;
  }
  const Repr rf = reprOf(from), rt = reprOf(to);
  if (rf == Repr::None || rt == Repr::None || rf == Repr::Closure || rt == Repr::Closure) {
    return refused(format("there's no conversion from %s to %s in a shader", from ? from->name.c_str() : "?",
                          to ? to->name.c_str() : "?"));
  }
  const char *number = rf == Repr::Float3 ? (isColor(from) ? "castLuminance" : "castMean") : "";
  switch (to->valueType) {
  case GraphValue::Type::Bool:
    return format(rf == Repr::Float ? "castBool(%s)" : "castBool3(%s)", e.c_str());
  case GraphValue::Type::Int:
    return format(rf == Repr::Float ? "trunc(%s)" : "trunc(%s(%s))", rf == Repr::Float ? e.c_str() : number,
                  e.c_str());
  case GraphValue::Type::Float:
    return rf == Repr::Float ? e : format("%s(%s)", number, e.c_str());
  default:
    return rf == Repr::Float ? format("float3(%s)", e.c_str()) : e;
  }
}

/* Floats of the values buffer, packed: a float3 never crosses a float4. */
struct Packer {
  int cursor = 0;
  int take(int count)
  {
    if (count == 3 && cursor % 4 > 1) {
      cursor = (cursor + 3) & ~3;
    }
    const int at = cursor;
    cursor += count;
    return at;
  }
};

/* The Slang that reads @p count floats at @p offset of the material's values. */
string readValues(int offset, int count)
{
  const char *swizzle = "xyzw";
  return format("materialValues[b + %d].%.*s", offset / 4, count, swizzle + offset % 4);
}

Status writeValue(const GraphValue &v, Repr r, float *out)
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

/* The network's output to draw: the active one; with none or several, the first added among them (§5). Node ids
 * are random, so node order (the order nodes were added in) is the rule, not the lowest id. */
Result<NodeId> activeOutput(const coredcc::GraphDef &def, Vector<string> *notes)
{
  NodeId firstActive, first;
  int active = 0, outputs = 0;
  def.forEachNode([&](const coredcc::GraphNode &n) {
    if (strcmp(n.typeName().c_str(), renderkit::kShaderOutputNode) != 0) {
      return;
    }
    outputs++;
    first = first.isNull() ? n.id() : first;
    const coredcc::NodeValue *p = n.param("isActive");
    if (p != nullptr && p->value.asBool()) {
      active++;
      firstActive = firstActive.isNull() ? n.id() : firstActive;
    }
  });
  if (outputs == 0) {
    return refused(string("its network has no Material Output node"));
  }
  if (active == 1 || (active == 0 && outputs == 1)) {
    return active == 1 ? firstActive : first;
  }
  const NodeId chosen = active > 1 ? firstActive : first;
  notes->append(format(active > 1 ? "%d of its network's outputs are active; drew node %lld, the first added."
                                  : "none of its network's %d outputs is active; drew node %lld, the first added.",
                       active > 1 ? active : outputs, (long long)chosen.value));
  return chosen;
}

/* One compile: the view, where its values go, and the function's lines. */
class Compiler {
public:
  explicit Compiler(const FlatGraph &view) : view_(view) {}

  Status layOut(CompiledNetwork *out)
  {
    for (int i = 0; i < int(view_.nodes.size()); i++) {
      inputAt_.append(Vector<int>());
      for (int k = 0; k < int(view_.nodes[i].inputs.size()); k++) {
        inputAt_[i].append(-1);
      }
    }
    struct Write {
      const GraphValue *value;
      Repr repr;
      int at;
    };
    Vector<Write> writes;
    Packer packer;
    const Vector<FlatValue> values = view_.values();
    for (const FlatValue &v : values) {
      if (v.kind != FlatValue::Kind::Input && v.kind != FlatValue::Kind::RootInterface) {
        continue; /* No node of N4 reads a value param. */
      }
      const FlatInput &in = view_.nodes[v.node].inputs[v.index];
      const SocketType *type = v.kind == FlatValue::Kind::Input ? in.type : in.chain[0];
      const Repr r = reprOf(type);
      if (r == Repr::None || r == Repr::Closure) {
        return refused(format("%s's input '%s' is of a type a shader can't hold", describe(view_.nodes[v.node]).c_str(),
                              in.key.c_str()));
      }
      const int at = packer.take(componentsOf(r));
      inputAt_[v.node][v.index] = at;
      writes.append({&v.value, r, at});
    }
    out->values.resize((packer.cursor + 3) & ~3);
    for (int i = 0; i < int(out->values.size()); i++) {
      out->values[i] = 0.0f;
    }
    for (const Write &w : writes) {
      CDCC_TRY(writeValue(*w.value, w.repr, &out->values[w.at]));
    }
    return Status();
  }

  /* The text of the function's body, after `b` is declared. */
  Result<string> body()
  {
    string text;
    for (int i = 0; i < int(view_.nodes.size()); i++) {
      const FlatNode &n = view_.nodes[i];
      const char *type = n.typeName.c_str();
      if (strcmp(type, renderkit::kShaderPrincipledNode) == 0) {
        const char *keys[] = {"baseColor", "metallic", "roughness", "emission", "emissionStrength"};
        string call = format("    Surface s%d = principled(i.position, i.normal", i);
        for (const char *key : keys) {
          Result<string> e = input(i, key);
          CDCC_TRY(e.status());
          call += string(", ") + *e;
        }
        text += call + ");\n";
      }
      else if (strcmp(type, renderkit::kShaderOutputNode) == 0) {
        Result<string> r = output(i);
        CDCC_TRY(r.status());
        text += *r;
      }
      else {
        return refused(format("%s can't be drawn yet", describe(n).c_str()));
      }
    }
    return text;
  }

private:
  /* The expression for input @p key of node @p node, of the input's type. */
  Result<string> input(int node, const char *key)
  {
    const FlatNode &n = view_.nodes[node];
    for (int k = 0; k < int(n.inputs.size()); k++) {
      const FlatInput &in = n.inputs[k];
      if (strcmp(in.key.c_str(), key) != 0) {
        continue;
      }
      switch (in.state) {
      case FlatInput::State::Value:
        return readValues(inputAt_[node][k], componentsOf(reprOf(in.type)));
      case FlatInput::State::RootInterface:
        return castAlong(readValues(inputAt_[node][k], componentsOf(reprOf(in.chain[0]))), in);
      case FlatInput::State::Linked:
        return castAlong(format("n%d_%d", in.node, in.output), in);
      default:
        return refused(format("%s's input '%s' has no value", describe(n).c_str(), key));
      }
    }
    return refused(format("%s has no input '%s'", describe(n).c_str(), key));
  }

  Result<string> castAlong(string e, const FlatInput &in)
  {
    for (int s = 1; s < int(in.chain.size()); s++) {
      Result<string> next = cast(e, in.chain[s - 1], in.chain[s]);
      CDCC_TRY(next.status());
      e = *next;
    }
    return e;
  }

  /* The Principled nodes a closure input draws, with their weights (§4). */
  Status lobes(const FlatInput &in, Vector<int> *out)
  {
    if (in.state == FlatInput::State::Nothing) {
      return Status(); /* An unlinked closure is black. */
    }
    if (in.state != FlatInput::State::Linked || in.chain.size() != 1) {
      return refused(format("a closure input, '%s', is fed by something that isn't a shader", in.key.c_str()));
    }
    const FlatNode &from = view_.nodes[in.node];
    if (strcmp(from.typeName.c_str(), renderkit::kShaderPrincipledNode) == 0) {
      out->append(in.node);
      return Status();
    }
    return refused(format("%s can't be drawn yet", describe(from).c_str()));
  }

  Result<string> output(int node)
  {
    const FlatNode &n = view_.nodes[node];
    Vector<int> drawn;
    for (const FlatInput &in : n.inputs) {
      if (strcmp(in.key.c_str(), "surface") == 0) {
        CDCC_TRY(lobes(in, &drawn));
      }
    }
    if (drawn.size() > kMaxLobes) {
      return refused(format("its network draws %d Principled BSDF nodes; at most %d can be drawn", int(drawn.size()),
                            kMaxLobes));
    }
    if (drawn.size() == 0) {
      return string("    return float4(0.0, 0.0, 0.0, 1.0);\n");
    }
    return format("    return shadeSurface(s%d);\n", drawn[0]);
  }

  const FlatGraph &view_;
  /* Per node and input, the float its value starts at in the material's values; -1 for none. */
  Vector<Vector<int>> inputAt_;
};

} // namespace

Result<CompiledNetwork> compileNetwork(const coredcc::GraphDef &def)
{
  CompiledNetwork out;
  Result<NodeId> root = activeOutput(def, &out.notes);
  CDCC_TRY(root.status());
  const NodeId roots[] = {*root};
  Result<FlatGraph> view = coredcc::flattenGraph(def, roots);
  CDCC_TRY(view.status());
  if (view->errors.size() > 0) {
    return refused(format("its network can't be evaluated: %s", view->errors[0].status.message()));
  }
  for (const FlatNode &n : view->nodes) {
    if (n.unknownType) {
      return refused(format("%s is of a type that isn't loaded", describe(n).c_str()));
    }
    if (n.otherKind) {
      return refused(format("%s isn't a shader node", describe(n).c_str()));
    }
  }
  Compiler c(*view);
  CDCC_TRY(c.layOut(&out));
  Result<string> body = c.body();
  CDCC_TRY(body.status());
  out.source = format("// A shading network, compiled by forgedcc's compiler %d (render/network/compile.cc).\n"
                      "import nodes;\n\n"
                      "[shader(\"fragment\")]\n"
                      "float4 mainFragment(VertexOut i) : SV_Target\n"
                      "{\n"
                      "    uint b = objects[i.slot].id.y;\n",
                      kCompilerVersion) +
               *body + "}\n";
  return out;
}

} // namespace forgedcc::render::network
