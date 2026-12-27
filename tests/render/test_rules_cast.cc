/* The rules of the groups of casters (docs/renderer/shadows.md), on WARP or the hardware adapter. Each row of the table starts from the same world:
 * a floor and 39 boxes under a shadowed sun, under the fixed material and a program. It draws, changes one thing, and
 * draws again with the same cache. The second frame's bundles are counted, split into the lists' and the groups':
 * a group with a version it didn't have before was encoded, since every group is in the sun's view. Each frame is
 * also drawn by a new cache, whose groups are made afresh, and its pictures and sun's map must be the same bytes.
 *
 * `rules_lights` (stage 4b) runs the same rows with two shadowed point lights as well: every group is then in view of
 * each cube too, so a changed group encodes two bundles, the sun's and the cubes' (one serves every face).
 *
 * `rules_quarters` runs them with the sun's map split in four: a bundle serves every quarter. The other two leave the
 * split at its default, which this small scene doesn't need. */
#include "test_rules.h"

#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/testing/meshes.h"
#include "harness.h"
#include "scene.h"

#include <cstdio>
#include <cstring>

using namespace forgedcc;
using namespace forgedcc::render;
using litestl::util::Vector;

namespace rtest {

namespace {

constexpr uint32_t kFrame = 128;
constexpr uint64_t kBoxMesh = 2, kSphereMesh = 3, kOwnBoxMesh = 4;
/* The sphere's object and the one with a box mesh of its own. */
constexpr uint32_t kSphereObject = 10, kOwnBoxObject = 11;
constexpr int32_t kProgram = 0;
/* Lists: the fixed material's and the program's, each drawn by the prepass and the main pass. */
constexpr int kAllLists = 4;
/* Expected groups: the groups whose signature changed, between 0 and 2; or every group. Expected lists: any. */
constexpr int kChangedGroups = -1, kAllGroups = -2, kAnyLists = -3;
/* rules_lights: the rows' worlds have two shadowed point lights, and a group has a bundle for each kind of map. */
bool withLights = false;
/* rules_quarters. */
bool withQuarters = false;

/* The fixed material's shading from the values buffer, as a program (test_programs.cc has the same). */
const char *kProgramText = R"(import mesh_interface;

Lit litAt(FragmentIn i, Shading shading)
{
    uint at = objects[i.slot].id.y;
    float4 a = materialValues[at];
    float4 b = materialValues[at + 1];
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = a.rgb;
    s.metallic = a.a;
    s.roughness = b.a;
    s.emission = b.rgb * view.shading.x;
    s.subsurface = 0.0;
    s.scatterDistance = float3(1e-6);
    return litBy(s, reachingAt(i, shading), shading);
}
)";

RenderShader programShader(const char *text = kProgramText)
{
  RenderShader sh;
  sh.source = text;
  for (float v : {0.3f, 0.5f, 0.8f, 0.0f, 0.0f, 0.0f, 0.0f, 0.5f}) {
    sh.values.append(v);
  }
  return sh;
}

/* The scene's program, with 16 float4s it doesn't read: the values buffer holds 32, so a second program's 2 don't
 * grow it, and 16 more do. */
RenderShader sceneShader()
{
  RenderShader sh = programShader();
  for (int i = 0; i < 64; i++) {
    sh.values.append(0.0f);
  }
  return sh;
}

RenderObject boxAt(uint32_t id, uint64_t mesh, double x, double y, double z)
{
  RenderObject o = object(id, mesh, Mat4d::translation(double3(x, y, z)), float3(0.7f, 0.4f, 0.3f), 0.0f, 0.6f);
  o.material.shader = id % 2 == 0 ? kProgram : -1;
  return o;
}

/* A floor (id 1) and 39 boxes on a 13 × 3 grid (ids 10 to 48): the even ones under the program. */
RenderWorld castScene()
{
  RenderWorld w;
  w.meshes.append(testing::makePlane(1, 5, 3));
  w.meshes.append(testing::makeBox(kBoxMesh, float3(0.15f, 0.15f, 0.15f)));
  w.meshes.append(testing::makeUvSphere(kSphereMesh, 0.2f, 24, 12));
  w.meshes.append(testing::makeBox(kOwnBoxMesh, float3(0.1f, 0.2f, 0.15f)));
  w.shaders.append(sceneShader());
  RenderObject floor = object(1, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.8f);
  w.objects.append(floor);
  for (uint32_t i = 0; i < 39; i++) {
    const uint32_t id = 10 + i;
    const uint64_t mesh = id == kSphereObject ? kSphereMesh : (id == kOwnBoxObject ? kOwnBoxMesh : kBoxMesh);
    w.objects.append(boxAt(id, mesh, -3.0 + 0.5 * double(i % 13), -1.0 + double(i / 13), 0.15 + 0.1 * double(i % 3)));
  }
  w.camera.world = lookAt(double3(0.5, -6.5, 5.0), double3(0, 0, 0), double3(0, 0, 1));
  w.camera.fovY = 0.8;
  w.lights.sun.direction = float3(0.35f, 0.5f, -1.0f);
  w.lights.sun.color = float3(1.0f, 0.95f, 0.9f);
  w.lights.sun.intensity = 3.0f;
  w.lights.sun.shadowed = true;
  w.lights.environment.color = float3(0.25f, 0.3f, 0.4f);
  if (withLights) {
    for (const double3 &at : {double3(-1.5, -2.0, 2.5), double3(2.0, 1.0, 1.8)}) {
      PointLight p;
      p.position = at;
      p.intensity = 4.0f;
      p.shadowed = true;
      w.lights.points.append(p);
    }
  }
  return w;
}

FrameSettings castSettings()
{
  FrameSettings s;
  s.width = s.height = kFrame;
  s.shadowMapSize = 512;
  s.sunShadowSplit = withQuarters ? SunShadowSplit::Always : SunShadowSplit::Auto;
  s.outputs.id = true;
  s.outputs.sunMap = true;
  return s;
}

int objectAt(const RenderWorld &w, uint32_t id)
{
  for (int i = 0; i < int(w.objects.size()); i++) {
    if (w.objects[i].id == id) {
      return i;
    }
  }
  return -1;
}

RenderMesh *meshOf(RenderWorld &w, uint64_t id)
{
  for (RenderMesh &m : w.meshes) {
    if (m.id == id) {
      return &m;
    }
  }
  return nullptr;
}

bool same(const gpu::Readback &a, const gpu::Readback &b)
{
  return a.data.size() == b.data.size() && memcmp(a.data.data(), b.data.data(), a.data.size()) == 0;
}

uint32_t casters(const RenderWorld &w)
{
  uint32_t n = 0;
  for (const RenderObject &o : w.objects) {
    const RenderMesh *m = nullptr;
    for (const RenderMesh &have : w.meshes) {
      m = have.id == o.mesh ? &have : m;
    }
    n += o.visible && o.castsShadows && m != nullptr && m->indices.size() > 0 ? 1 : 0;
  }
  return n;
}

/* One row: a world, a cache and the last frame drawn with it. */
struct Row {
  Renderer &r;
  const char *name;
  RenderWorld w = castScene();
  FrameSettings s = castSettings();
  RenderCache cache;
  FrameOutputs last;
  int listBundles = 0;
  bool ok = true;

  Row(Renderer &renderer, const char *row) : r(renderer), name(row), cache(renderer.device())
  {
    ok = checkOk(r.render(cache, w, s, &last), name);
    const FrameCounts &c = last.counts;
    printf("%s, first: %u lists, %u groups, %u bundles encoded, %u casters drawn, %u maps\n", name, c.lists,
           c.castGroups, c.bundlesEncoded, c.castersDrawn, c.shadowMaps);
    ok = ok && c.bundlesEncoded == uint32_t(kAllLists) + kinds() * c.castGroups && drawnAll(c) &&
         c.shadowMaps == maps(last.shadow) && c.lists == 2 && last.shadow.split == withQuarters;
    CHECK(ok);
  }

  /* The bundles a group has, the maps a frame draws, and whether every caster was drawn into each. A quarter draws
   * those over it, and every caster is over one. */
  uint32_t kinds() const
  {
    return withLights ? 2 : 1;
  }
  uint32_t maps(const ShadowView &sun) const
  {
    uint32_t n = sun.split ? 0 : 1;
    for (const SunQuarter &q : sun.quarters) {
      n += sun.split && q.valid ? 1 : 0;
    }
    return n + (withLights ? 2 : 0);
  }
  /* The casters of the groups that touch each of the sun's maps. */
  uint32_t overMaps()
  {
    ViewMatrices cull = viewMatrices(w.camera, kFrame, kFrame);
    uint32_t n = 0;
    for (uint32_t i = 0; i < (last.shadow.split ? kSunQuarters : 1); i++) {
      const SunQuarter &q = last.shadow.quarters[i];
      cull.viewProjection = last.shadow.split ? q.viewProjection : last.shadow.viewProjection;
      for (const RenderCache::CastGroup &g : cache.castGroups()) {
        n += (q.valid || !last.shadow.split) && boundsInView(cull, g.bounds) ? uint32_t(g.items.size()) : 0;
      }
    }
    return n;
  }
  bool drawnAll(const FrameCounts &c) const
  {
    const uint32_t all = casters(w);
    if (withLights) {
      return c.castersDrawn >= 3 * all;
    }
    const uint32_t most = s.sunShadowSplit == SunShadowSplit::Always ? kSunQuarters : 1;
    return c.castersDrawn >= all && c.castersDrawn <= most * all;
  }

  /* Draws the changed world, checks the lists' and the groups' bundles it encoded, and compares it with a new
   * cache's frame. Returns the frame's counts. */
  FrameCounts next(int lists, int groups)
  {
    FrameOutputs out;
    if (!ok) {
      return FrameCounts();
    }
    Vector<uint64_t> versions;
    for (const RenderCache::CastGroup &g : cache.castGroups()) {
      versions.append(g.version);
    }
    if (!checkOk(r.render(cache, w, s, &out), name)) {
      ok = false;
      return FrameCounts();
    }
    int encoded = 0;
    for (const RenderCache::CastGroup &g : cache.castGroups()) {
      bool had = false;
      for (uint64_t v : versions) {
        had = had || v == g.version;
      }
      encoded += had ? 0 : 1;
    }
    const FrameCounts &c = out.counts;
    encoded *= int(kinds());
    listBundles = int(c.bundlesEncoded) - encoded;
    printf("%s: %d list bundles, %d group bundles (%u groups, %u casters drawn); %llu bytes\n", name, listBundles,
           encoded, c.castGroups, c.castersDrawn, (unsigned long long)c.bytesUploaded);
    const int wantGroups = int(kinds()) * (groups == kAllGroups ? int(c.castGroups) : groups);
    if ((lists != kAnyLists && listBundles != lists) ||
        (groups == kChangedGroups ? encoded > 2 * int(kinds()) : encoded != wantGroups)) {
      printf("FAILED: %s: expected %d list bundles and %d group bundles\n", name, lists, wantGroups);
      failures++;
    }
    CHECK(drawnAll(c) && c.shadowMaps == maps(out.shadow) && c.shadowedLights == (withLights ? 2u : 0u));
    RenderCache fresh(r.device());
    FrameOutputs again;
    if (checkOk(r.render(fresh, w, s, &again), "a new cache")) {
      const bool equal = same(out.display, again.display) && same(out.toneMapped, again.toneMapped) &&
                         same(out.id, again.id) && same(out.sunMap, again.sunMap) && out.sunMap.data.size() > 0;
      if (!equal) {
        printf("FAILED: %s: not the frame a new cache draws\n", name);
        failures++;
      }
    }
    last = static_cast<FrameOutputs &&>(out);
    CHECK(withLights || last.counts.castersDrawn == overMaps());
    return last.counts;
  }

  /* How many of the sun's matrices changed in the last frame, against @p before's, as the floats that are written. */
  uint32_t fitsChanged(const ShadowView &before) const
  {
    const auto differ = [](const Mat4d &a, const Mat4d &b) {
      bool any = false;
      for (int i = 0; i < 16; i++) {
        any = any || float(a.at(i / 4, i % 4)) != float(b.at(i / 4, i % 4));
      }
      return any;
    };
    if (!last.shadow.split) {
      return differ(before.viewProjection, last.shadow.viewProjection) ? 1 : 0;
    }
    uint32_t n = 0;
    for (uint32_t i = 0; i < kSunQuarters; i++) {
      n += differ(before.quarters[i].viewProjection, last.shadow.quarters[i].viewProjection) ? 1 : 0;
    }
    return n;
  }
  /* The point lights whose cube's fit changed in the last frame, against @p before's. */
  int cubesChanged(const Vector<CubeShadow> &before) const
  {
    int n = 0;
    for (int i = 0; i < int(before.size()) && i < int(last.cubes.size()); i++) {
      const CubeShadow &a = before[i], &b = last.cubes[i];
      const bool same = a.valid == b.valid && a.k == b.k && a.nearDepth == b.nearDepth &&
                        memcmp(&a.position, &b.position, sizeof(double3)) == 0 &&
                        memcmp(&a.x, &b.x, sizeof(double3)) == 0 && memcmp(&a.y, &b.y, sizeof(double3)) == 0 &&
                        memcmp(&a.z, &b.z, sizeof(double3)) == 0;
      n += same ? 0 : 1;
    }
    return n;
  }
  /* What the fits write when they change: the view once, the sun's records that changed, and 6 records a cube. */
  uint64_t fitBytes(const ShadowView &sun, const Vector<CubeShadow> &cubes) const
  {
    const uint32_t moved = fitsChanged(sun);
    const int c = cubesChanged(cubes);
    return (moved > 0 || c > 0 ? sizeof(GpuView) : 0) + moved * sizeof(GpuCast) +
           uint64_t(c) * 6 * sizeof(GpuCast);
  }
};

void rowsUnchangedAndMoves(Renderer &r)
{
  {
    Row row(r, "nothing changed");
    CHECK(row.next(0, 0).bytesUploaded == 0);
  }
  {
    /* Within the casters' bounds, which stay the same: the cubes' fits too. */
    Row row(r, "an object moved a little");
    const ShadowView before = row.last.shadow;
    const Vector<CubeShadow> cubes = row.last.cubes;
    RenderObject &o = row.w.objects[objectAt(row.w, 30)];
    o.world = Mat4d::translation(double3(0.05, 0.02, 0.0)) * o.world;
    const uint64_t bytes = row.next(0, 0).bytesUploaded;
    CHECK(bytes == sizeof(GpuObject) + row.fitBytes(before, cubes) && row.cubesChanged(cubes) == 0);
  }
  {
    Row row(r, "an object moved far");
    const ShadowView before = row.last.shadow;
    const Vector<CubeShadow> cubes = row.last.cubes;
    RenderObject &o = row.w.objects[objectAt(row.w, 31)];
    o.world = Mat4d::translation(double3(2.5, 3.5, 0.6)) * o.world;
    const uint64_t bytes = row.next(0, 0).bytesUploaded;
    CHECK(bytes == sizeof(GpuObject) + row.fitBytes(before, cubes));
    CHECK(!withLights || row.cubesChanged(cubes) == 2);
  }
  {
    Row row(r, "the camera turned");
    const ShadowView before = row.last.shadow;
    const Vector<CubeShadow> cubes = row.last.cubes;
    const double3 eye = row.w.camera.world.point(double3(0, 0, 0));
    row.w.camera.world = lookAt(eye, double3(0.4, 0.3, 0.0), double3(0, 0, 1));
    const uint64_t bytes = row.next(0, 0).bytesUploaded;
    CHECK(bytes == sizeof(GpuView) + row.fitsChanged(before) * sizeof(GpuCast) && row.cubesChanged(cubes) == 0);
  }
  {
    Row row(r, "the camera moved");
    const double3 eye = row.w.camera.world.point(double3(0, 0, 0));
    row.w.camera.world = lookAt(eye + double3(0.3, -0.2, 0.2), double3(0, 0, 0), double3(0, 0, 1));
    row.next(0, 0);
  }
  if (withLights) {
    /* A moved light encodes nothing: the view and its cube's 6 records. */
    Row row(r, "a light moved");
    const Vector<CubeShadow> cubes = row.last.cubes;
    row.w.lights.points[0].position += double3(0.3, 0.1, 0.0);
    const uint64_t bytes = row.next(0, 0).bytesUploaded;
    CHECK(row.cubesChanged(cubes) == 1 && bytes == sizeof(GpuView) + 6 * sizeof(GpuCast));
  }
}

/* The sun's map split and whole again: the maps change, and no bundle is encoded. */
void rowsSplit(Renderer &r)
{
  Row row(r, "the sun's map split, then whole again");
  for (const SunShadowSplit split : {SunShadowSplit::Always, SunShadowSplit::Never, SunShadowSplit::Always}) {
    row.s.sunShadowSplit = split;
    row.next(0, 0);
    CHECK(row.last.shadow.split == (split == SunShadowSplit::Always));
  }
  /* The same map as one that was never split: Never's frame is that of the default here. */
  RenderCache cache(r.device());
  FrameOutputs plain, never;
  row.s.sunShadowSplit = SunShadowSplit::Never;
  CHECK(checkOk(r.render(row.cache, row.w, row.s, &never), "one map"));
  row.s.sunShadowSplit = SunShadowSplit::Auto;
  CHECK(checkOk(r.render(cache, row.w, row.s, &plain), "the default"));
  CHECK(same(plain.sunMap, never.sunMap) && same(plain.display, never.display) && plain.sunMap.data.size() > 0);
}

void rowsMeshes(Renderer &r)
{
  {
    Row row(r, "a mesh edited in place");
    RenderMesh *m = meshOf(row.w, kSphereMesh);
    for (int i = 0; i < 90; i++) {
      m->positions[i] *= 1.05f;
    }
    m->computeBounds();
    m->changedVertices.append({0, 30});
    m->version++;
    row.next(0, 0);
  }
  {
    Row row(r, "a mesh with another number of indices");
    RenderMesh finer = testing::makeUvSphere(kSphereMesh, 0.2f, 32, 16);
    finer.version = meshOf(row.w, kSphereMesh)->version + 1;
    *meshOf(row.w, kSphereMesh) = static_cast<RenderMesh &&>(finer);
    row.next(2, 1);
  }
  {
    /* Three more vertices, which the last triangle now uses: the same indices, in new buffers. */
    Row row(r, "a mesh with new buffers");
    RenderMesh *m = meshOf(row.w, kSphereMesh);
    const uint32_t n = m->vertexCount(), last = uint32_t(m->indices.size()) - 3;
    for (int k = 0; k < 3; k++) {
      const uint32_t v = m->indices[int(last) + k];
      for (int c = 0; c < 3; c++) {
        m->positions.append(m->positions[int(v * 3 + c)]);
        m->normals.append(m->normals[int(v * 3 + c)]);
      }
      m->indices[int(last) + k] = n + k;
    }
    m->version++;
    CHECK(row.w.validate().ok());
    row.next(2, 1);
  }
  {
    Row row(r, "a mesh becomes empty, then not");
    RenderMesh *m = meshOf(row.w, kSphereMesh);
    const RenderMesh full = *m;
    m->indices.clear();
    m->version++;
    CHECK(row.w.validate().ok());
    row.next(2, 1);
    RenderMesh back = full;
    back.version = m->version + 1;
    *m = static_cast<RenderMesh &&>(back);
    row.next(2, 1);
  }
  {
    Row row(r, "an object given another mesh");
    row.w.objects[objectAt(row.w, kOwnBoxObject)].mesh = kBoxMesh;
    row.next(2, 1);
  }
}

void rowsOrderAndBuffers(Renderer &r)
{
  {
    /* Two of the program's boxes swap places in the world: its list's order changes, no group's does. */
    Row row(r, "objects reordered");
    const int a = objectAt(row.w, 12), b = objectAt(row.w, 14);
    const RenderObject t = row.w.objects[a];
    row.w.objects[a] = row.w.objects[b];
    row.w.objects[b] = t;
    row.next(2, 0);
  }
  {
    /* Neighbours under different materials: neither list's order changes. */
    Row row(r, "objects reordered across lists");
    const int a = objectAt(row.w, 20), b = objectAt(row.w, 21);
    const RenderObject t = row.w.objects[a];
    row.w.objects[a] = row.w.objects[b];
    row.w.objects[b] = t;
    row.next(0, 0);
  }
  {
    Row row(r, "the object buffer grew");
    for (uint32_t i = 0; i < 30; i++) {
      row.w.objects.append(boxAt(100 + i, kBoxMesh, -3.0 + 0.4 * double(i % 15), -0.5 + double(i / 15), 0.6));
    }
    row.next(kAllLists, kAllGroups);
  }
  {
    Row row(r, "the material values grew");
    for (int i = 0; i < 64; i++) {
      row.w.shaders[kProgram].values.append(0.0f);
    }
    row.next(kAllLists, 0);
  }
  {
    Row row(r, "the environment made again");
    row.w.lights.environment.color = float3(0.3f, 0.3f, 0.35f);
    row.next(kAllLists, 0);
  }
  {
    Row row(r, "shadowMapSize changed");
    row.s.shadowMapSize = 1024;
    row.next(kAllLists, 0);
  }
  if (withLights) {
    /* The cubes are made again, so group 0 is too. */
    Row row(r, "pointShadowSize changed");
    row.s.pointShadowSize = 256;
    row.next(kAllLists, 0);
  }
  {
    /* The main pass's bundles for one sample are encoded the first time; back to 4, they are all there. */
    Row row(r, "samples switched");
    row.s.samples = 1;
    row.next(2, 0);
    row.s.samples = 4;
    row.next(0, 0);
  }
}

void rowsMembers(Renderer &r)
{
  {
    Row row(r, "an object added");
    row.w.objects.append(boxAt(200, kBoxMesh, 0.25, -1.5, 0.15));
    row.next(2, 1);
  }
  {
    Row row(r, "an object removed");
    row.w.objects.remove_at(objectAt(row.w, 20));
    row.next(2, 1);
  }
  {
    Row row(r, "an object hidden, then shown");
    row.w.objects[objectAt(row.w, 21)].visible = false;
    row.next(2, 1);
    row.w.objects[objectAt(row.w, 21)].visible = true;
    row.next(2, 1);
  }
  {
    /* Left out of shadows (stage 4b), it is still drawn: its lists stay, and its group changes. */
    Row row(r, "an object left out of shadows, then let cast");
    row.w.objects[objectAt(row.w, 25)].castsShadows = false;
    row.next(0, kChangedGroups);
    row.w.objects[objectAt(row.w, 25)].castsShadows = true;
    row.next(0, kChangedGroups);
  }
  {
    /* The floor is a group of its own: removed, its group goes, and no other changes. */
    Row row(r, "the floor removed");
    row.w.objects.remove_at(objectAt(row.w, 1));
    row.next(2, 0);
  }
  {
    /* Box 22 gives way to box 300, with its slot, mesh, place and material: no list changes. */
    Row row(r, "one object removed and another added");
    RenderObject &o = row.w.objects[objectAt(row.w, 22)];
    o.id = 300;
    o.source = 1300;
    row.next(0, kChangedGroups);
  }
}

void rowsPrograms(Renderer &r)
{
  {
    /* From the fixed material to the program: both lists, in both passes. */
    Row row(r, "an object given another program");
    row.w.objects[objectAt(row.w, 23)].material.shader = kProgram;
    row.next(kAllLists, 0);
  }
  {
    /* A new text for the program: a new list (its bundles, drawn with the fixed material while it is pending), then,
     * once ready, its main bundle again. */
    Row row(r, "a program pending, then ready");
    row.w.shaders[kProgram].source = litestl::util::string("// another\n") + kProgramText;
    const FrameCounts first = row.next(2, 0);
    if (first.programsPending == 0) {
      printf("%s: the program was ready in its first frame; the pending half isn't seen here\n", row.name);
    }
    for (int i = 0; i < 100 && row.ok && row.last.counts.programsPending > 0; i++) {
      const FrameCounts c = row.next(kAnyLists, 0);
      CHECK(row.listBundles == (c.programsPending == 0 ? 1 : 0));
      if (c.programsPending == 0) {
        printf("%s: ready after %d more frames\n", row.name, i + 1);
      }
    }
  }
  {
    /* A second program on box 24, then 8 renders without it, which release it; with it again, it has a new id: the
     * list it left and its own, which is new. */
    Row row(r, "a program used again after its release");
    RenderWorld with = row.w;
    with.shaders.append(programShader());
    with.shaders.last().source = litestl::util::string("// a second program\n") + kProgramText;
    with.objects[objectAt(with, 24)].material.shader = 1;
    const RenderWorld without = row.w;
    row.w = with;
    row.next(4, 0);
    /* Back to the first program: its list, and the second's is gone. Two renders a row, a new cache's too. */
    row.w = without;
    for (int i = 0; i < 8; i++) {
      row.next(i == 0 ? 2 : 0, 0);
    }
    row.w = with;
    row.next(4, 0);
  }
}

} // namespace

bool runCastRulesCase(const char *which, Renderer &r)
{
  if (strcmp(which, "rules_cast") != 0 && strcmp(which, "rules_lights") != 0 && strcmp(which, "rules_quarters") != 0) {
    return false;
  }
  withLights = strcmp(which, "rules_lights") == 0;
  withQuarters = strcmp(which, "rules_quarters") == 0;
  rowsUnchangedAndMoves(r);
  rowsSplit(r);
  rowsMeshes(r);
  rowsOrderAndBuffers(r);
  rowsMembers(r);
  rowsPrograms(r);
  return true;
}

} // namespace rtest
