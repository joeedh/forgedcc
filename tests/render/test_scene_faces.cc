/* Faces through forgedcc::render (stage 3b of docs/plans/2026-12-17-renderer-pipeline-implementation.md), run by
 * forgedcc_scene_tests:
 * - scene_faces: a sheet of a box's six sides with `faces` on gives six different face paths, each of which parses
 *   and resolves. After an edit that removes the bottom face, the other five keep their paths, and none of the
 *   bottom view's pixels names the face that is gone. The face colors PNG is written. */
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

} // namespace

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
