/* Pictures of objects whose parts have names (docs/materials.md), through forgedcc::render.
 *
 *   forgedcc_scene_materials_tests whole|cut warp|hardware
 *
 * Two objects share a mesh of three closed boxes, called left, middle and right, whose triangles are in mixed order. Their
 * materials come from the names, from pairs and from a single material. The same scene is made again of six objects of one box,
 * each with a single material. Colors, depth and normals have to be the same bytes: with lights and shadows, after a pair is
 * changed on one of the two objects, and, for `cut`, with planes through all three boxes, through one, and along a border. Only
 * on the cut faces themselves may depth and normals differ in their last bits, and in a cut picture a few pixels' colors by one
 * step of 255.
 * Exits 0 on success, 1 on a failure, 77 when asked for hardware on a machine that has none. */
#include "../mesh_block.h"
#include "../cases.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/host.h"
#include "forgedcc/host/render_api.h"

#include "renderkit/renderkit.h"

#include "coredcc/api/resolve.h"
#include "coredcc/command/executor.h"
#include "coredcc/command/set_property.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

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

const char *const kNames[3] = {"left", "middle", "right"};

/* Adds the box from (at, 0, 0) to (at + 1, 1, 1 + at / 2), whose triangles have the number @p number. */
void addBox(meshblock::Mesh *m, float at, uint32_t number)
{
  const float lo[3] = {at, 0, 0}, size[3] = {1, 1, 1 + at / 2};
  for (int axis = 0; axis < 3; axis++) {
    const int u = (axis + 1) % 3, v = (axis + 2) % 3;
    for (int side = 0; side < 2; side++) {
      const uint32_t first = uint32_t(m->positions.size() / 3);
      for (int corner = 0; corner < 4; corner++) {
        float p[3] = {lo[0], lo[1], lo[2]}, n[3] = {0, 0, 0};
        p[axis] += float(side) * size[axis];
        p[u] += float(corner == 1 || corner == 2) * size[u];
        p[v] += float(corner >= 2) * size[v];
        n[axis] = side == 1 ? 1.0f : -1.0f;
        m->positions.insert(m->positions.end(), p, p + 3);
        m->normals.insert(m->normals.end(), n, n + 3);
      }
      const uint32_t out[6] = {0, 1, 2, 0, 2, 3}, in[6] = {0, 2, 1, 0, 3, 2};
      for (const uint32_t i : side == 1 ? out : in) {
        m->indices.push_back(first + i);
      }
      m->materials.insert(m->materials.end(), 2, number);
    }
  }
}

/* The triangles of the three boxes in turns, so that the extractor has to group them. */
void mix(meshblock::Mesh *m)
{
  const std::vector<uint32_t> indices = m->indices, numbers = m->materials;
  const size_t each = numbers.size() / 3;
  m->indices.clear();
  m->materials.clear();
  for (size_t t = 0; t < numbers.size(); t++) {
    const size_t from = t % 3 * each + t / 3;
    m->indices.insert(m->indices.end(), &indices[from * 3], &indices[from * 3] + 3);
    m->materials.push_back(numbers[from]);
  }
}

struct Scene {
  Host host;

  Scene()
  {
    checkOk(meshblock::addKit(host), "the kit");
    run("render.light.newObject(name='Sun' kind='sun' location=(-4.0, -6.0, 9.0))");
    run("render.lookAt(object='scene.objects[\"Sun\"]' target=(0.0, 0.0, 0.0))");
    run("render.light.newObject(name='Lamp' kind='point' location=(1.0, -3.0, 4.0))");
    run("render.light.newObject(name='Sky' kind='environment')");
    material("left", "(0.7, 0.1, 0.05)", 0.9);
    material("middle", "(0.1, 0.6, 0.1)", 0.3);
    material("right", "(0.1, 0.15, 0.7)", 0.6);
    material("Other", "(0.7, 0.6, 0.1)", 0.4);
  }
  void run(const std::string &call)
  {
    checkOk(coredcc::invoke(host.context(), call.c_str()).status(), call.c_str());
  }
  void material(const char *name, const char *color, double roughness)
  {
    run(std::string("render.material.new(name='") + name + "' baseColor=" + color + " roughness=" + std::to_string(roughness) + ")");
  }
  BlockHandle named(const char *type, const std::string &name)
  {
    BlockHandle found;
    host.context().library()->forEach([&](BlockHandle b, const coredcc::Datablock &d) {
      found = d.type() == coredcc::TypeId::of(type) && name == d.name().c_str() ? b : found;
    });
    return found;
  }
  void assign(const std::string &object, const char *name, const char *part = "")
  {
    coredcc::Context &ctx = host.context();
    const coredcc::CommandDef *def = ctx.runtime().ext<coredcc::CommandRegistry>().find(renderkit::kAssignMaterialCommand);
    coredcc::PropertyBag in = def->newInputs();
    checkOk(in.set("target", coredcc::detail::pointerTo(*ctx.library(), named(coredcc::kObjectType, object))), "the object");
    checkOk(in.set("material", coredcc::detail::pointerTo(*ctx.library(), named(renderkit::kMaterialType, name))), "the material");
    checkOk(in.set("name", PropValue::ofString(part)), "the name");
    checkOk(ctx.executor()->run(ctx, *def, std::move(in)).status(), renderkit::kAssignMaterialCommand);
  }
  void place(const std::string &object, double y)
  {
    const std::string path = "scene.objects[\"" + object + "\"].transform.location";
    checkOk(coredcc::setValueUndo(host.context(), path, PropValue::ofVec3(0.0, y, 0.0)), path.c_str());
  }
};

/* Near and Far have the mesh. Far has a pair for middle, and no material is called right there: a single one stands in. */
struct Parts : Scene {
  Parts()
  {
    BlockHandle data;
    meshblock::Mesh *m = meshblock::addMesh(host, "Near", &data);
    for (int i = 0; i < 3; i++) {
      addBox(m, float(i), uint32_t(i));
      m->names.push_back(kNames[i]);
    }
    m->names[2] = "";
    mix(m);
    checkOk(meshblock::addObject(host, "Far", data), "Far");
    place("Far", 2.0);
    assign("Near", "right");
    assign("Far", "Other", "middle");
    assign("Far", "left");
  }
};

struct Singles : Scene {
  Singles()
  {
    const char *const used[2][3] = {{"left", "middle", "right"}, {"left", "Other", "left"}};
    for (int i = 0; i < 3; i++) {
      BlockHandle data;
      const std::string nearName = std::string("Near ") + kNames[i], farName = std::string("Far ") + kNames[i];
      addBox(meshblock::addMesh(host, nearName.c_str(), &data), float(i), 0);
      checkOk(meshblock::addObject(host, farName.c_str(), data), "a far box");
      place(farName, 2.0);
      assign(nearName, used[0][i]);
      assign(farName, used[1][i]);
    }
  }
};

template <class T> bool sameBytes(const litestl::util::Vector<T> &a, const litestl::util::Vector<T> &b)
{
  return a.size() > 0 && a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(T)) == 0;
}

/* The largest difference of two colors in a channel, in steps of 255. */
int stepsApart(uint32_t a, uint32_t b)
{
  int most = 0;
  for (int shift = 0; shift < 32; shift += 8) {
    const int d = std::abs(int(a >> shift & 255) - int(b >> shift & 255));
    most = d > most ? d : most;
  }
  return most;
}

/* Draws both scenes and compares them. */
void compare(Scene &parts, Scene &singles, RenderSettings s, const char *what)
{
  s.width = 200;
  s.height = 160;
  s.ids = s.depth = s.normals = true;
  s.ev100 = 14.0;
  s.lightsFrom = "scene";
  s.lookFrom(5.5, -6.0, 5.0, 1.2, 1.2, 0.5);
  const RenderResult a = renderDocument(parts.host, s), b = renderDocument(singles.host, s);
  if (!checkOk(a.status, what) || !checkOk(b.status, what)) {
    return;
  }
  for (const litestl::util::string &w : a.warningList) {
    printf("%s: warning: %s\n", what, w.c_str());
  }
  CHECK(a.warningList.size() == b.warningList.size());
  /* The cut's faces are objects of their own. */
  CHECK(s.cut.on || (a.objectsDrawn == 2 && b.objectsDrawn == 6));
  int different = 0, shown = 0, steps = 0;
  for (int i = 0; i < int(a.displayPixels.size()) && i < int(b.displayPixels.size()); i++) {
    different += a.displayPixels[i] != b.displayPixels[i];
    steps = std::max(steps, stepsApart(a.displayPixels[i], b.displayPixels[i]));
    shown += a.idPixels[i] != 0;
  }
  printf("%s: %d pixels shown, %d with another color, by %d of 255 at most\n", what, shown, different, steps);
  CHECK(shown > 2000);
  if (s.cut.on) {
    /* The face filled in other triangles casts shadows too, and its depth in the sun's map differs in the last bits. At a
     * shadow's edge that can turn one comparison, and so round a color the other way: 1 pixel here, 2 with other biases. */
    CHECK(a.displayPixels.size() == b.displayPixels.size() && different <= 4 && steps <= 1);
  }
  else {
    CHECK(sameBytes(a.displayPixels, b.displayPixels));
  }
  if (!CHECK(a.depthPixels.size() == b.depthPixels.size() && a.normalPixels.size() == b.normalPixels.size())) {
    return;
  }
  /* A cut face is filled in one piece for the parts, and in three for the single boxes. Other triangles lie in the same plane,
   * but not to the last bit. */
  int kept = 0, faces = 0;
  for (int i = 0; i < int(a.depthPixels.size()); i++) {
    const double allowed = s.cut.on && a.cutPixels[i] != 0 ? 1e-3 : 0.0;
    bool same = std::fabs(double(a.depthPixels[i]) - double(b.depthPixels[i])) <= allowed;
    for (int c = 0; c < 3; c++) {
      same = same && std::fabs(double(a.normalPixels[i * 3 + c]) - double(b.normalPixels[i * 3 + c])) <= allowed;
    }
    kept += !same && allowed == 0.0;
    faces += !same && allowed > 0.0;
  }
  CHECK(kept == 0);
  CHECK(faces == 0);
}

void testWhole()
{
  Parts parts;
  Singles singles;
  RenderSettings s;
  compare(parts, singles, s, "whole");
  parts.assign("Near", "Other", "left");
  singles.assign("Near left", "Other");
  compare(parts, singles, s, "another pair");
}

void testCut()
{
  Parts parts;
  Singles singles;
  RenderSettings s;
  checkOk(s.cutAt("top", 0.6), "the cut");
  compare(parts, singles, s, "through all");
  checkOk(s.cutAt("right", 2.5), "the cut");
  compare(parts, singles, s, "through one");
  checkOk(s.cutAt("right", 2.0), "the cut");
  compare(parts, singles, s, "along a border");
}

} // namespace

int main(int argc, char **argv)
{
  return rtest::runSceneCases(argc, argv, failures, [](const char *which) {
    if (strcmp(which, "whole") == 0) {
      testWhole();
    }
    else if (strcmp(which, "cut") == 0) {
      testCut();
    }
    else {
      printf("usage: forgedcc_scene_materials_tests whole|cut warp|hardware\n");
      return false;
    }
    return true;
  });
}
