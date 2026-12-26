/* Pictures of a document's lists of copies (docs/renderer/copies.md), through forgedcc::render.
 *
 *   forgedcc_scene_instances_tests drawn|left_out warp|hardware
 *
 * `drawn`: an object with five copies of two meshes: moved, turned, mirrored and scaled, one with a material of its own. The
 * same scene is made again with an object for each copy. The pictures, depths and normals are the same but for single pixels at
 * edges, and again after a copy moves. What the result says of the copies is their object, and no face.
 * `left_out`: the cut view and bounced light say that they leave copies out.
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

void compare(Listed &listed, Apart &apart, const char *what)
{
  const RenderSettings s = settings();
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
  CHECK(ids <= 8 && colors <= 40 && depths <= 8 && normals <= 8);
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

void testLeftOut()
{
  Listed listed;
  RenderSettings s = settings();
  checkOk(s.cutAt("top", 0.25), "the cut");
  const RenderResult cut = renderDocument(listed.host, s);
  CHECK(checkOk(cut.status, "the cut view") && says(cut, "The copies of 'Row' are left out: the cut view can't cut copies yet."));
  s = settings();
  s.bouncedLight.on = true;
  s.bouncedLight.rays = 4;
  const RenderResult bounced = renderDocument(listed.host, s);
  CHECK(checkOk(bounced.status, "bounced light") && says(bounced, "Bounced light leaves copies out"));
  /* And afterwards they are drawn again. */
  const RenderResult whole = renderDocument(listed.host, settings());
  CHECK(whole.status.ok() && whole.objectsDrawn == 2);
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
  else if (strcmp(which, "left_out") == 0) {
    testLeftOut();
  }
  else {
    printf("usage: forgedcc_scene_instances_tests drawn|left_out warp|hardware\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}
