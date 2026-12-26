/* The scene's lights, through forgedcc::render (C3 step 4, docs/plans/2026-12-03-c3-neutral-blocks.md).
 *
 *   forgedcc_scene_tests <case> warp|hardware
 *
 * Cases:
 * - match: a sun and an environment of the kit `render`, at EV100 15, draw the same picture as the settings' sun and
 *   environment with the same values pre-exposed by hand.
 * - mirror: a mirror-like metal (roughness 0) under 100 000 lux, the sun reflected straight into an orthographic
 *   camera, gives white pixels, not black or NaN ones. The radiance there is far over a half float's 65504; on
 *   D3D12 (WARP, RTX 5050) it is white without the main pass's clamp too, so this checks the result, not the clamp.
 * - camera_match, camera_fallback: the scene's camera (C3 step 5); see each.
 * - dark: a point light alone at the daylight exposure gives an almost black picture, and a warning saying so.
 * - picture_off: `picture` false with ids runs the prepass alone: no colors, the ids of a render with the picture, and
 *   no exposure warning under the scene's lights; a picture file without the picture is refused.
 * - position: for 200 pixels on a box 1 m away and on one 1 km away, positionAt is on the box's face within 1e-5 of
 *   the distance; the background has no hit and a zero position (renderer pipeline, stage 2a).
 * - camera_again: a framed render, then one with useCameraOf, are byte-identical; the same with a scene camera of
 *   EV100 9 and the scene's light (stage 2a).
 * - faces, preset: test_scene_inspect.cc (stage 3b).
 * - compare_*: test_scene_compare.cc (stage 3c).
 * - shadows_off: test_scene_shadows.cc (stage 4b).
 * - lights_v1, lights_v2: test_scene_lights.cc (stages 6a and 6b); materials_v1 there too (scattering, stage 0).
 * - area_units, area_scale, area_left_out, area_soft: test_scene_area.cc (stage 6b).
 * - hdr, transparent: test_scene_hdr.cc (stage 6d).
 * - sky: test_scene_sky.cc (stage 7).
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/extract/extract.h"

#include "scene_cases.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/block_list.h"
#include "coredcc/scene/commands.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using namespace forgedcc;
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

coredcc::BlockHandle named(Host &h, const char *type, const char *name)
{
  const coredcc::Library &lib = *h.context().library();
  coredcc::BlockHandle found;
  lib.forEach([&](coredcc::BlockHandle b, const coredcc::Datablock &d) {
    if (d.type() == coredcc::TypeId::of(type) && strcmp(d.name().c_str(), name) == 0) {
      found = b;
    }
  });
  return found;
}

/* Runs `id` with pointer inputs, and a vec3 input when `vecName` is given. */
bool runWith(Host &h, const char *id, std::initializer_list<std::pair<const char *, coredcc::BlockHandle>> pointers,
             const char *vecName = nullptr, double x = 0.0, double y = 0.0, double z = 0.0)
{
  coredcc::Context &ctx = h.context();
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(id);
  coredcc::PropertyBag in = def->newInputs();
  for (const auto &[name, b] : pointers) {
    CDCC_CHECK(in.set(name, coredcc::detail::pointerTo(*ctx.library(), b)).ok(), "a pointer input");
  }
  if (vecName) {
    CDCC_CHECK(in.set(vecName, coredcc::PropValue::ofVec3(x, y, z)).ok(), "a vector input");
  }
  return checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), id);
}

bool lookAt(Host &h, const char *object, double x, double y, double z)
{
  return runWith(h, renderkit::kLookAtCommand, {{"object", named(h, coredcc::kObjectType, object)}}, "target", x, y,
                 z);
}

void printWarnings(const RenderResult &r)
{
  for (int i = 0; i < r.warningCount(); i++) {
    printf("warning: %s\n", r.warning(i).c_str());
  }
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

void testMatch()
{
  const float k = render::extract::exposureScale(15.0);
  /* The scene's: a sun at (2, -3, 4) looking at the origin, and a constant environment. */
  Host scene;
  if (!checkOk(addBoxAt(scene, "box", 1.0, 0.0, 0.0, 0.0), "a box") ||
      !run(scene, "render.light.newObject(name='Sun' kind='sun' location=(2.0, -3.0, 4.0))") ||
      !run(scene, "render.light.newObject(name='Sky' kind='environment')") ||
      !lookAt(scene, "Sun", 0.0, 0.0, 0.0))
  {
    return;
  }
  coredcc::setValueUndo(scene.context(), "lights[\"Sky\"].intensity", coredcc::PropValue::ofFloat(3000.0)).ignore();
  RenderSettings fromScene = framed(128, 96);
  RenderResult a = renderDocument(scene, fromScene);
  printWarnings(a);
  if (!checkOk(a.status, "rendering with the scene's lights")) {
    return;
  }

  /* The settings': the same values, pre-exposed here. */
  Host plain;
  checkOk(addBoxAt(plain, "box", 1.0, 0.0, 0.0, 0.0), "a box");
  RenderSettings fromSettings = framed(128, 96);
  const double len = std::sqrt(4.0 + 9.0 + 16.0);
  fromSettings.sunDirection = litestl::math::double3(-2.0 / len, 3.0 / len, -4.0 / len);
  fromSettings.sunIntensity = double(100000.0f * k);
  fromSettings.environmentColor = litestl::math::double3(3000.0f * k, 3000.0f * k, 3000.0f * k);
  RenderResult b = renderDocument(plain, fromSettings);
  if (!checkOk(b.status, "rendering with the settings' lights")) {
    return;
  }
  CHECK(strcmp(a.lightsFrom.c_str(), "scene") == 0 && strcmp(b.lightsFrom.c_str(), "settings") == 0);
  CHECK(a.lights == 2 && a.objectsSkipped == 0 && a.warningCount() == 0);
  int worst = 0;
  for (int y = 0; y < 96; y++) {
    for (int x = 0; x < 128; x++) {
      for (int c = 0; c < 3; c++) {
        worst = std::max(worst, std::abs(channel(a.colorAt(x, y), c) - channel(b.colorAt(x, y), c)));
      }
    }
  }
  printf("sun %g, environment %g after exposure; the largest difference is %d of 255\n", 100000.0f * k, 3000.0f * k,
         worst);
  CHECK(worst <= 1);
  CHECK(channel(a.colorAt(64, 48), 0) > 20); /* the box is lit, not black */
}

void testMirror()
{
  Host h;
  if (!checkOk(addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box") ||
      !run(h, "render.material.new(name='Mirror' metallic=1.0 roughness=0.0)") ||
      !run(h, "render.light.newObject(name='Sun' kind='sun' location=(0.5, 0.5, 10.0))") ||
      !lookAt(h, "Sun", 0.5, 0.5, 0.0) ||
      !runWith(h, renderkit::kAssignMaterialCommand,
               {{"target", named(h, coredcc::kObjectType, "box")},
                {"material", named(h, renderkit::kMaterialType, "Mirror")}}))
  {
    return;
  }
  RenderSettings s = framed(64, 64);
  s.frameAll = false;
  s.orthographic = true;
  s.orthoHeight = 2.0;
  s.lookFrom(0.5, 0.5, 5.0, 0.5, 0.5, 0.0);
  s.up = litestl::math::double3(0.0, 1.0, 0.0);
  RenderResult r = renderDocument(h, s);
  printWarnings(r);
  if (!checkOk(r.status, "rendering the mirror")) {
    return;
  }
  const double c = r.colorAt(32, 32);
  printf("the top face's centre: %d %d %d\n", channel(c, 0), channel(c, 1), channel(c, 2));
  CHECK(channel(c, 0) >= 250 && channel(c, 1) >= 250 && channel(c, 2) >= 250);
}

void testDark()
{
  Host h;
  if (!checkOk(addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box") ||
      !run(h, "render.light.newObject(name='Bulb' kind='point' location=(2.0, -2.0, 2.0))"))
  {
    return;
  }
  RenderResult r = renderDocument(h, framed(64, 48));
  printWarnings(r);
  if (!checkOk(r.status, "rendering by a bulb")) {
    return;
  }
  bool said = false;
  for (int i = 0; i < r.warningCount(); i++) {
    said = said || strstr(r.warning(i).c_str(), "almost black") != nullptr;
  }
  CHECK(said);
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

bool hasWarning(const RenderResult &r, const char *text)
{
  for (int i = 0; i < r.warningCount(); i++) {
    if (strstr(r.warning(i).c_str(), text) != nullptr) {
      return true;
    }
  }
  return false;
}

/*
 * Under a sun and a sky, a scene camera at (6, -8, 5) looking at the origin, with EV100 16, draws what lookFrom does with the same eye
 * and target at EV100 16; at EV100 15 the picture differs, so the camera's exposure is what was used. lookFrom
 * wins over the scene's camera under "auto".
 */
void testCameraMatch()
{
  Host h;
  if (!checkOk(addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box") ||
      !run(h, "render.light.newObject(name='Sun' kind='sun' location=(2.0, -3.0, 4.0))") ||
      !lookAt(h, "Sun", 0.0, 0.0, 0.0) || !run(h, "render.light.newObject(name='Sky' kind='environment')") ||
      !run(h, "render.camera.newObject(name='Cam' location=(6.0, -8.0, 5.0))") ||
      !lookAt(h, "Cam", 0.0, 0.0, 0.0))
  {
    return;
  }
  checkOk(coredcc::setValueUndo(h.context(), "cameras[\"Cam\"].exposure", coredcc::PropValue::ofFloat(16.0)),
          "EV100 16");
  RenderResult a = renderDocument(h, framed(128, 96));
  printWarnings(a);
  RenderSettings same = framed(128, 96);
  same.lookFrom(6.0, -8.0, 5.0, 0.0, 0.0, 0.0);
  same.ev100 = 16.0;
  RenderResult b = renderDocument(h, same);
  same.ev100 = 15.0;
  RenderResult c = renderDocument(h, same);
  if (!checkOk(a.status, "from the scene's camera") || !checkOk(b.status, "from lookFrom") ||
      !checkOk(c.status, "from lookFrom at EV100 15"))
  {
    return;
  }
  const int ab = largestDifference(a, b), ac = largestDifference(a, c);
  printf("camera %s, then %s: %d of 255 apart; at EV100 15, %d apart\n", a.cameraFrom.c_str(), b.cameraFrom.c_str(),
         ab, ac);
  CHECK(strcmp(a.cameraFrom.c_str(), "scene") == 0 && strcmp(b.cameraFrom.c_str(), "settings") == 0);
  CHECK(a.cameras == 1 && a.lights == 2 && a.objectsSkipped == 0 && a.warningCount() == 0);
  CHECK(ab <= 1 && ac > 20);
}

/* A deleted camera, or one taken out of the scene, falls back to the render's own camera with a warning; undone,
 * the scene's camera is used again. cameraFrom "scene" without a camera fails, saying why. */
void testCameraFallback()
{
  Host h;
  if (!checkOk(addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box") ||
      !run(h, "render.camera.newObject(name='Cam' location=(6.0, -8.0, 5.0))") || !lookAt(h, "Cam", 0.0, 0.0, 0.0))
  {
    return;
  }
  coredcc::Context &ctx = h.context();
  const coredcc::BlockId id = ctx.library()->get(named(h, coredcc::kObjectType, "Cam"))->id();
  const coredcc::PropValue list = coredcc::blockList(std::span<const coredcc::BlockId>(&id, 1));
  const std::string objects = "objects=[\"" + coredcc::formatRef(ctx.runtime(), list.listItem(0).asPointer()) + "\"]";
  auto from = [&](const char *expect, const char *warning) {
    RenderResult r = renderDocument(h, framed(64, 48));
    printWarnings(r);
    CHECK(r.status.ok() && strcmp(r.cameraFrom.c_str(), expect) == 0);
    CHECK(warning == nullptr ? r.warningCount() == 0 : hasWarning(r, warning));
  };
  from("scene", nullptr);
  if (!run(h, ("core.object.delete(" + objects + ")").c_str())) {
    return;
  }
  from("settings", "The scene's camera was deleted");
  checkOk(ctx.executor()->undo(ctx), "undoing the delete");
  from("scene", nullptr);
  if (!run(h, ("core.scene.unlink(" + objects + ")").c_str())) {
    return;
  }
  from("settings", "isn't in the scene");
  RenderSettings forced = framed(64, 48);
  forced.cameraFrom = "scene";
  RenderResult r = renderDocument(h, forced);
  printf("forced: %s\n", r.status.toString().c_str());
  CHECK(r.status.code() == coredcc::StatusCode::FailedPrecondition &&
        strstr(r.status.message(), "but the scene's camera 'Cam' isn't in the scene") != nullptr &&
        strstr(r.status.message(), "own camera") == nullptr);
}

void testPictureOff()
{
  Host h;
  if (!checkOk(addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box") ||
      !run(h, "render.light.newObject(name='Bulb' kind='point' location=(2.0, -2.0, 2.0))"))
  {
    return;
  }
  RenderSettings s = framed(64, 48);
  s.picture = false;
  s.ids = true;
  RenderResult off = renderDocument(h, s);
  printWarnings(off);
  if (!checkOk(off.status, "without the picture")) {
    return;
  }
  s.picture = true;
  RenderResult on = renderDocument(h, s);
  if (!checkOk(on.status, "with the picture")) {
    return;
  }
  std::string passes;
  for (const litestl::util::string &p : off.passes()) {
    passes += std::string(passes.empty() ? "" : " ") + p.c_str();
  }
  printf("without the picture: %s; colorAt %g; with it, %d passes\n", passes.c_str(), off.colorAt(32, 24),
         int(on.passes().size()));
  CHECK(passes == "prepass" && off.colorAt(32, 24) == -1.0 && on.colorAt(32, 24) >= 0.0);
  CHECK(off.warningCount() == 0 && hasWarning(on, "almost black"));
  bool sameIds = off.idPixels.size() == on.idPixels.size() && off.idPixels.size() > 0;
  for (int i = 0; sameIds && i < int(off.idPixels.size()); i++) {
    sameIds = off.idPixels[i] == on.idPixels[i];
  }
  CHECK(sameIds && off.idAt(32, 24) > 0);
  s.picture = false;
  s.displayPath = "never.png";
  RenderResult refused = renderDocument(h, s);
  printf("a picture file without the picture: %s\n", refused.status.toString().c_str());
  CHECK(refused.status.code() == coredcc::StatusCode::InvalidArgument &&
        strstr(refused.status.message(), "A picture file was asked for, but `picture` is false.") != nullptr);
}

/* A box from the origin to @p size, seen from @p eye: 200 of its pixels, and the background's. */
void checkPositions(const char *what, double size, const double eye[3], const double target[3], double fovY,
                    double farClip)
{
  Host h;
  if (!checkOk(addBoxAt(h, "box", size, 0.0, 0.0, 0.0), "a box")) {
    return;
  }
  /* 256 pixels: D3D12 snaps vertices to 1/256 of a pixel, which moves the depth by that much of its slope across
   * a pixel. At 64 pixels that alone is 1e-5 of the distance on the near box. */
  const int n = 256;
  RenderSettings s = framed(n, n);
  s.picture = false;
  s.ids = true;
  s.depth = true;
  s.fovY = fovY;
  s.farClip = farClip;
  s.lookFrom(eye[0], eye[1], eye[2], target[0], target[1], target[2]);
  RenderResult r = renderDocument(h, s);
  printWarnings(r);
  if (!checkOk(r.status, what)) {
    return;
  }
  int hits = 0, background = 0;
  for (int i = 0; i < n * n; i++) {
    const int x = i % n, y = i / n;
    const litestl::math::double3 p = r.positionAt(x, y);
    hits += r.hit(x, y) ? 1 : 0;
    background += !r.hit(x, y) && p[0] == 0.0 && p[1] == 0.0 && p[2] == 0.0 && r.idAt(x, y) == 0 ? 1 : 0;
  }
  CHECK(hits >= 200 && background > 0 && hits + background == n * n);
  const int step = std::max(1, hits / 200);
  int checked = 0, seen = 0;
  double worst = 0.0;
  for (int i = 0; i < n * n && checked < 200; i++) {
    const int x = i % n, y = i / n;
    if (!r.hit(x, y) || seen++ % step != 0) {
      continue;
    }
    /* The face y = 0, within the box's square there. */
    const litestl::math::double3 p = r.positionAt(x, y);
    const double distance = std::sqrt((p[0] - eye[0]) * (p[0] - eye[0]) + (p[1] - eye[1]) * (p[1] - eye[1]) +
                                      (p[2] - eye[2]) * (p[2] - eye[2]));
    const double off = std::fabs(p[1]) / distance;
    const double slack = 1e-5 * distance;
    worst = std::max(worst, off);
    CHECK(off <= 1e-5 && p[0] >= -slack && p[0] <= size + slack && p[2] >= -slack && p[2] <= size + slack);
    checked++;
  }
  printf("%s: %d pixels hit, %d checked; the farthest off the face, %.3g of the distance; %d background\n", what,
         hits, checked, worst, background);
  CHECK(checked == 200);
}

void testPosition()
{
  const double nearEye[3] = {0.2, -1.0, 0.9}, nearTarget[3] = {0.5, 0.0, 0.5};
  checkPositions("a box 1 m away", 1.0, nearEye, nearTarget, 1.2, 1000.0);
  const double farEye[3] = {150.0, -1000.0, 260.0}, farTarget[3] = {200.0, 0.0, 200.0};
  checkPositions("a box 1 km away", 400.0, farEye, farTarget, 0.8, 5000.0);
}

/* Whether @p a and @p b have the same pixels, byte for byte, in every output they have. */
bool samePixels(const RenderResult &a, const RenderResult &b)
{
  auto same = [](const auto &x, const auto &y) {
    return x.size() == y.size() && (x.size() == 0 || memcmp(x.data(), y.data(), x.size() * sizeof(x[0])) == 0);
  };
  return same(a.displayPixels, b.displayPixels) && same(a.idPixels, b.idPixels) &&
         same(a.depthPixels, b.depthPixels) && same(a.normalPixels, b.normalPixels) && a.displayPixels.size() > 0;
}

void testCameraAgain()
{
  {
    Host h;
    if (!checkOk(addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box") ||
        !checkOk(addBoxAt(h, "far", 0.5, 3.0, 1.0, 0.2), "a second box"))
    {
      return;
    }
    RenderSettings s = framed(96, 64);
    s.ids = s.depth = s.normals = true;
    RenderResult a = renderDocument(h, s);
    RenderSettings again = framed(96, 64);
    again.ids = again.depth = again.normals = true;
    if (!checkOk(a.status, "framed") || !checkOk(again.useCameraOf(a), "useCameraOf")) {
      return;
    }
    RenderResult b = renderDocument(h, again);
    /* The same eye, target and up without the exact frame: only printed, as lookAt may or may not match. */
    again.hasExactCamera = false;
    RenderResult c = renderDocument(h, again);
    if (!checkOk(b.status, "with useCameraOf") || !checkOk(c.status, "from eye, target and up")) {
      return;
    }
    printf("framed, then with its camera: %s; from its eye, target and up alone: %s, colors %d of 255 apart\n",
           samePixels(a, b) ? "the same" : "different", samePixels(a, c) ? "the same" : "different",
           largestDifference(a, c));
    CHECK(samePixels(a, b));
    CHECK(strcmp(b.cameraFrom.c_str(), "settings") == 0 && !again.frameAll);
  }
  Host h;
  if (!checkOk(addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box") ||
      !run(h, "render.light.newObject(name='Bulb' kind='point' location=(2.0, -2.0, 2.0))") ||
      !run(h, "render.camera.newObject(name='Cam' location=(4.0, -5.0, 3.0))") || !lookAt(h, "Cam", 0.5, 0.5, 0.5))
  {
    return;
  }
  checkOk(coredcc::setValueUndo(h.context(), "cameras[\"Cam\"].exposure", coredcc::PropValue::ofFloat(9.0)),
          "EV100 9");
  RenderSettings s = framed(96, 64);
  s.ids = true;
  RenderResult a = renderDocument(h, s);
  printWarnings(a);
  RenderSettings again = framed(96, 64);
  again.ids = true;
  if (!checkOk(a.status, "from the scene's camera") || !checkOk(again.useCameraOf(a), "useCameraOf")) {
    return;
  }
  RenderResult b = renderDocument(h, again);
  if (!checkOk(b.status, "with useCameraOf")) {
    return;
  }
  printf("the scene's camera at EV100 %g, then its copy at EV100 %g (camera from the %s, lights from the %s): %s\n",
         a.ev100, b.ev100, b.cameraFrom.c_str(), b.lightsFrom.c_str(), samePixels(a, b) ? "the same" : "different");
  CHECK(strcmp(a.cameraFrom.c_str(), "scene") == 0 && strcmp(b.cameraFrom.c_str(), "settings") == 0);
  CHECK(strcmp(b.lightsFrom.c_str(), "scene") == 0 && a.ev100 == 9.0 && b.ev100 == 9.0);
  CHECK(samePixels(a, b) && channel(a.colorAt(48, 32), 0) > 20);
  RenderResult failed;
  failed.status = Status::error(coredcc::StatusCode::Internal, "a failed render");
  CHECK(again.useCameraOf(failed).code() == coredcc::StatusCode::FailedPrecondition);
}

} // namespace

bool sceneTests::checkOk(const Status &s, const char *what)
{
  return ::checkOk(s, what);
}

bool sceneTests::check(bool ok, const char *what)
{
  ::check(ok, what, 0);
  return ok;
}

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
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
  if (strcmp(which, "match") == 0) {
    testMatch();
  }
  else if (strcmp(which, "mirror") == 0) {
    testMirror();
  }
  else if (strcmp(which, "camera_match") == 0) {
    testCameraMatch();
  }
  else if (strcmp(which, "camera_fallback") == 0) {
    testCameraFallback();
  }
  else if (strcmp(which, "dark") == 0) {
    testDark();
  }
  else if (strcmp(which, "picture_off") == 0) {
    testPictureOff();
  }
  else if (strcmp(which, "position") == 0) {
    testPosition();
  }
  else if (strcmp(which, "camera_again") == 0) {
    testCameraAgain();
  }
  else if (strcmp(which, "faces") == 0) {
    sceneTests::testFaces();
  }
  else if (strcmp(which, "compare_moved") == 0) {
    sceneTests::testCompareMoved();
  }
  else if (strcmp(which, "compare_same") == 0) {
    sceneTests::testCompareSame();
  }
  else if (strcmp(which, "compare_triangulation") == 0) {
    sceneTests::testCompareTriangulation();
  }
  else if (strcmp(which, "compare_tolerance") == 0) {
    sceneTests::testCompareTolerance();
  }
  else if (strcmp(which, "compare_small_move") == 0) {
    sceneTests::testCompareSmallMove();
  }
  else if (strcmp(which, "compare_grazing") == 0) {
    sceneTests::testCompareGrazing();
  }
  else if (strcmp(which, "compare_edges") == 0) {
    sceneTests::testCompareEdges();
  }
  else if (strcmp(which, "compare_refused") == 0) {
    sceneTests::testCompareRefused();
  }
  else if (strcmp(which, "shadows_off") == 0) {
    sceneTests::testShadowsOff();
  }
  else if (strcmp(which, "sun_split") == 0) {
    sceneTests::testSunSplit();
  }
  else if (strcmp(which, "lights_v1") == 0) {
    sceneTests::testLightsV1();
  }
  else if (strcmp(which, "lights_v2") == 0) {
    sceneTests::testLightsV2();
  }
  else if (strcmp(which, "materials_v1") == 0) {
    sceneTests::testMaterialsV1();
  }
  else if (strcmp(which, "area_units") == 0) {
    sceneTests::testAreaUnits();
  }
  else if (strcmp(which, "area_scale") == 0) {
    sceneTests::testAreaScale();
  }
  else if (strcmp(which, "area_left_out") == 0) {
    sceneTests::testAreaLeftOut();
  }
  else if (strcmp(which, "area_soft") == 0) {
    sceneTests::testAreaSoft();
  }
  else if (strcmp(which, "hdr") == 0) {
    sceneTests::testHdr();
  }
  else if (strcmp(which, "sky") == 0) {
    sceneTests::testSky();
  }
  else if (strcmp(which, "transparent") == 0) {
    sceneTests::testTransparent();
  }
  else if (strcmp(which, "bounced") == 0) {
    sceneTests::testBounced();
  }
  else if (strcmp(which, "bounced_large") == 0) {
    sceneTests::testBouncedLarge();
  }
  else if (strcmp(which, "preset") == 0) {
    sceneTests::testPreset();
  }
  else {
    printf("usage: forgedcc_scene_tests match|mirror|dark|camera_match|camera_fallback|picture_off|position|camera_again|faces|preset|shadows_off|"
           "lights_v1|lights_v2|materials_v1|area_units|area_scale|area_left_out|area_soft|hdr|transparent|sky|bounced|bounced_large warp|hardware\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
