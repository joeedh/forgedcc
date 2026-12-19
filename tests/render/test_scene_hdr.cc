/* The `.hdr` file and the transparent background through forgedcc::render (stage 6d of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md, "Tests"):
 * - hdr: under a scene environment of 250 nits, the file's background times hdrToNits is 250 within the format's 1%;
 *   under the settings' lights the values are the lights' own, whatever the exposure; the picture is the same bytes
 *   with and without the file; a path that can't be written, and a file without the picture, are errors; light the
 *   renderer can't hold carries a warning; a sheet's file and data files cover its tiles.
 * - transparent: an environment's picture is hidden and lights as before; the inspect preset, a sheet and
 *   compareRenders with a transparent background; both settings together carry one warning; no exposure warning for
 *   the empty part of the picture. */
#include "scene_cases.h"

#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/environment.h"

#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace sceneTests {

namespace {

#define CHECK(expr) check((expr), #expr)

using forgedcc::Host;
using forgedcc::RenderResult;
using forgedcc::RenderSettings;
using forgedcc::render::HdrImage;
using litestl::math::double3;

constexpr int kWidth = 96, kHeight = 72;

bool makeBox(Host &h)
{
  return checkOk(forgedcc::addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box");
}

RenderSettings plain()
{
  RenderSettings s;
  s.width = kWidth;
  s.height = kHeight;
  s.ids = true;
  return s;
}

bool read(const char *path, HdrImage *out)
{
  auto image = forgedcc::render::readHdrFile(path);
  if (!checkOk(image.status(), path)) {
    return false;
  }
  *out = *image;
  return true;
}

bool has(const RenderResult &r, const char *text, int times = 1)
{
  int n = 0;
  for (int i = 0; i < r.warningCount(); i++) {
    n += strstr(r.warning(i).c_str(), text) != nullptr;
  }
  return n == times;
}

template <class V> bool same(const V &a, const V &b)
{
  return a.size() == b.size() && a.size() > 0 && memcmp(a.data(), b.data(), a.size() * sizeof(a[0])) == 0;
}

int alphaAt(const RenderResult &r, int x, int y)
{
  return int(r.displayPixels[y * r.width + x] >> 24);
}

/* The background's pixels: alpha 0 and color 0 everywhere no object is seen nearby, and how many. */
bool emptyIsClear(const RenderResult &r, int *empty, int *covered)
{
  bool ok = true;
  *empty = *covered = 0;
  for (int i = 0; i < int(r.displayPixels.size()); i++) {
    const uint32_t c = r.displayPixels[i];
    *empty += c == 0;
    *covered += (c >> 24) == 255;
    ok = ok && ((c >> 24) != 0 || c == 0);
  }
  return ok && *empty + *covered < int(r.displayPixels.size()); /* and some edge between */
}

} // namespace

void testHdr()
{
  {
    Host h;
    if (!makeBox(h) ||
        !checkOk(coredcc::invoke(h.context(), "render.light.newObject(name='Sky' kind='environment')").status(), "a sky") ||
        !checkOk(coredcc::setValueUndo(h.context(), "lights[\"Sky\"].intensity", coredcc::PropValue::ofFloat(250.0)),
                 "its intensity"))
    {
      return;
    }
    for (int accumulate : {1, 3}) {
      RenderSettings s = plain();
      s.ev100 = 7.0;
      s.accumulate = accumulate;
      const RenderResult without = forgedcc::renderDocument(h, s);
      s.hdrPath = "scene_hdr.hdr";
      const RenderResult r = forgedcc::renderDocument(h, s);
      HdrImage image;
      if (!checkOk(without.status, "without the file") || !checkOk(r.status, "with the file") ||
          !read("scene_hdr.hdr", &image) || !CHECK(image.width == kWidth && image.height == kHeight))
      {
        return;
      }
      const double nits = image.rgb[0] * r.hdrToNits;
      printf("%d samples: the sky of 250 nits is %.5f in the file, %.2f nits by hdrToNits %.3f at EV100 %g\n", accumulate,
             image.rgb[0], nits, r.hdrToNits, r.ev100);
      CHECK(std::fabs(nits / 250.0 - 1.0) <= 0.01 && std::fabs(r.hdrToNits / (1.2 * 128.0) - 1.0) < 1e-6);
      CHECK(same(without.displayPixels, r.displayPixels) && without.hdrToNits == 0.0 && r.warningCount() == 0);
    }
    /* Far more light than the renderer holds. */
    checkOk(coredcc::setValueUndo(h.context(), "lights[\"Sky\"].intensity", coredcc::PropValue::ofFloat(1e6)), "brighter");
    RenderSettings s = plain();
    s.ev100 = 0.0;
    s.hdrPath = "scene_hdr.hdr";
    const RenderResult bright = forgedcc::renderDocument(h, s);
    HdrImage image;
    if (!checkOk(bright.status, "too bright") || !read("scene_hdr.hdr", &image)) {
      return;
    }
    printf("a sky of %g after exposure: %g in the file; %s\n", 1e6 / bright.hdrToNits, double(image.rgb[0]),
           bright.warningCount() > 0 ? bright.warning(bright.warningCount() - 1).c_str() : "no warning");
    CHECK(image.rgb[0] >= 65000.0 * 0.99 && image.rgb[0] <= 65504.0 && has(bright, "the most the renderer holds"));
  }

  Host h;
  if (!makeBox(h)) {
    return;
  }
  RenderSettings s = plain();
  s.environmentColor = double3(0.5, 0.25, 0.125);
  s.exposure = 3.0;
  s.hdrPath = "scene_hdr.hdr";
  const RenderResult r = forgedcc::renderDocument(h, s);
  HdrImage image;
  if (!checkOk(r.status, "the settings' lights") || !read("scene_hdr.hdr", &image)) {
    return;
  }
  printf("the settings' environment (0.5, 0.25, 0.125) at exposure 3: (%g, %g, %g); hdrToNits %g\n", double(image.rgb[0]),
         double(image.rgb[1]), double(image.rgb[2]), r.hdrToNits);
  CHECK(image.rgb[0] == 0.5f && image.rgb[1] == 0.25f && image.rgb[2] == 0.125f && r.hdrToNits == 0.0);

  RenderSettings nowhere = s;
  nowhere.hdrPath = "no/such/folder/picture.hdr";
  const RenderResult unwritten = forgedcc::renderDocument(h, nowhere);
  RenderSettings noPicture = s;
  noPicture.picture = false;
  const RenderResult refused = forgedcc::renderDocument(h, noPicture);
  printf("no such folder: %s\nwithout the picture: %s\n", unwritten.status.toString().c_str(),
         refused.status.toString().c_str());
  CHECK(strstr(unwritten.status.message(), "can't write the .hdr file no/such/folder/picture.hdr") != nullptr);
  CHECK(refused.status.code() == coredcc::StatusCode::InvalidArgument &&
        strstr(refused.status.message(), "Leave out hdrPath") != nullptr);

  /* A sheet's files cover it, also those whose data only their path asks for. */
  s.depthPath = "scene_hdr.pfm";
  s.accumulate = 2;
  const RenderResult sheet = forgedcc::renderSheet(h, s, "front, top");
  s.view = "top";
  s.hdrPath = "scene_hdr_top.hdr";
  s.depthPath = "";
  const RenderResult top = forgedcc::renderDocument(h, s);
  HdrImage tiles, one;
  if (!checkOk(sheet.status, "a sheet") || !checkOk(top.status, "its second view") || !read("scene_hdr.hdr", &tiles) ||
      !read("scene_hdr_top.hdr", &one) || !CHECK(tiles.width == 2 * kWidth && tiles.height == kHeight))
  {
    return;
  }
  int differ = 0;
  for (int y = 0; y < kHeight; y++) {
    differ += memcmp(&tiles.rgb[(y * 2 * kWidth + kWidth) * 3], &one.rgb[y * kWidth * 3], kWidth * 12) != 0;
  }
  printf("a sheet's .hdr: %d rows of the second tile differ from the view alone\n", differ);
  CHECK(differ == 0);
}

void testTransparent()
{
  Host h;
  if (!makeBox(h)) {
    return;
  }
  /* An environment with a picture: the box's own render, as a file. */
  RenderSettings s = plain();
  s.hdrPath = "scene_sky.hdr";
  s.environmentColor = double3(0.6, 0.8, 1.0);
  if (!checkOk(forgedcc::renderDocument(h, s).status, "the environment's picture")) {
    return;
  }
  s.hdrPath = "";
  s.environmentPath = "scene_sky.hdr";
  s.normals = s.depth = true;
  const RenderResult opaque = forgedcc::renderDocument(h, s);
  s.transparent = true;
  const RenderResult clear = forgedcc::renderDocument(h, s);
  if (!checkOk(opaque.status, "over the environment") || !checkOk(clear.status, "transparent")) {
    return;
  }
  int empty, covered, differ = 0;
  CHECK(emptyIsClear(clear, &empty, &covered));
  for (int i = 0; i < int(clear.displayPixels.size()); i++) {
    differ += (clear.displayPixels[i] >> 24) == 255 && clear.displayPixels[i] != opaque.displayPixels[i];
  }
  printf("an environment's picture hidden: %d pixels empty, %d covered, %d of those lit another way\n", empty, covered,
         differ);
  CHECK(empty > 1000 && covered > 1000 && differ == 0 && clear.warningCount() == 0);

  /* Compared: with itself nothing differs; with the opaque one nothing changed, and the background looks different. */
  const RenderResult again = forgedcc::renderDocument(h, s);
  const forgedcc::RenderDifference none = forgedcc::compareRenders(clear, again);
  const forgedcc::RenderDifference background = forgedcc::compareRenders(opaque, clear);
  printf("compared with itself: %g changed, %g shaded; with the opaque one: %g changed, %g shaded\n",
         double(none.changedPixels), double(none.shadedPixels), double(background.changedPixels),
         double(background.shadedPixels));
  CHECK(none.status.ok() && none.same && none.shadedPixels == 0);
  CHECK(background.status.ok() && background.same && background.shadedPixels >= empty);

  RenderSettings both = s;
  both.hdrPath = "scene_hdr.hdr";
  const RenderResult warned = forgedcc::renderDocument(h, both);
  const RenderResult sheetWarned = forgedcc::renderSheet(h, both, "front, iso");
  CHECK(warned.status.ok() && warned.warningCount() == 1 && has(warned, "The .hdr file has no alpha"));
  CHECK(sheetWarned.status.ok() && has(sheetWarned, "The .hdr file has no alpha"));
  CHECK(same(warned.displayPixels, clear.displayPixels));

  RenderSettings inspect = plain();
  inspect.transparent = true;
  CHECK(inspect.usePreset("inspect").ok() && inspect.transparent);
  inspect.displayPath = "scene_transparent.png";
  const RenderResult preset = forgedcc::renderDocument(h, inspect);
  CHECK(preset.status.ok() && emptyIsClear(preset, &empty, &covered) && empty > 1000 && covered > 1000);
  const RenderResult sheet = forgedcc::renderSheet(h, inspect, "front, top, right, iso, left");
  /* Five views leave a place empty, which is clear too. */
  CHECK(sheet.status.ok() && sheet.width == 3 * kWidth && alphaAt(sheet, sheet.width - 1, sheet.height - 1) == 0 &&
        alphaAt(sheet, kWidth / 2, kHeight / 2) == 255 && alphaAt(sheet, 0, 0) == 0);

  /* For people to look at: FORGEDCC_RENDER_OUT names a directory to write larger pictures to. */
  if (const char *keep = getenv("FORGEDCC_RENDER_OUT")) {
    for (const char *name : {"inspect", "studio"}) {
      RenderSettings big;
      big.width = 384;
      big.height = 288;
      big.accumulate = 64;
      big.transparent = true;
      CHECK(big.usePreset(name).ok());
      big.displayPath = (std::string(keep) + "/render-transparent-" + name + ".png").c_str();
      checkOk(forgedcc::renderDocument(h, big).status, "a transparent picture to look at");
    }
  }

  /* A small, well lit box in a wide empty picture isn't "almost black". */
  if (!checkOk(coredcc::invoke(h.context(), "render.light.newObject(name='Sky' kind='environment')").status(), "a sky") ||
      !checkOk(coredcc::setValueUndo(h.context(), "lights[\"Sky\"].intensity", coredcc::PropValue::ofFloat(100.0)),
               "its intensity"))
  {
    return;
  }
  RenderSettings far = plain();
  far.transparent = true;
  far.ev100 = 6.0;
  far.lookFrom(15.0, -20.0, 12.0, 0.5, 0.5, 0.5);
  const RenderResult small = forgedcc::renderDocument(h, far);
  far.lookFrom(15.0, -20.0, 12.0, 30.0, -40.0, 24.0);
  const RenderResult nothing = forgedcc::renderDocument(h, far);
  far.lookFrom(15.0, -20.0, 12.0, 0.5, 0.5, 0.5);
  far.ev100 = 18.0;
  const RenderResult dark = forgedcc::renderDocument(h, far);
  printf("a small box: %d warnings; nothing in view: %d; the box at EV100 18: %d\n", small.warningCount(),
         nothing.warningCount(), dark.warningCount());
  CHECK(small.status.ok() && small.warningCount() == 0 && nothing.status.ok() && nothing.warningCount() == 0);
  CHECK(dark.status.ok() && has(dark, "almost black"));
}

} // namespace sceneTests
