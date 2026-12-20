/* Each shader node on the GPU against node_reference.cc (C4 N5, docs/plans/2026-12-13-c4-shading-networks.md,
 * "Tests"). A box spanning -1 to 1 is seen from above by an orthographic camera whose view is the top face;
 * the node's output goes into Principled's Emission Color, with a black base color and no lights, so each pixel
 * is that color, clamped to 0 to 1. The tone map is Reinhard at an exposure of 0.25, undone here: every pixel's
 * value, to 1e-3 beyond the readback's rounding (kReadback). */
#include "test_nodes.h"

#include "node_reference.h"
#include "images/writers.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/render/extract/extract.h"
#include "forgedcc/render/images/world_images.h"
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
#include <filesystem>
#include <process.h>
#include <string>
#include <vector>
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
  /* Image Texture nodes (C4b): the files, their folder, warnings that may come, and the box's matrix if it is placed. */
  render::images::ImageFiles files;
  std::string folder;
  std::vector<const char *> allowed;
  bool placed = false;
  render::Mat4d placement;
  render::FrameCounts counts;
  render::extract::ExtractCounts extracted;

  ~Bench()
  {
    cache.reset();
    renderer.reset();
    if (!folder.empty()) {
      std::error_code ec;
      std::filesystem::remove_all(folder, ec);
    }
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
    if (placed) {
      world.objects[0].world = placement;
    }
    files.beginCall();
    renderer->imageTextures().beginCall();
    render::images::DecodeLimits limits;
    render::images::loadWorldImages(files, folder.c_str(), limits, &world, &counts.warnings);
    int unexpected = 0;
    for (const litestl::util::string &w : counts.warnings) {
      bool ok = false;
      for (const char *a : allowed) {
        ok = ok || strstr(w.c_str(), a) != nullptr;
      }
      printf("warning%s: %s\n", ok ? " (expected)" : "", w.c_str());
      unexpected += ok ? 0 : 1;
    }
    extracted = counts;
    CHECK(unexpected == 0 && world.shaders.size() == 1);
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
    this->counts = o.counts;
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
double compare(const Linear &img, double camX, const std::function<V3(V3)> &expected, const char *what,
               double tolerance = kTolerance)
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
  if (!(worst <= tolerance)) {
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

/* ---- Image Texture (C4b stage 2) ---- */

/* A closest read is exact but for the sRGB decode on the GPU; a linear one has the filter's weights, which WebGPU leaves
 * open (8 bits of a texel on some adapters). */
constexpr double kClosest = 2e-3, kLinear = 1.5e-2;

float fromSrgb(uint8_t c)
{
  const float v = float(c) / 255.0f;
  return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

/* An image of @p width × @p height with @p channels, as a PNG in the bench's folder, and as the GPU holds it. */
nref::RefImage writePng(Bench &b, const char *name, int width, int height, int channels, const std::vector<uint8_t> &px,
                        bool srgb)
{
  const imageTests::Bytes bytes = imageTests::png(width, height, channels, px.data());
  FILE *f = fopen((b.folder + "/" + name).c_str(), "wb");
  CHECK(f != nullptr && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  if (f != nullptr) {
    fclose(f);
  }
  nref::RefImage r;
  r.width = width;
  r.height = height;
  for (int i = 0; i < width * height; i++) {
    const uint8_t *p = &px[size_t(i * channels)];
    auto c = [&](int k) { return srgb ? fromSrgb(p[k]) : float(p[k]) / 255.0f; };
    const float a = channels == 4 ? float(p[3]) / 255.0f : 1.0f;
    r.premultiplied = r.premultiplied || (srgb && a < 1.0f);
    r.texels.push_back({c(0), c(1), c(2), a});
  }
  if (r.premultiplied) {
    for (nref::V4 &t : r.texels) {
      t = {t.r * t.a, t.g * t.a, t.b * t.a, t.a};
    }
  }
  return r;
}

/* 4 × 4 texels, each its own color, as a 3-channel PNG. */
std::vector<uint8_t> gridPixels()
{
  std::vector<uint8_t> px;
  for (int row = 0; row < 4; row++) {
    for (int col = 0; col < 4; col++) {
      px.push_back(uint8_t(30 + 60 * col));
      px.push_back(uint8_t(30 + 60 * row));
      px.push_back(uint8_t(220 - 25 * (row + col)));
    }
  }
  return px;
}

bool startImages(Bench &b, const char *test)
{
  namespace fs = std::filesystem;
  std::error_code ec;
  /* Its own folder: the WARP and hardware runs of a case run beside each other. */
  const fs::path dir = fs::temp_directory_path(ec) / (std::string("forgedcc_") + test + "_" + std::to_string(_getpid()));
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  b.folder = dir.string();
  return !ec;
}

BlockHandle openImage(Bench &b, const char *path, const char *name, const char *space = "srgb")
{
  const std::string text = std::string("render.image.open(path='") + path + "' name='" + name + "' colorSpace='" +
                           space + "')";
  checkOk(coredcc::invoke(b.host.context(), text.c_str()).status(), text.c_str());
  return b.named(renderkit::kImageType, name);
}

void setImage(Bench &b, NodeId n, BlockHandle image)
{
  b.set(n, "image", coredcc::detail::pointerTo(*b.host.context().library(), image));
}

V3 rgbOf(nref::V4 c, bool edge)
{
  return edge ? V3{NAN, 0.0f, 0.0f} : V3{c.r, c.g, c.b};
}

/* Every extension and interpolation on the top face, whose own position is (x + 1, y + 1, 2); then Flat, Data, Alpha. */
void testImage(Bench &b)
{
  if (!startImages(b, "image_nodes")) {
    return;
  }
  const nref::RefImage grid = writePng(b, "grid.png", 4, 4, 3, gridPixels(), true);
  const NodeId n = b.add(renderkit::kShaderImageTextureNode);
  setImage(b, n, openImage(b, "grid.png", "Grid"));
  b.link(n, "color", b.principled, "emission");
  Linear img;
  for (int extension = 0; extension < 3; extension++) {
    for (int closest = 0; closest < 2; closest++) {
      b.set(n, "extension", PropValue::ofEnum(extension));
      b.set(n, "interpolation", PropValue::ofEnum(closest));
      char what[64];
      snprintf(what, sizeof(what), "box, extension %d, %s", extension, closest ? "closest" : "linear");
      if (b.frame(0.0, &img)) {
        compare(img, 0.0, [&](V3 w) {
          bool edge = false;
          const nref::V4 c = nref::imageBox(grid, {w.x + 1, w.y + 1, 2}, {0, 0, 1}, 0, extension, closest, true, &edge);
          return rgbOf(c, edge);
        }, what, closest ? kClosest : kLinear);
      }
    }
  }
  /* Flat with the object's position: the same as the top side. */
  b.set(n, "extension", PropValue::ofEnum(0));
  b.set(n, "interpolation", PropValue::ofEnum(1));
  b.set(n, "projection", PropValue::ofEnum(1));
  b.link(b.add(renderkit::kShaderGeometryNode), "objectPosition", n, "vector");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [&](V3 w) {
      bool edge = false;
      return rgbOf(nref::imageRead(grid, w.x + 1, w.y + 1, 0, true, true, &edge), edge);
    }, "flat", kClosest);
  }
  /* The same file as data: its numbers as they are. */
  const nref::RefImage data = writePng(b, "grid.png", 4, 4, 3, gridPixels(), false);
  setImage(b, n, openImage(b, "grid.png", "Numbers", "data"));
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [&](V3 w) {
      bool edge = false;
      return rgbOf(nref::imageRead(data, w.x + 1, w.y + 1, 0, true, true, &edge), edge);
    }, "data", kClosest);
  }
  b.link(n, "alpha", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3) { return splat(1.0f); }, "alpha of an opaque image");
  }
}

/* Each side of a cube from 0 to 1 (Vector Scale 0.5 of its own position), turned up in turn, mirrored, and turned about
 * z: Clip, with an image whose corners differ, so a side the wrong way round or mirrored shows. */
void testImageSides(Bench &b)
{
  if (!startImages(b, "image_sides")) {
    return;
  }
  const std::vector<uint8_t> px = {230, 40, 40, 40, 200, 60, 50, 70, 220, 230, 210, 60};
  const nref::RefImage corners = writePng(b, "corners.png", 2, 2, 3, px, true);
  const NodeId n = b.add(renderkit::kShaderImageTextureNode), s = b.add(renderkit::kShaderVectorMathNode);
  setImage(b, n, openImage(b, "corners.png", "Corners"));
  b.set(n, "extension", PropValue::ofEnum(2));
  b.set(n, "interpolation", PropValue::ofEnum(1));
  b.set(s, "operation", PropValue::ofEnum(4));
  b.literal(s, "scale", PropValue::ofFloat(0.5));
  b.link(b.add(renderkit::kShaderGeometryNode), "objectPosition", s, "a");
  b.link(s, "vector", n, "vector");
  b.link(n, "color", b.principled, "emission");
  using render::double3;
  using render::Mat4d;
  const double pi = 3.14159265358979323846, q = pi / 2;
  struct Turn {
    const char *what;
    Mat4d m;
  };
  const Turn turns[] = {{"+z up", Mat4d()},
                        {"+y up", Mat4d::rotation(double3(1, 0, 0), q)},
                        {"-y up", Mat4d::rotation(double3(1, 0, 0), -q)},
                        {"-x up", Mat4d::rotation(double3(0, 1, 0), q)},
                        {"+x up", Mat4d::rotation(double3(0, 1, 0), -q)},
                        {"-z up", Mat4d::rotation(double3(1, 0, 0), 2 * q)},
                        {"+z up, turned 30 degrees", Mat4d::rotation(double3(0, 0, 1), pi / 6)},
                        {"mirrored", Mat4d::scaling(double3(-1, 1, 1))},
                        {"+x up, mirrored", Mat4d::rotation(double3(0, 1, 0), -q) * Mat4d::scaling(double3(1, -1, 1))}};
  b.placed = true;
  for (const Turn &t : turns) {
    b.placement = t.m * Mat4d::translation(double3(-1, -1, -1));
    /* The matrix is orthogonal: its inverse is its transpose (columns m[0..2], m[4..6], m[8..10]). */
    auto back = [&](V3 w) {
      const double *m = t.m.m;
      return V3{float(m[0] * w.x + m[1] * w.y + m[2] * w.z), float(m[4] * w.x + m[5] * w.y + m[6] * w.z),
                float(m[8] * w.x + m[9] * w.y + m[10] * w.z)};
    };
    Linear img;
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 w) {
        const V3 l = back(w), up = back(V3{0, 0, 1});
        bool edge = false;
        const nref::V4 c = nref::imageBox(corners, {(l.x + 1) * 0.5f, (l.y + 1) * 0.5f, (l.z + 1) * 0.5f}, up, 0, 2,
                                          true, true, &edge);
        return rgbOf(c, edge);
      }, t.what, kClosest);
    }
  }
}

/* Box with a fixed slanted Normal: the three sides' weights at blend 0, 0.5 and 1. */
void testImageBlend(Bench &b)
{
  if (!startImages(b, "image_blend")) {
    return;
  }
  const nref::RefImage grid = writePng(b, "grid.png", 4, 4, 3, gridPixels(), true);
  const NodeId n = b.add(renderkit::kShaderImageTextureNode), rgb = b.add(renderkit::kShaderRgbNode);
  setImage(b, n, openImage(b, "grid.png", "Grid"));
  b.set(rgb, "color", PropValue::ofVec3(0.6, 0.3, 0.75));
  b.link(rgb, "color", n, "normal");
  b.link(n, "color", b.principled, "emission");
  for (float blend : {0.0f, 0.5f, 1.0f}) {
    b.set(n, "blend", PropValue::ofFloat(blend));
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), "blend %g", double(blend));
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 w) {
        bool edge = false;
        return rgbOf(nref::imageBox(grid, {w.x + 1, w.y + 1, 2}, {0.6f, 0.3f, 0.75f}, blend, 0, false, true, &edge),
                     edge);
      }, what, kLinear);
    }
  }
}

/* Magenta with a warning: no image, and a file that isn't there, which is read once it is. */
void testImageMissing(Bench &b)
{
  if (!startImages(b, "image_missing")) {
    return;
  }
  const NodeId n = b.add(renderkit::kShaderImageTextureNode);
  b.link(n, "color", b.principled, "emission");
  const auto magenta = [](V3) { return V3{1.0f, 0.0f, 1.0f}; };
  Linear img;
  b.allowed = {"has no image, so it gives magenta"};
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, magenta, "no image");
  }
  setImage(b, n, openImage(b, "later.png", "Later"));
  b.allowed = {"couldn't be read, so it gives magenta"};
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, magenta, "a file that isn't there");
    CHECK(b.extracted.warnings.size() == 1 && b.counts.imagesUploaded == 0);
  }
  const nref::RefImage grid = writePng(b, "later.png", 4, 4, 3, gridPixels(), true);
  b.allowed.clear();
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [&](V3 w) {
      bool edge = false;
      return rgbOf(nref::imageRead(grid, w.x + 1, w.y + 1, 0, false, true, &edge), edge);
    }, "the file, once it is there", kLinear);
    CHECK(b.counts.imagesUploaded == 1);
  }
}

/* A transparent texel's hidden color doesn't reach its opaque neighbour, and Alpha is the image's. */
void testImageTransparent(Bench &b)
{
  if (!startImages(b, "image_transparent")) {
    return;
  }
  const std::vector<uint8_t> px = {255, 0, 0, 255, 0, 255, 0, 0, 0, 0, 255, 128, 255, 255, 255, 255};
  const nref::RefImage image = writePng(b, "clear.png", 2, 2, 4, px, true);
  CHECK(image.premultiplied);
  const NodeId n = b.add(renderkit::kShaderImageTextureNode);
  setImage(b, n, openImage(b, "clear.png", "Clear"));
  b.link(n, "color", b.principled, "emission");
  Linear img;
  auto read = [&](V3 w) {
    bool edge = false;
    return nref::imageBox(image, {w.x + 1, w.y + 1, 2}, {0, 0, 1}, 0, 0, false, true, &edge);
  };
  if (b.frame(0.0, &img)) {
    /* Not where alpha is small: dividing by it magnifies the filter's rounding. A hidden green would show above it. */
    compare(img, 0.0, [&](V3 w) { return rgbOf(read(w), read(w).a < 0.25f); }, "color under transparency", kLinear);
  }
  b.link(n, "alpha", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [&](V3 w) { return splat(read(w).a); }, "alpha", kLinear);
  }
}

/* Two nodes on one image, mixed; one pointed at another image draws it without compiling; nothing is made again for an
 * unchanged frame, and a changed file is read again. */
void testImageKept(Bench &b)
{
  if (!startImages(b, "image_kept")) {
    return;
  }
  const nref::RefImage grid = writePng(b, "grid.png", 4, 4, 3, gridPixels(), true);
  std::vector<uint8_t> other = gridPixels();
  std::reverse(other.begin(), other.end());
  nref::RefImage second = writePng(b, "other.png", 4, 4, 3, other, true);
  const BlockHandle a = openImage(b, "grid.png", "Grid"), c = openImage(b, "other.png", "Other");
  const NodeId n1 = b.add(renderkit::kShaderImageTextureNode), n2 = b.add(renderkit::kShaderImageTextureNode);
  const NodeId mix = b.add(renderkit::kShaderMixColorNode);
  for (NodeId n : {n1, n2}) {
    setImage(b, n, a);
    b.set(n, "interpolation", PropValue::ofEnum(1));
  }
  b.literal(mix, "factor", PropValue::ofFloat(0.5));
  b.link(n1, "color", mix, "a");
  b.link(n2, "color", mix, "b");
  b.link(mix, "color", b.principled, "emission");
  auto mixed = [&](const nref::RefImage &x, const nref::RefImage &y) {
    return [&x, &y](V3 w) {
      bool edge = false;
      const nref::V4 p = nref::imageRead(x, w.x + 1, w.y + 1, 0, true, true, &edge);
      const nref::V4 q = nref::imageRead(y, w.x + 1, w.y + 1, 0, true, true, &edge);
      return rgbOf({(p.r + q.r) / 2, (p.g + q.g) / 2, (p.b + q.b) / 2, 1}, edge);
    };
  };
  Linear img;
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, mixed(grid, grid), "two nodes on one image", kClosest);
    CHECK(b.counts.imagesUploaded == 1);
  }
  setImage(b, n2, c);
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, mixed(grid, second), "one pointed at another", kClosest);
    CHECK(b.extracted.networksRefilled == 1 && b.extracted.networksCompiled == 0);
    CHECK(b.counts.programsCompiled == 0 && b.counts.imagesUploaded == 1);
  }
  if (b.frame(0.0, &img)) {
    CHECK(b.counts.imagesUploaded == 0 && b.counts.bundlesEncoded == 0 && b.counts.programsCompiled == 0);
  }
  /* A larger file in its place: read again. */
  std::vector<uint8_t> big;
  for (int row = 0; row < 8; row++) {
    for (int col = 0; col < 8; col++) {
      const uint8_t *t = &other[size_t((row / 2 * 4 + col / 2) * 3)];
      big.insert(big.end(), t, t + 3);
    }
  }
  second = writePng(b, "other.png", 8, 8, 3, big, true);
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, mixed(grid, second), "the file changed", kClosest);
    CHECK(b.counts.imagesUploaded == 1);
  }
  /* Calls of other documents let go of both textures; this document's groups still name them, and must not be drawn. */
  for (uint64_t i = 0; i <= render::ImageTextures::kUnusedCalls; i++) {
    b.renderer->imageTextures().beginCall();
  }
  CHECK(b.renderer->imageTextures().count() == 0);
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, mixed(grid, second), "after its textures were let go of", kClosest);
    CHECK(b.counts.imagesUploaded == 2);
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
                        {"nodes_values", testValues},     {"nodes_mix", testMixShader},
                        {"nodes_image", testImage},       {"nodes_image_sides", testImageSides},
                        {"nodes_image_blend", testImageBlend}, {"nodes_image_missing", testImageMissing},
                        {"nodes_image_transparent", testImageTransparent}, {"nodes_image_kept", testImageKept}};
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
