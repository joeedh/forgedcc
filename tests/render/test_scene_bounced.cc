/* Bounced light through forgedcc::render (docs/rendering/bounced-light.md), run by forgedcc_scene_tests:
 * - scene_bounced: in a room with one lamp, the wall in the table's shadow is black without `bouncedLight` and lit with
 *   it. The result has the gathering's time and rays; drawn again, both are 0 and the picture is the same. More rays are
 *   more rays. Without the picture nothing is gathered. A sheet has its views' sums. A number of rays out of range is
 *   refused by the setting's name. Neither AO's warning nor the note on environmentShadows comes with it.
 * - scene_bounced_large: a scene with too many triangles is drawn without it, with one warning, also in a sheet. The
 *   shadows from the environment take over, and their note comes back. Without the large object there is no warning. */
#include "mesh_block.h"
#include "scene_cases.h"

#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"

#include <cstdio>
#include <cstring>
#include <string>

#define CHECK(expr) check((expr), #expr)

namespace sceneTests {

namespace {

using forgedcc::Host;
using forgedcc::RenderResult;
using forgedcc::RenderSettings;

bool made(Host &h, const char *invocation)
{
  return checkOk(coredcc::invoke(h.context(), invocation).status(), invocation);
}

/* How many of @p r's warnings have @p text in them. */
int says(const RenderResult &r, const char *text)
{
  int n = 0;
  for (const litestl::util::string &w : r.warningList) {
    n += strstr(w.c_str(), text) != nullptr ? 1 : 0;
  }
  return n;
}

bool samePicture(const RenderResult &a, const RenderResult &b)
{
  return a.displayPixels.size() > 0 && a.displayPixels.size() == b.displayPixels.size() &&
         memcmp(a.displayPixels.data(), b.displayPixels.data(), a.displayPixels.size() * sizeof(a.displayPixels[0])) == 0;
}

bool ran(const RenderResult &r, const char *pass)
{
  for (const litestl::util::string &p : r.passList) {
    if (p == litestl::util::string(pass)) {
      return true;
    }
  }
  return false;
}

/* A room of 4 by 4 by 3 without a front wall, a table top at a height of 1, and a lamp above it. */
bool makeRoom(Host &h)
{
  return made(h, "ubertopo.complex.box(name='Floor' size=(4.0, 4.0, 0.2) location=(0.0, 0.0, -0.2))") &&
         made(h, "ubertopo.complex.box(name='Ceiling' size=(4.0, 4.0, 0.2) location=(0.0, 0.0, 3.0))") &&
         made(h, "ubertopo.complex.box(name='Left' size=(0.2, 4.0, 3.0) location=(-0.2, 0.0, 0.0))") &&
         made(h, "ubertopo.complex.box(name='Right' size=(0.2, 4.0, 3.0) location=(4.0, 0.0, 0.0))") &&
         made(h, "ubertopo.complex.box(name='Back' size=(4.0, 0.2, 3.0) location=(0.0, 4.0, 0.0))") &&
         made(h, "ubertopo.complex.box(name='Table' size=(3.0, 3.0, 0.05) location=(0.5, 0.5, 1.0))") &&
         made(h, "render.light.newObject(name='Lamp' kind='point' location=(2.0, 2.0, 2.5))");
}

} // namespace

void testBounced()
{
  Host h;
  if (!makeRoom(h)) {
    return;
  }
  auto render = [&](const RenderSettings &s, const char *what) {
    RenderResult r = forgedcc::renderDocument(h, s);
    checkOk(r.status, what);
    return r;
  };
  RenderSettings s;
  CHECK(!s.bouncedLight.on && s.bouncedLight.rays == 32);
  s.width = s.height = 128;
  s.ev100 = 6.0;
  s.ao.on = true;
  /* Below the table: the middle of the picture is the back wall at a height of 0.25, in the table's shadow. */
  s.lookFrom(2.0, -3.0, 0.25, 2.0, 4.0, 0.25);
  const auto middle = [](const RenderResult &r) { return int(uint32_t(r.colorAt(r.width / 2, r.height / 2)) >> 8 & 0xff); };

  const RenderResult off = render(s, "without");
  s.bouncedLight.on = true;
  const RenderResult on = render(s, "with"), again = render(s, "again");
  printf("in the table's shadow: %d of 255 without, %d with; %g rays in %.1f ms, again %g in %g\n", middle(off),
         middle(on), on.gatherRays, on.gatherMs, again.gatherRays, again.gatherMs);
  CHECK(middle(off) == 0 && middle(on) > 20);
  CHECK(off.gatherMs == 0.0 && off.gatherRays == 0.0);
  CHECK(on.gatherMs > 0.0 && on.gatherMs <= on.renderMs && on.gatherRays > 1000.0);
  CHECK(again.gatherMs == 0.0 && again.gatherRays == 0.0 && samePicture(on, again));
  /* AO needs the environment's light, and there is none here. Bounced light doesn't need AO. */
  CHECK(says(off, "Ambient occlusion is on, but") == 1 && on.warningCount() == 0);

  s.bouncedLight.rays = 64;
  const RenderResult more = render(s, "64 rays");
  CHECK(more.gatherRays > 1.5 * on.gatherRays);

  s.environmentShadows = true;
  const RenderResult shadows = render(s, "with environmentShadows");
  s.bouncedLight.on = false;
  const RenderResult noted = render(s, "environmentShadows alone");
  CHECK(says(shadows, "environmentShadows") == 0 && samePicture(more, shadows));
  CHECK(says(noted, "environmentShadows does nothing in a single frame") == 1);
  s.environmentShadows = false;

  RenderSettings data = s;
  data.bouncedLight.on = true;
  data.bouncedLight.rays = 16;
  data.picture = false;
  data.ids = true;
  const RenderResult ids = render(data, "without the picture");
  CHECK(ids.gatherMs == 0.0 && ids.gatherRays == 0.0 && ids.warningCount() == 0);

  for (const int rays : {3, 257, -1}) {
    for (const bool with : {true, false}) {
      RenderSettings bad = s;
      bad.bouncedLight.on = with;
      bad.bouncedLight.rays = rays;
      const RenderResult r = forgedcc::renderDocument(h, bad);
      const std::string text = "bouncedLight.rays is " + std::to_string(rays) + ": it must be from 4 to 256";
      CHECK(r.status.code() == coredcc::StatusCode::InvalidArgument && strstr(r.status.message(), text.c_str()) != nullptr);
    }
  }

  RenderSettings views;
  views.width = views.height = 64;
  views.bouncedLight.on = true;
  const RenderResult sheet = forgedcc::renderSheet(h, views, "front, iso");
  views.view = "front";
  const RenderResult front = render(views, "front");
  views.view = "iso";
  const RenderResult iso = render(views, "iso");
  printf("a sheet: %g rays in %.1f ms; its views alone %g and %g\n", sheet.gatherRays, sheet.gatherMs, front.gatherRays,
         iso.gatherRays);
  CHECK(sheet.status.ok() && sheet.gatherMs > 0.0);
  CHECK(front.gatherRays > 0.0 && iso.gatherRays > 0.0 && sheet.gatherRays == front.gatherRays + iso.gatherRays);
}

void testBouncedLarge()
{
  Host h;
  coredcc::BlockHandle data;
  if (!makeRoom(h) || !checkOk(meshblock::addKit(h), "the kit")) {
    return;
  }
  meshblock::Mesh *m = meshblock::addMesh(h, "Heavy", &data);
  if (!CHECK(m != nullptr)) {
    return;
  }
  /* One triangle with an area, and with ten objects 8 million without one, which cost little to draw. */
  m->positions = {1.0f, 1.0f, 1.2f, 2.0f, 1.0f, 1.2f, 1.0f, 1.0f, 2.0f};
  m->indices.assign(3 * size_t(800001), 0);
  m->indices[1] = 1;
  m->indices[2] = 2;
  std::vector<std::string> names = {"Heavy"};
  for (int i = 1; i < 10; i++) {
    names.push_back("Heavy" + std::to_string(i));
    if (!checkOk(meshblock::addObject(h, names.back().c_str(), data), "another object")) {
      return;
    }
  }
  /* or WARP draws the 8 million into every shadow map */
  for (const std::string &name : names) {
    if (!setCastShadows(h, name.c_str(), false)) {
      check(false, "no shadows");
      return;
    }
  }

  RenderSettings s;
  s.width = s.height = 64;
  s.view = "iso";
  CHECK(s.usePreset("studio").ok());
  s.ao.on = s.sharpen.on = s.scatter.on = false; /* or the 8 million are drawn once more, before the picture */
  const RenderResult one = forgedcc::renderDocument(h, s);
  RenderSettings asked = s;
  asked.environmentShadowsFromPreset = false;
  const RenderResult sheet = forgedcc::renderSheet(h, asked, "front, iso");
  s.accumulate = 2;
  const RenderResult two = forgedcc::renderDocument(h, s);
  if (!checkOk(one.status, "one view") || !checkOk(sheet.status, "a sheet") ||
      !checkOk(two.status, "two samples"))
  {
    return;
  }
  for (const litestl::util::string &w : one.warningList) {
    printf("%s\n", w.c_str());
  }
  const char *refusal = "Hide or isolate objects to draw fewer, or set bouncedLight.on to false.";
  CHECK(says(one, "has no bounced light: its objects have 8000082 triangles") == 1 && says(one, refusal) == 1);
  CHECK(says(sheet, refusal) == 1 && sheet.gatherRays == 0.0 && one.gatherRays == 0.0 && one.gatherMs == 0.0);
  CHECK(says(one, "environmentShadows") == 0 &&
        says(sheet, "environmentShadows does nothing in a single frame") == 1);
  CHECK(!ran(one, "environment_shadow") && ran(two, "environment_shadow"));

  s.accumulate = 1;
  for (const std::string &name : names) {
    const std::string path = "scene.objects[\"" + name + "\"]";
    const coredcc::Result<coredcc::PropValue> heavy = coredcc::getValue(h.context(), path.c_str());
    if (!checkOk(heavy.status(), "a heavy one")) {
      return;
    }
    s.hide(coredcc::formatRef(h.context().runtime(), *heavy->tryPointer()));
  }
  const RenderResult hidden = forgedcc::renderDocument(h, s);
  if (checkOk(hidden.status, "without the heavy ones")) {
    CHECK(says(hidden, "bounced light") == 0 && hidden.gatherRays > 0.0);
  }
}

} // namespace sceneTests
