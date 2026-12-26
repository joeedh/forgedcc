/* An object's copies in the cut view (docs/renderer/copies.md), through forgedcc::render.
 *
 *   forgedcc_cut_instances_tests pick|compare|lines|scatter|turns warp|hardware
 *
 * - `pick`: a pixel's object and key are those of coredcc's pick. A pick gives each object's nearest hit alone, so pixels
 *   where one of those is on the side that the cut leaves out aren't compared. On a cut face, the point lies in the copy
 *   that the key names.
 * - `compare`: compareRenders of two cut pictures finds nothing after the list's order changes, and exactly one copy's
 *   pixels, its cut face among them, after its key changes.
 * - `lines`: on the cut through a fence of touching boards, outlines draw a line at each joint.
 * - `scatter`: light doesn't scatter from one cut board into the next, as with an object for each.
 * - `turns`: cut and uncut frames in turn, the plane moved and the list changed between them: always the picture that a new
 *   document gives, and only what changed is uploaded.
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "scenes.h"

#include <cmath>
#include <map>

using namespace instancescenes;
using litestl::math::double3;

namespace {

/* Through the yard's posts and blocks, aslant, so that every copy is cut or partly behind the plane. */
RenderSettings cutYard()
{
  RenderSettings s = yardSettings();
  s.cut.on = true;
  s.cut.point = double3(3.0, 2.0, 0.6);
  s.cut.normal = double3(0.35, -0.5, 1.0);
  return s;
}

/* Whether the point @p at of the world is in the copy of @p yard with the key @p key, within @p off. */
bool inCopy(const Yard &yard, const std::string &key, const double3 &at, double off)
{
  const int place = int(strtoull(key.c_str() + 16, nullptr, 16)) - 1;
  const coredcc::InstanceList &l = yard.list->list;
  if (place < 0 || place >= int(l.count())) {
    return false;
  }
  /* Where the two objects are (Yard's constructor). The copies of the first end at 2.5 in y, and those of the second start at
   * 5. */
  const double3 move = at[1] > 3.7 ? double3(1.0, 5.0, 0.0) : double3(0.5, -0.5, 0.0);
  const float *m = &l.transforms[place * 12];
  const double3 q(at[0] - move[0] - m[3], at[1] - move[1] - m[7], at[2] - move[2] - m[11]);
  /* The transforms turn, mirror and scale evenly, so the inverse is the transpose over the scale squared. */
  const double scale = double(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]);
  double p[3];
  for (int c = 0; c < 3; c++) {
    p[c] = (m[c] * q[0] + m[4 + c] * q[1] + m[8 + c] * q[2]) / scale;
  }
  const auto in = [&](const double (&lo)[3], const double (&hi)[3]) {
    bool all = true;
    for (int c = 0; c < 3; c++) {
      all = all && p[c] >= lo[c] - off && p[c] <= hi[c] + off;
    }
    return all;
  };
  return l.prototype[place] == 0 ? in({0, 0, 0}, {0.5, 0.25, 2}) || in({0.5, 0, 1.5}, {1, 0.25, 1.75})
                                 : in({0, 0, 0}, {1, 1, 0.5});
}

void testPick()
{
  Yard yard;
  const RenderSettings s = cutYard();
  const RenderResult r = renderDocument(yard.host, s);
  if (!checkOk(r.status, "the picture")) {
    return;
  }
  const coredcc::View view = viewOf(r);
  coredcc::PickOptions options;
  options.maxHits = 64;
  const double3 n = s.cut.normal * (1.0 / std::sqrt(s.cut.normal.dot(s.cut.normal)));
  const double3 eye = r.cameraEye;
  int asked = 0, cut = 0, copies = 0, wrongObject = 0, wrongKey = 0, outside = 0;
  for (int y = 0; y < r.height; y += 2) {
    for (int x = 0; x < r.width; x += 2) {
      const std::string key = r.instanceAt(x, y).c_str();
      if (r.isCut(x, y)) {
        cut++;
        const double3 at = r.positionAt(x, y);
        CHECK(std::fabs(n.dot(at - s.cut.point)) < 1e-3);
        outside += key.empty() ? 0 : !inCopy(yard, key, at, 0.03);
        copies += !key.empty();
        continue;
      }
      const coredcc::script::PickResult p = coredcc::script::pick(yard.host.context(), view, x + 0.5, y + 0.5, options);
      if (!checkOk(p.status, "a pick")) {
        return;
      }
      std::string object, hitKey;
      double nearest = 1e30;
      bool gone = false;
      for (const auto &hit : p.value.hits) {
        const double3 h(hit.point[0], hit.point[1], hit.point[2]);
        const double d = (h - eye).dot(h - eye);
        gone = gone || n.dot(h - s.cut.point) >= 0.0;
        if (d < nearest) {
          nearest = d;
          object = hit.object.c_str();
          hitKey = hit.instance >= 0 ? hit.instanceKey.c_str() : "";
        }
      }
      if (gone) {
        continue;
      }
      asked++;
      wrongObject += object != std::string(r.objectOf(r.idAt(x, y)).c_str());
      wrongKey += hitKey != key;
      copies += !key.empty();
    }
  }
  printf("%d pixels of cut faces, %d others, %d of copies; another object at %d, another key at %d, a cut face outside its "
         "copy at %d\n",
         cut, asked, copies, wrongObject, wrongKey, outside);
  CHECK(cut > 300 && copies > 500);
  CHECK(wrongObject <= 12 && wrongKey <= 12 && outside == 0); /* pixels whose centre is on an edge */
}

void testCompare()
{
  Yard yard;
  const RenderResult before = renderDocument(yard.host, cutYard());
  if (!checkOk(before.status, "before")) {
    return;
  }
  auto difference = [&](const char *what) {
    RenderSettings s = cutYard();
    checkOk(s.useCameraOf(before), "the camera");
    const RenderDifference d = compareRenders(before, renderDocument(yard.host, s));
    checkOk(d.status, what);
    printf("%s: %d changed, %d only shaded\n", what, int(d.changedPixels), int(d.shadedPixels));
    return d;
  };
  int second = 0, face = 0;
  const string key = "00000000000000030000000000000002";
  for (int y = 0; y < before.height; y++) {
    for (int x = 0; x < before.width; x++) {
      const bool is = before.instanceAt(x, y) == key;
      second += is;
      face += is && before.isCut(x, y);
    }
  }
  CHECK(face > 10 && second > face);
  yard.reverse();
  CHECK(difference("another order").same);
  yard.reverse();
  yard.list->list.keys[1] = coredcc::Hash128{77, 3};
  yard.list->changed();
  CHECK(difference("another copy in the place of the second").changedPixels == second);
}

/* The fence cut half way up, from above. */
RenderSettings cutFence()
{
  RenderSettings s = fenceSettings();
  s.ids = s.faces = true;
  s.lookFrom(1.0, -0.3, 6.0, 1.0, 0.025, 0.0);
  s.fovY = 0.4;
  checkOk(s.cutAt("top", 0.5), "the cut");
  return s;
}

/* How many runs of pixels that @p with has otherwise than @p without are on the cut faces' middle row. */
int joints(const RenderResult &with, const RenderResult &without)
{
  int low = with.height, high = -1;
  for (int y = 0; y < with.height; y++) {
    for (int x = 0; x < with.width; x++) {
      if (with.isCut(x, y)) {
        low = std::min(low, y);
        high = std::max(high, y);
      }
    }
  }
  int runs = 0;
  bool dark = false;
  for (int x = 0; high >= 0 && x < with.width; x++) {
    const int y = (low + high) / 2;
    const bool now = with.isCut(x, y) && with.displayPixels[y * with.width + x] != without.displayPixels[y * with.width + x];
    runs += now && !dark;
    dark = now;
  }
  return runs;
}

void testLines()
{
  FenceDocument listed(Fence::Listed), apart(Fence::Apart);
  for (const bool above : {true, false}) {
    RenderSettings s = above ? cutFence() : fenceSettings();
    checkOk(s.cutAt("top", 0.5), "the cut");
    s.ids = true;
    const RenderResult plain = draw(listed, s, "no lines");
    s.outline.on = true;
    const RenderResult a = draw(listed, s, "copies"), b = draw(apart, s, "objects");
    const int other = differ(a, b), drawn = differ(a, plain), runs = joints(a, plain);
    printf("%s: %d pixels differ from an object for each board, %d from no lines; %d lines along the cut\n",
           above ? "from above" : "aslant", other, drawn, runs);
    CHECK(other <= 8 && drawn > 200);
    /* At the two ends the line is on the cut face too. */
    CHECK(!above || runs == kBoards + 1);
  }
}

void testScatter()
{
  FenceDocument listed(Fence::Listed), apart(Fence::Apart), one(Fence::OneMesh);
  RenderSettings s = fenceSettings();
  checkOk(s.cutAt("top", 0.5), "the cut");
  const RenderResult plain = draw(listed, s, "no scattering");
  s.scatter.on = true;
  s.scatter.colorAfter = false;
  const RenderResult a = draw(listed, s, "copies"), b = draw(apart, s, "objects"), c = draw(one, s, "one mesh");
  const int other = differ(a, b), run = differ(a, c), all = differ(a, plain);
  printf("scattering: %d pixels differ from an object for each board, %d from one mesh, %d from none\n", other, run, all);
  CHECK(other <= 8 && run > 1000 && all > 1000);
}

int differentPixels(const RenderResult &a, const RenderResult &b)
{
  int n = 0;
  for (int i = 0; i < int(a.displayPixels.size()); i++) {
    n += a.displayPixels[i] != b.displayPixels[i] || a.idPixels[i] != b.idPixels[i] ||
         a.depthPixels[i] != b.depthPixels[i];
  }
  return n;
}

void testTurns()
{
  Yard yard;
  const auto shot = [&](Yard &y, double lower, const char *what) {
    RenderSettings s = lower < 0.0 ? yardSettings() : cutYard();
    s.cut.point[2] -= std::fmax(lower, 0.0);
    const RenderResult r = renderDocument(y.host, s);
    checkOk(r.status, what);
    return r;
  };
  std::map<double, RenderResult> expected;
  const auto matches = [&](const RenderResult &r, double lower, const char *what) {
    if (expected.count(lower) == 0) {
      Yard fresh;
      fresh.list->list = yard.list->list;
      fresh.list->changed();
      expected[lower] = shot(fresh, lower, "a new document");
    }
    const int other = differentPixels(r, expected[lower]), keys = differentKeys(r, expected[lower]);
    printf("%-34s %d other pixels, %d other keys; %d meshes, %g bytes, %d objects written, %d bundles\n", what, other, keys,
           r.meshesUploaded, r.bytesUploaded, r.objectsWritten, r.bundlesEncoded);
    CHECK(other == 0 && keys == 0);
  };
  matches(shot(yard, -1, "uncut"), -1, "uncut");
  matches(shot(yard, 0, "cut"), 0, "cut");
  for (int i = 0; i < 2; i++) {
    const RenderResult again = shot(yard, 0, "the same cut");
    matches(again, 0, "the same cut");
    CHECK(again.meshesUploaded == 0 && again.bytesUploaded == 0.0 && again.bundlesEncoded == 0);
    /* The meshes of the block stay on the GPU while it is cut, and what the cut made while it isn't, or not at all. */
    const RenderResult whole = shot(yard, -1, "uncut again");
    matches(whole, -1, "uncut again");
    CHECK(whole.meshesUploaded == 0);
    matches(shot(yard, 0, "cut again"), 0, "cut again");
  }
  const RenderResult lower = shot(yard, 0.1, "a lower plane");
  matches(lower, 0.1, "a lower plane");
  matches(shot(yard, 0, "back"), 0, "back");

  /* One copy moves, in both kinds of frames. */
  expected.clear();
  yard.list->list.transforms[4 * 12 + 3] -= 0.5f;
  yard.list->changed();
  matches(shot(yard, 0, "a copy moved, cut"), 0, "a copy moved, cut");
  matches(shot(yard, -1, "a copy moved, uncut"), -1, "a copy moved, uncut");
  expected.clear();
  yard.list->list.transforms[4 * 12 + 3] += 0.5f;
  yard.list->changed();
  matches(shot(yard, -1, "and back, uncut"), -1, "and back, uncut");
  matches(shot(yard, 0, "and back, cut"), 0, "and back, cut");
  /* And there are none for a while. */
  const coredcc::InstanceList all = yard.list->list;
  yard.list->list = coredcc::InstanceList();
  yard.list->changed();
  expected.clear();
  matches(shot(yard, 0, "no copies, cut"), 0, "no copies, cut");
  yard.list->list = all;
  yard.list->changed();
  expected.clear();
  matches(shot(yard, 0, "all again, cut"), 0, "all again, cut");
  matches(shot(yard, -1, "all again, uncut"), -1, "all again, uncut");
}

} // namespace

int main(int argc, char **argv)
{
  return runCase(argc, argv, {{"pick", testPick}, {"compare", testCompare}, {"lines", testLines}, {"scatter", testScatter},
                              {"turns", testTurns}});
}
