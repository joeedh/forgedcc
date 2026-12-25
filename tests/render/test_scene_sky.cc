/* Shadows from the environment through forgedcc::render (see
 * docs/renderer/shadows.md), run by forgedcc_scene_tests:
 * - scene_sky: `environmentShadows` darkens the floor beside a box in an accumulated picture, also under an environment
 *   with a picture of its own. A single frame is the same bytes with it and says so, but for the preset "studio", which
 *   sets it without a note. A box left out of shadows darkens nothing. A repeated call writes nothing. */
#include "scene_cases.h"

#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"

#include <cstdio>
#include <cstring>
#include <string>

#define CHECK(expr) check((expr), #expr)

namespace sceneTests {

namespace {

using forgedcc::Host;
using forgedcc::RenderResult;
using forgedcc::RenderSettings;
using litestl::math::double3;

RenderSettings plain(int accumulate)
{
  RenderSettings s;
  s.width = s.height = 128;
  s.accumulate = accumulate;
  s.toneMap = "plain";
  s.sunIntensity = 0.0;
  s.environmentColor = double3(0.8, 0.8, 0.8);
  s.lookFrom(4.0, -6.0, 5.0, 0.5, 0.0, 0.0);
  return s;
}

bool samePicture(const RenderResult &a, const RenderResult &b)
{
  return a.displayPixels.size() > 0 && a.displayPixels.size() == b.displayPixels.size() &&
         memcmp(a.displayPixels.data(), b.displayPixels.data(), a.displayPixels.size() * sizeof(a.displayPixels[0])) == 0;
}

bool says(const RenderResult &r, const char *text)
{
  for (int i = 0; i < int(r.warningList.size()); i++) {
    if (strstr(r.warningList[i].c_str(), text) != nullptr) {
      return true;
    }
  }
  return false;
}

/* Pixels that @p b has darker than @p a by more than 4 of 255, and lighter; with @p tops, only of surfaces that face
 * up around the pixel too, from @p a's normals. */
void compare(const RenderResult &a, const RenderResult &b, int *darker, int *lighter, bool tops = false)
{
  *darker = *lighter = 0;
  for (int i = 0; i < int(a.displayPixels.size()) && i < int(b.displayPixels.size()); i++) {
    bool up = true;
    for (int k = 0; tops && k < 9; k++) {
      up = up && a.normalAt(i % a.width + k % 3 - 1, i / a.width + k / 3 - 1)[2] > 0.9;
    }
    if (!up) {
      continue;
    }
    const int d = int(a.displayPixels[i] & 255) - int(b.displayPixels[i] & 255);
    *darker += d > 4;
    *lighter += d < -4;
  }
}

} // namespace

void testSky()
{
  Host h;
  if (!checkOk(forgedcc::addBoxAt(h, "slab", 4.0, -2.0, -2.0, -4.0), "a slab") ||
      !checkOk(forgedcc::addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box"))
  {
    return;
  }
  auto render = [&](const RenderSettings &s, const char *what) {
    RenderResult r = forgedcc::renderDocument(h, s);
    checkOk(r.status, what);
    return r;
  };
  RenderSettings s = plain(64);
  const RenderResult off = render(s, "without");
  s.environmentShadows = true;
  const RenderResult on = render(s, "with"), again = render(s, "again");
  int darker, lighter;
  compare(off, on, &darker, &lighter);
  bool pass = false;
  for (int i = 0; i < int(on.passList.size()); i++) {
    pass = pass || on.passList[i] == litestl::util::string("environment_shadow");
  }
  printf("64 samples: %d pixels darker and %d lighter; the pass ran: %s; %d maps; again: %g bytes written\n", darker,
         lighter, pass ? "yes" : "no", int(on.shadowMaps), again.bytesUploaded);
  CHECK(darker > 300 && lighter == 0 && pass && on.shadowMaps == 64 && samePicture(on, again) && again.bytesUploaded == 0.0);
  CHECK(!says(on, "environmentShadows"));

  /* One sample: the setting does nothing, and says so when the script set it itself. */
  s.accumulate = 1;
  const RenderResult one = render(s, "one sample");
  s.environmentShadows = false;
  const RenderResult oneOff = render(s, "one sample without");
  RenderSettings studio = plain(1), old = plain(1);
  CHECK(studio.usePreset("studio").ok() && studio.environmentShadows);
  CHECK(studio.usePreset("studio").ok()); /* twice: still the preset's, so no note below */
  /* Bounced light takes the place of these shadows (test_scene_bounced.cc), so it is off here. */
  studio.bouncedLight.on = false;
  /* the preset has a light of its own (scene_preset checks it); here both have the plain one */
  studio.sunDirection = old.sunDirection;
  studio.environmentColor = old.environmentColor;
  old.ao.on = old.sharpen.on = true;
  old.sharpen.strength = 0.3;
  const RenderResult preset = render(studio, "studio"), before = render(old, "studio before stage 7");
  printf("one sample: the same picture: %s, a note: %s; studio the same as before: %s, a note: %s\n",
         samePicture(one, oneOff) ? "yes" : "no", says(one, "environmentShadows") ? "yes" : "no",
         samePicture(preset, before) ? "yes" : "no", says(preset, "environmentShadows") ? "yes" : "no");
  CHECK(samePicture(one, oneOff) && says(one, "environmentShadows does nothing in a single frame. Set accumulate"));
  CHECK(samePicture(preset, before) && !says(preset, "environmentShadows"));
  studio.accumulate = old.accumulate = 16;
  compare(render(old, "studio before, 16 samples"), render(studio, "studio, 16 samples"), &darker, &lighter);
  printf("studio with 16 samples: %d pixels darker and %d lighter than before\n", darker, lighter);
  CHECK(darker > 100);

  /* An environment with a picture: this scene's own. */
  RenderSettings make = plain(1);
  make.hdrPath = "scene_sky_light.hdr";
  if (!checkOk(forgedcc::renderDocument(h, make).status, "the environment's picture")) {
    return;
  }
  s = plain(64);
  s.environmentPath = "scene_sky_light.hdr";
  const RenderResult lit = render(s, "a picture");
  s.environmentShadows = true;
  compare(lit, render(s, "a picture, with"), &darker, &lighter);
  printf("under a picture: %d pixels darker and %d lighter\n", darker, lighter);
  CHECK(darker > 100 && lighter == 0);

  /* The box casts nothing: nothing then blocks the sky over the slab's top. The slab still blocks it below the box's
   * sides. */
  if (!setCastShadows(h, "box", false)) {
    return;
  }
  s = plain(64);
  s.normals = true;
  const RenderResult without = render(s, "left out, without");
  s.environmentShadows = true;
  compare(without, render(s, "left out"), &darker, &lighter, true);
  printf("the box left out of shadows: %d pixels of the tops darker and %d lighter\n", darker, lighter);
  CHECK(lighter == 0 && darker == 0);
}

} // namespace sceneTests
