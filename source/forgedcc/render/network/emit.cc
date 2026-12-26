/* The body of a compiled network's `litAt` (C4 §4, §5). Nodes come in the view's order, each after what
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

/* Whether Principled node @p n scatters: its Subsurface linked, fed by the root's interface, or set above 0. */
bool principledScatters(const FlatNode &n)
{
  for (const FlatInput &in : n.inputs) {
    if (strcmp(in.key.c_str(), "subsurface") != 0) {
      continue;
    }
    if (in.state == FlatInput::State::Value) {
      switch (in.value.type()) {
      case coredcc::GraphValue::Type::Float:
        return in.value.asFloat() > 0.0;
      case coredcc::GraphValue::Type::Int:
        return in.value.asInt() > 0;
      default:
        return false;
      }
    }
    return in.state == FlatInput::State::Linked || in.state == FlatInput::State::RootInterface;
  }
  return false;
}

class Emitter {
public:
  Emitter(const FlatGraph &view, const Layout &layout, const Vector<NetworkImage> &images)
      : view_(view), layout_(layout), images_(images)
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
    if (is(n, renderkit::kShaderUvMapNode)) {
      line(format("float3 n%d_0 = float3(uv%d, 0.0);", i, layout_.uvAt[i]));
      return Status();
    }
    if (is(n, renderkit::kShaderNoiseNode)) {
      return noise(i);
    }
    if (is(n, renderkit::kShaderImageTextureNode)) {
      return image(i);
    }
    if (is(n, renderkit::kShaderNormalMapNode)) {
      return normalMap(i);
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
    const char *keys[] = {"baseColor", "metallic",   "roughness",        "emission",
                          "emissionStrength", "subsurface", "subsurfaceRadius", "subsurfaceScale"};
    string text = format("Surface s%d = principled(i.position, i.normal", i);
    /* A surface that doesn't scatter has the literal 0, so its program gives scatter_light nothing to draw. */
    const bool scatters = principledScatters(view_.nodes[i]);
    for (const char *key : keys) {
      if (!scatters && strcmp(key, "subsurface") == 0) {
        text += ", 0.0";
        continue;
      }
      Result<string> e = input(i, key);
      CDCC_TRY(e.status());
      text += string(", ") + *e;
    }
    line(text + ");");
    if (normalLinked(view_.nodes[i])) {
      Result<string> e = input(i, "normal");
      CDCC_TRY(e.status());
      line(format("s%d = bentTo(s%d, %s);", i, i, e->c_str()));
    }
    closures_[i].append({i, string("1.0")});
    return Status();
  }

  /* Unlinked, Vector is the Object Position. A Detail above 15 is drawn as 15 (its note is layOut's). */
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

  /* Its Vector and Normal, the derivatives of Vector right after it is worked out (litAt is straight-line code), and
   * the image read with them (nodes.slang). Without an image, magenta; layOut says why. */
  Status image(int i)
  {
    const FlatNode &n = view_.nodes[i];
    const int binding = layout_.imageAt[i];
    if (binding < 0) {
      line(format("float3 n%d_0 = float3(1.0, 0.0, 1.0);", i));
      line(format("float n%d_1 = 1.0;", i));
      return Status();
    }
    const bool box = code(n, "projection") == 0;
    const FlatInput *vector = inputNamed(n, "vector");
    string v = "i.local";
    if (vector != nullptr && vector->state != FlatInput::State::Value) {
      Result<string> e = input(i, "vector");
      CDCC_TRY(e.status());
      v = *e;
    }
    else if (!box) {
      v = format("float3(uv%d, 0.0)", layout_.imageUvAt[i]); /* the active set (layOut) */
    }
    line(format("float3 v%d = %s;", i, v.c_str()));
    line(format("float3 dx%d = ddx(v%d);", i, i));
    line(format("float3 dy%d = ddy(v%d);", i, i));
    const int64_t extension = code(n, "extension");
    const char *sampler = samplerOf(n);
    const string flags = readValues(int(images_[binding].flagsAt), 2);
    if (box) {
      Result<string> nn = boxNormal(i);
      CDCC_TRY(nn.status());
      Result<string> blend = paramValue(i, "blend");
      CDCC_TRY(blend.status());
      line(format("float4 t%d = imageBox(image%d, %s, v%d, %s, dx%d, dy%d, %s, %lld, %s);", i, binding,
                  sampler, i, nn->c_str(), i, i, blend->c_str(), (long long)extension, flags.c_str()));
    }
    else {
      line(format("float4 t%d = imageFlat(image%d, %s, v%d.xy, dx%d.xy, dy%d.xy, %lld, %s);", i, binding,
                  sampler, i, i, i, (long long)extension, flags.c_str()));
    }
    line(format("float3 n%d_0 = t%d.rgb;", i, i));
    line(format("float n%d_1 = t%d.a;", i, i));
    return Status();
  }

  /* For Box: the normal that picks the sides of Image Texture node @p i. */
  Result<string> boxNormal(int i)
  {
    const FlatInput *normal = inputNamed(view_.nodes[i], "normal");
    if (normal != nullptr && normal->state != FlatInput::State::Value) {
      return input(i, "normal");
    }
    return string("objectNormal(i)");
  }

  const char *samplerOf(const FlatNode &image)
  {
    return kSamplers[(code(image, "extension") == 0 ? 0 : 2) + (code(image, "interpolation") == 1 ? 1 : 0)];
  }

  /* The surface's own normal leant by the map (relief.slang), along the directions of the first image behind Color
   * (relief.cc). Without an image there, or with one missing, the own normal; layOut says why. */
  Status normalMap(int i)
  {
    const FlatNode &n = view_.nodes[i];
    const Relief &relief = layout_.reliefAt[i];
    /* 1, or 0 while one of the images can't be read. */
    string there;
    for (int image : relief.images) {
      if (layout_.imageAt[image] < 0) {
        there = string();
        break;
      }
      there += string(there.size() == 0 ? "" : " * ") + readValues(int(images_[layout_.imageAt[image]].flagsAt), 1);
    }
    if (there.size() == 0) {
      line(format("float3 n%d_0 = normalize(i.normal);", i));
      return Status();
    }
    if (!derived_) {
      derived_ = true;
      line("float3 px = ddx(i.position);");
      line("float3 py = ddy(i.position);");
    }
    Result<string> strength = input(i, "strength");
    CDCC_TRY(strength.status());
    const string last = format("i.normal, px, py, %s, %s", strength->c_str(), code(n, "convention") == 1 ? "true" : "false");
    const int at = relief.images[0];
    const FlatNode &image = view_.nodes[at];
    const long long extension = (long long)code(image, "extension");
    Result<string> color = input(i, "color");
    CDCC_TRY(color.status());
    if (code(image, "projection") != 0) {
      line(format("float3 n%d_0 = normalMapFlat(%s, %s, v%d.xy, dx%d.xy, dy%d.xy, %lld, %s);", i, color->c_str(),
                  there.c_str(), at, at, at, extension, last.c_str()));
      return Status();
    }
    Result<string> nn = boxNormal(at);
    CDCC_TRY(nn.status());
    Result<string> blend = paramValue(at, "blend");
    CDCC_TRY(blend.status());
    if (relief.direct) {
      const int binding = layout_.imageAt[at];
      line(format("float3 n%d_0 = normalMapBox(image%d, %s, v%d, %s, dx%d, dy%d, %s, %lld, %s, %s);", i, binding,
                  samplerOf(image), at, nn->c_str(), at, at, blend->c_str(), extension,
                  readValues(int(images_[binding].flagsAt), 2).c_str(), last.c_str()));
      return Status();
    }
    line(format("float3 n%d_0 = normalMapBoxColor(%s, %s, v%d, %s, dx%d, dy%d, %s, %lld, %s);", i, color->c_str(),
                there.c_str(), at, nn->c_str(), at, at, blend->c_str(), extension, last.c_str()));
    return Status();
  }

  Result<string> paramValue(int i, const char *name)
  {
    const FlatNode &n = view_.nodes[i];
    const int k = paramIndex(n, name);
    if (k < 0 || layout_.paramAt[i][k] < 0) {
      return refused(format("%s has no value '%s'", describe(n).c_str(), name));
    }
    return readValues(layout_.paramAt[i][k], 1);
  }

  static constexpr const char *kSamplers[4] = {"imageRepeat", "imageRepeatClosest", "imageClamp", "imageClampClosest"};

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
      line("return noLight();");
      return Status();
    }
    /* What reaches the point (the sun's shadow taps, AO) once for every lobe (C4 §4); the clamp is the entry point's. */
    line("Reaching r = reachingAt(i, shading);");
    if (lobes.size() == 1 && strcmp(lobes[0].weight.c_str(), "1.0") == 0) {
      line(format("return litBy(s%d, r, shading);", lobes[0].principled));
      return Status();
    }
    line("Lit sum = noLight();");
    for (const Lobe &l : lobes) {
      line(format("sum = addLit(sum, %s, litBy(s%d, r, shading));", l.weight.c_str(), l.principled));
    }
    line("return sum;");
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
  const Vector<NetworkImage> &images_;
  string text_;
  /* Whether the position's derivatives, `px` and `py`, are in the text. */
  bool derived_ = false;
  /* Per node of the view: the lobes of its closure output (Principled, Mix Shader). */
  Vector<Vector<Lobe>> closures_;
};

} // namespace

bool viewScatters(const FlatGraph &view)
{
  for (const FlatNode &n : view.nodes) {
    if (is(n, renderkit::kShaderPrincipledNode) && principledScatters(n)) {
      return true;
    }
  }
  return false;
}

Result<string> emitBody(const FlatGraph &view, const Layout &layout, const Vector<NetworkImage> &images)
{
  Emitter e(view, layout, images);
  return e.run();
}

} // namespace forgedcc::render::network::detail
