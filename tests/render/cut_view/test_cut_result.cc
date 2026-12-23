/* What a script sets and reads of the cut view (cut_view/parts.h): settings, results, warnings, files, sheets, comparing,
 * and what a second call costs. */
#include "parts.h"

#include "forgedcc/host/render/cut.h"
#include "forgedcc/render/output/readable.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/set_property.h"
#include "coredcc/lib/library.h"
#include "coredcc/scene/object.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>

#include <process.h>

namespace cutview {

namespace {

namespace cut = forgedcc::render::cut;
using litestl::util::string;

/* A box, and a second one in it by 0.25 in x; the cut at y = 0.5 leaves 1 × 1 and 0.75 × 0.5 + 0.25 × 0.5 of overlap. */
std::vector<Part> twoBoxes()
{
  return {box("A", {0, 0, 0}, {1, 1, 1}), box("B", {0.75, 0, 0}, {1.75, 1, 0.5})};
}

int count(const RenderResult &r, int kind)
{
  int n = 0;
  for (uint8_t k : r.cutPixels) {
    n += k == kind;
  }
  return n;
}

bool refused(Host &h, const RenderSettings &s, const char *text)
{
  const RenderResult r = forgedcc::renderDocument(h, s);
  printf("refused: %s\n", r.status.ok() ? "no" : r.status.message());
  return !r.status.ok() && strstr(r.status.message(), text) != nullptr;
}

} // namespace

/* Bad values are refused, also with the cut off, by a message that names the field; cutAt's six sides. */
void testSettings()
{
  Host h;
  if (!addAll(h, twoBoxes())) {
    return;
  }
  const double inf = std::numeric_limits<double>::infinity(), nan = std::numeric_limits<double>::quiet_NaN();
  for (bool on : {false, true}) {
    RenderSettings base = dataSettings(32, 32);
    base.cut.on = on;
    RenderSettings s = base;
    s.cut.point[1] = nan;
    CHECK(refused(h, s, "cut.point is ("));
    s = base;
    s.cut.point = double3(1.7e308, 1.7e308, 0), s.cut.normal = double3(1, 1, 0);
    CHECK(refused(h, s, "which is too far off"));
    s = base;
    s.cut.normal = double3(0, 0, 0);
    CHECK(refused(h, s, "cut.normal is (0, 0, 0): give the direction to the side to leave out"));
    s.cut.normal = double3(0, inf, 0);
    CHECK(refused(h, s, "cut.normal is ("));
    s = base;
    s.cut.colorFrom = "material";
    CHECK(refused(h, s, "cut.colorFrom is \"material\": it must be \"settings\""));
    s = base;
    s.cut.most = -1;
    CHECK(refused(h, s, "cut.most is negative"));
    s = base;
    s.cut.color[0] = 1.5;
    CHECK(refused(h, s, "cut.color is (1.5, 0.25, 0.1): give red, green and blue from 0 to 1"));
    s = base;
    s.cut.overlapColor[2] = -0.1;
    CHECK(refused(h, s, "cut.overlapColor is (1, 0.8, -0.1)"));
    s.cut.overlapColor[2] = nan;
    CHECK(refused(h, s, "cut.overlapColor is ("));
  }
  const struct {
    const char *side;
    double3 point, normal;
  } sides[] = {{"front", {0, 0.5, 0}, {0, -1, 0}}, {"back", {0, 0.5, 0}, {0, 1, 0}}, {"left", {0.5, 0, 0}, {-1, 0, 0}},
               {"right", {0.5, 0, 0}, {1, 0, 0}},  {"top", {0, 0, 0.5}, {0, 0, 1}},  {"bottom", {0, 0, 0.5}, {0, 0, -1}}};
  for (const auto &side : sides) {
    RenderSettings s = dataSettings(64, 64);
    CHECK(s.cutAt(side.side, 0.5).ok() && s.cut.on && s.cut.point == side.point && s.cut.normal == side.normal);
    /* The view of that name looks straight at the cut. */
    s.view = side.side;
    const RenderResult r = draw(h, s, side.side);
    printf("%s: %d pixels of cut faces\n", side.side, count(r, 1) + count(r, 2));
    CHECK(count(r, 1) + count(r, 2) > 400);
  }
  RenderSettings s;
  const forgedcc::RenderCutSettings before = s.cut;
  for (const char *bad : {"iso", "side", ""}) {
    const coredcc::Status st = s.cutAt(bad, 0.5);
    printf("cutAt: %s\n", st.message());
    CHECK(!st.ok() && strstr(st.message(), "must be front, back, left, right, top or bottom") != nullptr);
  }
  CHECK(!s.cutAt("front", nan).ok() && !s.cut.on && s.cut.point == before.point && s.cut.normal == before.normal);
  /* A normal of any length is the same cut. */
  RenderSettings one = dataSettings(64, 64), many = one;
  CHECK(one.cutAt("front", 0.5).ok() && many.cutAt("front", 0.5).ok());
  many.cut.normal = double3(0, -1e-200, 0);
  const RenderResult a = draw(h, one, "unit"), b = draw(h, many, "tiny");
  CHECK(memcmp(a.displayPixels.data(), b.displayPixels.data(), a.displayPixels.size() * 4) == 0);
}

/* The ids, the faces, the areas, the overlaps, the colors, the counts and the files. */
void testResult()
{
  Host h;
  const std::vector<Part> parts = twoBoxes();
  if (!addAll(h, parts) || !paint(h, "A", 0.1, 0.2, 0.9) || !paint(h, "B", 0.1, 0.9, 0.2)) {
    return;
  }
  const std::string nameA = objectNamed(h, "A"), nameB = objectNamed(h, "B");
  RenderSettings s = dataSettings(128, 96);
  s.view = "front";
  s.toneMap = "plain";
  s.lightsFrom = "settings";
  s.environmentIntensity = 0.5;
  s.ids = false; /* the cut turns them on */
  const RenderResult whole = draw(h, s, "whole");
  CHECK(whole.cutPixels.size() == 0 && !whole.isCut(64, 48) && whole.cutAreas().size() == 0 &&
        whole.overlaps().size() == 0 && whole.cutMs == 0.0 && whole.idAt(64, 48) == -1);
  s.faces = true;
  const std::string dir = "cut_view_result_" + std::to_string(_getpid());
  s.idPath = (dir + ".ids").c_str();
  s.idColorsPath = (dir + "_ids.png").c_str();
  s.faceColorsPath = (dir + "_faces.png").c_str();
  CHECK(s.cutAt("front", 0.5).ok());
  const RenderResult r = draw(h, s, "cut");
  printWarnings("cut", r);
  const Plane plane = {{0, 0.5, 0}, {0, -1, 0}};
  const Compared c = compare(h, r, parts, &plane);
  print("cut", c);
  CHECK(c.wrong == 0 && c.stray == 0);
  const auto areas = r.cutAreas();
  const auto overlaps = r.overlaps();
  for (const auto &l : areas) {
    printf("area: %s\n", l.c_str());
  }
  for (const auto &l : overlaps) {
    printf("overlap: %s\n", l.c_str());
  }
  CHECK(areas.size() == 2 && ("1 " + nameA) == areas[0].c_str() && ("0.5 " + nameB) == areas[1].c_str());
  CHECK(overlaps.size() == 1 && ("0.125 " + nameA + " and " + nameB) == overlaps[0].c_str());
  /* The id table has each object once, and the pixels have its ids and no others. */
  CHECK(r.ids().size() == 2 && r.objectOf(r.ids()[0]) == string(nameA.c_str()) && r.objectsDrawn == 2 &&
        whole.objectsDrawn == 2 && r.legend().size() == 2 && r.warningCount() == 0);
  /* The middle of A's face, of B's beyond it, and of the overlap. The view is 1.75 × 1 in 128 × 96, 5% larger. */
  const double scale = 128 / (1.75 * 1.05);
  auto at = [&](double x, double z) {
    return std::pair<int, int>(int(64 + (x - 0.875) * scale), int(48 - (z - 0.5) * scale));
  };
  const auto [ax, ay] = at(0.3, 0.7);
  const auto [bx, by] = at(1.4, 0.25);
  const auto [ox, oy] = at(0.875, 0.25);
  CHECK(r.isCut(ax, ay) && r.isCut(bx, by) && r.isCut(ox, oy) && !r.isCut(0, 0) && !r.isCut(-1, 5) && !r.isCut(5, 96));
  CHECK(r.cutPixels[oy * 128 + ox] == 2 && r.cutPixels[ay * 128 + ax] == 1);
  CHECK(r.objectOf(r.idAt(ax, ay)) == string(nameA.c_str()) && r.objectOf(r.idAt(bx, by)) == string(nameB.c_str()) &&
        r.objectOf(r.idAt(ox, oy)) == string(nameA.c_str()));
  CHECK(r.faceAt(ax, ay).size() == 0 && whole.hit(ax, ay));
  /* The raw ids in the file are those of idAt. */
  if (FILE *f = fopen((dir + ".ids").c_str(), "rb")) {
    std::vector<uint32_t> ids(128 * 96);
    CHECK(fread(ids.data(), 4, ids.size(), f) == ids.size());
    fclose(f);
    CHECK(memcmp(ids.data(), r.idPixels.data(), ids.size() * 4) == 0);
  }
  else {
    CHECK(!"the ids' file");
  }
  for (const char *end : {".ids", "_ids.png", "_faces.png"}) {
    remove((dir + end).c_str());
  }
  /* The colors: one for all, orange; or each object's own; the overlap yellow either way. */
  auto color = [&](const RenderResult &q, int x, int y) {
    return double3(channel(q, x, y, 0), channel(q, x, y, 1), channel(q, x, y, 2));
  };
  const double3 one = color(r, ax, ay), other = color(r, bx, by), both = color(r, ox, oy);
  s.idPath = s.idColorsPath = s.faceColorsPath = string();
  s.cut.colorFrom = "object";
  const RenderResult own = draw(h, s, "the objects' colors");
  const double3 blue = color(own, ax, ay), green = color(own, bx, by);
  printf("settings: %g %g %g, %g %g %g; overlap %g %g %g; object: %g %g %g, %g %g %g\n", one[0], one[1], one[2], other[0],
         other[1], other[2], both[0], both[1], both[2], blue[0], blue[1], blue[2], green[0], green[1], green[2]);
  CHECK(one == other && one[0] > 1.4 * one[1] && one[1] > one[2]);
  CHECK(both[0] > 100 && both[1] > 100 && both[2] < 0.6 * both[1] && color(own, ox, oy) == both);
  CHECK(blue[2] > 1.5 * blue[1] && green[1] > 1.5 * green[2] && green[1] > 1.5 * green[0]);
  /* A material with a network gives its own base color field. */
  if (addNetwork(h, "A")) {
    const RenderResult network = draw(h, s, "a network");
    CHECK(network.networksCompiled == 1 && color(network, ax, ay) == blue);
  }
  /* A hidden object isn't cut, and an overlap with it is none. */
  s.hide(string(nameA.c_str()));
  const RenderResult alone = draw(h, s, "A hidden");
  CHECK(alone.cutAreas().size() == 1 && ("0.5 " + nameB) == alone.cutAreas()[0].c_str() && alone.overlaps().size() == 0 &&
        count(alone, 2) == 0 && alone.ids().size() == 1);
  /* Without the picture; and with nothing asked for but the cut, which turns the ids on. */
  s.showAll();
  s.faces = false;
  s.picture = false;
  const RenderResult data = draw(h, s, "no picture");
  CHECK(data.cutPixels.size() == r.cutPixels.size() &&
        memcmp(data.cutPixels.data(), r.cutPixels.data(), r.cutPixels.size()) == 0);
}

/* cut.most: the largest areas, the largest first and equal ones in their order; the counts, the picture and the
 * overlaps' cells are those of the whole cut. */
void testMost()
{
  Host h;
  /* At y = 0.5: areas 1, 4, 1 and 1.5; overlaps 0.25 of A and B, 0.5 of B and D. */
  if (!addAll(h, {box("A", {0, 0, 0}, {1, 1, 1}), box("B", {0.75, 0, 0}, {4.75, 1, 1}), box("C", {6, 0, 0}, {7, 1, 1}),
                  box("D", {4.25, 0, 0}, {5.75, 1, 1})}))
  {
    return;
  }
  const auto line = [&](const char *area, const char *name) { return std::string(area) + " " + objectNamed(h, name); };
  RenderSettings s = dataSettings(64, 48);
  s.view = "front";
  CHECK(s.cutAt("front", 0.5).ok());
  const RenderResult all = draw(h, s, "all");
  CHECK(all.cutAreas().size() == 4 && all.cutAreaCount == 4 && all.overlaps().size() == 2 && all.overlapCount == 2);
  struct Want {
    int most;
    std::vector<std::string> areas;
  };
  const std::vector<std::string> sorted = {line("4", "B"), line("1.5", "D"), line("1", "A"), line("1", "C")};
  const std::vector<std::string> given = {line("1", "A"), line("4", "B"), line("1", "C"), line("1.5", "D")};
  for (const Want &w : {Want{0, given}, Want{4, given}, Want{9, given}, Want{1, {sorted[0]}},
                        Want{3, {sorted[0], sorted[1], sorted[2]}}})
  {
    s.cut.most = w.most;
    const RenderResult r = draw(h, s, "most");
    const auto areas = r.cutAreas(), overlaps = r.overlaps();
    CHECK(areas.size() == w.areas.size() && r.cutAreaCount == 4 && r.overlapCount == 2);
    for (int i = 0; i < int(areas.size()) && i < int(w.areas.size()); i++) {
      CHECK(w.areas[size_t(i)] == areas[i].c_str());
    }
    CHECK(int(overlaps.size()) == (w.most == 1 ? 1 : 2));
    CHECK(w.most != 1 || strncmp(overlaps[0].c_str(), "0.5 ", 4) == 0);
    CHECK(memcmp(r.displayPixels.data(), all.displayPixels.data(), r.displayPixels.size() * 4) == 0 &&
          memcmp(r.cutPixels.data(), all.cutPixels.data(), r.cutPixels.size()) == 0);
  }
}

/* Each warning, the objects it names, and how many lines there can be. */
void testWarnings()
{
  Host h;
  std::vector<Part> parts = {box("A", {0, 0, 0}, {1, 1, 1})};
  if (!addAll(h, parts)) {
    return;
  }
  RenderSettings s = dataSettings(64, 48);
  CHECK(s.cutAt("front", -0.5).ok());
  RenderResult r = draw(h, s, "nothing left out");
  printWarnings("nothing left out", r);
  CHECK(r.warningCount() == 1 && warned(r, "The cut leaves nothing out: the plane doesn't reach the scene") &&
        warned(r, "by between -1.5 and -0.5") && r.cutAreas().size() == 0 && count(r, 1) == 0 && r.ids().size() == 1);
  CHECK(s.cutAt("front", 1.5).ok());
  r = draw(h, s, "nothing to draw");
  printWarnings("nothing to draw", r);
  CHECK(r.warningCount() == 1 && warned(r, "The cut leaves nothing to draw") && warned(r, "by between 0.5 and 1.5") &&
        r.ids().size() == 0 && !r.hit(32, 24) && r.objectsDrawn == 0);
  /* Moved as it says, it cuts. */
  s.cut.point = s.cut.point + s.cut.normal * 1.0;
  CHECK(draw(h, s, "moved").warningCount() == 0);
  /* A plane between two objects leaves one out, which is no mistake. */
  CHECK(add(h, box("Far", {0, 3, 0}, {1, 4, 1})) && s.cutAt("front", 2.0).ok());
  r = draw(h, s, "between two");
  CHECK(r.warningCount() == 0 && r.ids().size() == 1 && r.cutAreas().size() == 0);

  /* Open meshes: five boxes without a top, as a tray's outside alone. */
  Host o;
  for (int i = 0; i < 5; i++) {
    litestl::util::Vector<double> xyz;
    litestl::util::Vector<uint32_t> loops, sizes;
    for (int k = 0; k < 8; k++) {
      for (double v : {i * 1.5 + (k & 1), double((k >> 1) & 1), double(k >> 2)}) {
        xyz.append(v);
      }
    }
    for (uint32_t v : {0, 2, 3, 1, 0, 1, 5, 4, 1, 3, 7, 5, 3, 2, 6, 7, 2, 0, 4, 6}) {
      loops.append(v);
    }
    for (int f = 0; f < 5; f++) {
      sizes.append(4);
    }
    const std::string name = "Lid" + std::to_string(i + 1);
    checkOk(forgedcc::addSolid(o, name.c_str(), xyz, loops, sizes, 0, 0, 0), name.c_str());
    s = dataSettings(64, 48);
    CHECK(s.cutAt("front", 0.5).ok());
    r = draw(o, s, "open");
    printWarnings("open", r);
    CHECK(r.warningCount() == 1 && count(r, 1) == 0 && int(r.cutAreas().size()) == i + 1 &&
          strncmp(r.cutAreas()[0].c_str(), "0 ", 2) == 0);
    if (i == 0) {
      CHECK(r.warning(0) == string("'Lid1' isn't a closed solid, so its cut face isn't filled. Set backFaces to "
                                   "\"marked\" to see its inside."));
      s.backFaces = "marked";
      const RenderResult marked = draw(o, s, "marked");
      CHECK(marked.backFacePixels > 50 &&
            marked.warning(0) == string("'Lid1' isn't a closed solid, so its cut face isn't filled."));
    }
    else if (i == 1) {
      CHECK(warned(r, "'Lid1' and 'Lid2' aren't closed solids, so their cut faces aren't filled."));
    }
    else if (i == 4) {
      CHECK(warned(r, "'Lid1', 'Lid2', 'Lid3' and 2 more objects aren't closed solids"));
    }
  }
  /* All that can be wrong at once, made up: the geometry's own tests (render_cut) find such sections. */
  cut::CutResult made;
  for (int i = 0; i < 9; i++) {
    cut::CutObject c;
    c.state = cut::CutState::Cut;
    c.open = i < 3, c.crossing = i == 3, c.overlapsUnknown = i >= 4;
    made.objects.append(c);
  }
  const auto lines = forgedcc::cutWarnings(made, cut::CutPlane(), forgedcc::render::Bounds3d(), false, [](int i) {
    const char letter[2] = {char('a' + i), 0};
    return string(letter);
  });
  for (const string &l : lines) {
    printf("made up: %s\n", l.c_str());
  }
  CHECK(lines.size() == 3 && strstr(lines[0].c_str(), "'a', 'b' and 'c' aren't closed") != nullptr &&
        strstr(lines[1].c_str(), "outline of 'd' crosses itself") != nullptr &&
        strstr(lines[2].c_str(), "'e', 'f', 'g' and 2 more objects couldn't be compared") != nullptr);
}

/* The second of two equal calls writes nothing and gives the same picture: cut, not cut, cut again, the plane moved,
 * another color. Not cut, the picture is the one from before any cut. */
void testAgain()
{
  Host h;
  if (!addAll(h, {tray("Case", {-1.2, -0.8, 0}, {1.2, 0.8, 0.9}, 0.12), box("Lid", {-1.2, -0.8, 0.8}, {1.2, 0.8, 1.05}),
                  box("Far", {-3, 2, 0}, {3, 2.2, 1})}))
  {
    return;
  }
  RenderSettings s = dataSettings(128, 96);
  s.ao.on = true;
  s.sunShadowed = true;
  const RenderResult first = draw(h, s, "never cut");
  struct Step {
    const char *what;
    bool on;
    double at, red;
  };
  for (const Step &step : {Step{"cut", true, 0.0, 0.8}, {"off", false, 0.0, 0.8}, {"on again", true, 0.0, 0.8},
                           {"the plane moved", true, 0.3, 0.8}, {"another color", true, 0.3, 0.2},
                           {"off at the end", false, 0.3, 0.2}})
  {
    CHECK(s.cutAt("front", step.at).ok());
    s.cut.on = step.on;
    s.cut.color[0] = step.red;
    const RenderResult a = draw(h, s, step.what), b = draw(h, s, step.what);
    printf("%s: %g bytes and %d meshes, %d bundles; again %g bytes, %d meshes, %d bundles\n", step.what, a.bytesUploaded,
           a.meshesUploaded, a.bundlesEncoded, b.bytesUploaded, b.meshesUploaded, b.bundlesEncoded);
    CHECK(b.bytesUploaded == 0.0 && b.meshesUploaded == 0 && b.bundlesEncoded == 0 && a.meshesBuilt == 0);
    CHECK(memcmp(a.displayPixels.data(), b.displayPixels.data(), a.displayPixels.size() * 4) == 0);
    const bool same = memcmp(a.displayPixels.data(), first.displayPixels.data(), a.displayPixels.size() * 4) == 0;
    CHECK(same == !step.on && (count(a, 1) > 100) == step.on);
  }
  /* A render refused after a cut leaves the document whole. */
  CHECK(s.cutAt("front", 0.0).ok());
  s.outline.on = true;
  s.outline.width = 20;
  CHECK(!forgedcc::renderDocument(h, s).status.ok());
  s.outline = forgedcc::RenderOutlineSettings();
  s.cut.on = false;
  const RenderResult last = draw(h, s, "after a refused render");
  CHECK(memcmp(last.displayPixels.data(), first.displayPixels.data(), last.displayPixels.size() * 4) == 0);
}

/* An object hidden, edited and shown again, with a render without the cut while it is hidden: the cut then shows its new
 * shape. A tetrahedron, so that its top can move and its faces stay flat. */
void testHiddenEdit()
{
  Host h;
  litestl::util::Vector<double> xyz;
  litestl::util::Vector<uint32_t> loops, sizes;
  for (double v : {0.0, 0.0, 0.0, 2.0, 0.0, 0.0, 0.0, 2.0, 0.0, 0.0, 0.0, 2.0}) {
    xyz.append(v);
  }
  for (uint32_t v : {0u, 2u, 1u, 0u, 1u, 3u, 1u, 2u, 3u, 2u, 0u, 3u}) {
    loops.append(v);
  }
  for (int f = 0; f < 4; f++) {
    sizes.append(3);
  }
  if (!checkOk(forgedcc::addSolid(h, "Tent", xyz, loops, sizes, 0, 0, 0), "the tent") ||
      !add(h, box("Floor", {-1, -1, -1}, {3, 3, -0.5})))
  {
    return;
  }
  coredcc::Context &ctx = h.context();
  coredcc::BlockHandle tent;
  ctx.library()->forEach([&](coredcc::BlockHandle b, const coredcc::Datablock &d) {
    tent = d.type() == coredcc::TypeId::of(coredcc::kObjectType) && strcmp(d.name().c_str(), "Tent") == 0 ? b : tent;
  });
  const std::string name = objectNamed(h, "Tent");
  /* The section at y = 0.5 is a right triangle with sides 1.5 and 3/4 of the top's height. */
  RenderSettings s = dataSettings(64, 48);
  CHECK(s.cutAt("front", 0.5).ok());
  auto area = [&](const char *what) {
    s.cut.on = true;
    const RenderResult r = draw(h, s, what);
    double found = -1.0;
    for (const string &line : r.cutAreas()) {
      found = strstr(line.c_str(), name.c_str()) != nullptr ? atof(line.c_str()) : found;
    }
    printf("%s: %g\n", what, found);
    return found;
  };
  CHECK(std::fabs(area("the tent") - 0.5 * 1.5 * 1.5) < 1e-5);
  CHECK(checkOk(coredcc::writeFlags(ctx, tent, coredcc::ObjectFlags::Hidden), "hiding it"));
  s.cut.on = false;
  draw(h, s, "hidden, without the cut");
  CHECK(checkOk(coredcc::setValueUndo(ctx, "complexes[\"Tent\"].verts[3].co", coredcc::PropValue::ofVec3(0.0, 0.0, 1.0)),
                "lowering its top"));
  CHECK(checkOk(coredcc::writeFlags(ctx, tent, coredcc::ObjectFlags::None), "showing it"));
  CHECK(std::fabs(area("the tent, lowered") - 0.5 * 1.5 * 0.75) < 1e-5);
}

/* A sheet cuts each tile alike, and says each warning once. */
void testSheet()
{
  Host h;
  if (!addAll(h, {tray("Case", {-1.2, -0.8, 0}, {1.2, 0.8, 0.9}, 0.12),
                  box("Block", {-0.5, -0.5, 0.05}, {0.2, 0.5, 0.5})})) {
    return;
  }
  RenderSettings s = dataSettings(96, 72);
  CHECK(s.cutAt("front", 0.0).ok());
  const RenderResult sheet = forgedcc::renderSheet(h, s, "front, top, right, iso");
  if (!checkOk(sheet.status, "the sheet")) {
    return;
  }
  const char *views[] = {"front", "top", "right", "iso"};
  for (int t = 0; t < 4; t++) {
    RenderSettings one = s;
    one.view = views[t];
    const RenderResult r = draw(h, one, views[t]);
    int wrong = 0, faces = 0;
    for (int y = 0; y < 72; y++) {
      for (int x = 0; x < 96; x++) {
        const int sx = x + 96 * (t % 2), sy = y + 72 * (t / 2);
        wrong += r.isCut(x, y) != sheet.isCut(sx, sy) || r.idAt(x, y) != sheet.idAt(sx, sy) ||
                 r.colorAt(x, y) != sheet.colorAt(sx, sy);
        faces += r.isCut(x, y);
      }
    }
    printf("%s: %d pixels of cut faces, %d differ from the sheet's\n", views[t], faces, wrong);
    CHECK(wrong == 0 && (faces > 100) == (t == 0 || t == 3));
  }
  CHECK(sheet.cutAreas().size() == 2 && sheet.overlaps().size() == 1 && sheet.warningCount() == 0);
  CHECK(s.cutAt("front", -5.0).ok());
  const RenderResult missed = forgedcc::renderSheet(h, s, "front, top, right, iso");
  printWarnings("sheet", missed);
  CHECK(missed.warningCount() == 1);
}

/* compareRenders: the same cut is the same; another plane changes pixels; and a box cut exactly at its top, whose cut face
 * takes the top's place at the same depth, is a change though nothing else there differs. */
void testCompare()
{
  Host h;
  if (!addAll(h, twoBoxes())) {
    return;
  }
  RenderSettings s = dataSettings(96, 72);
  const RenderResult whole = draw(h, s, "whole");
  CHECK(s.cutAt("front", 0.5).ok());
  const RenderResult a = draw(h, s, "cut"), b = draw(h, s, "cut again");
  forgedcc::RenderDifference d = forgedcc::compareRenders(a, b);
  CHECK(checkOk(d.status, "the same cut") && d.changedPixels == 0 && d.shadedPixels == 0);
  CHECK(s.cutAt("front", 0.52).ok());
  d = forgedcc::compareRenders(a, draw(h, s, "moved"));
  printf("moved by 0.02: %d changed\n", int(d.changedPixels));
  CHECK(d.status.ok() && d.changedPixels > 500);
  d = forgedcc::compareRenders(whole, a);
  CHECK(d.status.ok() && d.changedPixels > 500);
  CHECK(s.cutAt("top", 1.0).ok());
  const RenderResult top = draw(h, s, "cut at the top");
  d = forgedcc::compareRenders(whole, top);
  printf("cut at A's top: %d changed, %d pixels of cut faces\n", int(d.changedPixels), count(top, 1));
  CHECK(d.status.ok() && count(top, 1) > 200 && d.changedPixels == count(top, 1));
}

/* Where the plane is changes neither the camera, nor its target, nor AO's automatic radius. */
void testWhole()
{
  Host h;
  if (!add(h, box("Bar", {-3, -0.5, 0}, {3, 0.5, 0.4}))) {
    return;
  }
  for (const char *view : {"", "right"}) {
    RenderSettings s = dataSettings(96, 72);
    s.view = view;
    s.ao.on = true;
    s.environmentIntensity = 2.0;
    const RenderResult whole = draw(h, s, "whole");
    for (double at : {-2.0, 0.0, 2.9, 5.0}) {
      CHECK(s.cutAt("right", at).ok());
      const RenderResult r = draw(h, s, "cut");
      printf("cut at x = %g: AO radius %g, target (%g, %g, %g)\n", at, r.aoRadius, r.cameraTarget[0], r.cameraTarget[1],
             r.cameraTarget[2]);
      CHECK(r.aoRadius == whole.aoRadius && r.aoRadius > 0.3 && r.cameraTarget == whole.cameraTarget &&
            memcmp(r.cameraWorld, whole.cameraWorld, sizeof(r.cameraWorld)) == 0 && r.nearClip == whole.nearClip &&
            r.farClip == whole.farClip && r.orthoHeight == whole.orthoHeight);
    }
  }
}

} // namespace cutview
