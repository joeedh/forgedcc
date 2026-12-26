/* Which copy of a list a pixel shows (docs/renderer/copies.md), through forgedcc::render.
 *
 *   forgedcc_which_copy_tests pick|compare|lines|scatter warp|hardware [folder]
 *
 * - `pick`: RenderResult::instanceAt gives the key that coredcc's pick gives at the same pixel, on two objects that share a
 *   block with a mesh of its own and five copies; so do the object and the raw face number. A sheet's tiles agree with the
 *   views rendered alone. A result keeps its keys when the list changes, and another order of the list changes none.
 * - `compare`: compareRenders finds nothing changed after the list's order changes, exactly one copy's pixels after its key
 *   changes, and the copies' pixels after they are gone.
 * - `lines`: a fence of touching boards has the outlines and the cavity that it has with an object for each board.
 * - `scatter`: light doesn't scatter from one board into the next, as with an object for each.
 * With a folder, `lines` and `scatter` also write pictures for people there.
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "scenes.h"

#include <set>

using namespace instancescenes;

namespace {

std::string folder;

/* ---- pick and compare ---- */

void testPick()
{
  Yard yard;
  const RenderResult r = renderDocument(yard.host, yardSettings());
  if (!checkOk(r.status, "the picture")) {
    return;
  }
  const coredcc::View view = viewOf(r);
  checkOk(view.validate(), "the view");
  coredcc::PickOptions options;
  options.maxHits = 1;
  int asked = 0, otherObject = 0, otherKey = 0, otherFace = 0, copies = 0, floor = 0, empty = 0;
  std::set<std::string> seen;
  for (int y = 0; y < r.height; y += 2) {
    for (int x = 0; x < r.width; x += 2) {
      const coredcc::script::PickResult p = coredcc::script::pick(yard.host.context(), view, x + 0.5, y + 0.5, options);
      if (!checkOk(p.status, "a pick")) {
        return;
      }
      asked++;
      const std::string key = r.instanceAt(x, y).c_str();
      if (p.value.hits.size() == 0) {
        empty++;
        otherObject += r.idAt(x, y) != 0;
        otherKey += !key.empty();
        continue;
      }
      const auto &hit = p.value.hits[0];
      otherObject += !(r.objectOf(r.idAt(x, y)) == hit.object);
      const bool copy = hit.instance >= 0;
      otherKey += copy ? key != hit.instanceKey.c_str() : !key.empty();
      /* A copy's faces count down (docs/renderer/copies.md). */
      const int number = int(r.facePixels[y * r.width + x]) - 1;
      otherFace += number != (copy ? int(render::kMaxFaceNumber) - hit.element : hit.element);
      CHECK(!copy || r.faceAt(x, y).size() == 0);
      copies += copy;
      floor += !copy;
      if (copy) {
        seen.insert(std::string(hit.object.c_str()) + " " + key);
      }
    }
  }
  printf("%d pixels: %d of %d copies, %d of the block's own mesh, %d empty; another object at %d, key at %d, face at %d\n",
         asked, copies, int(seen.size()), floor, empty, otherObject, otherKey, otherFace);
  CHECK(copies > 1000 && floor > 1000 && empty > 1000 && seen.size() == 10);
  /* Only pixels whose centre is on an edge. */
  CHECK(otherObject <= 5 && otherKey <= 5 && otherFace <= 5);
  CHECK(r.instanceAt(-1, 0).size() == 0 && r.instanceAt(0, r.height).size() == 0);

  /* A sheet: its tiles have numbers of their own. */
  RenderSettings s;
  s.width = s.height = 120;
  s.faces = true;
  const RenderResult sheet = renderSheet(yard.host, s, "front, top, iso");
  if (checkOk(sheet.status, "the sheet") && CHECK(sheet.tiles.size() == 3)) {
    int shown = 0, others = 0;
    for (const RenderResult::Tile &t : sheet.tiles) {
      s.view = t.view;
      s.frameAll = true;
      const RenderResult one = renderDocument(yard.host, s);
      checkOk(one.status, "a view");
      for (int y = 0; y < s.height; y++) {
        for (int x = 0; x < s.width; x++) {
          shown += one.instanceAt(x, y).size() > 0;
          others += one.instanceAt(x, y) == sheet.instanceAt(t.x + x, t.y + y) ? 0 : 1;
        }
      }
    }
    printf("the sheet: %d pixels of copies, %d with another key\n", shown, others);
    CHECK(shown > 1000 && others == 0);
  }

  /* Another order, and then no copies at all: the first result still has its keys. */
  const RenderResult before = r;
  yard.reverse();
  const RenderResult turned = renderDocument(yard.host, yardSettings());
  CHECK(checkOk(turned.status, "the turned list") && differentKeys(before, turned) == 0);
  yard.list->list = coredcc::InstanceList();
  yard.list->changed();
  const RenderResult none = renderDocument(yard.host, yardSettings());
  int kept = 0, left = 0;
  for (int y = 0; y < r.height; y++) {
    for (int x = 0; x < r.width; x++) {
      kept += r.instanceAt(x, y).size() == 32;
      left += none.instanceAt(x, y).size() > 0;
    }
  }
  CHECK(checkOk(none.status, "the empty list") && kept > 4000 && left == 0 && differentKeys(before, r) == 0);
  RenderSettings without = yardSettings();
  without.faces = false;
  CHECK(renderDocument(yard.host, without).instancePixels.size() == 0);
}

void testCompare()
{
  Yard yard;
  const RenderResult before = renderDocument(yard.host, yardSettings());
  if (!checkOk(before.status, "before")) {
    return;
  }
  auto difference = [&](const char *what) {
    RenderSettings s = yardSettings();
    checkOk(s.useCameraOf(before), "the camera");
    const RenderDifference d = compareRenders(before, renderDocument(yard.host, s));
    checkOk(d.status, what);
    printf("%s: %d changed, %d only shaded\n", what, int(d.changedPixels), int(d.shadedPixels));
    return d;
  };
  int all = 0, second = 0;
  const string key = "00000000000000030000000000000002";
  for (int y = 0; y < before.height; y++) {
    for (int x = 0; x < before.width; x++) {
      all += before.instanceAt(x, y).size() > 0;
      second += before.instanceAt(x, y) == key;
    }
  }
  CHECK(second > 100 && all > second);
  yard.reverse();
  CHECK(difference("another order").same);
  yard.reverse();
  yard.list->list.keys[1] = coredcc::Hash128{77, 3};
  yard.list->changed();
  const RenderDifference other = difference("another copy in the place of the second");
  CHECK(other.changedPixels == second && other.objectList.size() == 2);
  yard.list->list = coredcc::InstanceList();
  yard.list->changed();
  /* Where the floor behind a copy has the same depth, normal and object, only the copy tells. */
  CHECK(difference("no copies").changedPixels >= all);
}

/* ---- lines and scatter ---- */

void picture(FenceDocument &d, RenderSettings s, const char *name)
{
  if (folder.empty()) {
    return;
  }
  s.width = 1280;
  s.height = 960;
  s.accumulate = 16;
  s.displayPath = (folder + "/" + name + ".png").c_str();
  draw(d, s, name);
}

void testLines()
{
  FenceDocument listed(Fence::Listed), apart(Fence::Apart);
  RenderSettings outline = fenceSettings(), cavity = fenceSettings(), both = fenceSettings();
  outline.outline.on = both.outline.on = true;
  cavity.cavity.on = both.cavity.on = true;
  const RenderResult plain = draw(listed, fenceSettings(), "no lines");
  for (const auto &[s, what] : {std::pair{&outline, "outlines"}, std::pair{&cavity, "cavity"}, std::pair{&both, "both"}}) {
    const RenderResult a = draw(listed, *s, what), b = draw(apart, *s, what);
    const int other = differ(a, b), drawn = differ(a, plain);
    printf("%s: %d pixels differ from an object for each board, %d from no lines\n", what, other, drawn);
    CHECK(other <= 8);
    CHECK(s == &cavity || drawn > 500);
  }

  /* From the front, half way up: a line at each end and at each of the seven joints. */
  RenderSettings front = fenceSettings();
  front.view = "front";
  front.frameAll = true;
  const RenderResult without = draw(listed, front, "the front");
  front.outline.on = true;
  const RenderResult with = draw(listed, front, "the front with outlines");
  int runs = 0;
  bool dark = false;
  for (int x = 0; x < with.width; x++) {
    const int at = with.height / 2 * with.width + x;
    const bool now = with.displayPixels[at] != without.displayPixels[at];
    runs += now && !dark;
    dark = now;
  }
  printf("%d lines along the fence\n", runs);
  CHECK(runs == kBoards + 1);
  picture(listed, outline, "fence_outlines");
}

void testScatter()
{
  FenceDocument listed(Fence::Listed), apart(Fence::Apart), one(Fence::OneMesh);
  RenderSettings s = fenceSettings();
  const RenderResult plain = draw(listed, s, "no scattering");
  s.scatter.on = true;
  s.scatter.colorAfter = false; /* so that the colors would run into each other */
  const RenderResult a = draw(listed, s, "copies"), b = draw(apart, s, "objects"), c = draw(one, s, "one mesh");
  CHECK(a.scatterObjects == 1 && b.scatterObjects == 2 * kBoards);
  const int other = differ(a, b), run = differ(a, c), all = differ(a, plain);
  printf("scattering: %d pixels differ from an object for each board, %d from one mesh, %d from none\n", other, run, all);
  CHECK(other <= 8 && run > 2000 && all > 2000);
  picture(listed, s, "fence_scatter");
}

} // namespace

int main(int argc, char **argv)
{
  folder = argc > 3 ? argv[3] : "";
  return runCase(argc, argv, {{"pick", testPick}, {"compare", testCompare}, {"lines", testLines}, {"scatter", testScatter}});
}
