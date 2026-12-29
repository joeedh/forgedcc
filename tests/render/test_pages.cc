/* The render cache's pages on WARP or the hardware adapter (docs/plans/2026-12-24-mesh-gpu-packing.md, stage 2).
 *
 * - `random*`: a world changes at random, and after each step its frame must be the one that a new cache draws, byte for
 *   byte: the picture, ids, depth, normals and face numbers. Freed ranges are filled with numbers that draw
 *   something wrong (MeshPages::Testing), so a bundle that still draws from one shows it. The rule for a mesh's
 *   generation is also checked itself.
 * - `second_cut`: the cut view's meshes find room in the pages of the cut before.
 * - `failed_frame`: a frame that fails is followed by a right one. */
#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/render/cut.h"
#include "forgedcc/render/testing/meshes.h"
#include "harness.h"
#include "scene.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <string>

using namespace forgedcc;
using namespace forgedcc::render;
using litestl::util::string;

namespace {

using rtest::check;
using rtest::checkOk;
using rtest::failures;

constexpr uint32_t kFrame = 128;
/* Reads the set "map", and "detail" and "map": so "map" is at vertex buffer 2 for one and at 3 for the other. */
const char *kMapText = R"(import mesh_interface;
static float2 uv0;
Lit litAt(FragmentIn i, Shading shading)
{
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = float3(frac(uv0), 0.3);
    s.metallic = 0.0;
    s.roughness = 0.6;
    s.emission = float3(0.0);
    s.subsurface = 0.0;
    s.scatterDistance = float3(1e-6);
    return litBy(s, reachingAt(i, shading), shading);
}
)";
const char *kDetailText = R"(import mesh_interface;
static float2 uv0;
static float2 uv1;
Lit litAt(FragmentIn i, Shading shading)
{
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = float3(frac(uv0.x), frac(uv1.y), frac(uv0.y + uv1.x));
    s.metallic = 0.0;
    s.roughness = 0.6;
    s.emission = float3(0.0);
    s.subsurface = 0.0;
    s.scatterDistance = float3(1e-6);
    return litBy(s, reachingAt(i, shading), shading);
}
)";

bool same(const gpu::Readback &a, const gpu::Readback &b)
{
  return a.data.size() == b.data.size() && memcmp(a.data.data(), b.data.data(), a.data.size()) == 0;
}

/* The first output that differs, or null. */
const char *difference(const FrameOutputs &a, const FrameOutputs &b)
{
  return !same(a.id, b.id)                   ? "ids"
         : !same(a.depth, b.depth)           ? "depth"
         : !same(a.normal, b.normal)         ? "normals"
         : !same(a.face, b.face)             ? "face numbers"
         : !same(a.toneMapped, b.toneMapped) ? "the picture"
         : !same(a.display, b.display)       ? "the display"
                                             : nullptr;
}

/* Draws until every program is ready, so that two caches' pictures can be compared. */
bool draw(Renderer &r, RenderCache &cache, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out)
{
  for (int i = 0; i < 400; i++) {
    if (!checkOk(r.render(cache, w, s, out), "rendering")) {
      return false;
    }
    if (out->counts.programsPending == 0) {
      return true;
    }
  }
  check(false, "the programs are ready", __LINE__);
  return false;
}

/* Whether @p out is what a new cache draws. */
bool asNew(Renderer &r, const RenderWorld &w, const FrameSettings &s, const FrameOutputs &out)
{
  RenderCache fresh(r.device());
  FrameOutputs again;
  if (!draw(r, fresh, w, s, &again)) {
    return false;
  }
  const char *what = difference(out, again);
  if (what != nullptr) {
    printf("  not what a new cache draws: %s\n", what);
  }
  return what == nullptr;
}

/* The buffers' pages of a kind that are there now. */
int pagesOf(const RenderCache &cache, PageKind kind, bool own)
{
  int n = 0;
  for (const PagePlan::Page &p : cache.pages().plan().pages()) {
    n += p.size > 0 && p.kind == kind && p.own == own ? 1 : 0;
  }
  return n;
}

/* The rule the lists rely on, checked itself, since pictures show only the breaks that a list has no other sign of: a mesh's
 * generation is new, and never one used before, whenever its ranges, its buffers or a UV set's stream are. */
class Generations {
public:
  bool hold(const RenderCache &cache, const RenderWorld &w)
  {
    bool ok = true;
    for (const RenderMesh &mesh : w.meshes) {
      const RenderCache::MeshRanges &m = *cache.mesh(mesh.id);
      if (m.vertices == 0) {
        continue;
      }
      Places now;
      now["vertices"] = place(cache, m.vertices, kPositionStream);
      now["indices"] = place(cache, m.indices, kIndexStream);
      if (m.turned != 0) {
        now["turned"] = place(cache, m.turned, kIndexStream);
      }
      for (const RenderCache::UvSet &u : m.uvs) {
        now[std::string("uv ") + u.name.c_str()] = {nullptr, uint32_t(u.stream)};
      }
      Seen &before = seen_[mesh.id];
      for (const auto &[name, at] : now) {
        const auto was = before.places.find(name);
        if ((was == before.places.end() || was->second != at) && m.generation == before.generation) {
          printf("  mesh %llu: its %s moved, and its generation stayed\n", (unsigned long long)mesh.id, name.c_str());
          ok = false;
        }
      }
      if (m.generation != before.generation && !used_.insert(m.generation).second) {
        printf("  mesh %llu: a generation used before\n", (unsigned long long)mesh.id);
        ok = false;
      }
      before = {m.generation, now};
    }
    return ok;
  }

private:
  using Places = std::map<std::string, std::pair<WGPUBuffer, uint32_t>>;
  struct Seen {
    uint64_t generation = 0;
    Places places;
  };
  static std::pair<WGPUBuffer, uint32_t> place(const RenderCache &cache, RangeId id, int stream)
  {
    const PageRange &r = cache.pages().range(id);
    return {cache.pages().buffer(r.page, stream), r.first};
  }
  std::map<uint64_t, Seen> seen_;
  std::set<uint64_t> used_;
};

FrameSettings allOutputs()
{
  FrameSettings s;
  s.width = s.height = kFrame;
  s.shadowMapSize = 512;
  s.pointShadowSize = 128;
  s.outputs.id = s.outputs.depth = s.outputs.normal = true;
  return s;
}

/* ---- A world that changes at random. ---- */

struct Changing {
  std::mt19937 random;
  RenderWorld w;
  uint64_t nextMesh = 1;
  uint32_t nextObject = 1;
  std::map<std::string, int> done;

  int below(int n)
  {
    return int(random() % uint32_t(n));
  }
  double between(double a, double b)
  {
    return a + (b - a) * double(random() >> 8) / double(1 << 24);
  }

  RenderMesh shape(uint64_t id)
  {
    if (below(4) == 0) {
      return testing::makeBox(id, float3(float(between(0.1, 0.4)), float(between(0.1, 0.4)), float(between(0.1, 0.4))));
    }
    return testing::makeUvSphere(id, float(between(0.15, 0.4)), 8 + below(60), 6 + below(50));
  }
  static void addUvs(RenderMesh &m, const string &name)
  {
    RenderUvSet set;
    set.name = name;
    const float scale = name == string("map") ? 2.0f : name == string("detail") ? 5.0f : 9.0f;
    for (uint32_t v = 0; v < m.vertexCount(); v++) {
      const float3 p = m.position(v);
      set.uvs.append(p[0] * scale + p[2]);
      set.uvs.append(p[1] * scale - p[2]);
    }
    m.uvSets.append(set);
  }
  void addFaces(RenderMesh &m)
  {
    const int number = below(40);
    m.faces.clear();
    for (uint32_t v = 0; v < m.vertexCount(); v++) {
      m.faces.append(float(m.vertexCount() == 24 ? int(v / 4) : number));
    }
  }
  /* Gives @p m the data of @p next and the UV sets it had, as a new version. */
  void replace(RenderMesh &m, RenderMesh next)
  {
    next.id = m.id;
    next.version = m.version + 1;
    for (const RenderUvSet &u : m.uvSets) {
      addUvs(next, u.name);
    }
    if (below(4) > 0) {
      addFaces(next);
    }
    m = next;
  }
  /* The next version of @p m, all of it changed. */
  static void changedAll(RenderMesh &m)
  {
    m.version++;
    m.changedVertices.clear();
    m.changedIndices.clear();
  }

  RenderMesh *anyMesh()
  {
    return w.meshes.size() == 0 ? nullptr : &w.meshes[below(int(w.meshes.size()))];
  }
  /* Any object but the floor. */
  RenderObject *anyObject()
  {
    return w.objects.size() < 2 ? nullptr : &w.objects[1 + below(int(w.objects.size()) - 1)];
  }
  RenderMesh &meshOf(const RenderObject &o)
  {
    for (RenderMesh &m : w.meshes) {
      if (m.id == o.mesh) {
        return m;
      }
    }
    return w.meshes[0];
  }

  void addObject(uint64_t mesh)
  {
    const Mat4d at = Mat4d::translation(double3(between(-2.5, 2.5), between(-1.8, 1.8), between(0.2, 1.0)));
    w.objects.append(rtest::object(nextObject++, mesh, at,
                                   float3(float(between(0.1, 0.9)), float(between(0.1, 0.9)), 0.4f), 0.0f, 0.5f));
  }
  uint64_t addMesh()
  {
    RenderMesh m = shape(nextMesh++);
    addFaces(m);
    w.meshes.append(m);
    return m.id;
  }

  void start(uint32_t seed, bool shadows)
  {
    random.seed(seed);
    RenderShader map, detail;
    map.source = kMapText;
    detail.source = kDetailText;
    map.uvSets.append("map");
    detail.uvSets.append("detail");
    detail.uvSets.append("map");
    w.shaders.append(map);
    w.shaders.append(detail);
    w.meshes.append(testing::makePlane(nextMesh++, 4, 3));
    w.objects.append(rtest::object(nextObject++, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.8f));
    for (int i = 0; i < 20; i++) {
      addObject(addMesh());
    }
    w.camera.world = lookAt(double3(0.5, -6.0, 5.0), double3(0, 0, 0.2), double3(0, 0, 1));
    w.camera.fovY = 0.8;
    w.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
    w.lights.sun.shadowed = shadows;
    w.lights.environment.color = float3(0.25f, 0.3f, 0.4f);
    if (shadows) {
      for (const double3 &at : {double3(-1.5, -2.0, 2.5), double3(2.0, 1.0, 1.8)}) {
        PointLight p;
        p.position = at;
        p.intensity = 4.0f;
        p.shadowed = true;
        w.lights.points.append(p);
      }
    }
  }

  /* One change, by its number; its name, or "" when there was nothing to change. */
  static constexpr int kChanges = 15;
  std::string change(int which);
  std::string changeMesh(int which);
  std::string changeUvs(bool add);
  void sweep();
};

std::string Changing::changeMesh(int which)
{
  RenderMesh *found = anyMesh();
  if (found == nullptr || found->id == 1) {
    return "";
  }
  RenderMesh &m = *found;
  const uint32_t n = m.vertexCount(), corners = uint32_t(m.indices.size());
  switch (which) {
    case 0: {
      /* Some vertices moved, and two triangles swapped, both named as what changed. */
      if (corners < 6) {
        return "";
      }
      const uint32_t first = uint32_t(below(int(n))), count = 1 + uint32_t(below(int(n - first)));
      for (uint32_t i = first * 3; i < (first + count) * 3; i++) {
        m.positions[int(i)] *= 1.1f;
      }
      for (int k = 0; k < 3; k++) {
        std::swap(m.indices[k], m.indices[int(corners) - 3 + k]);
      }
      m.computeBounds();
      changedAll(m);
      m.changedVertices.append({first, count});
      m.changedIndices.append({0, 3});
      m.changedIndices.append({corners - 3, 3});
      return "edit";
    }
    case 1:
      replace(m, testing::makeUvSphere(m.id, 0.35f, 30 + below(50), 20 + below(50)));
      return "grow";
    case 2:
      replace(m, testing::makeBox(m.id, float3(0.3f, 0.2f, 0.25f)));
      return "shrink";
    case 3: {
      /* More vertices and as many indices: only the generation tells a list that the mesh is elsewhere. */
      if (corners < 3) {
        return "";
      }
      RenderMesh next = m;
      next.uvSets.clear();
      next.faces.clear();
      for (int k = 0; k < 3; k++) {
        const uint32_t v = next.indices[int(corners) - 3 + k];
        for (int c = 0; c < 3; c++) {
          next.positions.append(float(m.positions[int(v * 3 + c)]));
          next.normals.append(float(m.normals[int(v * 3 + c)]));
        }
        next.indices[int(corners) - 3 + k] = n + k;
      }
      changedAll(next);
      next.version--; /* replace() counts it up */
      replace(m, next);
      return "more vertices";
    }
    default:
      /* To nothing, or back. */
      if (corners == 0) {
        replace(m, shape(m.id));
        return "back from nothing";
      }
      m.indices.clear();
      changedAll(m);
      return "to nothing";
  }
}

std::string Changing::changeUvs(bool add)
{
  RenderObject *o = anyObject();
  if (o == nullptr) {
    return "";
  }
  RenderMesh &m = meshOf(*o);
  if (add) {
    /* What a program needs, in either order, and then the program; or a set that nothing reads. */
    const int shader = below(3) - 1;
    const char *const names[3] = {"detail", "map", "spare"};
    const int from = below(2);
    for (int k = 0; k < 2; k++) {
      const string name = shader < 0 ? "spare" : names[(from + k) % 2];
      if (m.findUvSet(name) == nullptr && (shader != 0 || name == string("map"))) {
        addUvs(m, name);
        changedAll(m);
      }
    }
    o->material.shader = shader;
    return shader < 0 ? "a program less" : "a program with UVs";
  }
  if (m.uvSets.size() == 0) {
    return "";
  }
  const int gone = below(int(m.uvSets.size()));
  const string name = m.uvSets[gone].name;
  m.uvSets.remove_at(gone);
  changedAll(m);
  for (RenderObject &other : w.objects) {
    if (other.mesh == m.id && other.material.shader >= 0) {
      const bool reads = name == string("map") || (name == string("detail") && other.material.shader == 1);
      other.material.shader = reads ? -1 : other.material.shader;
    }
  }
  return "a UV set less";
}

/* Drops the meshes that no object has, as the extractor does. */
void Changing::sweep()
{
  for (int i = int(w.meshes.size()) - 1; i >= 0; i--) {
    bool used = false;
    for (const RenderObject &o : w.objects) {
      used = used || o.mesh == w.meshes[i].id;
    }
    if (!used) {
      w.meshes.remove_at(i);
    }
  }
}

std::string Changing::change(int which)
{
  if (which < 6) {
    return changeMesh(which);
  }
  RenderObject *o = anyObject();
  if (which == 6 || which == 7) {
    if (w.objects.size() > 36) {
      return "";
    }
    const bool shared = which == 7 && o != nullptr;
    const uint64_t mesh = shared ? o->mesh : addMesh();
    addObject(mesh);
    return shared ? "add a copy" : "add";
  }
  if (which == 8 || which == 9) {
    return changeUvs(which == 8);
  }
  if (o == nullptr) {
    return "";
  }
  switch (which) {
    case 10:
      if (w.objects.size() < 12) {
        return "";
      }
      w.objects.remove_at(int(o - w.objects.data()));
      sweep();
      return "remove";
    case 11:
      /* One that is hidden comes back half the time, so that few stay hidden. */
      if (below(2) == 0) {
        for (RenderObject &hidden : w.objects) {
          o = hidden.visible ? o : &hidden;
        }
      }
      o->visible = !o->visible;
      return o->visible ? "show" : "hide";
    case 12: o->world = o->world * Mat4d::scaling(double3(-1, 1, 1)); return "mirror";
    case 13: o->castsShadows = !o->castsShadows; return "cast";
    default: {
      const uint64_t mesh = anyMesh()->id;
      o->mesh = mesh;
      o->material.shader = -1;
      sweep();
      return "another mesh";
    }
  }
}

/* A mesh too large for a shared page comes, grows into the spare room of its own, outgrows it, shrinks and goes. */
std::string largeMesh(Changing &c, int step, uint32_t *object)
{
  const int stage = step == 14 ? 0 : step == 18 ? 1 : step == 22 ? 2 : step == 26 ? 3 : step == 30 ? 4 : -1;
  if (stage < 0) {
    return "";
  }
  if (stage == 0) {
    c.w.meshes.append(testing::makeUvSphere(c.nextMesh++, 0.6f, 420, 330));
    *object = c.nextObject;
    c.addObject(c.w.meshes.last().id);
    return "a large mesh";
  }
  for (int i = 0; i < int(c.w.objects.size()); i++) {
    if (c.w.objects[i].id != *object) {
      continue;
    }
    if (stage == 4) {
      c.w.objects.remove_at(i);
      c.sweep();
      return "the large mesh goes";
    }
    const int segments[3] = {450, 600, 40};
    RenderMesh &m = c.meshOf(c.w.objects[i]);
    c.replace(m, testing::makeUvSphere(m.id, 0.6f, segments[stage - 1], 330));
    return "the large mesh changes";
  }
  return "";
}

void testRandom(Renderer &r, uint32_t seed, bool shadows, bool cuts, int steps)
{
  Changing c;
  c.start(seed, shadows);
  RenderCache cache(r.device());
  cache.pages().testing.fillFreed = true;
  SceneCut cut;
  Generations generations;
  uint32_t large = 0;
  int mostPages = 0, own = 0, faces = 0, dataOnly = 0, moved = 0;
  FrameSettings s = allOutputs();
  FrameOutputs out;
  if (!draw(r, cache, c.w, s, &out) || !asNew(r, c.w, s, out) || !generations.hold(cache, c.w)) {
    check(false, "the first frame is right", __LINE__);
    return;
  }
  for (int step = 0; step < steps; step++) {
    std::string what = largeMesh(c, step, &large);
    c.done[what]++;
    for (int k = 1 + c.below(5); k > 0; k--) {
      const std::string name = c.change(c.below(Changing::kChanges));
      if (name.size() > 0) {
        c.done[name]++;
        what += (what.size() > 0 ? ", " : "") + name;
      }
    }
    /* Every fifth frame is without the picture, and so without UVs; every third has face numbers. */
    s = allOutputs();
    s.outputs.face = c.below(3) == 0;
    s.picture = s.outputs.display = s.outputs.toneMapped = c.below(5) > 0;
    s.samples = c.below(4) == 0 ? 1 : 4;
    faces += s.outputs.face, dataOnly += !s.picture;
    const bool cutNow = cuts && c.below(3) > 0;
    if (cutNow) {
      RenderCutSettings cs;
      cs.on = true;
      cs.point = double3(0.0, c.between(-1.0, 1.0), c.between(0.2, 0.7));
      cs.normal = c.below(2) == 0 ? double3(0, -1, 0) : double3(0, 0, 1);
      if (!checkOk(cut.apply(cs, &c.w), "cutting")) {
        return;
      }
      what += ", cut";
      c.done["cut"]++;
    }
    const bool ok = checkOk(c.w.validate(), "the changed world") && draw(r, cache, c.w, s, &out) &&
                    asNew(r, c.w, s, out) && generations.hold(cache, c.w);
    if (cutNow) {
      cut.restore(&c.w);
    }
    moved += out.counts.bundlesEncoded > 0;
    mostPages = std::max(mostPages, pagesOf(cache, PageKind::Vertex, false));
    own = std::max(own, pagesOf(cache, PageKind::Vertex, true));
    if (!ok) {
      printf("FAILED: seed %u, step %d: %s; %s, faces %d\n", seed, step, what.c_str(), s.picture ? "picture" : "data",
             int(s.outputs.face));
      failures++;
      return;
    }
  }
  printf("seed %u: %d steps, %d with new bundles, %d with face numbers, %d without the picture; at most %d shared vertex pages, %d "
         "of their own\n",
         seed, steps, moved, faces, dataOnly, mostPages, own);
  c.done.erase("");
  for (const auto &[name, n] : c.done) {
    printf("  %s: %d\n", name.c_str(), n);
  }
  /* What the test is for has happened. */
  for (const char *name : {"edit", "grow", "shrink", "more vertices", "to nothing", "back from nothing", "add", "remove",
                           "hide", "show", "mirror", "a program with UVs", "a UV set less"}) {
    if (c.done[name] == 0) {
      printf("FAILED: seed %u never did: %s\n", seed, name);
      failures++;
    }
  }
  CHECK(mostPages >= 2 && own >= 1 && faces > 0 && dataOnly > 0);
  CHECK(pagesOf(cache, PageKind::Vertex, true) == 0); /* the large mesh is gone, and its page */
}

/* ---- Cuts. ---- */

void testSecondCut(Renderer &r)
{
  RenderWorld w;
  constexpr int kSide = 32;
  for (int i = 0; i < kSide * kSide; i++) {
    w.meshes.append(testing::makeBox(uint64_t(i) + 1, float3(0.4f, 0.4f, 0.4f)));
    w.objects.append(rtest::object(uint32_t(i) + 1, uint64_t(i) + 1,
                                   Mat4d::translation(double3(i % kSide, i / kSide, 0.4)), float3(0.6f, 0.5f, 0.4f),
                                   0.0f, 0.5f));
  }
  w.camera.world = lookAt(double3(16, -20, 30), double3(16, 16, 0), double3(0, 0, 1));
  w.lights.sun.shadowed = true;
  RenderCache cache(r.device());
  SceneCut cut;
  FrameSettings s = allOutputs();
  s.outputs.face = true;
  /* Heights to cut at, 0 for none, and whether the frame may make buffers. */
  const struct {
    double height;
    bool buffers;
  } frames[] = {{0.0, true}, {0.4, true}, {0.5, false}, {0.3, false}, {0.0, false}, {0.6, false}};
  for (const auto &f : frames) {
    RenderCutSettings cs;
    cs.on = true;
    cs.point = double3(0, 0, f.height);
    cs.normal = double3(0, 0, 1);
    if (f.height > 0.0 && !checkOk(cut.apply(cs, &w), "cutting")) {
      return;
    }
    FrameOutputs out;
    const bool ok = draw(r, cache, w, s, &out) && asNew(r, w, s, out);
    if (f.height > 0.0) {
      cut.restore(&w);
    }
    printf("cut at %.1f: %u meshes uploaded, %llu bytes, %u buffers made\n", f.height, out.counts.meshesUploaded,
           (unsigned long long)out.counts.bytesUploaded, out.counts.buffersCreated);
    CHECK(ok && out.counts.buffersCreated < 24);
    CHECK((out.counts.buffersCreated > 0) == f.buffers);
  }
}

/* ---- A frame that fails. ---- */

void testFailedFrame(Renderer &r)
{
  const FrameSettings s = allOutputs();
  auto fails = [&](RenderCache &cache, const RenderWorld &w) {
    FrameOutputs out;
    cache.pages().testing.failNextBuffer = true;
    const coredcc::Status status = r.render(cache, w, s, &out);
    printf("made to fail: %s\n", status.ok() ? "it didn't" : status.message());
    CHECK(!status.ok() && !cache.pages().testing.failNextBuffer);
  };
  auto rightAgain = [&](RenderCache &cache, const RenderWorld &w) {
    FrameOutputs out, again;
    if (!draw(r, cache, w, s, &out)) {
      return;
    }
    printf("the next frame: %u meshes, %u objects, %u buffers made\n", out.counts.meshesUploaded,
           out.counts.objectsWritten, out.counts.buffersCreated);
    CHECK(out.counts.meshesUploaded == uint32_t(w.meshes.size()) &&
          out.counts.objectsWritten == uint32_t(w.objects.size()));
    CHECK(asNew(r, w, s, out));
    CHECK(draw(r, cache, w, s, &again) && again.counts.bytesUploaded == 0 && again.counts.buffersCreated == 0 &&
          difference(out, again) == nullptr);
  };
  RenderWorld w = rtest::makeScene();
  RenderCache cache(r.device());
  /* The first frame, then one with a new mesh that needs another page. */
  fails(cache, w);
  rightAgain(cache, w);
  w.meshes.append(testing::makeUvSphere(20, 0.5f, 150, 140));
  w.objects.append(rtest::object(20, 20, Mat4d::translation(double3(1.0, -1.5, 0.6)), float3(0.2f, 0.7f, 0.3f), 0.0f, 0.5f));
  fails(cache, w);
  rightAgain(cache, w);
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string which = argc > 1 ? argv[1] : "";
  const bool hardware = argc > 2 && strcmp(argv[2], "hardware") == 0;
  if (!checkOk(gpu::loadLibraries(), "loading the GPU DLLs")) {
    return 1;
  }
  gpu::Device dev;
  const coredcc::Status s = dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp, gpu::processDiskCache());
  if (hardware && (!s.ok() || dev.adapter().type == WGPUAdapterType_CPU)) {
    printf("no hardware adapter: %s\n", s.ok() ? dev.adapter().toString().c_str() : s.message());
    return 77;
  }
  if (!checkOk(s, "the device")) {
    return 1;
  }
  printf("%s on %s\n", which.c_str(), dev.adapter().toString().c_str());
  {
    Renderer r(dev);
    if (!checkOk(r.init(), "the renderer")) {
      return 1;
    }
    /* A third argument is another seed, by hand. */
    const uint32_t seed = argc > 3 ? uint32_t(atoi(argv[3])) : 0;
    const int steps = argc > 4 ? atoi(argv[4]) : 60;
    if (which == "random") {
      testRandom(r, seed != 0 ? seed : 1, false, false, steps);
    }
    else if (which == "random_shadows") {
      testRandom(r, seed != 0 ? seed : 2, true, false, steps);
    }
    else if (which == "random_cuts") {
      testRandom(r, seed != 0 ? seed : 3, true, true, steps);
    }
    else if (which == "second_cut") {
      testSecondCut(r);
    }
    else if (which == "failed_frame") {
      testFailedFrame(r);
    }
    else {
      printf("usage: forgedcc_page_tests random|random_shadows|random_cuts|second_cut|failed_frame [warp|hardware] [seed] "
             "[steps]\n");
      return 1;
    }
  }
  checkOk(dev.takeErrors(), "uncaptured errors");
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
