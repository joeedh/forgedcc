/* scene_shadows_off (docs/renderer/shadows.md): a box over a
 * floor under the scene's lights, through forgedcc::render. Floor pixels whose ray to the light passes well inside
 * the box are judged against those well clear of it: dark with the light's castShadows on, lit with it off, and lit
 * with the box left out of shadows by `render.object.setCastShadows`, for a point light and for the sun. The box
 * left out is still drawn.
 *
 * scene_sun_split: the setting `sunShadowSplit` on a slab of 600 m with a post on it, as the script sets it and as the
 * result tells it. */
#include "scene_cases.h"

#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace sceneTests {

namespace {

using forgedcc::Host;
using forgedcc::RenderResult;
using forgedcc::RenderSettings;
using litestl::math::double3;

/* The box: 0.6 across, centred 1 above the floor's top at z = 0. */
constexpr double kHalf = 0.3, kCentre = 1.0;

coredcc::BlockHandle named(Host &h, const char *type, const char *name)
{
  coredcc::BlockHandle found;
  h.context().library()->forEach([&](coredcc::BlockHandle b, const coredcc::Datablock &d) {
    if (d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0) {
      found = b;
    }
  });
  return found;
}

bool run(Host &h, const char *invocation)
{
  return checkOk(coredcc::invoke(h.context(), invocation).status(), invocation);
}

} // namespace

bool setCastShadows(Host &h, const char *object, bool casts)
{
  coredcc::Context &ctx = h.context();
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(renderkit::kSetCastShadowsCommand);
  coredcc::PropertyBag in = def->newInputs();
  CDCC_CHECK(in.set("object", coredcc::detail::pointerTo(*ctx.library(), named(h, coredcc::kObjectType, object))).ok(),
             "the object");
  CDCC_CHECK(in.set("castShadows", coredcc::PropValue::ofBool(casts)).ok(), "the flag");
  return checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), "render.object.setCastShadows");
}

namespace {

/* Where the segment from @p p along @p d (to length @p len) meets the box grown by @p grow on every side. */
bool meetsBox(const double3 &p, const double3 &d, double len, double grow)
{
  const double lo[3] = {-kHalf - grow, -kHalf - grow, kCentre - kHalf - grow};
  const double hi[3] = {kHalf + grow, kHalf + grow, kCentre + kHalf + grow};
  double t0 = 0.0, t1 = len;
  for (int a = 0; a < 3; a++) {
    if (std::fabs(d[a]) < 1e-12) {
      if (p[a] < lo[a] || p[a] > hi[a]) {
        return false;
      }
      continue;
    }
    double ta = (lo[a] - p[a]) / d[a], tb = (hi[a] - p[a]) / d[a];
    if (ta > tb) {
      std::swap(ta, tb);
    }
    t0 = std::max(t0, ta);
    t1 = std::min(t1, tb);
  }
  return t0 <= t1;
}

struct Judged {
  int blocked = 0, open = 0, blockedDark = 0, openLit = 0, boxPixels = 0;
};

/* The floor's pixels judged for a light at @p light (a point), or towards @p light (the sun, @p sun true). The floor's
 * top is at z = 0 and the box's bottom at 0.7, so a pixel's height says which it shows. */
Judged judge(const RenderResult &r, const double3 &light, bool sun)
{
  Judged j;
  for (int y = 0; y < r.height; y++) {
    for (int x = 0; x < r.width; x++) {
      if (r.idAt(x, y) <= 0) {
        continue;
      }
      const double3 p = r.positionAt(x, y);
      j.boxPixels += p[2] > kCentre - kHalf - 1e-3;
      if (std::fabs(p[2]) > 1e-3) {
        continue;
      }
      double3 d = sun ? light : light - p;
      const double len = sun ? 1e9 : std::sqrt(d.dot(d));
      d = d / std::sqrt(d.dot(d));
      const int red = int(uint32_t(r.colorAt(x, y)) & 0xff);
      if (meetsBox(p, d, len, -0.05)) {
        j.blocked++;
        j.blockedDark += red <= 3;
      }
      else if (!meetsBox(p, d, len, 0.05)) {
        j.open++;
        j.openLit += red >= 20;
      }
    }
  }
  return j;
}

RenderSettings settings(double ev100)
{
  RenderSettings s;
  s.width = 160;
  s.height = 120;
  s.ids = s.depth = true;
  s.ev100 = ev100;
  s.lookFrom(2.5, -3.5, 3.5, 0.0, 0.3, 0.0);
  return s;
}

/* One light: the shadow there, then castShadows off, then on again with the box left out. */
void oneLight(bool sun)
{
  Host h;
  /* addBoxAt places the box's lowest corner. */
  if (!checkOk(forgedcc::addBoxAt(h, "floor", 6.0, -3.0, -3.0, -6.0), "the floor") ||
      !checkOk(forgedcc::addBoxAt(h, "box", 2 * kHalf, -kHalf, -kHalf, kCentre - kHalf), "the box"))
  {
    return;
  }
  const double3 at = sun ? double3(0.6, -0.4, 5.0) : double3(0.3, -0.2, 3.0);
  char make[160];
  snprintf(make, sizeof(make), "render.light.newObject(name='Lamp' kind='%s' location=(%g, %g, %g))",
           sun ? "sun" : "point", at[0], at[1], at[2]);
  if (!run(h, make)) {
    return;
  }
  if (sun) {
    const coredcc::CommandDef *def = h.context().runtime().ext<coredcc::CommandRegistry>().find(renderkit::kLookAtCommand);
    coredcc::PropertyBag in = def->newInputs();
    CDCC_CHECK(in.set("object", coredcc::detail::pointerTo(*h.context().library(),
                                                          named(h, coredcc::kObjectType, "Lamp")))
                   .ok(),
               "the sun");
    CDCC_CHECK(in.set("target", coredcc::PropValue::ofVec3(0.0, 0.0, 0.0)).ok(), "the target");
    checkOk(h.context().executor()->run(h.context(), *def, std::move(in)).status(), "turning the sun");
  }
  const double ev = sun ? 15.0 : 5.0;
  const char *label = sun ? "sun" : "point light";
  const double3 toward = sun ? at / std::sqrt(at.dot(at)) : at;
  auto render = [&](const char *what) {
    RenderResult r = renderDocument(h, settings(ev));
    checkOk(r.status, what);
    const Judged j = judge(r, toward, sun);
    printf("%s, %s: %d floor pixels behind the box (%d dark), %d clear of it (%d lit), %d of the box; %d shadowed "
           "point lights, %d maps\n",
           label, what, j.blocked, j.blockedDark, j.open, j.openLit, j.boxPixels, int(r.shadowedLights),
           int(r.shadowMaps));
    check(j.blocked >= 30 && j.open >= 30 && j.openLit == j.open && j.boxPixels > 100, "the pixels judged");
    return std::pair<Judged, RenderResult>(j, std::move(r));
  };
  {
    auto [j, r] = render("castShadows on");
    check(j.blockedDark == j.blocked, "the shadow is there");
    check(r.shadowedLights == (sun ? 0 : 1) && r.shadowMaps == 1, "one map");
  }
  coredcc::setValueUndo(h.context(), "lights[\"Lamp\"].castShadows", coredcc::PropValue::ofBool(false)).ignore();
  {
    auto [j, r] = render("castShadows off");
    check(j.blockedDark == 0, "no shadow");
    check(r.shadowedLights == 0 && r.shadowMaps == 0, "no map");
  }
  coredcc::setValueUndo(h.context(), "lights[\"Lamp\"].castShadows", coredcc::PropValue::ofBool(true)).ignore();
  if (!setCastShadows(h, "box", false)) {
    return;
  }
  {
    auto [j, r] = render("the box left out");
    check(j.blockedDark == 0, "no shadow of the box");
    check(r.shadowedLights == (sun ? 0 : 1), "the light still casts");
  }
  checkOk(h.context().executor()->undo(h.context()), "undoing the box left out");
  {
    auto [j, r] = render("the box let cast again");
    check(j.blockedDark == j.blocked, "the shadow is back");
  }
}

} // namespace

void testSunSplit()
{
  Host h;
  if (!checkOk(forgedcc::addBoxAt(h, "slab", 600.0, -300.0, -300.0, -600.0), "a slab") ||
      !checkOk(forgedcc::addBoxAt(h, "box", 0.5, 0.0, 0.0, 0.0), "a box")) {
    return;
  }
  const auto render = [&](const char *split, double sunHeight, int size) {
    RenderSettings s;
    s.width = s.height = size;
    s.toneMap = "plain";
    s.sunDirection = double3(0.8, 0.6, -sunHeight);
    s.sunShadowSplit = split;
    s.lookFrom(3.0, -4.0, 2.0, 0.0, 0.0, 0.0);
    return forgedcc::renderDocument(h, s);
  };
  const auto same = [](const RenderResult &a, const RenderResult &b) {
    return a.displayPixels.size() > 0 && a.displayPixels.size() == b.displayPixels.size() &&
           memcmp(a.displayPixels.data(), b.displayPixels.data(), a.displayPixels.size() * sizeof(a.displayPixels[0])) == 0;
  };
  /* One map has texels of 0.4 m, nearly as wide as the box. */
  const RenderResult automatic = render("auto", 0.5, 256), always = render("always", 0.5, 256), never = render("never", 0.5, 256);
  printf("the split: %d maps by itself, %d always, %d never\n", int(automatic.sunShadowMaps), int(always.sunShadowMaps),
         int(never.sunShadowMaps));
  checkOk(automatic.status, "auto");
  check(automatic.sunShadowMaps > 1 && automatic.sunShadowMaps <= 4, "a large slab splits the map");
  check(automatic.shadowMaps == automatic.sunShadowMaps, "the maps that were drawn");
  check(same(automatic, always) && always.sunShadowMaps == automatic.sunShadowMaps, "always is the same here");
  check(never.status.ok() && never.sunShadowMaps == 1 && !same(automatic, never), "never keeps one map");
  const RenderResult bad = render("sometimes", 0.5, 64);
  printf("refused: %s\n", bad.status.message());
  check(!bad.status.ok() && strstr(bad.status.message(), "sunShadowSplit must be") != nullptr, "another word is refused");
  RenderSettings dark;
  dark.width = dark.height = 64;
  dark.sunIntensity = 0.0;
  dark.sunShadowSplit = "always";
  dark.lookFrom(3.0, -4.0, 2.0, 0.0, 0.0, 0.0);
  const RenderResult none = forgedcc::renderDocument(h, dark);
  printf("without a sun: %d maps\n", int(none.sunShadowMaps));
  check(none.status.ok() && none.sunShadowMaps == 0, "no sun, no map");
}

void testShadowsOff()
{
  oneLight(false);
  oneLight(true);
}

} // namespace sceneTests
