/* Faces and the presets through forgedcc::render (see
 * docs/renderer/readable-data.md), run by forgedcc_scene_tests:
 * - scene_faces: a sheet of a box's six sides with `faces` on gives six different face paths, each of which parses
 *   and resolves. After an edit that removes the bottom face, the other five keep their paths, and none of the
 *   bottom view's pixels names the face that is gone. The face colors PNG is written.
 * - scene_preset: usePreset("inspect") and ("studio") change exactly their fields, and another name is an error that
 *   names the two. On the design's part, inspect's ids, depths and normals are those without it, and its passes and
 *   lights are what it promises. Writes scene_inspect.png and scene_inspect_faces.png. "studio" lights a scene
 *   without lights so that a box's three sides differ, and changes nothing under the scene's own. */
#include "doc_solids.h"
#include "scene_cases.h"

#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"

#include "coredcc/api/ref_text.h"
#include "coredcc/api/resolve.h"
#include "coredcc/base/kit.h"
#include "coredcc/command/executor.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/commands.h"

#include "ubertopo/dcc/edit_command.h"

#include <cstdio>
#include <cstring>
#include <string>

#define CHECK(expr) check((expr), #expr)

namespace sceneTests {

namespace {

namespace dcc = ubertopo::dcc;
using forgedcc::Host;
using forgedcc::RenderResult;
using forgedcc::RenderSettings;

/* test.killFace: removes face row `face` of the complex `block`, then rebuilds its regions. */
struct KillFace : dcc::EditCommand<double, KillFace> {
  static constexpr const char *kLabel = "test.killFace";
  coredcc::Result<coredcc::BlockHandle> target(coredcc::Context &ctx) const
  {
    return block_input(ctx);
  }
  coredcc::Status edit(dcc::EditSession<double> &s, coredcc::Context &ctx)
  {
    const uint32_t row = uint32_t(ctx.inputs()->get("face")->asInt());
    CDCC_TRY(s.txn("kill a face", [&](ubertopo::topo::Editor<double> &ed) {
      return ed.kill_face(ubertopo::topo::FaceRef(row));
    }));
    return s.rebuild_regions();
  }
  static litestl::binding::types::Struct<KillFace> *defineBindings()
  {
    auto *st = new litestl::binding::types::Struct<KillFace>("test::KillFace", sizeof(KillFace));
    UBERTOPO_BIND_EDIT_COMMAND(st);
    return st;
  }
};

/* The kit holding test.killFace, loaded after the host's (the host is strict: nothing outside a kit). */
coredcc::Status loadTestKit(Host &h)
{
  coredcc::KitDef def("forgedcc_scene_tests");
  def.version(1).uiName("forgedcc_scene_tests").description("Edits for forgedcc's scene tests.").dependency("ubertopo",
                                                                                                               1);
  def.registerFn([](coredcc::Runtime &rt) {
    coredcc::CommandDef cmd("test.killFace");
    cmd.input(coredcc::PropertyDef::pointerProp("block", coredcc::StructId()))
        .input(coredcc::PropertyDef::intProp("face").defaultValue(coredcc::PropValue::ofInt(0)));
    return coredcc::addNativeCommand<KillFace>(rt, std::move(cmd)).status();
  });
  return h.context().runtime().kits().add(std::move(def)).status();
}

const char *const kSides[6] = {"front", "back", "left", "right", "top", "bottom"};

/* The face path at the middle of each tile of @p r. */
void middles(const RenderResult &r, std::string out[6])
{
  for (int i = 0; i < 6 && i < int(r.tiles.size()); i++) {
    const RenderResult::Tile &t = r.tiles[i];
    out[i] = r.faceAt(t.x + t.width / 2, t.y + t.height / 2).c_str();
  }
}

/* The settings' fields as text, but for the hidden lists and the exact camera. */
std::string describe(const RenderSettings &s)
{
  char buf[4096];
  const auto v3 = [](const litestl::math::double3 &v) { return std::to_string(v[0]) + "," + std::to_string(v[1]) +
                                                               "," + std::to_string(v[2]); };
  snprintf(buf, sizeof(buf),
           "%d %d %d %s|%s|%s ao %d %g %g outline %d %g %g %g cavity %d %g %g %g sharpen %d %g frame %d %s %s %s %d "
           "%g %g %g %g sun %s %s %g %d env %s %s %g exp %g %g %s %s %s %d paths %s|%s|%s|%s|%s|%s|%s|%s out %d %d %d %d hdr %s %d acc %d %d sky %d "
           "bounced %d %d",
           s.width, s.height, int(s.picture), s.view.c_str(), s.frameOn.c_str(), s.backFaces.c_str(), int(s.ao.on),
           s.ao.radius, s.ao.strength, int(s.outline.on), s.outline.strength, s.outline.width, s.outline.smoothAngle,
           int(s.cavity.on), s.cavity.ridge, s.cavity.valley, s.cavity.width, int(s.sharpen.on), s.sharpen.strength,
           int(s.frameAll), v3(s.eye).c_str(), v3(s.target).c_str(), v3(s.up).c_str(), int(s.orthographic), s.fovY,
           s.orthoHeight, s.nearClip, s.farClip, v3(s.sunDirection).c_str(), v3(s.sunColor).c_str(), s.sunIntensity,
           int(s.sunShadowed), v3(s.environmentColor).c_str(), s.environmentPath.c_str(), s.environmentIntensity,
           s.exposure, s.ev100, s.lightsFrom.c_str(), s.cameraFrom.c_str(), s.toneMap.c_str(), s.samples,
           s.displayPath.c_str(), s.depthPath.c_str(), s.normalPath.c_str(), s.idPath.c_str(), s.idPngPath.c_str(),
           s.idColorsPath.c_str(), s.depthPngPath.c_str(), s.faceColorsPath.c_str(), int(s.depth), int(s.ids),
           int(s.normals), int(s.faces), s.hdrPath.c_str(), int(s.transparent), s.accumulate, s.pointShadowSize,
           int(s.environmentShadows), int(s.bouncedLight.on), s.bouncedLight.rays);
  return buf;
}

bool samePixels(const RenderResult &a, const RenderResult &b)
{
  auto same = [](const auto &x, const auto &y) {
    return x.size() == y.size() && x.size() > 0 && memcmp(x.data(), y.data(), x.size() * sizeof(x[0])) == 0;
  };
  return same(a.idPixels, b.idPixels) && same(a.depthPixels, b.depthPixels) && same(a.normalPixels, b.normalPixels);
}

} // namespace

/* What a box looks like from `iso` with "studio": in a scene without lights its three sides are bright and each has a
 * tone of its own. With a light in the scene, the preset's own light changes nothing. */
static void testStudioLight()
{
  Host h;
  if (!checkOk(forgedcc::addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box")) {
    return;
  }
  RenderSettings s;
  s.width = s.height = 64;
  s.view = "iso";
  s.normals = true;
  CHECK(s.usePreset("studio").ok());
  const RenderResult r = forgedcc::renderDocument(h, s);
  if (!checkOk(r.status, "studio without lights")) {
    return;
  }
  /* the mean of the green channel on the front, the right and the top */
  double sum[3] = {}, count[3] = {};
  for (int y = 0; y < r.height; y++) {
    for (int x = 0; x < r.width; x++) {
      const litestl::math::double3 n = r.normalAt(x, y);
      const int side = n[1] < -0.9 ? 0 : n[0] > 0.9 ? 1 : n[2] > 0.9 ? 2 : -1;
      if (side >= 0) {
        sum[side] += double((r.displayPixels[y * r.width + x] >> 8) & 0xff);
        count[side]++;
      }
    }
  }
  const double front = sum[0] / count[0], right = sum[1] / count[1], top = sum[2] / count[2];
  printf("studio without lights: front %.0f, right %.0f, top %.0f of 255; %d warnings\n", front, right, top,
         r.warningCount());
  CHECK(right > 80.0 && front > right + 25.0 && top > front + 5.0 && top < 250.0 && r.warningCount() == 0);

  if (!checkOk(coredcc::invoke(h.context(), "render.light.newObject(name='Sun' kind='sun')").status(), "a sun")) {
    return;
  }
  const RenderResult lit = forgedcc::renderDocument(h, s);
  const RenderSettings plain;
  s.sunDirection = plain.sunDirection;
  s.environmentColor = plain.environmentColor;
  const RenderResult same = forgedcc::renderDocument(h, s);
  CHECK(lit.status.ok() && same.status.ok() && lit.lightsFrom == litestl::util::string("scene"));
  CHECK(lit.displayPixels.size() > 0 && lit.displayPixels.size() == same.displayPixels.size() &&
        memcmp(lit.displayPixels.data(), same.displayPixels.data(), lit.displayPixels.size() * sizeof(uint32_t)) == 0);
}

void testPreset()
{
  const RenderSettings plain;
  RenderSettings inspect, studio;
  CHECK(inspect.usePreset("inspect").ok() && studio.usePreset("studio").ok());
  /* Undo exactly the preset's fields: then nothing else may differ. */
  RenderSettings back = inspect;
  back.ao.on = back.outline.on = back.cavity.on = back.faces = back.ids = false;
  back.toneMap = "aces";
  back.lightsFrom = "auto";
  const bool inspectSets = inspect.ao.on && inspect.outline.on && inspect.cavity.on && inspect.faces && inspect.ids &&
                           inspect.toneMap == litestl::util::string("plain") &&
                           inspect.lightsFrom == litestl::util::string("inspection");
  RenderSettings studioBack = studio;
  studioBack.ao.on = studioBack.sharpen.on = studioBack.environmentShadows = studioBack.bouncedLight.on = false;
  studioBack.sharpen.strength = plain.sharpen.strength;
  studioBack.scatter.on = plain.scatter.on;
  studioBack.sunDirection = plain.sunDirection;
  studioBack.environmentColor = plain.environmentColor;
  const bool studioSets = studio.ao.on && studio.sharpen.on && studio.sharpen.strength == 0.3 &&
                          studio.environmentShadows && !inspect.environmentShadows && studio.scatter.on &&
                          studio.bouncedLight.on && !inspect.bouncedLight.on &&
                          studio.environmentColor[0] == 0.3 && studio.sunDirection[0] == 0.45;
  RenderSettings other;
  const coredcc::Status unknown = other.usePreset("bright");
  const std::string message = unknown.message();
  printf("inspect sets its fields: %s, and only those: %s; studio: %s, %s; another name: %s\n",
         inspectSets ? "yes" : "no", describe(back) == describe(plain) ? "yes" : "no", studioSets ? "yes" : "no",
         describe(studioBack) == describe(plain) ? "yes" : "no", message.c_str());
  CHECK(inspectSets && describe(back) == describe(plain) && studioSets && describe(studioBack) == describe(plain));
  CHECK(!unknown.ok() && message.find("\"inspect\"") != std::string::npos &&
        message.find("\"studio\"") != std::string::npos && describe(other) == describe(plain));

  /* The design's part, from the prototype's camera: the data outputs don't change with the preset. */
  Host h;
  if (!checkOk(rtest::docsolids::addPrism(h, "part", rtest::docsolids::designPart()), "the design's part")) {
    return;
  }
  RenderSettings s;
  s.width = 512;
  s.height = 384;
  s.lookFrom(-190.0, -330.0, 330.0, 0.0, 0.0, 12.0);
  s.fovY = 0.42;
  s.ids = s.depth = s.normals = true;
  RenderResult without = forgedcc::renderDocument(h, s);
  CHECK(s.usePreset("inspect").ok());
  s.displayPath = "scene_inspect.png";
  s.faceColorsPath = "scene_inspect_faces.png";
  RenderResult with = forgedcc::renderDocument(h, s);
  if (!checkOk(without.status, "without the preset") || !checkOk(with.status, "with inspect")) {
    return;
  }
  std::string passes;
  for (int i = 0; i < int(with.passList.size()); i++) {
    passes += std::string(" ") + with.passList[i].c_str();
  }
  const int middle = with.width / 2 + (with.height / 2) * with.width;
  printf("inspect on the design's part: ids, depths and normals the same: %s; lights from %s; passes%s; the middle "
         "pixel's face %s\n",
         samePixels(without, with) ? "yes" : "no", with.lightsFrom.c_str(), passes.c_str(),
         with.faceAt(middle % with.width, middle / with.width).c_str());
  CHECK(samePixels(without, with) && with.lightsFrom == litestl::util::string("inspection"));
  CHECK(passes == " prepass_faces ao ao_blur main lines tone_map");
  CHECK(with.faceAt(with.width / 2, with.height / 2).size() > 0);
  testStudioLight();
}

void testFaces()
{
  Host h;
  if (!checkOk(forgedcc::addBoxAt(h, "box", 1.0, 0.0, 0.0, 0.0), "a box") || !checkOk(loadTestKit(h), "the test kit")) {
    return;
  }
  RenderSettings s;
  s.width = s.height = 64;
  s.faces = true;
  s.faceColorsPath = "scene_faces.png";
  const std::string sides = "front, back, left, right, top, bottom";
  RenderResult before = forgedcc::renderSheet(h, s, sides.c_str());
  if (!checkOk(before.status, "the sheet with faces") || !check(before.tiles.size() == 6, "six tiles")) {
    return;
  }
  std::string paths[6];
  middles(before, paths);
  coredcc::Context &ctx = h.context();
  int distinct = 0, resolved = 0;
  for (int i = 0; i < 6; i++) {
    printf("%s: %s\n", kSides[i], paths[i].c_str());
    bool unique = paths[i].size() > 0;
    for (int j = 0; j < i; j++) {
      unique = unique && paths[i] != paths[j];
    }
    distinct += unique ? 1 : 0;
    coredcc::Result<coredcc::StableRef> ref = coredcc::parseRef(ctx.runtime(), paths[i]);
    resolved += ref.ok() && coredcc::resolve(ctx, *ref).ok() ? 1 : 0;
  }
  printf("six sides: %d distinct paths, %d resolve; %d faces named in the sheet\n", distinct, resolved,
         int(before.faceKeys.size()));
  FILE *png = fopen("scene_faces.png", "rb");
  CHECK(distinct == 6 && resolved == 6 && before.faceKeys.size() == 6 && png != nullptr);
  if (png != nullptr) {
    fclose(png);
  }
  /* The box's bottom removed by an edit: its row is the face number drawn in the bottom tile. */
  const RenderResult::Tile &low = before.tiles[5];
  const uint32_t bottomRow = before.facePixels[(low.y + low.height / 2) * before.width + low.x + low.width / 2] - 1;
  coredcc::Result<coredcc::StableRef> bottom = coredcc::parseRef(ctx.runtime(), paths[5]);
  if (!check(bottom.ok(), "the bottom's path parses")) {
    return;
  }
  coredcc::Library &lib = *ctx.library();
  const coredcc::CommandDef *kill = ctx.runtime().ext<coredcc::CommandRegistry>().find("test.killFace");
  coredcc::PropertyBag in = kill->newInputs();
  CHECK(in.set("block", coredcc::detail::pointerTo(lib, lib.find(bottom->owner.block))).ok());
  CHECK(in.set("face", coredcc::PropValue::ofInt(int64_t(bottomRow))).ok());
  if (!checkOk(ctx.executor()->run(ctx, *kill, std::move(in)).status(), "removing the bottom")) {
    return;
  }
  RenderResult after = forgedcc::renderSheet(h, s, sides.c_str());
  if (!checkOk(after.status, "the sheet after the edit")) {
    return;
  }
  std::string again[6];
  middles(after, again);
  int kept = 0, gone = 0, bottomPixels = 0;
  for (int i = 0; i < 5; i++) {
    kept += again[i] == paths[i] ? 1 : 0;
    if (again[i] != paths[i]) {
      printf("%s now: %s\n", kSides[i], again[i].c_str());
    }
  }
  const RenderResult::Tile &t = after.tiles[5];
  for (int y = t.y; y < t.y + t.height; y++) {
    for (int x = t.x; x < t.x + t.width; x++) {
      const std::string p = after.faceAt(x, y).c_str();
      bottomPixels += p.size() > 0 ? 1 : 0;
      gone += p == paths[5] ? 1 : 0;
    }
  }
  printf("after removing the bottom (row %u): %d of 5 sides keep their paths; the bottom view has %d pixels on faces, %d on "
         "the one removed (%s)\n",
         bottomRow, kept, bottomPixels, gone, again[5].c_str());
  CHECK(kept == 5 && gone == 0);
}

} // namespace sceneTests
