/* Subsurface scattering, stage 1 (docs/plans/2026-12-21-subsurface-scattering.md): the members, the nodes' inputs and
 * the main pass's split, before any pass scatters.
 *
 *   forgedcc_scatter_tests <case> [warp|hardware]
 *
 * Cases:
 * - members: no GPU. A material's three new members: Blender's defaults, set by command and by path, their distances
 *   (d = radius × scale / 4π, at least 1 µm), values outside their ranges drawn clamped with a warning, and a document
 *   saved before them read with the defaults.
 * - compile: no GPU. A network whose Subsurface is 0 has the literal 0 in its text and doesn't scatter; a raise from 0
 *   compiles once, a second raise only refills, and a return to 0 compiles again.
 * - unchanged: a material and a network at Subsurface 0.5 draw the same bytes as at 0 with scattering off (the
 *   fixed material's row is read all the same).
 * - drawn (stage 2): with scattering on, a network that scatters draws through its program's scatter entry points
 *   within 3 a byte of the fixed material with the same values, and both differ from scattering off.
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/extract/extract.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/library_io.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/graph/def.h"
#include "coredcc/graph/provider.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"

#include "litestl/util/alloc.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <vector>

using namespace forgedcc;
using coredcc::BlockHandle;
using coredcc::GraphDef;
using coredcc::NodeId;
using coredcc::PropValue;
using coredcc::Status;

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

GraphDef *newNetwork(Host &h, const char *material)
{
  const BlockHandle m = named(h, renderkit::kMaterialType, material);
  if (!runWith(h, renderkit::kNewNetworkCommand, {{"material", m}})) {
    return nullptr;
  }
  return coredcc::graphDefOf(*h.context().library(), renderkit::materialNetwork(*h.context().library(), m));
}

NodeId principledOf(const GraphDef &d)
{
  NodeId found;
  d.forEachNode([&](const coredcc::GraphNode &n) {
    found = found.isNull() && strcmp(n.typeName().c_str(), renderkit::kShaderPrincipledNode) == 0 ? n.id() : found;
  });
  return found;
}

renderkit::Material *materialNamed(Host &h, const char *name)
{
  return const_cast<renderkit::Material *>(
      renderkit::materialOf(*h.context().library(), named(h, renderkit::kMaterialType, name)));
}

struct Extracted {
  render::RenderWorld world;
  render::extract::ExtractCounts counts;
};

bool extractInto(Host &h, render::extract::Extractor &x, Extracted *out)
{
  *out = Extracted();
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

/* Within a float's rounding of @p want. */
bool near(float got, double want)
{
  return std::fabs(double(got) - want) <= 1e-6 * std::fabs(want);
}

constexpr double kFourPi = 4.0 * 3.14159265358979323846;

/* ---- members ---- */

void testMembers()
{
  Host h;
  if (!boxWith(h, "a", 0.0, "render.material.new(name='Plain')", "Plain") ||
      !boxWith(h, "b", 3.0,
               "render.material.new(name='Skin' subsurface=0.5 subsurfaceRadius=(2.0, 1.0, 0.0) subsurfaceScale=0.1)",
               "Skin"))
  {
    return;
  }
  const renderkit::Material *plain = materialNamed(h, "Plain");
  renderkit::Material *skin = materialNamed(h, "Skin");
  if (plain == nullptr || skin == nullptr) {
    CHECK(!"the two materials");
    return;
  }
  /* Blender's defaults. */
  CHECK(plain->subsurface == 0.0f && plain->subsurfaceRadius[0] == 1.0f && plain->subsurfaceRadius[1] == 0.2f &&
        plain->subsurfaceRadius[2] == 0.1f && plain->subsurfaceScale == 0.05f);
  CHECK(skin->subsurface == 0.5f && skin->subsurfaceRadius[0] == 2.0f && skin->subsurfaceScale == 0.1f);
  checkOk(coredcc::setValueUndo(h.context(), "materials[\"Plain\"].subsurface", PropValue::ofFloat(0.25)),
          "Subsurface by path");
  CHECK(plain->subsurface == 0.25f);

  render::extract::Extractor x;
  Extracted e;
  if (extractInto(h, x, &e) && e.world.objects.size() == 2) {
    const render::RenderMaterial &a = e.world.objects[0].material, &b = e.world.objects[1].material;
    CHECK(a.subsurface == 0.25f && near(a.scatterDistance[0], 0.05 / kFourPi) &&
          near(a.scatterDistance[1], 0.01 / kFourPi) && near(a.scatterDistance[2], 0.005 / kFourPi));
    /* A radius of 0 is 1 µm, so nothing divides by 0. */
    CHECK(b.subsurface == 0.5f && near(b.scatterDistance[0], 0.2 / kFourPi) &&
          near(b.scatterDistance[1], 0.1 / kFourPi) && b.scatterDistance[2] == 1e-6f);
    CHECK(e.counts.warnings.size() == 0);
  }

  /* Outside their ranges, as a script writing the struct could leave them: drawn clamped, and said so. */
  skin->subsurface = 1.5f;
  skin->subsurfaceRadius[1] = -1.0f;
  skin->subsurfaceScale = NAN;
  if (extractInto(h, x, &e) && e.world.objects.size() == 2) {
    const render::RenderMaterial &b = e.world.objects[1].material;
    CHECK(b.subsurface == 1.0f && near(b.scatterDistance[0], 2.0 * 0.05 / kFourPi) && b.scatterDistance[1] == 1e-6f);
    CHECK(warned(e, "its subsurface, 1.5") && warned(e, "its subsurface radius, -1") &&
          warned(e, "its subsurface scale, nan"));
  }

  /* A document saved before the members: every material reads them as the defaults, so nothing scatters. */
  std::vector<uint8_t> bytes;
  FILE *f = fopen(FORGEDCC_TEST_DATA "/scene_materials_v1.coredcc", "rb");
  if (f == nullptr) {
    CHECK(!"reading scene_materials_v1.coredcc");
    return;
  }
  for (int c = fgetc(f); c != EOF; c = fgetc(f)) {
    bytes.push_back(uint8_t(c));
  }
  fclose(f);
  Host *saved = forgedcc::newEmptyDocument();
  if (checkOk(coredcc::loadLibrary(saved->context(), std::span<const uint8_t>(bytes.data(), bytes.size())).status(),
              "loading it"))
  {
    int seen = 0;
    for (const char *name : {"Fixed", "Net"}) {
      const renderkit::Material *m = materialNamed(*saved, name);
      seen += m != nullptr ? 1 : 0;
      CHECK(m != nullptr && m->subsurface == 0.0f && m->subsurfaceRadius[0] == 1.0f &&
            m->subsurfaceRadius[2] == 0.1f && m->subsurfaceScale == 0.05f);
    }
    CHECK(seen == 2);
  }
  litestl::alloc::Delete(saved);
}

/* ---- compile ---- */

/* Extracts @p h and checks what its one network cost: 'k'ept, 'r'efilled or 'c'ompiled. */
bool extractedAs(Host &h, render::extract::Extractor &x, Extracted *e, char expected, int line)
{
  if (!extractInto(h, x, e)) {
    return false;
  }
  const render::extract::ExtractCounts &c = e->counts;
  const char got = c.networksKept == 1 ? 'k' : c.networksRefilled == 1 ? 'r' : c.networksCompiled == 1 ? 'c' : '?';
  check(got == expected, "the network was kept, refilled or compiled as expected", line);
  if (got != expected) {
    printf("  expected '%c', got kept %u, refilled %u, compiled %u\n", expected, c.networksKept, c.networksRefilled,
           c.networksCompiled);
  }
  return e->world.shaders.size() == 1;
}
#define EXTRACTED_AS(e, expected) extractedAs(h, x, &(e), (expected), __LINE__)

void testCompile()
{
  Host h;
  if (!boxWith(h, "a", 0.0, "render.material.new(name='M')", "M")) {
    return;
  }
  GraphDef *d = newNetwork(h, "M");
  if (d == nullptr) {
    return;
  }
  const NodeId p = principledOf(*d);
  render::extract::Extractor x;
  Extracted e;
  litestl::util::string text;
  if (EXTRACTED_AS(e, 'c')) {
    const render::RenderShader &sh = e.world.shaders[0];
    CHECK(!sh.scatters && strstr(sh.source.c_str(), "compiler 5") != nullptr);
    CHECK(strstr(sh.source.c_str(), "Lit litAt(FragmentIn i, Shading shading)") != nullptr);
    text = sh.source;
  }
  checkOk(d->setLiteral(p, "subsurface", PropValue::ofFloat(0.5)), "Subsurface 0.5");
  if (EXTRACTED_AS(e, 'c')) {
    CHECK(e.world.shaders[0].scatters && e.world.shaders[0].source != text);
  }
  checkOk(d->setLiteral(p, "subsurface", PropValue::ofFloat(0.7)), "Subsurface 0.7");
  if (EXTRACTED_AS(e, 'r')) {
    CHECK(e.world.shaders[0].scatters);
  }
  checkOk(d->setLiteral(p, "subsurface", PropValue::ofFloat(0.0)), "Subsurface 0");
  if (EXTRACTED_AS(e, 'c')) {
    CHECK(!e.world.shaders[0].scatters && e.world.shaders[0].source == text);
  }
  /* Radius and scale are values: an edit refills. */
  checkOk(d->setLiteral(p, "subsurfaceScale", PropValue::ofFloat(0.2)), "Subsurface Scale");
  EXTRACTED_AS(e, 'r');
}

/* ---- on the GPU ---- */

RenderSettings framed()
{
  RenderSettings s;
  s.width = 96;
  s.height = 96;
  return s;
}

bool samePixels(const RenderResult &a, const RenderResult &b)
{
  return checkOk(a.status, "drawing") && checkOk(b.status, "drawing") && a.displayPixels.size() > 0 &&
         a.displayPixels.size() == b.displayPixels.size() &&
         memcmp(a.displayPixels.data(), b.displayPixels.data(), a.displayPixels.size() * 4) == 0;
}

void testUnchanged()
{
  const char *red = "render.material.new(name='M' baseColor=(0.9, 0.3, 0.1) roughness=0.35)";
  const char *studio[] = {nullptr, "studio"};
  for (const char *preset : studio) {
    RenderSettings s = framed();
    if (preset != nullptr) {
      checkOk(s.usePreset(preset), preset);
    }
    /* Stage 2's studio preset turns scattering on; this checks the split with it off (test_scatter.cc has it on). */
    s.scatter.on = false;
    Host fixed, net;
    if (!boxWith(fixed, "box", 0.0, red, "M") || !boxWith(net, "box", 0.0, red, "M")) {
      return;
    }
    GraphDef *d = newNetwork(net, "M");
    if (d == nullptr) {
      return;
    }
    const RenderResult fixedBefore = renderDocument(fixed, s), netBefore = renderDocument(net, s);
    checkOk(coredcc::setValueUndo(fixed.context(), "materials[\"M\"].subsurface", PropValue::ofFloat(0.5)),
            "the material's Subsurface");
    checkOk(d->setLiteral(principledOf(*d), "subsurface", PropValue::ofFloat(0.5)), "the node's Subsurface");
    const RenderResult fixedAfter = renderDocument(fixed, s), netAfter = renderDocument(net, s);
    printf("%s: the fixed material %s, the network %s\n", preset != nullptr ? preset : "default",
           samePixels(fixedBefore, fixedAfter) ? "the same" : "DIFFERENT",
           samePixels(netBefore, netAfter) ? "the same" : "DIFFERENT");
    CHECK(samePixels(fixedBefore, fixedAfter) && samePixels(netBefore, netAfter));
    CHECK(netAfter.programsCompiled == 1);
  }
}

/* Stage 2: a network that scatters draws through its program's scatter entry points, as the fixed material with the
 * same values does; both change with scattering on, and neither program fails. */
void testDrawn()
{
  const char *skin = "render.material.new(name='M' baseColor=(0.9, 0.6, 0.5) roughness=0.5 subsurface=0.8 "
                     "subsurfaceScale=1.0)";
  Host fixed, net;
  if (!boxWith(fixed, "box", 0.0, skin, "M") || !boxWith(net, "box", 0.0, skin, "M")) {
    return;
  }
  GraphDef *d = newNetwork(net, "M");
  if (d == nullptr) {
    return;
  }
  const NodeId p = principledOf(*d);
  checkOk(d->setLiteral(p, "subsurface", PropValue::ofFloat(0.8)), "the node's Subsurface");
  checkOk(d->setLiteral(p, "subsurfaceScale", PropValue::ofFloat(1.0)), "the node's Subsurface Scale");
  RenderSettings off = framed(), on = framed();
  on.scatter.on = true;
  const RenderResult fixedOff = renderDocument(fixed, off), fixedOn = renderDocument(fixed, on);
  const RenderResult netOff = renderDocument(net, off), netOn = renderDocument(net, on);
  for (const RenderResult *r : {&fixedOff, &fixedOn, &netOff, &netOn}) {
    CHECK(checkOk(r->status, "drawing") && r->programsFailed == 0 && r->displayPixels.size() > 0);
  }
  if (failures > 0) {
    return;
  }
  CHECK(fixedOn.scatterObjects == 1 && netOn.scatterObjects == 1 && fixedOff.scatterObjects == 0);
  CHECK(!samePixels(fixedOff, fixedOn) && !samePixels(netOff, netOn));
  /* The program against the fixed material, byte by byte: the same shading, rounded alike or nearly. */
  const uint8_t *a = reinterpret_cast<const uint8_t *>(fixedOn.displayPixels.data());
  const uint8_t *b = reinterpret_cast<const uint8_t *>(netOn.displayPixels.data());
  const size_t bytes = fixedOn.displayPixels.size() * 4;
  int worst = 0;
  double sum = 0.0;
  for (size_t i = 0; i < bytes && netOn.displayPixels.size() == fixedOn.displayPixels.size(); i++) {
    const int diff = std::abs(int(a[i]) - int(b[i]));
    worst = std::max(worst, diff);
    sum += diff;
  }
  printf("drawn: the network against the fixed material, at most %d, on average %.4f a byte\n", worst, sum / bytes);
  CHECK(netOn.displayPixels.size() == fixedOn.displayPixels.size() && worst <= 3);
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
  if (strcmp(which, "members") == 0 || strcmp(which, "compile") == 0) {
    strcmp(which, "members") == 0 ? testMembers() : testCompile();
    printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
    return failures == 0 ? 0 : 1;
  }
  if (strcmp(which, "unchanged") != 0 && strcmp(which, "drawn") != 0) {
    printf("usage: forgedcc_scatter_tests members|compile | unchanged|drawn warp|hardware\n");
    return 1;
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
  strcmp(which, "drawn") == 0 ? testDrawn() : testUnchanged();
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
