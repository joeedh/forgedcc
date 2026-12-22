/* scene_lights_v1 and scene_lights_v2 (stages 6a and 6b of docs/plans/2026-12-17-renderer-pipeline-implementation.md,
 * "Tests"): tests/data/scene_lights_v1.coredcc, saved before the light block had a member for each kind's unit, and
 * scene_lights_v2.coredcc, saved before it had sizes, draw the same bytes as the same scene made now by commands. The scene is the one
 * forgedcc_render_dump's `save-scene` made (tests/render/dump.cc, saveScene). scene_materials_v1: tests/data/
 * scene_materials_v1.coredcc, saved before subsurface scattering changed the material, the same as materials_v1.h's
 * scene made now, with the default settings and with "studio". */
#include "lights_v1.h"
#include "materials_v1.h"
#include "scene_cases.h"

#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/library_io.h"
#include "coredcc/command/executor.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"

#include "litestl/util/alloc.h"

#include <cstdio>
#include <cstring>
#include <vector>

namespace sceneTests {

namespace {

using forgedcc::Host;
using forgedcc::RenderResult;
using forgedcc::RenderSettings;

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

/* saveScene's document, with the lights' values set through each kind's member. */
bool makeScene(Host &h)
{
  coredcc::Context &ctx = h.context();
  if (!checkOk(forgedcc::addBoxAt(h, "floor", 8.0, -4.0, -4.0, -8.0), "the floor") ||
      !checkOk(forgedcc::addBoxAt(h, "a", 1.0, -1.5, -0.5, 0.0), "box a") ||
      !checkOk(forgedcc::addBoxAt(h, "b", 0.8, 0.6, 0.2, 0.0), "box b") ||
      !checkOk(lights_v1::addLights(ctx, true), "the lights") ||
      !checkOk(coredcc::invoke(ctx, "render.camera.newObject(name='Cam' location=(5.0, -7.0, 4.0))").status(),
               "the camera"))
  {
    return false;
  }
  const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(renderkit::kLookAtCommand);
  coredcc::PropertyBag in = def->newInputs();
  return checkOk(in.set("object", coredcc::detail::pointerTo(*ctx.library(), named(h, coredcc::kObjectType, "Cam"))),
                 "the camera's object") &&
         checkOk(in.set("target", coredcc::PropValue::ofVec3(0.0, 0.0, 0.5)), "its target") &&
         checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), "looking at the boxes");
}

bool readFile(const char *path, std::vector<uint8_t> *out)
{
  FILE *f = fopen(path, "rb");
  if (f == nullptr) {
    return false;
  }
  for (int c = fgetc(f); c != EOF; c = fgetc(f)) {
    out->push_back(uint8_t(c));
  }
  fclose(f);
  return true;
}

RenderSettings settings()
{
  RenderSettings s;
  s.width = 480;
  s.height = 320;
  s.ids = s.depth = true;
  return s;
}

template <class T> bool same(const litestl::util::Vector<T> &a, const litestl::util::Vector<T> &b)
{
  return a.size() == b.size() && a.size() > 0 && memcmp(a.data(), b.data(), size_t(a.size()) * sizeof(T)) == 0;
}

using MakeScene = bool (*)(Host &);

bool makeMaterials(Host &h)
{
  return checkOk(materials_v1::makeScene(h), "the materials' scene");
}

void drawsAsMadeNow(const char *path, MakeScene make = makeScene, const char *preset = nullptr)
{
  printf("%s\n", path);
  std::vector<uint8_t> bytes;
  if (!check(readFile(path, &bytes), "reading the saved document")) {
    return;
  }
  Host *saved = forgedcc::newEmptyDocument();
  const bool loaded =
      checkOk(coredcc::loadLibrary(saved->context(), std::span<const uint8_t>(bytes.data(), bytes.size())).status(),
              "loading it") &&
      checkOk(forgedcc::useFirstScene(*saved), "its scene");
  if (loaded) {
    Host made;
    RenderSettings s = settings();
    if (preset != nullptr) {
      checkOk(s.usePreset(preset), preset);
      printf("the preset %s\n", preset);
    }
    if (make(made)) {
      const RenderResult a = forgedcc::renderDocument(*saved, s);
      const RenderResult b = forgedcc::renderDocument(made, s);
      if (checkOk(a.status, "drawing the saved document") && checkOk(b.status, "drawing the one made now")) {
        const bool display = same(a.displayPixels, b.displayPixels), depth = same(a.depthPixels, b.depthPixels),
                   ids = same(a.idPixels, b.idPixels);
        printf("saved and made now, at %dx%d on %s: the picture %s, the depth %s, the ids %s; %d warnings and %d\n",
               a.width, a.height, a.adapter.c_str(), display ? "the same" : "DIFFERENT", depth ? "the same" : "DIFFERENT",
               ids ? "the same" : "DIFFERENT", int(a.warningList.size()), int(b.warningList.size()));
        for (const litestl::util::string &w : a.warningList) {
          printf("  saved: %s\n", w.c_str());
        }
        check(display && depth && ids, "the same bytes");
        check(a.warningList.size() == b.warningList.size(), "the same warnings");
      }
    }
  }
  litestl::alloc::Delete(saved);
}

} // namespace

void testLightsV1()
{
  drawsAsMadeNow(FORGEDCC_TEST_DATA "/scene_lights_v1.coredcc");
}

void testLightsV2()
{
  drawsAsMadeNow(FORGEDCC_TEST_DATA "/scene_lights_v2.coredcc");
}

void testMaterialsV1()
{
  drawsAsMadeNow(FORGEDCC_TEST_DATA "/scene_materials_v1.coredcc", makeMaterials);
  drawsAsMadeNow(FORGEDCC_TEST_DATA "/scene_materials_v1.coredcc", makeMaterials, "studio");
}

} // namespace sceneTests
