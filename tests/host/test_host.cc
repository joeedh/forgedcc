/* The document host (source/forgedcc/host/host.h).
 *
 *   forgedcc_host_tests <case>
 *
 * Cases: kits (C3 step 1, docs/plans/2026-12-03-c3-neutral-blocks.md); scenes (the document's collection `scenes`);
 * generated (the collections `graphs` and `generated`, docs/plans/2026-12-25-generated-output.md). No GPU. Exits 0 on success, 1 on a failure. */
#include "forgedcc/host/host.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/api/struct.h"
#include "coredcc/base/kit.h"
#include "coredcc/bind/catalog.h"
#include "coredcc/command/block_commands.h"
#include "coredcc/command/command.h"
#include "coredcc/command/executor.h"
#include "coredcc/graph/provider.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/object.h"
#include "coredcc/scene/scene.h"
#include "coredcc/scene/scene_bvh.h"

#include "ubertopo/dcc/complex_api.h"
#include "ubertopo/dcc/proc/generated_commands.h"
#include "ubertopo/dcc/proc/kind.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace forgedcc;
using namespace coredcc;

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

bool ownedBy(const Kit *kit, const char *id)
{
  return kit != nullptr && strcmp(kit->name().c_str(), id) == 0;
}

/* The host loads UberTopo and itself as kits, owns nothing outside them, and is strict. */
void testKits()
{
  Host host;
  Runtime &rt = host.context().runtime();
  KitRegistry &kits = rt.kits();
  const Kit *ubertopo = kits.find("ubertopo");
  const Kit *forgedcc = kits.find("forgedcc");
  CHECK(ubertopo != nullptr && ubertopo->state() == KitState::Loaded);
  CHECK(forgedcc != nullptr && forgedcc->state() == KitState::Loaded);
  const Kit *procedural = kits.find("ubertopo.procedural");
  CHECK(procedural != nullptr && procedural->state() == KitState::Loaded);
  const Kit *render = kits.find("render");
  CHECK(render != nullptr && render->state() == KitState::Loaded);
  CHECK(kits.strict() && kits.unownedCount() == 0 && kits.validate().ok());
#ifndef NDEBUG
  /* Debug builds audit the scene's patched lookups (coredcc's evaluator plan, S2). */
  CHECK(rt.ext<SceneSettings>().auditLookups);
#endif

  /* Who owns what: the root struct is forgedcc's, the complex's commands UberTopo's, scenes coredcc's. */
  CHECK(ownedBy(kits.ownerOf<ApiRegistry>("forgedcc.Document"), "forgedcc"));
  CHECK(ownedBy(kits.ownerOf<CommandRegistry>(ubertopo::dcc::kComplexNewObjectCommand), "ubertopo"));
  CHECK(ownedBy(kits.ownerOf<CommandRegistry>(ubertopo::dcc::kNewGeneratedCommand), "ubertopo.procedural"));
  CHECK(ownedBy(kits.ownerOf<CommandRegistry>("core.object.new"), "core"));
  CHECK(ownedBy(kits.ownerOf<CommandRegistry>("render.material.new"), "render"));

  /* The catalog lists both kits. */
  const std::string catalog = apiCatalog(host.context());
  CHECK(catalog.find("\"forgedcc\"") != std::string::npos && catalog.find("\"ubertopo\"") != std::string::npos &&
        catalog.find("\"render\"") != std::string::npos);

  /* Strict: a registration outside every kit is refused where it is made. */
  const Status stray = rt.ext<ApiRegistry>().add(ApiStruct("forgedcc.Stray")).status();
  printf("outside a kit: %s\n", stray.toString().c_str());
  CHECK(stray.code() == StatusCode::FailedPrecondition);
}

bool checkOk(const Status &s, const char *what)
{
  if (!s.ok()) {
    printf("%s: %s\n", what, s.toString().c_str());
  }
  CHECK(s.ok());
  return s.ok();
}

/* What `scenes` lists by index: "name name", and each item's ref in @p refs. */
std::string scenesOf(Host &host, std::vector<std::string> *refs = nullptr)
{
  Context &ctx = host.context();
  const Result<PropValue> count = getValue(ctx, "scenes.length");
  std::string all;
  if (!checkOk(count.status(), "scenes.length")) {
    return all;
  }
  for (int i = 0; i < int(count->asInt()); i++) {
    const std::string path = "scenes[" + std::to_string(i) + "]";
    const Result<PropValue> item = getValue(ctx, path.c_str()), name = getValue(ctx, (path + ".name").c_str());
    if (!checkOk(item.status(), path.c_str()) || !checkOk(name.status(), path.c_str())) {
      return all;
    }
    all += (i > 0 ? " " : "") + std::string(name->asString().c_str());
    if (refs != nullptr) {
      refs->push_back(formatRef(ctx.runtime(), *item->tryPointer()).c_str());
    }
  }
  printf("scenes: %d: %s\n", int(count->asInt()), all.c_str());
  return all;
}

std::string refAt(Host &host, const char *path)
{
  const Result<PropValue> v = getValue(host.context(), path);
  return checkOk(v.status(), path) ? formatRef(host.context().runtime(), *v->tryPointer()).c_str() : "";
}

/* The document's scenes by path: none, one, more, two with one name, and one that is deleted and brought back. */
void testScenes()
{
  Host empty(false);
  CHECK(scenesOf(empty) == "");
  const Status none = getValue(empty.context(), "scenes[0]").status();
  printf("none: %s\n", none.message());
  CHECK(!none.ok() && none.code() == getValue(empty.context(), "complexes[0]").status().code());

  Host host;
  Context &ctx = host.context();
  CHECK(scenesOf(host) == "Scene" && refAt(host, "scenes[0]") == refAt(host, "scene"));
  CHECK(checkOk(invoke(ctx, "core.scene.new(name='Two')").status(), "a second scene"));
  CHECK(scenesOf(host) == "Scene Two" && refAt(host, "scenes[\"Two\"]") == refAt(host, "scenes[1]"));
  CHECK(refAt(host, "scene") == refAt(host, "scenes[0]")); /* the active one is still the first */
  CHECK(getValue(ctx, "scenes[2]").status().code() == none.code());
  CHECK(getValue(ctx, "scenes[\"Three\"]").status().code() == StatusCode::NotFound);

  /* Of two with one name, the name gives the first, as in `complexes`. */
  CHECK(checkOk(invoke(ctx, "core.scene.new(name='Two')").status(), "a third scene"));
  std::vector<std::string> refs;
  CHECK(scenesOf(host, &refs) == "Scene Two Two" && refs.size() == 3 && refs[1] != refs[2]);
  CHECK(refAt(host, "scenes[\"Two\"]") == refs[1]);
  for (const char *name : {"twin", "twin"}) {
    checkOk(addBox(host, name, 1.0), name);
  }
  CHECK(refAt(host, "complexes[0]") != refAt(host, "complexes[1]") &&
        refAt(host, "complexes[\"twin\"]") == refAt(host, "complexes[0]"));

  /* Deleted, the first `Two` is only kept for undo, and not listed. */
  const Library &lib = *ctx.library();
  BlockHandle second;
  lib.forEach([&](BlockHandle b, const Datablock &d) {
    second = !second && d.type() == TypeId::of(kSceneType) && strcmp(d.name().c_str(), "Two") == 0 ? b : second;
  });
  const CommandDef *del = ctx.runtime().ext<CommandRegistry>().find(kDeleteBlockCommand);
  PropertyBag in = del->newInputs();
  CHECK(in.set("block", coredcc::detail::pointerTo(lib, second)).ok());
  CHECK(checkOk(ctx.executor()->run(ctx, *del, std::move(in)).status(), "deleting it"));
  CHECK(lib.get(second) != nullptr && lib.get(second)->state() == BlockState::InHistory);
  CHECK(scenesOf(host) == "Scene Two" && refAt(host, "scenes[1]") == refs[2] &&
        refAt(host, "scenes[\"Two\"]") == refs[2]);
  CHECK(checkOk(ctx.executor()->undo(ctx), "undo"));
  std::vector<std::string> back;
  CHECK(scenesOf(host, &back) == "Scene Two Two" && back == refs);
}

/* The procedural graphs and generated blocks by path. Graphs of other kinds aren't in `graphs`. */
void testGenerated()
{
  Host host;
  Context &ctx = host.context();
  const auto count = [&](const char *path) {
    const Result<PropValue> n = getValue(ctx, path);
    return checkOk(n.status(), path) ? int(n->asInt()) : -1;
  };
  CHECK(count("graphs.length") == 0 && count("generated.length") == 0);
  CHECK(!getValue(ctx, "graphs[0]").status().ok());

  CHECK(checkOk(invoke(ctx, "ubertopo.generated.new(name='House')").status(), "a generated object"));
  CHECK(checkOk(newGraph(*ctx.library(), "part", ubertopo::dcc::kProcKind).status(), "a graph of its own"));
  CHECK(checkOk(newGraph(*ctx.library(), "paint", "render.shader").status(), "a shading network"));
  CHECK(count("graphs.length") == 2 && count("generated.length") == 1 && count("scene.objects.length") == 1);
  CHECK(refAt(host, "graphs[\"part\"]") == refAt(host, "graphs[1]"));
  CHECK(refAt(host, "generated[0].graph") == refAt(host, "graphs[\"House\"]"));
  CHECK(refAt(host, "scene.objects[\"House\"].data") == refAt(host, "generated[\"House\"]"));
  CHECK(!getValue(ctx, "graphs[\"paint\"]").status().ok());

  /* The command's one step: its block and graph are only kept for redo then, and not listed. */
  CHECK(checkOk(ctx.executor()->undo(ctx), "undo"));
  CHECK(count("graphs.length") == 1 && count("generated.length") == 0 && refAt(host, "graphs[0]") != "");
  CHECK(checkOk(ctx.executor()->redo(ctx), "redo") && count("generated.length") == 1);
}

} // namespace

int main(int argc, char **argv)
{
  const char *which = argc > 1 ? argv[1] : "";
  if (strcmp(which, "kits") == 0) {
    testKits();
  }
  else if (strcmp(which, "scenes") == 0) {
    testScenes();
  }
  else if (strcmp(which, "generated") == 0) {
    testGenerated();
  }
  else {
    printf("usage: forgedcc_host_tests kits|scenes|generated\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
