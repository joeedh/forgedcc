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
#include "copies_block.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"
#include "forgedcc/render/view.h"

#include "coredcc/bind/scene_facades.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <set>

using namespace forgedcc;
using coredcc::BlockHandle;
using coredcc::PropValue;
using coredcc::Status;
using litestl::util::string;

namespace {

int failures = 0;
std::string folder;

bool check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
  return ok;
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

struct Document {
  Host host;

  Document()
  {
    checkOk(copiesblock::addKit(host), "the kit of copies");
  }
  void run(const std::string &call)
  {
    checkOk(coredcc::invoke(host.context(), call.c_str()).status(), call.c_str());
  }
  void place(const char *object, double x, double y)
  {
    const std::string path = std::string("scene.objects[\"") + object + "\"].transform.location";
    checkOk(coredcc::setValueUndo(host.context(), path, PropValue::ofVec3(x, y, 0.0)), path.c_str());
  }
};

/* ---- pick and compare ---- */

/* A floor of its own and five copies: posts with an arm, one turned, one mirrored, and two blocks, one half as large. */
struct Yard : Document {
  copiesblock::Copies *list = nullptr;

  Yard()
  {
    BlockHandle data;
    list = copiesblock::addCopies(host, copiesblock::kBoth, "Yard", &data);
    checkOk(meshblock::addObject(host, "Twin", data), "the second object");
    place("Yard", 0.5, -0.5);
    place("Twin", 1.0, 5.0);
    copiesblock::addBox(&list->own, {-1, -1, -0.25f}, {6, 4, 0});
    copiesblock::Shape &post = list->shapes[1], &block = list->shapes[2];
    copiesblock::addBox(&post, {0, 0, 0}, {0.5f, 0.25f, 2});
    copiesblock::addBox(&post, {0.5f, 0, 1.5f}, {1, 0.25f, 1.75f});
    copiesblock::addBox(&block, {0, 0, 0}, {1, 1, 0.5f});
    list->prototype(1);
    list->prototype(2);
    list->add(0, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0});
    list->add(0, {0, -1, 0, 3, 1, 0, 0, 0, 0, 0, 1, 0});
    list->add(0, {-1, 0, 0, 1.5f, 0, 1, 0, 2, 0, 0, 1, 0});
    list->add(1, {0.5f, 0, 0, 3, 0, 0.5f, 0, 2, 0, 0, 0.5f, 0});
    list->add(1, {1, 0, 0, 4, 0, 1, 0, 1, 0, 0, 1, 0});
    list->changed();
  }
  /* The same copies with the same keys, the last first. */
  void reverse()
  {
    const coredcc::InstanceList old = list->list;
    coredcc::InstanceList &now = list->list;
    const int n = int(old.count());
    for (int i = 0; i < n; i++) {
      const int from = n - 1 - i;
      now.prototype[i] = old.prototype[from];
      now.keys[i] = old.keys[from];
      for (int k = 0; k < 12; k++) {
        now.transforms[i * 12 + k] = old.transforms[from * 12 + k];
      }
    }
    list->changed();
  }
};

RenderSettings yardSettings()
{
  RenderSettings s;
  s.width = 240;
  s.height = 180;
  s.ids = s.depth = s.normals = s.faces = true;
  s.lookFrom(5.5, -4.0, 6.5, 3.2, 3.4, 0.5);
  return s;
}

/* The camera of @p r, as coredcc's picking takes it. */
coredcc::View viewOf(const RenderResult &r)
{
  render::RenderCamera c;
  c.projection = r.orthographic ? render::Projection::Orthographic : render::Projection::Perspective;
  c.world = render::Mat4d::fromColumns(r.cameraWorld);
  c.fovY = r.fovY;
  c.orthoHeight = r.orthoHeight;
  c.nearClip = r.nearClip;
  c.farClip = r.farClip;
  const render::ViewMatrices m = render::viewMatrices(c, uint32_t(r.width), uint32_t(r.height));
  coredcc::View v;
  v.viewport[2] = r.width;
  v.viewport[3] = r.height;
  v.reversedZ = true;
  v.ortho = r.orthographic;
  double *view = v.view, *proj = v.proj;
  for (int i = 0; i < 16; i++) {
    view[i] = m.view.m[i];
    proj[i] = m.projection.m[i];
  }
  /* The renderer's is relative to the camera's place. */
  for (int row = 0; row < 3; row++) {
    view[12 + row] -= view[row] * m.origin[0] + view[4 + row] * m.origin[1] + view[8 + row] * m.origin[2];
  }
  return v;
}

int differentKeys(const RenderResult &a, const RenderResult &b)
{
  int n = 0;
  for (int y = 0; y < a.height; y++) {
    for (int x = 0; x < a.width; x++) {
      n += a.instanceAt(x, y) == b.instanceAt(x, y) ? 0 : 1;
    }
  }
  return n;
}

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

constexpr int kBoards = 8;

/* Board @p i: the first eight stand side by side, and the others lie at their foot, from the fence towards the camera. */
void rowsOf(int i, float (&rows)[12])
{
  const float x = float(i % kBoards) * 0.25f;
  const float standing[12] = {1, 0, 0, x, 0, 1, 0, 0, 0, 0, 1, 0}, lying[12] = {1, 0, 0, x, 0, 0, -1, 0, 0, 1, 0, 0};
  std::copy_n(i < kBoards ? standing : lying, 12, rows);
}

const char *materialOf(int i)
{
  return (i + i / kBoards) % 2 == 0 ? "red" : "blue";
}

copiesblock::Shape boardShape()
{
  copiesblock::Shape s;
  copiesblock::addBox(&s, {0, 0, 0}, {0.25f, 0.05f, 1});
  return s;
}

/* Adds board @p i to @p to where the copy has it. */
void addBoard(int i, uint32_t material, copiesblock::Shape *to)
{
  const copiesblock::Shape s = boardShape();
  float m[12];
  rowsOf(i, m);
  const uint32_t first = uint32_t(to->positions.size() / 3);
  const float face = to->faces.empty() ? 0.0f : to->faces.back() + 1.0f;
  for (size_t v = 0; v < s.positions.size(); v += 3) {
    for (size_t row = 0; row < 12; row += 4) {
      const float *p = &s.positions[v], *n = &s.normals[v];
      to->positions.push_back(m[row] * p[0] + m[row + 1] * p[1] + m[row + 2] * p[2] + m[row + 3]);
      to->normals.push_back(m[row] * n[0] + m[row + 1] * n[1] + m[row + 2] * n[2]);
    }
    to->faces.push_back(face + s.faces[v / 3]);
  }
  for (const uint32_t index : s.indices) {
    to->indices.push_back(first + index);
  }
  to->materials.insert(to->materials.end(), s.indices.size() / 3, material);
}

enum class Fence { Listed, Apart, OneMesh };

/* The boards as copies in one object, as an object each, or as one mesh. */
struct FenceDocument : Document {
  explicit FenceDocument(Fence kind)
  {
    run("render.light.newObject(name='Sun' kind='sun' location=(-3.0, -5.0, 6.0))");
    run("render.lookAt(object='scene.objects[\"Sun\"]' target=(1.0, 0.0, 0.5))");
    run("render.light.newObject(name='Sky' kind='environment')");
    run("render.material.new(name='red' baseColor=(0.8, 0.1, 0.05) roughness=0.8 subsurface=1.0 "
        "subsurfaceRadius=(1.0, 1.0, 1.0) subsurfaceScale=0.4)");
    run("render.material.new(name='blue' baseColor=(0.1, 0.2, 0.8) roughness=0.8 subsurface=1.0 "
        "subsurfaceRadius=(1.0, 1.0, 1.0) subsurfaceScale=0.4)");
    BlockHandle data;
    copiesblock::Copies *c = nullptr;
    if (kind == Fence::Listed) {
      c = copiesblock::addCopies(host, copiesblock::kPlaced, "Fence", &data);
      c->shapes[1] = boardShape();
      c->prototype(1);
    }
    else if (kind == Fence::OneMesh) {
      c = copiesblock::addCopies(host, copiesblock::kBoth, "Fence", &data);
      c->ownNames = {"red", "blue"};
    }
    for (int i = 0; i < 2 * kBoards; i++) {
      if (kind == Fence::Listed) {
        float rows[12];
        rowsOf(i, rows);
        c->add(0, rows, materialOf(i));
      }
      else if (kind == Fence::OneMesh) {
        addBoard(i, materialOf(i)[0] == 'r' ? 0 : 1, &c->own);
      }
      else {
        c = copiesblock::addCopies(host, copiesblock::kBoth, ("Board " + std::to_string(i)).c_str(), &data);
        c->ownNames = {materialOf(i)};
        addBoard(i, 0, &c->own);
      }
      c->changed();
    }
  }
};

RenderSettings fenceSettings()
{
  RenderSettings s;
  s.width = 320;
  s.height = 240;
  s.ev100 = 14.0;
  s.lightsFrom = "scene";
  s.lookFrom(-0.4, -3.4, 1.9, 1.0, -0.3, 0.35);
  return s;
}

RenderResult draw(FenceDocument &d, const RenderSettings &s, const char *what)
{
  const RenderResult r = renderDocument(d.host, s);
  checkOk(r.status, what);
  for (const string &w : r.warningList) {
    printf("%s: warning: %s\n", what, w.c_str());
  }
  return r;
}

/* Pixels whose color differs by more than 2 in a channel. */
int differ(const RenderResult &a, const RenderResult &b)
{
  int n = a.displayPixels.size() == b.displayPixels.size() ? 0 : 1 << 30;
  for (int i = 0; n < 1 << 30 && i < int(a.displayPixels.size()); i++) {
    int most = 0;
    for (int c = 0; c < 24; c += 8) {
      most = std::max(most, std::abs(int(a.displayPixels[i] >> c & 255) - int(b.displayPixels[i] >> c & 255)));
    }
    n += most > 2;
  }
  return n;
}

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
  setvbuf(stdout, nullptr, _IONBF, 0);
  const char *which = argc > 1 ? argv[1] : "";
  const bool hardware = argc > 2 && strcmp(argv[2], "hardware") == 0;
  folder = argc > 3 ? argv[3] : "";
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
  const std::pair<const char *, void (*)()> cases[] = {
      {"pick", testPick}, {"compare", testCompare}, {"lines", testLines}, {"scatter", testScatter}};
  bool found = false;
  for (const auto &[name, run] : cases) {
    if (strcmp(which, name) == 0) {
      run();
      found = true;
    }
  }
  if (!found) {
    printf("usage: forgedcc_which_copy_tests pick|compare|lines|scatter warp|hardware [folder]\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
