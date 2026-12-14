/* Each shader node on the GPU against node_reference.cc (C4 N5, docs/plans/2026-12-13-c4-shading-networks.md,
 * "Tests"). A box spanning -1 to 1 is seen from above by an orthographic camera whose view is the top face;
 * the node's output goes into Principled's Emission Color, with a black base color and no lights, so each pixel
 * is that color, clamped to 0 to 1. The tone map is Reinhard at an exposure of 0.25, undone here: every pixel's
 * value, to 1e-3 beyond the readback's rounding (kReadback). */
#include "test_nodes.h"

#include "node_reference.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/network/compile.h"
#include "forgedcc/render/renderer.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"
#include "coredcc/scene/commands.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>

using namespace forgedcc;
using coredcc::BlockHandle;
using coredcc::GraphDef;
using coredcc::NodeId;
using coredcc::PropValue;
using coredcc::Status;
using nref::V3;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

bool checkOk(const Status &s, const char *what)
{
  if (!s.ok()) {
    printf("FAILED: %s: %s\n", what, s.toString().c_str());
    failures++;
  }
  return s.ok();
}

constexpr uint32_t kSize = 48;
/* The node's own error, and the readback's: the main pass's half-float target and the tone-mapped half-float
 * image each round to 2^-11 of the value, so a value is read to about 2^-10 of itself. */
constexpr double kTolerance = 1e-3;
constexpr double kReadback = 1.0 / 1024.0;
/* Keeps the tone-mapped values below 0.2, where undoing Reinhard magnifies a rounding by at most 1.25. */
constexpr double kPostExposure = 0.25;

float halfToFloat(uint16_t h)
{
  const uint32_t sign = uint32_t(h >> 15) << 31, exponent = (h >> 10) & 0x1f, mantissa = h & 0x3ff;
  if (exponent == 0) {
    const float v = std::ldexp(float(mantissa), -24);
    return sign ? -v : v;
  }
  if (exponent == 31) {
    return mantissa ? NAN : (sign ? -INFINITY : INFINITY);
  }
  const float v = std::ldexp(float(mantissa | 0x400), int(exponent) - 25);
  return sign ? -v : v;
}

/* The radiance of each pixel, the Reinhard tone map undone. */
struct Linear {
  std::vector<float> rgb;
  float at(uint32_t x, uint32_t y, int c) const
  {
    return rgb[(y * kSize + x) * 3 + c];
  }
};

/* One document with a box and its network, the GPU, the renderer and the document's cache. */
struct Bench {
  gpu::Device dev;
  std::unique_ptr<render::Renderer> renderer;
  std::unique_ptr<render::RenderCache> cache;
  Host host;
  render::extract::Extractor extractor;
  render::RenderWorld world;
  GraphDef *net = nullptr;
  NodeId principled, output;
  bool lit = false;

  ~Bench()
  {
    cache.reset();
    renderer.reset();
  }

  bool start(bool hardware)
  {
    if (!checkOk(gpu::loadLibraries(), "the GPU DLLs") ||
        !checkOk(dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp), "the device"))
    {
      return false;
    }
    renderer = std::make_unique<render::Renderer>(dev);
    if (!checkOk(renderer->init(), "the renderer")) {
      return false;
    }
    cache = std::make_unique<render::RenderCache>(dev);
    coredcc::Context &ctx = host.context();
    if (!checkOk(addBoxAt(host, "box", 2.0, -1.0, -1.0, -1.0), "the box") ||
        !checkOk(coredcc::invoke(ctx, "render.material.new(name='M')").status(), "the material"))
    {
      return false;
    }
    const BlockHandle m = named(renderkit::kMaterialType, "M");
    if (!runWith(renderkit::kAssignMaterialCommand, {{"target", named(coredcc::kObjectType, "box")}, {"material", m}}) ||
        !runWith(renderkit::kNewNetworkCommand, {{"material", m}}))
    {
      return false;
    }
    net = coredcc::graphDefOf(*ctx.library(), renderkit::materialNetwork(*ctx.library(), m));
    net->forEachNode([&](const coredcc::GraphNode &n) {
      (strcmp(n.typeName().c_str(), renderkit::kShaderOutputNode) == 0 ? output : principled) = n.id();
    });
    return checkOk(net->setLiteral(principled, "baseColor", PropValue::ofVec3(0.0, 0.0, 0.0)), "black") &&
           checkOk(net->setLiteral(principled, "emissionStrength", PropValue::ofFloat(1.0)), "strength 1");
  }

  BlockHandle named(const char *type, const char *name)
  {
    BlockHandle found;
    host.context().library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
      found = d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0 ? b : found;
    });
    return found;
  }

  bool runWith(const char *id, std::initializer_list<std::pair<const char *, BlockHandle>> pointers)
  {
    coredcc::Context &ctx = host.context();
    const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(id);
    coredcc::PropertyBag in = def->newInputs();
    for (const auto &[name, b] : pointers) {
      CDCC_CHECK(in.set(name, coredcc::detail::pointerTo(*ctx.library(), b)).ok(), "a pointer input");
    }
    return checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), id);
  }

  NodeId add(const char *type)
  {
    coredcc::Result<NodeId> n = net->addNode(type);
    checkOk(n.status(), type);
    return n.ok() ? *n : NodeId();
  }

  void link(NodeId from, const char *out, NodeId to, const char *in)
  {
    checkOk(net->link({from, out}, {to, in}).status(), in);
  }

  Status unlink(NodeId n, const char *input)
  {
    const coredcc::GraphLink *l = net->node(n)->linkInto(input);
    return l ? net->unlink(l->id) : Status();
  }

  void set(NodeId n, const char *param, const PropValue &v)
  {
    checkOk(net->setParam(n, param, v), param);
  }

  void literal(NodeId n, const char *input, const PropValue &v)
  {
    checkOk(net->setLiteral(n, input, v), input);
  }

  /* The top face from (camX, 0, 5); without lights unless `lit`. */
  bool frame(double camX, Linear *out)
  {
    render::extract::ExtractCounts counts;
    if (!checkOk(extractor.extract(host.context(), &world, &counts), "extracting")) {
      return false;
    }
    for (const litestl::util::string &w : counts.warnings) {
      printf("warning: %s\n", w.c_str());
    }
    CHECK(counts.warnings.size() == 0 && world.shaders.size() == 1);
    world.camera = render::RenderCamera();
    world.camera.projection = render::Projection::Orthographic;
    world.camera.orthoHeight = 2.0;
    world.camera.world = render::Mat4d::translation(render::double3(camX, 0.0, 5.0));
    world.lights = render::RenderLights();
    world.lights.sun.intensity = lit ? 3.0f : 0.0f;
    world.lights.sun.direction = render::float3(-0.3f, -0.4f, -1.0f);
    world.lights.environment.color = lit ? render::float3(0.2f, 0.25f, 0.3f) : render::float3(0.0f, 0.0f, 0.0f);
    render::FrameSettings fs;
    fs.width = fs.height = kSize;
    fs.samples = 1;
    fs.toneMap = render::ToneMap::Reinhard;
    fs.exposure = float(kPostExposure);
    fs.environmentSize = 64;
    fs.specularSize = 32;
    render::FrameOutputs o;
    if (!checkOk(renderer->render(*cache, world, fs, &o), "rendering")) {
      return false;
    }
    for (const litestl::util::string &p : o.problems) {
      printf("problem: %s\n", p.c_str());
    }
    CHECK(o.problems.size() == 0 && o.counts.programsFailed == 0);
    out->rgb.resize(kSize * kSize * 3);
    for (uint32_t i = 0; i < kSize * kSize; i++) {
      for (int c = 0; c < 3; c++) {
        uint16_t h;
        memcpy(&h, &o.toneMapped.data[int(i * 8 + c * 2)], 2);
        const float y = halfToFloat(h);
        out->rgb[i * 3 + c] = float(double(y) / (1.0 - double(y)) / kPostExposure);
      }
    }
    return o.problems.size() == 0;
  }
};

/* Each pixel well inside the top face against @p expected of its world point, clamped to 0 to 1: the largest
 * difference beyond what the readback rounds. A NaN expected skips the pixel (one on a step of a function). */
double compare(const Linear &img, double camX, const std::function<V3(V3)> &expected, const char *what)
{
  double worst = 0.0;
  int at[2] = {0, 0};
  for (uint32_t py = 0; py < kSize; py++) {
    for (uint32_t px = 0; px < kSize; px++) {
      const float x = float(camX - 1.0 + (px + 0.5) * 2.0 / kSize), y = float(1.0 - (py + 0.5) * 2.0 / kSize);
      if (std::fabs(x) > 0.9f || std::fabs(y) > 0.9f) {
        continue;
      }
      const V3 e = expected(V3{x, y, 1.0f});
      for (int c = 0; c < 3 && !std::isnan(e.x); c++) {
        const double want = std::min(std::max(double(e[c]), 0.0), 1.0);
        const double d = std::fabs(double(img.at(px, py, c)) - want) - kReadback * want;
        if (d > worst) {
          worst = d;
          at[0] = int(px);
          at[1] = int(py);
        }
      }
    }
  }
  printf("%s: the largest difference from the reference, beyond the readback's rounding, is %.2e (pixel %d, %d)\n", what, worst, at[0], at[1]);
  if (!(worst <= kTolerance)) {
    printf("FAILED: %s\n", what);
    failures++;
  }
  return worst;
}

V3 splat(float v)
{
  return V3{v, v, v};
}

float mean(V3 p)
{
  return (p.x + p.y + p.z) / 3.0f;
}

void testGeometry(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode);
  b.link(g, "position", b.principled, "emission");
  Linear img;
  /* Position is the world's: the same where the camera moves. */
  for (double camX : {0.0, 0.4}) {
    if (b.frame(camX, &img)) {
      compare(img, camX, [](V3 p) { return p; }, camX == 0.0 ? "position" : "position, camera moved");
    }
  }
  b.link(g, "normal", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3) { return V3{0.0f, 0.0f, 1.0f}; }, "normal");
  }
}

void testMath(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode), m = b.add(renderkit::kShaderMathNode);
  b.link(g, "position", m, "a"); /* a vector into a number: the mean */
  b.literal(m, "b", PropValue::ofFloat(0.7));
  b.link(m, "value", b.principled, "emission");
  for (int op = 0; op < 12; op++) {
    b.set(m, "operation", PropValue::ofEnum(op));
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), "math %d", op);
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [op](V3 p) { return splat(nref::nodeMath(mean(p), 0.7f, op)); }, what);
    }
  }
}

void testVectorMath(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode), v = b.add(renderkit::kShaderVectorMathNode);
  const V3 k{0.3f, -0.2f, 0.5f};
  b.link(g, "position", v, "a");
  b.literal(v, "b", PropValue::ofVec3(0.3, -0.2, 0.5));
  b.literal(v, "scale", PropValue::ofFloat(0.5));
  for (int op = 0; op < 10; op++) {
    const bool value = op == 5 || op == 8 || op == 9;
    b.link(v, value ? "value" : "vector", b.principled, "emission");
    b.set(v, "operation", PropValue::ofEnum(op));
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), "vector math %d", op);
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 p) {
        return value ? splat(nref::vectorMathValue(p, k, op)) : nref::vectorMathVector(p, k, 0.5f, op);
      }, what);
    }
  }
}

void testMixColor(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode), m = b.add(renderkit::kShaderMixColorNode);
  const V3 k{0.2f, 0.9f, 0.4f};
  b.link(g, "position", m, "factor");
  b.link(g, "position", m, "a");
  b.literal(m, "b", PropValue::ofVec3(0.2, 0.9, 0.4));
  b.link(m, "color", b.principled, "emission");
  for (int blend = 0; blend < 9; blend++) {
    const bool clampResult = blend == 8;
    b.set(m, "blend", PropValue::ofEnum(clampResult ? 1 : blend));
    b.set(m, "clamp", PropValue::ofBool(clampResult));
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), clampResult ? "mix color, add clamped" : "mix color %d", blend);
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 p) { return nref::mixColor(mean(p), p, k, clampResult ? 1 : blend, clampResult); },
              what);
    }
  }
}

PropValue stop(double position, double r, double g, double bl, double alpha)
{
  litestl::util::Vector<PropValue::Field> f;
  f.append({"position", PropValue::ofFloat(position)});
  f.append({"color", PropValue::ofVec3(r, g, bl)});
  f.append({"alpha", PropValue::ofFloat(alpha)});
  return PropValue::ofStruct(std::move(f));
}

void testRamp(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode), r = b.add(renderkit::kShaderColorRampNode);
  b.link(g, "position", r, "factor");
  /* Out of order: the compiler sorts them. */
  litestl::util::Vector<PropValue> stops;
  stops.append(stop(0.8, 0.1, 0.9, 0.2, 0.3));
  stops.append(stop(0.1, 1.0, 0.0, 0.0, 1.0));
  stops.append(stop(0.5, 0.2, 0.3, 0.9, 0.6));
  b.set(r, "stops", PropValue::ofList(std::move(stops)));
  const std::vector<nref::RampStop> sorted = {
      {0.1f, {1.0f, 0.0f, 0.0f}, 1.0f}, {0.5f, {0.2f, 0.3f, 0.9f}, 0.6f}, {0.8f, {0.1f, 0.9f, 0.2f}, 0.3f}};
  for (int interpolation = 0; interpolation < 4; interpolation++) {
    const bool alpha = interpolation == 3;
    b.set(r, "interpolation", PropValue::ofEnum(alpha ? 0 : interpolation));
    b.link(r, alpha ? "alpha" : "color", b.principled, "emission");
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), alpha ? "ramp alpha" : "ramp %d", interpolation);
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 p) {
        V3 c;
        float a;
        const float f = mean(p);
        for (const nref::RampStop &st : sorted) {
          if (interpolation == 1 && std::fabs(f - st.position) < 1e-3f) {
            return splat(NAN); /* Constant steps there: the GPU's factor may fall on either side. */
          }
        }
        nref::colorRamp(sorted, f, alpha ? 0 : interpolation, &c, &a);
        return alpha ? splat(a) : c;
      }, what);
    }
  }
}

void testNoise(Bench &b)
{
  const NodeId g = b.add(renderkit::kShaderGeometryNode), n = b.add(renderkit::kShaderNoiseNode);
  b.literal(n, "scale", PropValue::ofFloat(3.0));
  b.literal(n, "detail", PropValue::ofFloat(2.5));
  b.literal(n, "roughness", PropValue::ofFloat(0.6));
  b.link(g, "position", n, "vector");
  Linear img;
  b.link(n, "color", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3 p) {
      float f;
      V3 c;
      nref::noiseTexture(p, 3.0f, 2.5f, 0.6f, &f, &c);
      return c;
    }, "noise color");
  }
  b.link(n, "factor", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3 p) {
      float f;
      V3 c;
      nref::noiseTexture(p, 3.0f, 2.5f, 0.6f, &f, &c);
      return splat(f);
    }, "noise factor");
  }
  /* Unlinked, Vector is the Object Position. */
  Linear linked, unlinked;
  b.link(g, "objectPosition", n, "vector");
  const bool a = b.frame(0.0, &linked);
  checkOk(b.unlink(n, "vector"), "unlinking the vector");
  if (a && b.frame(0.0, &unlinked)) {
    float worst = 0.0f;
    for (size_t i = 0; i < linked.rgb.size(); i++) {
      worst = std::max(worst, std::fabs(linked.rgb[i] - unlinked.rgb[i]));
    }
    printf("noise, Vector unlinked against Object Position linked: largest difference %g\n", double(worst));
    CHECK(worst == 0.0f);
  }
}

void testValues(Bench &b)
{
  const NodeId v = b.add(renderkit::kShaderValueNode), c = b.add(renderkit::kShaderRgbNode);
  b.set(v, "value", PropValue::ofFloat(0.37));
  b.set(c, "color", PropValue::ofVec3(0.1, 0.5, 0.8));
  Linear img;
  b.link(v, "value", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3) { return splat(0.37f); }, "value");
  }
  b.link(c, "color", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3) { return V3{0.1f, 0.5f, 0.8f}; }, "rgb");
  }
}

void testMixShader(Bench &b)
{
  /* A glows (1, 0.2, 0.1); B glows (0.1, 0.3, 1) at half strength. */
  const NodeId q = b.add(renderkit::kShaderPrincipledNode), m = b.add(renderkit::kShaderMixNode);
  b.literal(b.principled, "emission", PropValue::ofVec3(1.0, 0.2, 0.1));
  b.literal(q, "baseColor", PropValue::ofVec3(0.0, 0.0, 0.0));
  b.literal(q, "emission", PropValue::ofVec3(0.1, 0.3, 1.0));
  b.literal(q, "emissionStrength", PropValue::ofFloat(0.5));
  b.link(b.principled, "bsdf", m, "a");
  b.link(q, "bsdf", m, "b");
  b.link(m, "shader", b.output, "surface");
  const V3 a{1.0f, 0.2f, 0.1f}, bb{0.05f, 0.15f, 0.5f};
  for (double f : {0.0, 1.0, 0.5}) {
    b.literal(m, "factor", PropValue::ofFloat(f));
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), "mix shader at %g", f);
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3) {
        const float t = float(f);
        return V3{a.x * (1 - t) + bb.x * t, a.y * (1 - t) + bb.y * t, a.z * (1 - t) + bb.z * t};
      }, what);
    }
  }
  /* Lit: factor 0 draws exactly what A alone draws. */
  b.lit = true;
  b.literal(b.principled, "baseColor", PropValue::ofVec3(0.7, 0.4, 0.2));
  b.literal(b.principled, "roughness", PropValue::ofFloat(0.3));
  b.literal(m, "factor", PropValue::ofFloat(0.0));
  Linear mixed, alone;
  const bool ok = b.frame(0.0, &mixed);
  b.link(b.principled, "bsdf", b.output, "surface");
  if (ok && b.frame(0.0, &alone)) {
    float worst = 0.0f;
    for (size_t i = 0; i < mixed.rgb.size(); i++) {
      worst = std::max(worst, std::fabs(mixed.rgb[i] - alone.rgb[i]));
    }
    printf("lit, mix at 0 against A alone: largest difference %g\n", double(worst));
    CHECK(worst == 0.0f);
  }
}

} // namespace

int runNodeCase(const char *which, bool hardware)
{
  struct Case {
    const char *name;
    void (*fn)(Bench &);
  };
  const Case cases[] = {{"nodes_geometry", testGeometry}, {"nodes_math", testMath},
                        {"nodes_vector", testVectorMath}, {"nodes_mixcolor", testMixColor},
                        {"nodes_ramp", testRamp},         {"nodes_noise", testNoise},
                        {"nodes_values", testValues},     {"nodes_mix", testMixShader}};
  for (const Case &c : cases) {
    if (strcmp(c.name, which) == 0) {
      Bench b;
      if (b.start(hardware)) {
        c.fn(b);
      }
      return failures;
    }
  }
  return -1;
}
