/* Area lights and spots of the kit `render` through forgedcc::render (see
 * docs/renderer/lights.md):
 * - area_units: the same panel in candela and in nits, switched by `brightnessIn`, draws the same picture within 1 of
 *   255; undoing the switch draws the first bytes again, and the scene's length unit changes nothing.
 * - area_scale: an object scaled unevenly, or mirrored, changes neither the size nor the side of its light.
 * - area_left_out: a panel without a width or a height is left out with a warning that says what to do; one of next to
 *   nothing is drawn.
 * - area_soft: with accumulate, a panel's shadow and that of a sun with an angle are soft (stage 6c), the data stay a
 *   single frame's, and many samples of many lights carry a warning. */
#include "scene_cases.h"

#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"

#include "renderkit/renderkit.h"

#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/scene/commands.h"
#include "coredcc/scene/scene.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace sceneTests {

namespace {

using coredcc::PropValue;
using forgedcc::Host;
using forgedcc::RenderResult;
using forgedcc::RenderSettings;

/* A box on a floor under light `Lamp` of @p kind, 2.5 above it. A new light shines down: its object isn't turned. */
bool makeScene(Host &h, const char *kind)
{
  char light[128];
  snprintf(light, sizeof(light), "render.light.newObject(name='Lamp' kind='%s' location=(0.3, -0.2, 2.5))", kind);
  return checkOk(forgedcc::addBoxAt(h, "floor", 6.0, -3.0, -3.0, -6.0), "the floor") &&
         checkOk(forgedcc::addBoxAt(h, "box", 0.6, -0.3, -0.3, 0.0), "the box") &&
         checkOk(coredcc::invoke(h.context(), light).status(), light);
}

bool set(Host &h, const char *path, const PropValue &v)
{
  return checkOk(coredcc::setValueUndo(h.context(), path, v), path);
}

RenderResult draw(Host &h, const char *what, int accumulate = 1, int width = 160, int cubes = 512)
{
  RenderSettings s;
  s.width = width;
  s.height = width * 3 / 4;
  s.ev100 = 5.0;
  s.accumulate = accumulate;
  s.pointShadowSize = cubes;
  s.ids = true;
  s.lookFrom(2.5, -3.5, 3.5, 0.0, 0.3, 0.0);
  RenderResult r = forgedcc::renderDocument(h, s);
  checkOk(r.status, what);
  return r;
}

/* The largest difference of a color between two pictures, and a picture's mean. */
int difference(const RenderResult &a, const RenderResult &b)
{
  if (a.displayPixels.size() != b.displayPixels.size() || a.displayPixels.size() == 0) {
    return 255;
  }
  const uint8_t *x = reinterpret_cast<const uint8_t *>(a.displayPixels.data());
  const uint8_t *y = reinterpret_cast<const uint8_t *>(b.displayPixels.data());
  int worst = 0;
  for (size_t i = 0; i < size_t(a.displayPixels.size()) * 4; i++) {
    worst = std::max(worst, std::abs(int(x[i]) - int(y[i])));
  }
  return worst;
}

double mean(const RenderResult &r)
{
  const uint8_t *x = reinterpret_cast<const uint8_t *>(r.displayPixels.data());
  double sum = 0.0;
  for (size_t i = 0; i < size_t(r.displayPixels.size()) * 4; i++) {
    sum += i % 4 == 3 ? 0 : x[i];
  }
  return r.displayPixels.size() > 0 ? sum / (double(r.displayPixels.size()) * 3.0) : 0.0;
}

} // namespace

void testAreaUnits()
{
  for (const char *shape : {"rectangle", "disc"}) {
    Host h;
    if (!makeScene(h, "area") || !set(h, "lights[\"Lamp\"].width", PropValue::ofFloat(0.8)) ||
        !set(h, "lights[\"Lamp\"].height", PropValue::ofFloat(0.4)) ||
        !set(h, "lights[\"Lamp\"].luminousIntensity", PropValue::ofFloat(300.0)) ||
        !set(h, "lights[\"Lamp\"].shape", PropValue::ofEnum(strcmp(shape, "disc") == 0 ? 1 : 0)))
    {
      return;
    }
    const RenderResult candela = draw(h, "in candela");
    set(h, "lights[\"Lamp\"].brightnessIn", PropValue::ofEnum(int64_t(renderkit::BrightnessIn::Nits)));
    const RenderResult nits = draw(h, "in nits");
    /* In nits, twice the width is twice the light; in candela it isn't. */
    set(h, "lights[\"Lamp\"].width", PropValue::ofFloat(1.6));
    const RenderResult wide = draw(h, "in nits, wider");
    checkOk(h.context().executor()->undo(h.context()), "undoing the width");
    checkOk(h.context().executor()->undo(h.context()), "undoing the switch");
    const RenderResult back = draw(h, "in candela again");
    coredcc::Scene *scene = coredcc::activeScene(h.context());
    check(scene != nullptr && scene->units.setDisplayUnit(coredcc::UnitFamily::Length, "mm").ok(), "millimetres");
    const RenderResult millimetres = draw(h, "shown in millimetres");
    printf("%s: candela against nits %d of 255, undone %d, in millimetres %d; mean %.1f, twice as wide in nits %.1f\n",
           shape, difference(candela, nits), difference(candela, back), difference(candela, millimetres), mean(candela),
           mean(wide));
    check(mean(candela) > 20.0, "the panel lights the scene");
    check(difference(candela, nits) <= 1, "candela and nits within 1 of 255");
    check(difference(candela, back) == 0, "undone, the same bytes");
    check(difference(candela, millimetres) == 0, "the unit shown changes nothing");
    check(mean(wide) > 1.2 * mean(candela), "a wider panel in nits gives more light");
  }
}

void testAreaScale()
{
  for (const char *kind : {"area", "spot"}) {
    Host h;
    if (!makeScene(h, kind) || !set(h, "lights[\"Lamp\"].luminousIntensity", PropValue::ofFloat(300.0))) {
      return;
    }
    const RenderResult plain = draw(h, "unscaled");
    check(mean(plain) > 5.0, "the light lights the scene");
    const double scales[][3] = {{3.0, 0.5, 2.0}, {-1.0, 1.0, 1.0}, {1.0, -2.0, 0.1}, {0.0, 1.0, 1.0}};
    for (const auto &s : scales) {
      set(h, "scene.objects[\"Lamp\"].transform.scale", PropValue::ofVec3(s[0], s[1], s[2]));
      const RenderResult scaled = draw(h, "scaled");
      printf("%s, scaled by (%g, %g, %g): %d of 255 from the unscaled\n", kind, s[0], s[1], s[2],
             difference(plain, scaled));
      check(difference(plain, scaled) <= 1, "the object's scale doesn't change the light");
    }
    /* Mirrored along z, it shines up, as a sun does. */
    set(h, "scene.objects[\"Lamp\"].transform.scale", PropValue::ofVec3(1.0, 1.0, -1.0));
    const RenderResult up = draw(h, "mirrored along z");
    printf("%s, mirrored along z: mean %.2f, unscaled %.2f\n", kind, mean(up), mean(plain));
    check(mean(up) == 0.0, "mirrored along z, it shines up");
  }
}

void testAreaLeftOut()
{
  Host h;
  if (!makeScene(h, "area")) {
    return;
  }
  auto warned = [&](const char *what, const char *text) {
    const RenderResult r = draw(h, what);
    bool found = false;
    for (const litestl::util::string &w : r.warningList) {
      printf("%s: %s\n", what, w.c_str());
      found = found || strstr(w.c_str(), text) != nullptr;
    }
    check(found, "the warning");
    check(mean(r) == 0.0, "without the light the scene is dark");
  };
  set(h, "lights[\"Lamp\"].height", PropValue::ofFloat(0.0));
  warned("no height", "'Lamp' was left out. An area light needs a height above 0. Use a point light for a light without a size.");
  set(h, "lights[\"Lamp\"].width", PropValue::ofFloat(0.0));
  warned("no width", "'Lamp' was left out. An area light needs a width above 0. Use a point light for a light without a size.");
  /* A disc needs no height. */
  set(h, "lights[\"Lamp\"].width", PropValue::ofFloat(0.5));
  set(h, "lights[\"Lamp\"].shape", PropValue::ofEnum(int64_t(renderkit::AreaShape::Disc)));
  const RenderResult disc = draw(h, "a disc without a height");
  check(mean(disc) > 5.0 && disc.warningList.size() == 0, "a disc without a height is drawn");
  /* Next to nothing is still drawn, with its candela. */
  set(h, "lights[\"Lamp\"].width", PropValue::ofFloat(1e-30));
  const RenderResult tiny = draw(h, "a disc of 1e-30 m");
  printf("a disc of 0.5 m: mean %.2f; of 1e-30 m: mean %.2f\n", mean(disc), mean(tiny));
  check(std::abs(mean(tiny) - mean(disc)) < 0.1 * mean(disc) && tiny.warningList.size() == 0, "a tiny disc is drawn");
  /* An object of no size has no direction. */
  set(h, "scene.objects[\"Lamp\"].transform.scale", PropValue::ofVec3(0.0, 0.0, 0.0));
  warned("scaled to zero", "It has no direction");
}

/* The pixels that differ by more than 8 of 255 in red. */
int changed(const RenderResult &a, const RenderResult &b)
{
  const uint8_t *x = reinterpret_cast<const uint8_t *>(a.displayPixels.data());
  const uint8_t *y = reinterpret_cast<const uint8_t *>(b.displayPixels.data());
  int n = 0;
  for (size_t i = 0; i < size_t(a.displayPixels.size()) && a.displayPixels.size() == b.displayPixels.size(); i++) {
    n += std::abs(int(x[4 * i]) - int(y[4 * i])) > 8 ? 1 : 0;
  }
  return n;
}

void testAreaSoft()
{
  for (const char *kind : {"area", "sun"}) {
    Host h;
    if (!makeScene(h, kind)) {
      return;
    }
    const bool sun = strcmp(kind, "sun") == 0;
    if (sun) {
      set(h, "lights[\"Lamp\"].illuminance", PropValue::ofFloat(80.0));
    }
    else {
      set(h, "lights[\"Lamp\"].luminousIntensity", PropValue::ofFloat(300.0));
    }
    /* The same light without a size, 16 samples: what only moves the pixels. */
    if (!sun) {
      set(h, "lights[\"Lamp\"].castShadows", PropValue::ofBool(false));
    }
    const RenderResult without = draw(h, "16 samples", 16);
    if (!sun) {
      set(h, "lights[\"Lamp\"].castShadows", PropValue::ofBool(true));
    }
    const RenderResult hard = draw(h, "one frame");
    if (sun) {
      set(h, "lights[\"Lamp\"].angle", PropValue::ofFloat(0.17));
    }
    const RenderResult one = draw(h, "one frame again"), soft = draw(h, "soft", 16);
    int ids = 0;
    for (int y = 0; y < 120; y += 3) {
      for (int x = 0; x < 160; x += 3) {
        ids += hard.idAt(x, y) != soft.idAt(x, y) ? 1 : 0;
      }
    }
    printf("%s: the soft shadow changes %d pixels from one frame's, and %d from 16 samples %s; %d ids differ\n", kind,
           changed(hard, soft), changed(without, soft), sun ? "without an angle" : "without a shadow", ids);
    check(difference(hard, one) == 0, "one frame reads no angle");
    check(changed(hard, soft) > 50 && changed(without, soft) > (sun ? 20 : 50), "the shadow is soft");
    check(ids == 0, "the ids are a single frame's");
    if (!sun) {
      const RenderResult slow = draw(h, "300 samples", 300, 32, 128);
      /* Only the warning about the size: the one about a slow call depends on the machine. */
      auto warned = [](const RenderResult &r, const char *what, const char *text) {
        bool found = false;
        for (const litestl::util::string &w : r.warningList) {
          printf("%s: %s\n", what, w.c_str());
          found = found || strstr(w.c_str(), text) != nullptr;
        }
        return found;
      };
      check(warned(slow, "300 samples", "1 light with a size and 300 samples"), "the warning at 300 samples");
      check(!warned(soft, "16 samples", "with a size and"), "no warning about the size at 16");
    }
  }
}

} // namespace sceneTests
