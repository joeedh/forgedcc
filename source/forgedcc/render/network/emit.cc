/* The body of a compiled network's `mainFragment` (C4 §4, §5). Nodes come in the view's order, each after what
 * it reads: a node's outputs become locals `n<node>_<output>`, a Principled node a Surface `s<node>`. A closure
 * is a list of lobes, each a Principled node with a weight; Mix Shader scales its sides' weights by 1 − factor
 * and factor and adds those of one node, so a chain of mixes reading one node twice stays one lobe per node. */
#include "forgedcc/render/network/internal.h"

#include "coredcc/graph/node_type.h"

#include <cstring>

namespace forgedcc::render::network::detail {

namespace {

bool is(const FlatNode &n, const char *type)
{
  return strcmp(n.typeName.c_str(), type) == 0;
}

class Emitter {
public:
  Emitter(const FlatGraph &view, const Layout &layout, Vector<string> *notes)
      : view_(view), layout_(layout), notes_(notes)
  {
    for (int i = 0; i < int(view.nodes.size()); i++) {
      closures_.append(Vector<Lobe>());
    }
  }

  Result<string> run()
  {
    for (int i = 0; i < int(view_.nodes.size()); i++) {
      CDCC_TRY(node(i));
    }
    return text_;
  }

private:
  struct Lobe {
    int principled;
    /* "1.0", or a local holding the weight. */
    string weight;
  };

  void line(const string &s)
  {
    text_ += "    ";
    text_ += s;
    text_ += "\n";
  }

  int64_t code(const FlatNode &n, const char *param)
  {
    const int k = paramIndex(n, param);
    return k < 0 ? 0 : n.params[k].value.asEnum();
  }

  Status node(int i)
  {
    const FlatNode &n = view_.nodes[i];
    if (is(n, renderkit::kShaderPrincipledNode)) {
      return principled(i);
    }
    if (is(n, renderkit::kShaderMixNode)) {
      return mixShader(i);
    }
    if (is(n, renderkit::kShaderOutputNode)) {
      return output(i);
    }
    if (is(n, renderkit::kShaderMathNode)) {
      return call(i, "float n%d_0 = nodeMath(%s, %s, %lld);", {"a", "b"}, code(n, "operation"));
    }
    if (is(n, renderkit::kShaderVectorMathNode)) {
      const int64_t op = code(n, "operation");
      CDCC_TRY(call(i, "float3 n%d_0 = vectorMathVector(%s, %s, %s, %lld);", {"a", "b", "scale"}, op));
      return call(i, "float n%d_1 = vectorMathValue(%s, %s, %lld);", {"a", "b"}, op);
    }
    if (is(n, renderkit::kShaderMixColorNode)) {
      const int k = paramIndex(n, "clamp");
      const bool clampResult = k >= 0 && n.params[k].value.asBool();
      return call(i, clampResult ? "float3 n%d_0 = mixColor(%s, %s, %s, %lld, true);"
                                 : "float3 n%d_0 = mixColor(%s, %s, %s, %lld, false);",
                  {"factor", "a", "b"}, code(n, "blend"));
    }
    if (is(n, renderkit::kShaderColorRampNode)) {
      const int at = layout_.paramAt[i][paramIndex(n, "stops")];
      Result<string> f = input(i, "factor");
      CDCC_TRY(f.status());
      line(format("float4 r%d = colorRamp(b + %d, %s, %lld);", i, at / 4, f->c_str(), (long long)code(n, "interpolation")));
      line(format("float3 n%d_0 = r%d.rgb;", i, i));
      line(format("float n%d_1 = r%d.a;", i, i));
      return Status();
    }
    if (is(n, renderkit::kShaderGeometryNode)) {
      line(format("float3 n%d_0 = i.position + view.origin.xyz;", i));
      line(format("float3 n%d_1 = normalize(i.normal);", i));
      line(format("float3 n%d_2 = i.local;", i));
      return Status();
    }
    if (is(n, renderkit::kShaderNoiseNode)) {
      return noise(i);
    }
    if (is(n, renderkit::kShaderValueNode) || is(n, renderkit::kShaderRgbNode)) {
      const bool rgb = is(n, renderkit::kShaderRgbNode);
      const int at = layout_.paramAt[i][paramIndex(n, rgb ? "color" : "value")];
      line(format(rgb ? "float3 n%d_0 = %s;" : "float n%d_0 = %s;", i, readValues(at, rgb ? 3 : 1).c_str()));
      return Status();
    }
    return refused(format("%s can't be drawn in a shader", describe(n).c_str()));
  }

  /* One line: @p fmt with the node's index, the expressions of @p keys, and @p constant last. */
  Status call(int i, const char *fmt, std::initializer_list<const char *> keys, int64_t constant)
  {
    string args[3];
    int k = 0;
    for (const char *key : keys) {
      Result<string> e = input(i, key);
      CDCC_TRY(e.status());
      args[k++] = *e;
    }
    if (k == 2) {
      line(format(fmt, i, args[0].c_str(), args[1].c_str(), (long long)constant));
    }
    else {
      line(format(fmt, i, args[0].c_str(), args[1].c_str(), args[2].c_str(), (long long)constant));
    }
    return Status();
  }

  Status principled(int i)
  {
    const char *keys[] = {"baseColor", "metallic", "roughness", "emission", "emissionStrength"};
    string text = format("Surface s%d = principled(i.position, i.normal", i);
    for (const char *key : keys) {
      Result<string> e = input(i, key);
      CDCC_TRY(e.status());
      text += string(", ") + *e;
    }
    line(text + ");");
    closures_[i].append({i, string("1.0")});
    return Status();
  }

  /* Unlinked, Vector is the Object Position; a Detail above 15 is drawn as 15. */
  Status noise(int i)
  {
    const FlatNode &n = view_.nodes[i];
    string args[4];
    const char *keys[] = {"vector", "scale", "detail", "roughness"};
    for (int k = 0; k < 4; k++) {
      const FlatInput *in = inputNamed(n, keys[k]);
      if (k == 0 && in != nullptr && in->state == FlatInput::State::Value) {
        args[k] = "i.local";
        continue;
      }
      if (k == 2 && in != nullptr && in->state == FlatInput::State::Value && in->value.asFloat() > 15.0) {
        notes_->append(format("%s's Detail, %g, is more than 15; drew it as 15.", describe(n).c_str(),
                              in->value.asFloat()));
      }
      Result<string> e = input(i, keys[k]);
      CDCC_TRY(e.status());
      args[k] = *e;
    }
    line(format("float4 z%d = noiseTexture(%s, %s, %s, %s);", i, args[0].c_str(), args[1].c_str(), args[2].c_str(),
                args[3].c_str()));
    line(format("float n%d_0 = z%d.w;", i, i));
    line(format("float3 n%d_1 = z%d.rgb;", i, i));
    return Status();
  }

  Status mixShader(int i)
  {
    const FlatNode &n = view_.nodes[i];
    Result<string> f = input(i, "factor");
    CDCC_TRY(f.status());
    Vector<Lobe> a, b;
    CDCC_TRY(closureOf(inputNamed(n, "a"), &a));
    CDCC_TRY(closureOf(inputNamed(n, "b"), &b));
    line(format("float f%d = saturate(%s);", i, f->c_str()));
    /* A's lobes, with B's weight added where B draws the same node; then B's others. */
    for (const Lobe &la : a) {
      string w = format("%s * (1.0 - f%d)", la.weight.c_str(), i);
      for (const Lobe &lb : b) {
        if (lb.principled == la.principled) {
          w += format(" + %s * f%d", lb.weight.c_str(), i);
        }
      }
      addLobe(i, la.principled, w);
    }
    for (const Lobe &lb : b) {
      bool inA = false;
      for (const Lobe &la : a) {
        inA = inA || la.principled == lb.principled;
      }
      if (!inA) {
        addLobe(i, lb.principled, format("%s * f%d", lb.weight.c_str(), i));
      }
    }
    return Status();
  }

  void addLobe(int node, int principled, const string &weight)
  {
    line(format("float w%d_%d = %s;", node, principled, weight.c_str()));
    closures_[node].append({principled, format("w%d_%d", node, principled)});
  }

  Status output(int i)
  {
    Vector<Lobe> lobes;
    CDCC_TRY(closureOf(inputNamed(view_.nodes[i], "surface"), &lobes));
    if (int(lobes.size()) > kMaxLobes) {
      return refused(format("its network draws %d Principled BSDF nodes; at most %d can be drawn", int(lobes.size()),
                            kMaxLobes));
    }
    if (lobes.size() == 0) {
      line("return float4(0.0, 0.0, 0.0, 1.0);");
      return Status();
    }
    if (lobes.size() == 1 && strcmp(lobes[0].weight.c_str(), "1.0") == 0) {
      line(format("return shadeSurface(s%d);", lobes[0].principled));
      return Status();
    }
    /* The sun's shadow taps once for every lobe (C4 §4); the clamp after the sum. */
    line("float sun = sunAt(i.position);");
    line("float3 radiance = float3(0.0);");
    for (const Lobe &l : lobes) {
      line(format("radiance += %s * radianceOf(s%d, sun);", l.weight.c_str(), l.principled));
    }
    line("return finishRadiance(radiance);");
    return Status();
  }

  /* The lobes a closure input draws: none when it's unlinked (black). */
  Status closureOf(const FlatInput *in, Vector<Lobe> *out)
  {
    if (in == nullptr || in->state == FlatInput::State::Nothing) {
      return Status();
    }
    if (in->state != FlatInput::State::Linked || in->chain.size() != 1) {
      return refused(format("a closure input, '%s', is fed by something that isn't a shader", in->key.c_str()));
    }
    const FlatNode &from = view_.nodes[in->node];
    if (!is(from, renderkit::kShaderPrincipledNode) && !is(from, renderkit::kShaderMixNode)) {
      return refused(format("%s gives a closure that can't be drawn", describe(from).c_str()));
    }
    *out = closures_[in->node];
    return Status();
  }

  const FlatInput *inputNamed(const FlatNode &n, const char *key) const
  {
    for (const FlatInput &in : n.inputs) {
      if (strcmp(in.key.c_str(), key) == 0) {
        return &in;
      }
    }
    return nullptr;
  }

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
        return readValues(layout_.inputAt[node][k], componentsOf(reprOf(in.type)));
      case FlatInput::State::RootInterface:
        return castAlong(readValues(layout_.inputAt[node][k], componentsOf(reprOf(in.chain[0]))), in);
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

  const FlatGraph &view_;
  const Layout &layout_;
  Vector<string> *notes_;
  string text_;
  /* Per node of the view: the lobes of its closure output (Principled, Mix Shader). */
  Vector<Vector<Lobe>> closures_;
};

} // namespace

Result<string> emitBody(const FlatGraph &view, const Layout &layout, Vector<string> *notes)
{
  Emitter e(view, layout, notes);
  return e.run();
}

} // namespace forgedcc::render::network::detail
