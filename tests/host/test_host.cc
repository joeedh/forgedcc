/* The document host (source/forgedcc/host/host.h).
 *
 *   forgedcc_host_tests <case>
 *
 * Cases: kits (C3 step 1, docs/plans/2026-12-03-c3-neutral-blocks.md). No GPU. Exits 0 on success, 1 on a failure. */
#include "forgedcc/host/host.h"

#include "coredcc/api/struct.h"
#include "coredcc/base/kit.h"
#include "coredcc/bind/catalog.h"
#include "coredcc/command/command.h"
#include "coredcc/scene/scene_bvh.h"

#include "ubertopo/dcc/complex_api.h"

#include <cstdio>
#include <cstring>
#include <string>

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

} // namespace

int main(int argc, char **argv)
{
  const char *which = argc > 1 ? argv[1] : "";
  if (strcmp(which, "kits") == 0) {
    testKits();
  }
  else {
    printf("usage: forgedcc_host_tests kits\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
