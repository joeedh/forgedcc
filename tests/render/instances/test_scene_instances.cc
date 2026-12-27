/* Pictures of a document's lists of copies (docs/renderer/copies.md), through forgedcc::render.
 *
 *   forgedcc_scene_instances_tests drawn|cut|empty|left_out warp|hardware
 *
 * `drawn`: an object with five copies of two meshes: moved, turned, mirrored and scaled, one with a material of its own. The
 * same scene is made again with an object for each copy. The pictures, depths and normals are the same but for single pixels at
 * edges, and again after a copy moves. What the result says of the copies is their object, and no face.
 * `cut`: the same in the cut view, with planes along the axes and aslant: also which pixels show a cut face or an overlap,
 * each pixel's copy, the areas and the overlaps. Two of the copies overlap, and so do one and the floor. What two copies share
 * is in the list's area once, and belongs to the first of them.
 * `empty`: with bounced light, a list without copies changes nothing, until it gets its first copy.
 * `left_out`: bounced light leaves out copies without a thickness and says so, and the cut view that it can't cut so many, or
 * that nothing is left, also when an object with copies has a mesh of its own without triangles.
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "copies_block.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

using namespace forgedcc;
using coredcc::BlockHandle;
using coredcc::PropValue;
using coredcc::Status;

namespace {

int failures = 0;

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

struct Copy {
  int shape;
  float rows[12];
  const char *own;
};

/* The second is turned by 90 degrees about z, the third mirrored in x, the fourth half as large. */
Copy kCopies[5] = {{0, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, nullptr},
                   {0, {0, -1, 0, 3, 1, 0, 0, 0, 0, 0, 1, 0}, nullptr},
                   {0, {-1, 0, 0, 1.5f, 0, 1, 0, 2, 0, 0, 1, 0}, nullptr},
                   {1, {0.5f, 0, 0, 3, 0, 0.5f, 0, 2, 0, 0, 0.5f, 0}, nullptr},
                   {1, {1, 0, 0, 4, 0, 1, 0, 1, 0, 0, 1, 0}, "Red"}};
const char *const kNames[2][2] = {{"wood", "iron"}, {"iron", ""}};

/* A post with an arm of another material, and a block whose two parts have a name and none. */
copiesblock::Shape shapeOf(int i)
{
  copiesblock::Shape s;
  if (i == 0) {
    copiesblock::addBox(&s, {0, 0, 0}, {0.5f, 0.25f, 2}, 0);
    copiesblock::addBox(&s, {0.5f, 0, 1.5f}, {1, 0.25f, 1.75f}, 1);
  }
  else {
    copiesblock::addBox(&s, {0, 0, 0}, {1, 1, 0.5f}, 0);
    copiesblock::addBox(&s, {0.25f, 0.25f, 0.5f}, {0.75f, 0.75f, 1}, 1);
  }
  return s;
}

struct Scene {
  Host host;

  Scene()
  {
    checkOk(meshblock::addKit(host), "the kit");
    checkOk(copiesblock::addKit(host), "the kit of copies");
    run("render.light.newObject(name='Sun' kind='sun' location=(-4.0, -6.0, 9.0))");
    run("render.lookAt(object='scene.objects[\"Sun\"]' target=(0.0, 0.0, 0.0))");
    run("render.light.newObject(name='Lamp' kind='point' location=(1.0, -3.0, 4.0))");
    run("render.light.newObject(name='Sky' kind='environment')");
    run("render.material.new(name='wood' baseColor=(0.7, 0.3, 0.1) roughness=0.8)");
    run("render.material.new(name='iron' baseColor=(0.2, 0.3, 0.6) roughness=0.3)");
    run("render.material.new(name='Red' baseColor=(0.8, 0.05, 0.05) roughness=0.5)");
    BlockHandle data;
    copiesblock::Shape floor;
    copiesblock::addBox(&floor, {-1, -1, -0.25f}, {6, 4, 0});
    mesh("Floor", floor, {"iron"}, &data);
  }
  void run(const std::string &call)
  {
    checkOk(coredcc::invoke(host.context(), call.c_str()).status(), call.c_str());
  }
  meshblock::Mesh *mesh(const char *name, const copiesblock::Shape &s, std::vector<std::string> names, BlockHandle *data)
  {
    meshblock::Mesh *m = meshblock::addMesh(host, name, data);
    m->positions = s.positions;
    m->normals = s.normals;
    m->indices = s.indices;
    m->materials = s.materials;
    m->names = std::move(names);
    return m;
  }
  void place(const std::string &object, double x, double y)
  {
    const std::string path = "scene.objects[\"" + object + "\"].transform.location";
    checkOk(coredcc::setValueUndo(host.context(), path, PropValue::ofVec3(x, y, 0.0)), path.c_str());
  }
};

struct Listed : Scene {
  copiesblock::Copies *list = nullptr;
  Listed()
  {
    BlockHandle data;
    list = copiesblock::addCopies(host, copiesblock::kPlaced, "Row", &data);
    fill();
    place("Row", 0.5, -0.5);
  }
  void fill()
  {
    list->list = coredcc::InstanceList();
    list->list.origin = coredcc::double3(-2.0, 0.0, 0.0); /* and the copies 2 to the right */
    for (int i = 0; i < 2; i++) {
      list->shapes[uint64_t(i) + 1] = shapeOf(i);
      list->prototype(uint64_t(i) + 1, {kNames[i][0], kNames[i][1]});
    }
    for (Copy c : kCopies) {
      c.rows[3] += 2.0f;
      list->add(uint32_t(c.shape), c.rows, c.own);
    }
    list->changed();
  }
};

/* Each copy's triangles where the copy has them, in an object of its own. */
struct Apart : Scene {
  meshblock::Mesh *meshes[5] = {};
  Apart()
  {
    for (int i = 0; i < 5; i++) {
      const Copy &c = kCopies[i];
      const std::string name = "Copy " + std::to_string(i);
      BlockHandle data;
      meshes[i] = mesh(name.c_str(), copiesblock::Shape(), {}, &data);
      if (c.own != nullptr) {
        meshes[i]->names = {c.own, c.own};
      }
      else {
        meshes[i]->names = {kNames[c.shape][0], kNames[c.shape][1]};
      }
      place(name, 0.5, -0.5);
    }
    fill();
  }
  void fill()
  {
    for (int i = 0; i < 5; i++) {
      const Copy &c = kCopies[i];
      const copiesblock::Shape s = shapeOf(c.shape);
      meshblock::Mesh *m = meshes[i];
      m->positions.assign(s.positions.size(), 0.0f);
      m->normals.assign(s.normals.size(), 0.0f);
      for (size_t k = 0; k < s.positions.size(); k++) {
        const size_t v = k / 3 * 3, row = k % 3 * 4;
        for (size_t a = 0; a < 3; a++) {
          m->positions[k] += c.rows[row + a] * s.positions[v + a];
          m->normals[k] += c.rows[row + a] * s.normals[v + a];
        }
        m->positions[k] += c.rows[row + 3];
      }
      m->indices = s.indices;
      m->materials = s.materials;
      if (c.rows[0] < 0) { /* mirrored, so the corners go the other way round */
        for (size_t t = 0; t < m->indices.size(); t += 3) {
          std::swap(m->indices[t + 1], m->indices[t + 2]);
        }
      }
      m->current += 1.0;
    }
  }
};

RenderSettings settings()
{
  RenderSettings s;
  s.width = 240;
  s.height = 180;
  s.ids = s.depth = s.normals = true;
  s.ev100 = 14.0;
  s.lightsFrom = "scene";
  s.lookFrom(6.5, -6.0, 5.0, 2.5, 1.0, 0.5);
  return s;
}

/* @p otherColors is how many pixels may have another color. */
void compare(Listed &listed, Apart &apart, const char *what, const RenderSettings &s = settings(), int otherColors = 40)
{
  const RenderResult a = renderDocument(listed.host, s), b = renderDocument(apart.host, s);
  if (!checkOk(a.status, what) || !checkOk(b.status, what)) {
    return;
  }
  for (const litestl::util::string &w : a.warningList) {
    printf("%s: warning: %s\n", what, w.c_str());
  }
  /* The part without a name is grey in both, and said in both. */
  CHECK(a.warningList.size() == b.warningList.size());
  CHECK(a.objectsDrawn == 2 && b.objectsDrawn == 6);
  int shown = 0, ids = 0, colors = 0, depths = 0, normals = 0;
  for (int i = 0; i < int(a.idPixels.size()); i++) {
    shown += a.idPixels[i] > 1; /* the floor is 1 */
    ids += (a.idPixels[i] == 0) != (b.idPixels[i] == 0) || (a.idPixels[i] == 1) != (b.idPixels[i] == 1);
    int most = 0;
    for (int c = 0; c < 32; c += 8) {
      most = std::max(most, std::abs(int(a.displayPixels[i] >> c & 255) - int(b.displayPixels[i] >> c & 255)));
    }
    colors += most > 2;
    depths += std::fabs(double(a.depthPixels[i]) - double(b.depthPixels[i])) > 1e-3;
    double off = 0.0;
    for (int c = 0; c < 3; c++) {
      off = std::max(off, std::fabs(double(a.normalPixels[i * 3 + c]) - double(b.normalPixels[i * 3 + c])));
    }
    normals += off > 0.01;
  }
  printf("%s: %d pixels of copies; other ids %d, colors %d, depths %d, normals %d\n", what, shown, ids, colors, depths, normals);
  CHECK(shown > 2000);
  CHECK(ids <= 8 && colors <= otherColors && depths <= 8 && normals <= 8);
}

void testDrawn()
{
  Listed listed;
  Apart apart;
  compare(listed, apart, "five copies");
  kCopies[1].rows[3] = 5.0f;
  kCopies[1].rows[7] = 1.5f;
  listed.fill();
  apart.fill();
  compare(listed, apart, "one moved");
  RenderSettings bounced = settings();
  bounced.bouncedLight.on = true;
  compare(listed, apart, "with bounced light", bounced, 200);

  /* Which object it is, no path of a face, and a view that frames the copies. */
  RenderSettings s = settings();
  s.faces = true;
  const RenderResult r = renderDocument(listed.host, s);
  CHECK(r.status.ok());
  int copies = 0, named = 0;
  litestl::util::string row;
  for (int y = 0; y < r.height; y++) {
    for (int x = 0; x < r.width; x++) {
      copies += r.idAt(x, y) > 1;
      row = r.idAt(x, y) > 1 ? r.objectOf(r.idAt(x, y)) : row;
      named += r.faceAt(x, y).size() > 0;
    }
  }
  CHECK(copies > 2000 && named == 0);
  RenderSettings framed;
  framed.width = framed.height = 100;
  framed.ids = true;
  framed.view = "top";
  framed.frameOn = row;
  const RenderResult top = renderDocument(listed.host, framed);
  if (checkOk(top.status, "the framed view")) {
    printf("framed: middle %g %g, height %g\n", top.cameraTarget[0], top.cameraTarget[1], top.orthoHeight);
    CHECK(top.cameraTarget[0] > 1.5 && top.cameraTarget[0] < 4.0 && top.orthoHeight < 8.0);
  }
}

/* The number at the start of each line that ends with @p object, summed; or of those that don't. */
double areasOf(const litestl::util::Vector<litestl::util::string> &lines, const std::string &object, bool with)
{
  double sum = 0.0;
  for (const litestl::util::string &l : lines) {
    const std::string line = l.c_str();
    const bool has = line.size() > object.size() && line.compare(line.size() - object.size(), object.size(), object) == 0;
    sum += has == with ? atof(line.c_str()) : 0.0;
  }
  return sum;
}

void compareCut(Listed &listed, Apart &apart, const RenderSettings &s, const char *what)
{
  const RenderResult a = renderDocument(listed.host, s), b = renderDocument(apart.host, s);
  if (!checkOk(a.status, what) || !checkOk(b.status, what)) {
    return;
  }
  int copies = 0, faces = 0, ids = 0, keys = 0, kinds = 0, colors = 0, depths = 0, normals = 0;
  for (int i = 0; i < int(a.idPixels.size()); i++) {
    const int x = i % a.width, y = i / a.width;
    const int ia = a.idPixels[i], ib = b.idPixels[i];
    copies += ia > 1;
    faces += ia > 1 && a.isCut(x, y);
    kinds += a.cutPixels[i] != b.cutPixels[i];
    ids += (ia == 0) != (ib == 0) || (ia == 1) != (ib == 1);
    if (ia > 1 && ib > 1) { /* also of two that overlap: the first has the face */
      char key[40];
      snprintf(key, sizeof(key), "0000000000000003%016x", ib - 1);
      keys += !(a.instanceAt(x, y) == litestl::util::string(key));
    }
    int most = 0;
    for (int c = 0; c < 32; c += 8) {
      most = std::max(most, std::abs(int(a.displayPixels[i] >> c & 255) - int(b.displayPixels[i] >> c & 255)));
    }
    colors += most > 2;
    depths += std::fabs(double(a.depthPixels[i]) - double(b.depthPixels[i])) > 1e-3;
    double off = 0.0;
    for (int c = 0; c < 3; c++) {
      off = std::max(off, std::fabs(double(a.normalPixels[i * 3 + c]) - double(b.normalPixels[i * 3 + c])));
    }
    normals += off > 0.01;
  }
  const std::string floor = a.objectOf(1).c_str(), floorApart = b.objectOf(1).c_str();
  const double areaA = areasOf(a.cutAreas(), floor, false), areaB = areasOf(b.cutAreas(), floorApart, false);
  const double floorA = areasOf(a.cutAreas(), floor, true), floorB = areasOf(b.cutAreas(), floorApart, true);
  double sharedA = 0.0, sharedB = 0.0, among = 0.0; /* the last of two copies: once in the list's area, twice in the objects' */
  for (const litestl::util::string &l : a.overlaps()) {
    sharedA += atof(l.c_str());
  }
  for (const litestl::util::string &l : b.overlaps()) {
    sharedB += atof(l.c_str());
    among += strstr(l.c_str(), floorApart.c_str()) == nullptr ? atof(l.c_str()) : 0.0;
  }
  printf("%s: %d pixels of copies, %d of them cut faces; other ids %d, copies %d, kinds %d, colors %d, depths %d, normals %d; "
         "areas %g %g and %g %g, overlaps %g %g in %d and %d\n",
         what, copies, faces, ids, keys, kinds, colors, depths, normals, areaA, areaB, floorA, floorB, sharedA, sharedB,
         a.overlapCount, b.overlapCount);
  CHECK(copies > 500 && faces > 100);
  CHECK(ids <= 8 && keys <= 8 && kinds <= 8 && colors <= 40 && depths <= 8 && normals <= 8);
  CHECK(areaA > 0.0 && std::fabs(areaA - (areaB - among)) < 1e-4 * areaB && std::fabs(floorA - floorB) < 1e-4);
  CHECK(std::fabs(sharedA - sharedB) < 1e-4);
  CHECK(a.warningList.size() == b.warningList.size());
  /* The objects that are drawn, once each. */
  CHECK(a.objectsDrawn == 2 && b.objectsDrawn >= 3);
}

void testCut()
{
  const Copy before = kCopies[1], sunk = kCopies[3];
  /* The turned post goes into the first, and the small block, which is made flat, into the floor. */
  kCopies[1].rows[3] = 0.6f;
  kCopies[3].rows[11] = -0.1f;
  Listed listed;
  Apart apart;
  int overlaps = 0;
  for (const char *from : {"settings", "object"}) {
    RenderSettings s = settings();
    s.faces = true; /* for the keys */
    s.cut.colorFrom = from;
    checkOk(s.cutAt("front", -0.4), "the cut");
    compareCut(listed, apart, s, "from the front");
    checkOk(s.cutAt("top", 0.25), "the cut");
    compareCut(listed, apart, s, "from above");
    overlaps += renderDocument(listed.host, s).overlapCount;
    s.cut.point = litestl::math::double3(3.0, 0.8, 0.4);
    s.cut.normal = litestl::math::double3(0.6, -0.9, 0.5);
    compareCut(listed, apart, s, "aslant");
    s.sunShadowed = false;
    s.backFaces = "marked";
    compareCut(listed, apart, s, "with marked back faces");
  }
  CHECK(overlaps == 2);
  kCopies[1] = before;
  kCopies[3] = sunk;
}

bool says(const RenderResult &r, const char *text)
{
  bool found = false;
  for (const litestl::util::string &w : r.warningList) {
    found = found || std::string(w.c_str()).find(text) != std::string::npos;
  }
  if (!found) {
    for (const litestl::util::string &w : r.warningList) {
      printf("warning: %s\n", w.c_str());
    }
  }
  return found;
}

bool samePicture(const RenderResult &a, const RenderResult &b)
{
  return a.displayPixels.size() > 0 && a.displayPixels.size() == b.displayPixels.size() &&
         memcmp(a.displayPixels.data(), b.displayPixels.data(), a.displayPixels.size() * sizeof(a.displayPixels[0])) == 0;
}

/* A scene whose only lists are empty is drawn like one without lists, to the byte, and bounced light has nothing to say.
 * The list's first copy shows in the next picture, and so does the loss of its last one. */
void testEmpty()
{
  Scene with, without;
  const copiesblock::Shape house = shapeOf(0);
  BlockHandle data, plain;
  copiesblock::Copies *c = copiesblock::addCopies(with.host, copiesblock::kBoth, "House", &data);
  c->own = house;
  c->ownNames = {"wood", "iron"};
  c->shapes[1] = shapeOf(1);
  without.mesh("House", house, {"wood", "iron"}, &plain);
  with.place("House", 2.0, 0.5);
  without.place("House", 2.0, 0.5);
  RenderSettings s = settings();
  s.bouncedLight.on = true;
  s.bouncedLight.rays = 4;
  const auto pictured = [&s](Scene &scene, const char *what) {
    RenderResult r = renderDocument(scene.host, s);
    checkOk(r.status, what);
    return r;
  };
  const RenderResult empty = pictured(with, "an empty list"), none = pictured(without, "no list");
  CHECK(empty.warningList.size() == 0 && none.warningList.size() == 0);
  CHECK(empty.objectsDrawn == 2 && samePicture(empty, none));

  c->addAt(c->prototype(1, {"wood", "iron"}), 1.5f);
  c->changed();
  const RenderResult one = pictured(with, "its first copy");
  int other = 0;
  for (int i = 0; i < int(one.displayPixels.size()); i++) {
    other += one.displayPixels[i] != empty.displayPixels[i];
  }
  printf("%d pixels changed with the first copy\n", other);
  CHECK(other > 500);
  c->list = coredcc::InstanceList();
  c->changed();
  CHECK(samePicture(pictured(with, "empty again"), none));
}

void testLeftOut()
{
  Listed listed;
  RenderSettings s = settings();
  s.bouncedLight.on = true;
  s.bouncedLight.rays = 4;
  listed.list->add(0, {1, 0, 0, 1, 0, 1, 0, 1, 0, 0, 0, 1});
  listed.list->changed();
  /* The second time the light is kept, and it is said again. */
  for (int i = 0; i < 2; i++) {
    const RenderResult bounced = renderDocument(listed.host, s);
    CHECK(checkOk(bounced.status, "bounced light") && says(bounced, "Bounced light leaves out 1 copy that is scaled to nothing"));
  }
  /* And afterwards they are drawn again. */
  const RenderResult whole = renderDocument(listed.host, settings());
  CHECK(whole.status.ok() && whole.objectsDrawn == 2);

  /* One copy too many for the cut, and two that aren't in the plane. */
  listed.list->list = coredcc::InstanceList();
  listed.list->prototype(2, {"wood", "iron"});
  for (int i = 0; i < 20481; i++) {
    listed.list->addAt(0, 2.0f * float(i % 128), 2.0f * float(i / 128));
  }
  listed.list->add(0, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 2});
  listed.list->add(0, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, -2});
  listed.list->changed();
  s = settings();
  checkOk(s.cutAt("top", 0.25), "the cut");
  const RenderResult many = renderDocument(listed.host, s);
  CHECK(checkOk(many.status, "too many") &&
        says(many, "The cut goes through 20481 copies, and at most 20480 can be cut. So 1 copy of 'Row' in its plane is left "
                   "out of the picture, and the cut areas don't list that object."));
  int cutPixels = 0;
  for (int i = 0; i < many.width * many.height; i++) {
    cutPixels += many.isCut(i % many.width, i / many.width);
  }
  CHECK(many.cutAreaCount == 0 && many.cutAreas().size() == 0 && cutPixels > 0);

  Scene both;
  BlockHandle house;
  copiesblock::Copies *c = copiesblock::addCopies(both.host, copiesblock::kBoth, "House", &house);
  c->shapes[1] = shapeOf(1);
  c->addAt(c->prototype(1, {"wood", "iron"}), 1.5f);
  c->changed();
  s = settings();
  checkOk(s.cutAt("top", -5.0), "the cut");
  const RenderResult none = renderDocument(both.host, s);
  CHECK(checkOk(none.status, "nothing left") && says(none, "The cut leaves nothing to draw") && none.objectsDrawn == 0);
}

} // namespace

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
  if (strcmp(which, "drawn") == 0) {
    testDrawn();
  }
  else if (strcmp(which, "cut") == 0) {
    testCut();
  }
  else if (strcmp(which, "empty") == 0) {
    testEmpty();
  }
  else if (strcmp(which, "left_out") == 0) {
    testLeftOut();
  }
  else {
    printf("usage: forgedcc_scene_instances_tests drawn|cut|empty|left_out warp|hardware\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
