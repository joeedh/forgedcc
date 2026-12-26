#pragma once

/* Documents with copies that the tests share: a yard of posts and blocks, and a fence of touching boards, which can also be
 * made of an object for each board or as one mesh. */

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

namespace instancescenes {

using namespace forgedcc;
using coredcc::BlockHandle;
using coredcc::PropValue;
using coredcc::Status;
using litestl::util::string;

inline int failures = 0;

inline bool check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
  return ok;
}
#define CHECK(expr) check((expr), #expr, __LINE__)

inline bool checkOk(const Status &s, const char *what)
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

inline RenderSettings yardSettings()
{
  RenderSettings s;
  s.width = 240;
  s.height = 180;
  s.ids = s.depth = s.normals = s.faces = true;
  s.lookFrom(5.5, -4.0, 6.5, 3.2, 3.4, 0.5);
  return s;
}

/* The camera of @p r, as coredcc's picking takes it. */
inline coredcc::View viewOf(const RenderResult &r)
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

inline int differentKeys(const RenderResult &a, const RenderResult &b)
{
  int n = 0;
  for (int y = 0; y < a.height; y++) {
    for (int x = 0; x < a.width; x++) {
      n += a.instanceAt(x, y) == b.instanceAt(x, y) ? 0 : 1;
    }
  }
  return n;
}

inline constexpr int kBoards = 8;

/* Board @p i: the first eight stand side by side, and the others lie at their foot, from the fence towards the camera. */
inline void rowsOf(int i, float (&rows)[12])
{
  const float x = float(i % kBoards) * 0.25f;
  const float standing[12] = {1, 0, 0, x, 0, 1, 0, 0, 0, 0, 1, 0}, lying[12] = {1, 0, 0, x, 0, 0, -1, 0, 0, 1, 0, 0};
  std::copy_n(i < kBoards ? standing : lying, 12, rows);
}

inline const char *materialOf(int i)
{
  return (i + i / kBoards) % 2 == 0 ? "red" : "blue";
}

inline copiesblock::Shape boardShape()
{
  copiesblock::Shape s;
  copiesblock::addBox(&s, {0, 0, 0}, {0.25f, 0.05f, 1});
  return s;
}

/* Adds board @p i to @p to where the copy has it. */
inline void addBoard(int i, uint32_t material, copiesblock::Shape *to)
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

inline RenderSettings fenceSettings()
{
  RenderSettings s;
  s.width = 320;
  s.height = 240;
  s.ev100 = 14.0;
  s.lightsFrom = "scene";
  s.lookFrom(-0.4, -3.4, 1.9, 1.0, -0.3, 0.35);
  return s;
}

inline RenderResult draw(FenceDocument &d, const RenderSettings &s, const char *what)
{
  const RenderResult r = renderDocument(d.host, s);
  checkOk(r.status, what);
  for (const string &w : r.warningList) {
    printf("%s: warning: %s\n", what, w.c_str());
  }
  return r;
}

/* Pixels whose color differs by more than 2 in a channel. */
inline int differ(const RenderResult &a, const RenderResult &b)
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

/* Runs the case argv[1] on the adapter argv[2]. 1 on a failure, 77 when asked for hardware on a machine without. */
struct Case {
  const char *name;
  void (*run)();
};
inline int runCase(int argc, char **argv, std::initializer_list<Case> cases)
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
  bool found = false;
  for (const Case &c : cases) {
    if (strcmp(which, c.name) == 0) {
      c.run();
      found = true;
    }
  }
  if (!found) {
    printf("usage: <case> warp|hardware [folder]; the cases:");
    for (const Case &c : cases) {
      printf(" %s", c.name);
    }
    printf("\n");
    return 1;
  }
  printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
  return failures == 0 ? 0 : 1;
}

} // namespace instancescenes
