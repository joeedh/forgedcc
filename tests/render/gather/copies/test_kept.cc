#include "cases.h"

#include "forgedcc/host/render/cut.h"

#include <algorithm>

namespace forgedcc::render::gather {

using namespace copies;

namespace {

/* What a gatherer has built so far, and that the light is as from a new one. */
struct Kept {
  LightGatherer gatherer;
  void expect(const RenderWorld &w, int flat, int tops, int meshes, int line)
  {
    Gathered g;
    rtest::check(gatherer.gather(w, GatherSettings(), 64, 64, &g).ok() && g.warning.size() == 0, "gathered", line);
    rtest::check(g.hash() == lightOf(w, 64).hash(), "the same light as from a new gatherer", line);
    if (gatherer.treesBuilt() != flat || gatherer.copyTreesBuilt() != tops || gatherer.meshTreesKept() != meshes) {
      printf("FAILED (line %d): %d trees of objects and %d of copies built, %d of meshes kept; not %d, %d and %d\n", line,
             gatherer.treesBuilt(), gatherer.copyTreesBuilt(), gatherer.meshTreesKept(), flat, tops, meshes);
      rtest::failures++;
    }
  }
};

RenderObject &objectOf(RenderWorld &w, uint32_t id)
{
  for (RenderObject &o : w.objects) {
    if (o.id == id) {
      return o;
    }
  }
  return w.objects[0];
}

/* The meshes that copies of @p w are drawn with. */
int copiedMeshes(const RenderWorld &w)
{
  const MeshIndex index(w);
  std::vector<uint64_t> ids;
  for (const RenderObject &o : w.objects) {
    if (hasGatheredCopies(o)) {
      forEachPlaced(index, o, [&](const Placed &p) {
        if (p.clump != nullptr) {
          ids.push_back(p.mesh->id);
        }
      });
    }
  }
  std::sort(ids.begin(), ids.end());
  return int(std::unique(ids.begin(), ids.end()) - ids.begin());
}

} // namespace

/* The trees stay while the triangles do, and what is kept never shows in the light. */
void testKept()
{
  Mixed m = mixed(5.0f);
  const RenderWorld a = worldOf(m, true);
  Kept k;
  k.expect(a, 1, 1, 5, __LINE__);
  k.expect(a, 1, 1, 5, __LINE__);
  /* Nothing here moves a triangle. */
  RenderWorld b = a;
  objectOf(b, 10).castsShadows = false;
  for (RenderMaterial &p : b.partMaterials) {
    p.baseColor = float3(0.9f, 0.1f, 0.1f);
  }
  k.expect(b, 1, 1, 5, __LINE__);

  /* One copy moves by 5 cm: only the tree on top is made again. */
  RenderWorld c = a;
  c.placements[0].rows[3] += 0.05f;
  c.placements[0].version++;
  k.expect(c, 1, 2, 5, __LINE__);
  /* A copy far out makes the scene larger, and so moves its centre. From there 5 cm at the scene's edge don't. */
  Mixed far = m;
  far.speck.copies[0].at = Mat4d::translation(double3(20.0, 0.0, -0.5));
  RenderWorld edge = worldOf(far, true);
  edge.placements.last().version = 7;
  k.expect(edge, 2, 3, 5, __LINE__);
  far.speck.copies[0].at = Mat4d::translation(double3(20.05, 0.0, -0.5));
  edge = worldOf(far, true);
  edge.placements.last().version = 8;
  k.expect(edge, 2, 4, 5, __LINE__);

  /* Two scenes in turn, and one without copies between them, which drops nothing. */
  RenderWorld none = a;
  for (RenderObject &o : none.objects) {
    o.visible = o.placements == 0;
  }
  k.expect(a, 2, 5, 5, __LINE__);
  k.expect(edge, 2, 5, 5, __LINE__);
  /* The middle of the ground, which is all that it has, is also the centre of `a`. */
  k.expect(none, 2, 5, 5, __LINE__);
  k.expect(a, 2, 5, 5, __LINE__);
  k.expect(edge, 2, 5, 5, __LINE__);

  /* The object moves, and one of its meshes changes: both versions of the mesh's tree are kept for a while. */
  RenderWorld moved = a;
  objectOf(moved, 10).world = Mat4d::translation(double3(0.1, 0.0, 0.0));
  k.expect(moved, 2, 6, 5, __LINE__);
  RenderWorld changed = moved;
  for (RenderMesh &mesh : changed.meshes) {
    if (mesh.id == 101) {
      for (float &p : mesh.positions) {
        p *= 0.9f;
      }
      mesh.version++;
    }
  }
  k.expect(changed, 2, 7, 6, __LINE__);
  k.expect(moved, 2, 7, 6, __LINE__);
  /* The older version goes with the last tree that used it. */
  changed.placements[0].rows[3] += 0.05f;
  changed.placements[0].version++;
  k.expect(changed, 2, 8, 6, __LINE__);
  changed.placements[0].rows[3] += 0.05f;
  changed.placements[0].version++;
  k.expect(changed, 2, 9, 5, __LINE__);
  k.gatherer.clear();
  CHECK(k.gatherer.meshTreesKept() == 0);
}

/* A plane that moves through copies: the objects' tree stays, and no copy's mesh is kept that nothing draws. */
void testCutPlanes()
{
  Asked a;
  a.copies = 64;
  a.triangles = 200;
  a.depth = 1.0;
  RenderWorld w = makeModel(a)->world(true, 1);
  LightGatherer gatherer;
  Gathered g;
  SceneCut scene;
  RenderCutSettings s;
  s.on = true;
  s.normal = double3(0, 0, 1);
  const auto cutAt = [&](double z) {
    s.point = double3(0, 0, z);
    CHECK(rtest::checkOk(scene.apply(s, &w), "cutting"));
  };
  const auto gatherNow = [&](uint32_t size) {
    CHECK(gatherer.gather(w, GatherSettings(), size, size, &g).ok() && g.warning.size() == 0);
  };
  /* Uncut and cut in turn. */
  const uint64_t whole = tracedTriangles(w, MeshIndex(w));
  int before = 0;
  for (int turn = 0; turn < 3; turn++) {
    gatherNow(64);
    const uint64_t uncut = g.hash();
    CHECK(uncut == lightOf(w, 64).hash());
    cutAt(6.0);
    CHECK(w.wholeTriangles == whole);
    CHECK(tracedTriangles(w, MeshIndex(w)) > whole);
    before = copiedMeshes(w);
    gatherNow(64);
    CHECK(g.hash() != uncut && g.hash() == lightOf(w, 64).hash());
    scene.restore(&w);
    CHECK(w.wholeTriangles == 0);
  }
  const int cutFaces = gatherer.treesBuilt();
  printf("in turn: %d trees of objects, %d of copies\n", cutFaces, gatherer.copyTreesBuilt());
  CHECK(gatherer.copyTreesBuilt() == 2);
  int most = 0;
  for (int i = 0; i < 100; i++) {
    cutAt(4.0 + 0.04 * i);
    gatherNow(16);
    const int now = copiedMeshes(w);
    most = (std::max)(most, now);
    if (gatherer.meshTreesKept() > now + before) {
      printf("FAILED: plane %d keeps %d trees, with %d meshes now and %d before\n", i, gatherer.meshTreesKept(), now, before);
      rtest::failures++;
    }
    before = now;
    scene.restore(&w);
  }
  printf("100 planes: %d trees of objects, at most %d meshes in copies at once\n", gatherer.treesBuilt() - cutFaces, most);
  CHECK(most > 40);
}

} // namespace forgedcc::render::gather
