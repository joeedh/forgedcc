/* Shading networks drawn (C4 N4, docs/plans/2026-12-13-c4-shading-networks.md, "Tests").
 *
 *   forgedcc_network_tests <case> [warp|hardware]
 *
 * Cases:
 * - compile: no GPU. A material's network as the extractor gives it to the renderer: its program and values, a
 *   network shared by two materials compiled once, and each fallback with its warning.
 * - kept: no GPU. A network kept between extracts (N7): unchanged or a node moved, it is neither flattened nor
 *   compiled; a value gives new values for the same text; a link gives new text.
 * - equal: a material and its network (newNetwork) draw the same pixels, with emission at an EV100 other than 15.
 * - soft: the same with a panel's soft shadow (stage 6c).
 * - clamped: a network's out-of-range values draw as the fixed material's clamped ones.
 * - casts: a color into Metallic and a number into Base Color, through the root's interface, converted on the GPU.
 * - group: Principled inside a node group, its Roughness set on the group node.
 * - black: an Output with nothing linked draws black.
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "test_nodes.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/extract/extract.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/node_type.h"
#include "coredcc/graph/provider.h"
#include "coredcc/graph/socket_type.h"
#include "coredcc/scene/commands.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace forgedcc;
using coredcc::BlockHandle;
using coredcc::GraphDef;
using coredcc::NodeId;
using coredcc::PropValue;
using coredcc::SocketSide;
using coredcc::Status;
using litestl::util::Vector;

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

bool run(Host &h, const char *invocation)
{
  return checkOk(coredcc::invoke(h.context(), invocation).status(), invocation);
}

BlockHandle named(Host &h, const char *type, const char *name)
{
  const coredcc::Library &lib = *h.context().library();
  BlockHandle found;
  lib.forEach([&](BlockHandle b, const coredcc::Datablock &d) {
    if (d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0) {
      found = b;
    }
  });
  return found;
}

bool runWith(Host &h, const char *id, std::initializer_list<std::pair<const char *, BlockHandle>> pointers)
{
  coredcc::Context &ctx = h.context();
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(id);
  coredcc::PropertyBag in = def->newInputs();
  for (const auto &[name, b] : pointers) {
    CDCC_CHECK(in.set(name, coredcc::detail::pointerTo(*ctx.library(), b)).ok(), "a pointer input");
  }
  return checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), id);
}

/* A box named @p box with material @p material, made by @p invocation (a render.material.new). */
bool boxWith(Host &h, const char *box, double x, const char *invocation, const char *material)
{
  return checkOk(addBoxAt(h, box, 1.0, x, 0.0, 0.0), "a box") && run(h, invocation) &&
         runWith(h, renderkit::kAssignMaterialCommand,
                 {{"target", named(h, coredcc::kObjectType, box)},
                  {"material", named(h, renderkit::kMaterialType, material)}});
}

/* Gives @p material a network (render.material.newNetwork) and returns it. */
GraphDef *newNetwork(Host &h, const char *material)
{
  const BlockHandle m = named(h, renderkit::kMaterialType, material);
  if (!runWith(h, renderkit::kNewNetworkCommand, {{"material", m}})) {
    return nullptr;
  }
  return coredcc::graphDefOf(*h.context().library(), renderkit::materialNetwork(*h.context().library(), m));
}

NodeId nodeOf(const GraphDef &d, const char *type)
{
  NodeId found;
  d.forEachNode([&](const coredcc::GraphNode &n) {
    found = found.isNull() && strcmp(n.typeName().c_str(), type) == 0 ? n.id() : found;
  });
  return found;
}

RenderSettings framed(int w, int h)
{
  RenderSettings s;
  s.width = w;
  s.height = h;
  return s;
}

int channel(double rgba, int c)
{
  return int((uint32_t(rgba) >> (8 * c)) & 0xff);
}

void printWarnings(const char *what, const RenderResult &r)
{
  for (int i = 0; i < r.warningCount(); i++) {
    printf("%s: warning: %s\n", what, r.warning(i).c_str());
  }
}

int largestDifference(const RenderResult &a, const RenderResult &b)
{
  int worst = 0;
  for (int y = 0; y < a.height; y++) {
    for (int x = 0; x < a.width; x++) {
      for (int c = 0; c < 3; c++) {
        worst = std::max(worst, std::abs(channel(a.colorAt(x, y), c) - channel(b.colorAt(x, y), c)));
      }
    }
  }
  return worst;
}

/* Renders @p net (a network document) and @p fixed (the same scene drawn by its materials' values) and returns the
 * largest difference, or -1 when either fails or the network wasn't drawn by its program. */
int compare(Host &net, Host &fixed, const RenderSettings &s)
{
  RenderResult a = renderDocument(net, s);
  RenderResult b = renderDocument(fixed, s);
  printWarnings("network", a);
  printWarnings("fixed", b);
  if (!checkOk(a.status, "rendering the network") || !checkOk(b.status, "rendering the fixed material")) {
    return -1;
  }
  CHECK(a.warningCount() == 0 && a.programsFailed == 0 && a.programsPending == 0);
  const int worst = largestDifference(a, b);
  printf("the largest difference from the fixed material is %d of 255\n", worst);
  return worst;
}

/* ---- compile ---- */

struct Extracted {
  render::RenderWorld world;
  render::extract::ExtractCounts counts;
};

bool extractInto(Host &h, render::extract::Extractor &x, Extracted *out)
{
  const bool ok = checkOk(x.extract(h.context(), &out->world, &out->counts), "extracting");
  for (const litestl::util::string &w : out->counts.warnings) {
    printf("warning: %s\n", w.c_str());
  }
  return ok;
}

bool warned(const Extracted &e, const char *text)
{
  for (const litestl::util::string &w : e.counts.warnings) {
    if (strstr(w.c_str(), text) != nullptr) {
      return true;
    }
  }
  return false;
}

void testCompile()
{
  Host h;
  if (!boxWith(h, "a", 0.0, "render.material.new(name='Red' baseColor=(1.0, 0.0, 0.0) roughness=0.25)", "Red") ||
      !boxWith(h, "b", 3.0, "render.material.new(name='Blue' baseColor=(0.0, 0.0, 1.0))", "Blue"))
  {
    return;
  }
  GraphDef *d = newNetwork(h, "Red");
  if (d == nullptr) {
    return;
  }
  render::extract::Extractor x;
  Extracted e;
  if (!extractInto(h, x, &e)) {
    return;
  }
  /* Red's network: one program; Base Color, Metallic and Roughness first in its values; Blue has none. */
  CHECK(e.world.shaders.size() == 1 && e.world.objects[0].material.shader == 0);
  CHECK(e.world.objects[1].material.shader == -1 && e.counts.warnings.size() == 0);
  if (e.world.shaders.size() == 1) {
    const render::RenderShader &sh = e.world.shaders[0];
    printf("%s", sh.source.c_str());
    CHECK(sh.values.size() % 4 == 0 && sh.values.size() >= 12);
    CHECK(sh.values[0] == 1.0f && sh.values[1] == 0.0f && sh.values[2] == 0.0f && sh.values[4] == 0.25f);
    CHECK(strstr(sh.source.c_str(), "principled(i.position") && strstr(sh.source.c_str(), "litBy(s"));
    CHECK(e.world.validate().ok());
  }

  /* Blue shares Red's network: still one program. */
  const BlockHandle net = renderkit::materialNetwork(*h.context().library(), named(h, renderkit::kMaterialType, "Red"));
  checkOk(coredcc::setValueUndo(h.context(), "materials[\"Blue\"].network",
                                coredcc::detail::pointerTo(*h.context().library(), net)),
          "Blue on Red's network");
  if (!extractInto(h, x, &e)) {
    return;
  }
  CHECK(e.world.shaders.size() == 1 && e.world.objects[1].material.shader == 0);

  /* Two active outputs: the first added draws, and both materials say so. */
  const NodeId first = nodeOf(*d, renderkit::kShaderOutputNode);
  coredcc::Result<NodeId> second = d->addNode(renderkit::kShaderOutputNode);
  checkOk(second.status(), "a second output");
  checkOk(d->setParam(*second, "isActive", PropValue::ofBool(true)), "making it active");
  if (!extractInto(h, x, &e)) {
    return;
  }
  CHECK(e.world.objects[0].material.shader == 0 && warned(e, "2 of its network's outputs are active"));
  CHECK(e.counts.warnings.size() == 2);
  /* The second, active alone: it has nothing linked, so the program draws black. */
  checkOk(d->setParam(first, "isActive", PropValue::ofBool(false)), "first inactive");
  if (!extractInto(h, x, &e)) {
    return;
  }
  CHECK(e.counts.warnings.size() == 0 && e.world.shaders.size() == 1 &&
        strstr(e.world.shaders[0].source.c_str(), "return noLight();"));
  checkOk(d->removeNode(*second), "removing the second output");

  /* A chain of 20 Mix Shaders, each mixing the last with P or Q in turn: two lobes, not 2^20. */
  const NodeId p = nodeOf(*d, renderkit::kShaderPrincipledNode);
  coredcc::Result<NodeId> q = d->addNode(renderkit::kShaderPrincipledNode);
  checkOk(q.status(), "a second principled");
  NodeId last = p;
  const char *lastKey = "bsdf";
  Vector<NodeId> added;
  for (int k = 0; k < 20; k++) {
    coredcc::Result<NodeId> m = d->addNode(renderkit::kShaderMixNode);
    checkOk(m.status(), "a mix");
    checkOk(d->link({last, lastKey}, {*m, "a"}).status(), "the chain");
    checkOk(d->link({k % 2 ? p : *q, "bsdf"}, {*m, "b"}).status(), "a side");
    last = *m;
    lastKey = "shader";
    added.append(*m);
  }
  checkOk(d->link({last, "shader"}, {first, "surface"}).status(), "the chain's end");
  if (!extractInto(h, x, &e)) {
    return;
  }
  CHECK(e.world.shaders.size() == 1 && e.counts.warnings.size() == 0);
  if (e.world.shaders.size() == 1) {
    int lobes = 0;
    for (const char *t = e.world.shaders[0].source.c_str(); (t = strstr(t, "litBy(")) != nullptr; t++) {
      lobes++;
    }
    printf("20 mixes of two Principled nodes: %d lobes, %d bytes of source\n", lobes,
           int(e.world.shaders[0].source.size()));
    CHECK(lobes == 2);
  }

  /* Nine Principled nodes in a tree of mixes: more than 8 lobes, so the material's own values. */
  for (NodeId m : added) {
    checkOk(d->removeNode(m), "removing a mix");
  }
  Vector<NodeId> sides;
  sides.append(p);
  sides.append(*q);
  for (int k = 0; k < 7; k++) {
    coredcc::Result<NodeId> more = d->addNode(renderkit::kShaderPrincipledNode);
    checkOk(more.status(), "another principled");
    sides.append(*more);
  }
  NodeId tree = sides[0];
  const char *treeKey = "bsdf";
  for (int k = 1; k < int(sides.size()); k++) {
    coredcc::Result<NodeId> m = d->addNode(renderkit::kShaderMixNode);
    checkOk(d->link({tree, treeKey}, {*m, "a"}).status(), "the tree");
    checkOk(d->link({sides[k], "bsdf"}, {*m, "b"}).status(), "a leaf");
    tree = *m;
    treeKey = "shader";
  }
  checkOk(d->link({tree, "shader"}, {first, "surface"}).status(), "the tree's root");
  if (!extractInto(h, x, &e)) {
    return;
  }
  CHECK(e.world.shaders.size() == 0 && e.world.objects[0].material.shader == -1);
  CHECK(warned(e, "draws 9 Principled BSDF nodes; at most 8 can be drawn; drew its own values."));
  CHECK(e.world.objects[0].material.baseColor[0] == 1.0f);

  /* No output at all. */
  checkOk(d->removeNode(first), "removing the output");
  if (!extractInto(h, x, &e)) {
    return;
  }
  CHECK(e.world.objects[0].material.shader == -1 && warned(e, "its network has no Material Output node"));

  /* A graph of another kind. */
  if (!run(h, "core.graph.new(name='Plain')")) {
    return;
  }
  checkOk(coredcc::setValueUndo(h.context(), "materials[\"Blue\"].network",
                                coredcc::detail::pointerTo(*h.context().library(),
                                                           named(h, coredcc::kGraphDefType, "Plain"))),
          "Blue on a plain graph");
  if (!extractInto(h, x, &e)) {
    return;
  }
  CHECK(e.world.objects[1].material.shader == -1 && warned(e, "Material 'Blue': its network isn't a shading network"));
}

/* ---- kept between extracts (N7) ---- */

bool sameFloats(const Vector<float> &a, const Vector<float> &b)
{
  bool same = a.size() == b.size();
  for (int i = 0; same && i < int(a.size()); i++) {
    same = a[i] == b[i];
  }
  return same;
}

/* Extracts @p h and checks what its one network cost: 'k'ept, 'r'efilled or 'c'ompiled. */
bool extractedAs(Host &h, render::extract::Extractor &x, Extracted *e, char expected, int line)
{
  *e = Extracted();
  if (!extractInto(h, x, e)) {
    return false;
  }
  const render::extract::ExtractCounts &c = e->counts;
  const char got = c.networksKept == 1 ? 'k' : c.networksRefilled == 1 ? 'r' : c.networksCompiled == 1 ? 'c' : '?';
  const bool one = c.networksKept + c.networksRefilled + c.networksCompiled == 1;
  check(one && got == expected, "the network was kept, refilled or compiled as expected", line);
  if (!one || got != expected) {
    printf("  expected '%c', got kept %u, refilled %u, compiled %u\n", expected, c.networksKept, c.networksRefilled,
           c.networksCompiled);
  }
  return e->world.shaders.size() == 1;
}
#define EXTRACTED_AS(e, expected) extractedAs(h, x, &(e), (expected), __LINE__)

void testKept()
{
  Host h;
  if (!boxWith(h, "a", 0.0, "render.material.new(name='Red' baseColor=(1.0, 0.0, 0.0))", "Red")) {
    return;
  }
  GraphDef *d = newNetwork(h, "Red");
  if (d == nullptr) {
    return;
  }
  const NodeId p = nodeOf(*d, renderkit::kShaderPrincipledNode);
  render::extract::Extractor x;
  Extracted e0, e;
  if (!EXTRACTED_AS(e0, 'c')) {
    return;
  }
  const litestl::util::string source = e0.world.shaders[0].source;

  /* Nothing changed: neither flattened nor compiled, and the same text and values. */
  if (EXTRACTED_AS(e, 'k')) {
    CHECK(e.world.shaders[0].source == source && sameFloats(e.world.shaders[0].values, e0.world.shaders[0].values));
  }
  /* A value: flattened again to the same structure, so the same text with new values. */
  checkOk(d->setLiteral(p, "baseColor", PropValue::ofVec3(0.0, 0.5, 0.0)), "a green base color");
  if (EXTRACTED_AS(e, 'r')) {
    CHECK(e.world.shaders[0].source == source);
    CHECK(e.world.shaders[0].values[0] == 0.0f && e.world.shaders[0].values[1] == 0.5f);
  }
  /* A node moved isn't a change to the network's content: kept. */
  checkOk(d->setPosition(p, 40.0, 10.0), "moving a node");
  if (EXTRACTED_AS(e, 'k')) {
    CHECK(e.world.shaders[0].source == source && e.world.shaders[0].values[1] == 0.5f);
  }

  /* A Value node into Roughness is structure; then its value is a value again. */
  coredcc::Result<NodeId> v = d->addNode(renderkit::kShaderValueNode);
  checkOk(v.status(), "a Value node");
  checkOk(d->link({*v, "value"}, {p, "roughness"}).status(), "into Roughness");
  if (EXTRACTED_AS(e, 'c')) {
    CHECK(e.world.shaders[0].source != source);
  }
  const litestl::util::string linked = e.world.shaders[0].source;
  const Vector<float> before = e.world.shaders[0].values;
  checkOk(d->setParam(*v, "value", PropValue::ofFloat(0.125)), "the Value's value");
  if (EXTRACTED_AS(e, 'r')) {
    CHECK(e.world.shaders[0].source == linked && !sameFloats(e.world.shaders[0].values, before));
    bool found = false;
    for (float f : e.world.shaders[0].values) {
      found = found || f == 0.125f;
    }
    CHECK(found);
  }

  /* A Noise into Base Color is structure; its Detail is a value. */
  coredcc::Result<NodeId> noise = d->addNode(renderkit::kShaderNoiseNode);
  checkOk(noise.status(), "a Noise node");
  checkOk(d->link({*noise, "color"}, {p, "baseColor"}).status(), "into Base Color");
  if (!EXTRACTED_AS(e, 'c')) {
    return;
  }
  const litestl::util::string noisy = e.world.shaders[0].source;
  checkOk(d->setLiteral(*noise, "detail", PropValue::ofFloat(4.0)), "Detail 4");
  if (EXTRACTED_AS(e, 'r')) {
    CHECK(e.counts.warnings.size() == 0 && e.world.shaders[0].source == noisy);
  }

  /* A network refused (no output) is compiled again each extract, and drawn once fixed. */
  checkOk(d->removeNode(nodeOf(*d, renderkit::kShaderOutputNode)), "removing the output");
  EXTRACTED_AS(e, 'c');
  CHECK(e.world.objects[0].material.shader == -1 && warned(e, "no Material Output node"));
  coredcc::Result<NodeId> out = d->addNode(renderkit::kShaderOutputNode);
  checkOk(out.status(), "a new output");
  checkOk(d->link({p, "bsdf"}, {*out, "surface"}).status(), "linked");
  if (EXTRACTED_AS(e, 'c')) {
    CHECK(e.world.shaders[0].source == noisy && e.world.objects[0].material.shader == 0);
  }

  /* An Image Texture without an image is drawn magenta, with a note, and reads no texture (C4b stage 2). */
  coredcc::Result<NodeId> image = d->addNode(renderkit::kShaderImageTextureNode);
  checkOk(image.status(), "an Image Texture node");
  checkOk(d->link({*image, "color"}, {p, "baseColor"}).status(), "its color into Base Color");
  EXTRACTED_AS(e, 'c');
  CHECK(e.world.objects[0].material.shader == 0 && warned(e, "has no image, so it gives magenta"));
  CHECK(e.world.shaders[0].images.size() == 0 && strstr(e.world.shaders[0].source.c_str(), "image0") == nullptr);
  checkOk(d->removeNode(*image), "removing it");
  if (EXTRACTED_AS(e, 'c')) {
    CHECK(e.world.objects[0].material.shader == 0 && e.counts.warnings.size() == 0);
  }
  /* At most 8 nodes with an image (group 3's textures): 9 in a chain are refused, 8 are drawn. */
  coredcc::Context &ctx = h.context();
  if (checkOk(coredcc::invoke(ctx, "render.image.open(path='chain.png' name='Chain')").status(), "an image")) {
    BlockHandle chain;
    ctx.library()->forEach([&](BlockHandle h, const coredcc::Datablock &blk) {
      chain = blk.type() == coredcc::TypeId::of(renderkit::kImageType) ? h : chain;
    });
    NodeId first, last;
    for (int k = 0; k < 9; k++) {
      coredcc::Result<NodeId> node = d->addNode(renderkit::kShaderImageTextureNode);
      checkOk(node.status(), "an image node");
      checkOk(d->setParam(*node, "image", coredcc::detail::pointerTo(*ctx.library(), chain)), "its image");
      if (!last.isNull()) {
        checkOk(d->link({last, "color"}, {*node, "vector"}).status(), "chained");
      }
      first = first.isNull() ? *node : first;
      last = *node;
    }
    checkOk(d->link({last, "color"}, {p, "baseColor"}).status(), "the last into Base Color");
    EXTRACTED_AS(e, 'c');
    CHECK(e.world.objects[0].material.shader == -1 && warned(e, "more than 8 Image Texture nodes"));
    checkOk(d->removeNode(first), "removing the first");
    if (EXTRACTED_AS(e, 'c')) {
      CHECK(e.world.objects[0].material.shader == 0 && e.world.shaders[0].images.size() == 8);
    }
  }
}

/* ---- on the GPU ---- */

void testEqual()
{
  /* Emission of 1.2 · 2^14 nits at EV100 15 is 0.5 after exposure, which the GPU applies to both. */
  const char *red = "render.material.new(name='M' baseColor=(0.9, 0.3, 0.1) metallic=0.3 roughness=0.35 "
                    "emission=(0.2, 0.6, 1.0) emissionStrength=19660.8)";
  Host net, fixed;
  if (!boxWith(net, "box", 0.0, red, "M") || !boxWith(fixed, "box", 0.0, red, "M") || newNetwork(net, "M") == nullptr) {
    return;
  }
  CHECK(compare(net, fixed, framed(96, 96)) == 0);
}

/* Soft shadows use an entry point of their own (stage 6c): a network's is the fixed material's. */
void testSoft()
{
  const char *red = "render.material.new(name='M' baseColor=(0.9, 0.3, 0.1) metallic=0.3 roughness=0.35)";
  const char *lamp = "render.light.newObject(name='Lamp' kind='area' location=(0.5, -0.5, 4.0))";
  Host net, fixed;
  for (Host *h : {&net, &fixed}) {
    if (!boxWith(*h, "box", 0.0, red, "M") || !checkOk(coredcc::invoke(h->context(), lamp).status(), lamp) ||
        !checkOk(coredcc::setValueUndo(h->context(), "lights[\"Lamp\"].luminousIntensity", PropValue::ofFloat(1e6)),
                 "the lamp's candela"))
    {
      return;
    }
  }
  if (newNetwork(net, "M") == nullptr) {
    return;
  }
  RenderSettings s = framed(96, 96);
  const RenderResult sharp = renderDocument(fixed, s);
  s.accumulate = 8;
  const RenderResult soft = renderDocument(fixed, s);
  CHECK(sharp.displayPixels.size() == soft.displayPixels.size() && soft.displayPixels.size() > 0 &&
        memcmp(sharp.displayPixels.data(), soft.displayPixels.data(), soft.displayPixels.size() * 4) != 0);
  CHECK(compare(net, fixed, s) == 0);
}

void testClamped()
{
  Host net, fixed;
  if (!boxWith(net, "box", 0.0, "render.material.new(name='M')", "M") ||
      !boxWith(fixed, "box", 0.0,
               "render.material.new(name='M' baseColor=(1.0, 0.0, 0.5) metallic=1.0 roughness=0.0 "
               "emission=(1.0, 0.0, 0.0) emissionStrength=0.0)",
               "M"))
  {
    return;
  }
  GraphDef *d = newNetwork(net, "M");
  if (d == nullptr) {
    return;
  }
  const NodeId p = nodeOf(*d, renderkit::kShaderPrincipledNode);
  checkOk(d->setLiteral(p, "baseColor", PropValue::ofVec3(1.5, -0.2, 0.5)), "base color");
  checkOk(d->setLiteral(p, "metallic", PropValue::ofFloat(2.0)), "metallic");
  checkOk(d->setLiteral(p, "roughness", PropValue::ofFloat(-1.0)), "roughness");
  checkOk(d->setLiteral(p, "emission", PropValue::ofVec3(3.0, -1.0, 0.0)), "emission");
  checkOk(d->setLiteral(p, "emissionStrength", PropValue::ofFloat(-5.0)), "strength");
  CHECK(compare(net, fixed, framed(96, 96)) == 0);
}

/* The document's luminance of @p c, as coredcc's color to float gives it. */
double luminance(Host &h, double r, double g, double b)
{
  const coredcc::LuminanceWeights w = h.context().runtime().ext<coredcc::SocketTypeRegistry>().luminanceWeights();
  const double s = w.r + w.g + w.b;
  return r + (w.g / s) * (g - r) + (w.b / s) * (b - r);
}

void testCasts()
{
  Host net, fixed;
  if (!boxWith(net, "box", 0.0, "render.material.new(name='M')", "M")) {
    return;
  }
  char invocation[256];
  snprintf(invocation, sizeof(invocation), "render.material.new(name='M' baseColor=(0.3, 0.3, 0.3) metallic=%.9g)",
           luminance(net, 0.2, 0.6, 0.9));
  if (!boxWith(fixed, "box", 0.0, invocation, "M")) {
    return;
  }
  GraphDef *d = newNetwork(net, "M");
  if (d == nullptr) {
    return;
  }
  /* The root's interface: what a material would set, if networks had parameters; here, their defaults. */
  coredcc::Result<int64_t> tint = d->addInterface(SocketSide::Input, "tint", "color");
  coredcc::Result<int64_t> gray = d->addInterface(SocketSide::Input, "gray", "float");
  coredcc::Result<NodeId> in = d->addNode(coredcc::kGraphInputType);
  if (!checkOk(tint.status(), "tint") || !checkOk(gray.status(), "gray") || !checkOk(in.status(), "an input node")) {
    return;
  }
  checkOk(d->setInterfaceDefault(*tint, PropValue::ofVec3(0.2, 0.6, 0.9)), "tint's default");
  checkOk(d->setInterfaceDefault(*gray, PropValue::ofFloat(0.3)), "gray's default");
  const NodeId p = nodeOf(*d, renderkit::kShaderPrincipledNode);
  const litestl::util::string tintKey = coredcc::interfaceKey(*tint), grayKey = coredcc::interfaceKey(*gray);
  checkOk(d->link({*in, tintKey.c_str()}, {p, "metallic"}).status(), "tint into metallic");
  checkOk(d->link({*in, grayKey.c_str()}, {p, "baseColor"}).status(), "gray into base color");
  /* The weighted mean on the GPU in floats against the CPU's in doubles: a step at most. */
  const int worst = compare(net, fixed, framed(96, 96));
  CHECK(worst >= 0 && worst <= 1);
}

void testGroup()
{
  Host net, fixed;
  if (!boxWith(net, "box", 0.0, "render.material.new(name='M')", "M") ||
      !boxWith(fixed, "box", 0.0, "render.material.new(name='M' roughness=0.8)", "M") ||
      !run(net, "core.graph.new(name='Inner' kind='render.shader')"))
  {
    return;
  }
  GraphDef *d = newNetwork(net, "M");
  const BlockHandle innerBlock = named(net, coredcc::kGraphDefType, "Inner");
  GraphDef *inner = coredcc::graphDefOf(*net.context().library(), innerBlock);
  if (d == nullptr || inner == nullptr) {
    return;
  }
  /* Inner: its input `rough` into a Principled's Roughness, whose BSDF is its output `bsdf`. */
  coredcc::Result<int64_t> rough = inner->addInterface(SocketSide::Input, "rough", "float");
  coredcc::Result<int64_t> bsdf = inner->addInterface(SocketSide::Output, "bsdf", renderkit::kClosureType);
  coredcc::Result<NodeId> in = inner->addNode(coredcc::kGraphInputType);
  coredcc::Result<NodeId> out = inner->addNode(coredcc::kGraphOutputType);
  coredcc::Result<NodeId> p = inner->addNode(renderkit::kShaderPrincipledNode);
  if (!checkOk(rough.status(), "rough") || !checkOk(bsdf.status(), "bsdf") || !checkOk(in.status(), "input") ||
      !checkOk(out.status(), "output") || !checkOk(p.status(), "principled"))
  {
    return;
  }
  const litestl::util::string roughKey = coredcc::interfaceKey(*rough), bsdfKey = coredcc::interfaceKey(*bsdf);
  checkOk(inner->link({*in, roughKey.c_str()}, {*p, "roughness"}).status(), "rough into roughness");
  checkOk(inner->link({*p, "bsdf"}, {*out, bsdfKey.c_str()}).status(), "the bsdf out");
  /* The network: the group node, its `rough` set to 0.8, in place of the Principled node. */
  coredcc::Result<NodeId> g = d->addNode(coredcc::kGraphGroupType);
  if (!checkOk(g.status(), "a group node") ||
      !checkOk(d->setGroup(*g, net.context().library()->get(innerBlock)->id()), "its def"))
  {
    return;
  }
  checkOk(d->setLiteral(*g, roughKey.c_str(), PropValue::ofFloat(0.8)), "rough on the group node");
  checkOk(d->removeNode(nodeOf(*d, renderkit::kShaderPrincipledNode)), "the network's own principled");
  checkOk(d->link({*g, bsdfKey.c_str()}, {nodeOf(*d, renderkit::kShaderOutputNode), "surface"}).status(),
          "the group into the output");
  CHECK(compare(net, fixed, framed(96, 96)) == 0);
}

void testBlack()
{
  Host h;
  if (!boxWith(h, "box", 0.0, "render.material.new(name='M' emission=(1.0, 1.0, 1.0) emissionStrength=30000.0)",
               "M"))
  {
    return;
  }
  GraphDef *d = newNetwork(h, "M");
  if (d == nullptr) {
    return;
  }
  checkOk(d->removeNode(nodeOf(*d, renderkit::kShaderPrincipledNode)), "removing principled");
  RenderResult r = renderDocument(h, framed(64, 64));
  printWarnings("black", r);
  if (!checkOk(r.status, "rendering")) {
    return;
  }
  const double c = r.colorAt(32, 32), corner = r.colorAt(1, 1);
  printf("the box's centre: %d %d %d; a corner: %d %d %d\n", channel(c, 0), channel(c, 1), channel(c, 2),
         channel(corner, 0), channel(corner, 1), channel(corner, 2));
  CHECK(channel(c, 0) == 0 && channel(c, 1) == 0 && channel(c, 2) == 0);
  CHECK(channel(corner, 0) + channel(corner, 1) + channel(corner, 2) > 0);
  CHECK(r.warningCount() == 0);
}

/* Stage 3a's program versions: a network of two surfaces mixed and a fixed material, drawn with the plain version
 * (AO off) and the full one (AO on at strength 0, so that it changes nothing), give the same bytes. A version is
 * made once: result.programsCompiled counts it the first time only. */
void testVersions()
{
  Host h;
  if (!boxWith(h, "box", 0.0, "render.material.new(name='M' baseColor=(0.9, 0.3, 0.1) roughness=0.35)", "M") ||
      !boxWith(h, "box2", 2.0, "render.material.new(name='F' baseColor=(0.2, 0.5, 0.9) metallic=1.0)", "F"))
  {
    return;
  }
  GraphDef *d = newNetwork(h, "M");
  if (d == nullptr) {
    return;
  }
  coredcc::Result<NodeId> q = d->addNode(renderkit::kShaderPrincipledNode);
  coredcc::Result<NodeId> m = d->addNode(renderkit::kShaderMixNode);
  if (!checkOk(q.status(), "a second principled") || !checkOk(m.status(), "a mix")) {
    return;
  }
  checkOk(d->setLiteral(*q, "metallic", PropValue::ofFloat(1.0)), "the second's metallic");
  checkOk(d->link({nodeOf(*d, renderkit::kShaderPrincipledNode), "bsdf"}, {*m, "a"}).status(), "a");
  checkOk(d->link({*q, "bsdf"}, {*m, "b"}).status(), "b");
  checkOk(d->link({*m, "shader"}, {nodeOf(*d, renderkit::kShaderOutputNode), "surface"}).status(), "the mix out");
  RenderSettings s = framed(96, 96);
  s.ao.strength = 0.0;
  RenderResult first;
  int differ = 0;
  for (int k = 0; k < 4; k++) {
    s.ao.on = k % 2 == 1;
    RenderResult r = renderDocument(h, s);
    if (!checkOk(r.status, s.ao.on ? "AO on" : "AO off")) {
      return;
    }
    printf("AO %s: %d programs compiled, %d failed\n", s.ao.on ? "on" : "off", r.programsCompiled, r.programsFailed);
    CHECK(r.programsFailed == 0 && r.programsCompiled == (k < 2 ? 1 : 0));
    if (k == 0) {
      first = r;
    }
    else {
      differ += r.displayPixels.size() != first.displayPixels.size() ||
                        memcmp(r.displayPixels.data(), first.displayPixels.data(), first.displayPixels.size() * 4) != 0
                    ? 1
                    : 0;
    }
  }
  printf("%d of 3 frames differ from the first\n", differ);
  CHECK(differ == 0);
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
  if (strcmp(which, "compile") == 0 || strcmp(which, "kept") == 0) {
    strcmp(which, "compile") == 0 ? testCompile() : testKept();
    printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
  }
  const bool hardware = argc > 2 && strcmp(argv[2], "hardware") == 0;
  if (hardware) {
    if (!checkOk(gpu::loadLibraries(), "loading the GPU DLLs")) {
      return 1;
    }
    gpu::Device probe;
    const Status s = probe.init(gpu::AdapterChoice::Hardware);
    if (!s.ok() || probe.adapter().type == WGPUAdapterType_CPU) {
      printf("no hardware adapter: %s\n", s.ok() ? probe.adapter().toString().c_str() : s.message());
      return 77;
    }
  }
#ifdef _WIN32
  _putenv_s("FORGEDCC_ADAPTER", hardware ? "hardware" : "warp");
#endif
  if (strcmp(which, "equal") == 0) {
    testEqual();
  }
  else if (strcmp(which, "soft") == 0) {
    testSoft();
  }
  else if (strcmp(which, "clamped") == 0) {
    testClamped();
  }
  else if (strcmp(which, "casts") == 0) {
    testCasts();
  }
  else if (strcmp(which, "group") == 0) {
    testGroup();
  }
  else if (strcmp(which, "black") == 0) {
    testBlack();
  }
  else if (strcmp(which, "versions") == 0) {
    testVersions();
  }
  else {
    const int nodeFailures = runNodeCase(which, hardware);
    if (nodeFailures < 0) {
      printf("usage: forgedcc_network_tests compile|kept | equal|soft|clamped|casts|group|black|versions|nodes_* warp|hardware\n");
      return 1;
    }
    failures += nodeFailures;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
