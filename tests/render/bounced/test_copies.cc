#include "bounced_cases.h"

#include "../placements/copies.h"

#include <cstdio>
#include <cstring>

namespace bounced {

using copies::CopyModel;

namespace {

const RenderMaterial kStone = copies::material(float3(0.7f, 0.2f, 0.1f), 0.0f, 0.8f);

/* The room with a lamp, and in it @p extra after three rows of blocks. */
RenderWorld copiesRoom(const CopyModel *extra = nullptr)
{
  RenderWorld w = gather::emptyRoom(gather::RoomLight::Lamp);
  RenderMesh block = w.meshes[0];
  block.id = 950;
  CopyModel model;
  model.addMesh(block, {kStone});
  for (int i = 0; i < 12; i++) {
    model.add(0, Mat4d::translation(double3(1.5 + 1.0 * (i % 4), 2.0 + 0.8 * (i / 4), 0.2)) *
                     Mat4d::rotation(double3(0, 0, 1), 0.3 * i) * Mat4d::scaling(double3(i % 2 == 0 ? 0.4 : -0.4, 0.4, 0.4)));
  }
  if (extra != nullptr) {
    for (const CopyModel::Copy &c : extra->copies) {
      model.add(c.mesh, c.at);
    }
  }
  copies::addCopies(&w, model, 960, Mat4d());
  return w;
}

/* Draws, and gives what the frame says about bounced light. */
FrameOutputs drawWarned(Bench &b, RenderCache &cache, const RenderWorld &w, const FrameSettings &s, int line)
{
  FrameOutputs f;
  rtest::check(rtest::checkOk(b.renderer->render(cache, w, s, &f), "drawing"), "drawn", line);
  return f;
}

/* That the frame has one problem to tell, with @p words in it. */
void says(const FrameOutputs &f, const char *words, int line)
{
  int with = 0;
  for (const auto &p : f.problems) {
    printf("the frame says: %s\n", p.c_str());
    with += strstr(p.c_str(), words) != nullptr;
  }
  rtest::check(with == 1 && f.problems.size() == 1, words, line);
}

} // namespace

/* Each change of a scene with copies is seen, and drawn as by a renderer that has never drawn anything. An unchanged frame
 * gathers nothing. */
void testCopies(Bench &b)
{
  RenderWorld w = copiesRoom();
  RenderObject &o = w.objects.last();
  RenderPlacements &list = w.placements[0];
  const FrameSettings s = frameOf(160, 120, true);
  RenderCache cache(b.dev);
  FrameOutputs before = draw(*b.renderer, cache, w, s);
  CHECK(before.counts.gatherRays > 0);
  CHECK(!sameBytes(before, draw(b, w, frameOf(160, 120, false))));
  Renderer other(b.dev);
  CHECK(rtest::checkOk(other.init(), "another renderer"));
  const struct {
    const char *what;
    std::function<void()> change;
  } changes[] = {
      {"a copy's material", [&] { w.partMaterials[o.placementMaterials].baseColor = float3(0.1f, 0.6f, 0.9f); }},
      {"a copy's glow", [&] { w.partMaterials[o.placementMaterials].emission = float3(2.0f, 1.0f, 0.5f); }},
      {"a copy moved",
       [&] {
         list.rows[3] += 0.1f;
         list.version++;
       }},
      {"the object with copies moved", [&] { o.world = Mat4d::translation(double3(0.1, 0.1, 0.1)); }},
      {"copies that cast no shadow", [&] { o.castsShadows = false; }},
      {"and again a shadow", [&] { o.castsShadows = true; }},
      {"a copied mesh, with the same list",
       [&] {
         RenderMesh &m = w.meshes.last();
         for (int i = 0; i < int(m.positions.size()); i += 3) {
           m.positions[i] *= 1.4f;
         }
         m.version++;
         m.computeBounds();
         for (RenderPlacements::Clump &c : list.clumps) {
           c.box.min = c.box.min * 1.5f;
           c.box.max = c.box.max * 1.5f;
         }
         list.meshVersion++;
       }},
      {"a mesh beside the copies",
       [&] {
         o.mesh = 950;
         o.material = copies::material(float3(0.2f, 0.2f, 0.9f), 0.0f, 0.5f);
       }},
      {"that object moved", [&] { o.world = Mat4d::translation(double3(0.4, 0.3, 0.5)); }},
      {"a copy moved beside a mesh",
       [&] {
         list.rows[3] += 0.1f;
         list.version++;
       }},
  };
  for (const auto &c : changes) {
    c.change();
    const FrameOutputs f = draw(*b.renderer, cache, w, s);
    RenderCache unseen(b.dev);
    const bool gathered = f.counts.gatherRays > 0, changed = !sameBytes(f, before);
    const bool right = sameBytes(f, draw(other, unseen, w, s));
    printf("%s: %s, %s, %s\n", c.what, gathered ? "gathered" : "FAILED: not gathered",
           changed ? "another picture" : "FAILED: the same picture",
           right ? "as another renderer's" : "FAILED: not another renderer's");
    rtest::failures += (gathered ? 0 : 1) + (changed ? 0 : 1) + (right ? 0 : 1);
    CHECK(draw(*b.renderer, cache, w, s).counts.gatherRays == 0);
    before = f;
  }
}

/* What a cut left out moves the scene's centre, which the light depends on a little. So two scenes that differ only there
 * have light of their own, whichever is drawn first. */
void testCopiesCentre(Bench &b)
{
  RenderWorld one = copiesRoom();
  one.whole = one.bounds();
  RenderWorld other = one;
  other.whole.add(double3(40.0, 3.0, 1.0));
  const FrameSettings s = frameOf(160, 120, true);
  const FrameOutputs rightOne = draw(b, one, s), rightOther = draw(b, other, s);
  for (const bool swap : {false, true}) {
    RenderCache cache(b.dev);
    for (int i = 0; i < 4; i++) {
      const bool first = (i % 2 == 0) != swap;
      const FrameOutputs f = draw(*b.renderer, cache, first ? one : other, s);
      CHECK(f.counts.gatherRays > 0);
      CHECK(sameBytes(f, first ? rightOne : rightOther));
    }
  }
}

/* What the user should know is said with each picture, also when its light is kept, and a scene over a limit is drawn as
 * without bounced light. */
void testCopiesWarned(Bench &b)
{
  const FrameSettings s = frameOf(96, 64, true), off = frameOf(96, 64, false);
  CopyModel flat;
  for (int i = 0; i < 3; i++) {
    flat.add(0, Mat4d::translation(double3(2.0 + i, 1.5, 1.0)) * Mat4d::rotation(double3(1, 2, 3), 1.0 + i) *
                    Mat4d::scaling(double3(0.4, 0.4, 0.0)));
  }
  RenderWorld w = copiesRoom(&flat);
  {
    RenderCache cache(b.dev);
    const FrameOutputs first = drawWarned(b, cache, w, s, __LINE__), second = drawWarned(b, cache, w, s, __LINE__);
    CHECK(first.counts.gatherRays > 0 && second.counts.gatherRays == 0);
    says(first, "3 copies that are scaled to nothing", __LINE__);
    says(second, "3 copies that are scaled to nothing", __LINE__);
    CHECK(sameBytes(first, second));
    CHECK(drawWarned(b, cache, w, off, __LINE__).problems.size() == 0);
  }
  /* More glowing triangles than rays are aimed at, nearly all without area. */
  w = copiesRoom();
  RenderMesh &mesh = w.meshes.last();
  while (mesh.triangleCount() < 90000) {
    for (int k = 0; k < 3; k++) {
      mesh.indices.append(0u);
    }
  }
  for (RenderMaterial &m : w.partMaterials) {
    m.emission = float3(1.0f, 1.0f, 1.0f);
  }
  {
    RenderCache cache(b.dev);
    const FrameOutputs first = drawWarned(b, cache, w, s, __LINE__), second = drawWarned(b, cache, w, s, __LINE__);
    CHECK(first.counts.gatherRays > 0 && second.counts.gatherRays == 0);
    says(first, "1080000 glowing triangles", __LINE__);
    says(second, "1080000 glowing triangles", __LINE__);
  }
  /* Over the limit because of the cut. */
  w = copiesRoom();
  RenderMesh many = w.meshes[0];
  many.id = 970;
  while (many.triangleCount() < 90000) {
    for (int k = 0; k < 3; k++) {
      many.indices.append(0u);
    }
  }
  w.meshes.append(many);
  for (uint32_t i = 0; i < 100; i++) { /* as a cut gives each copy that it goes through a mesh of its own */
    RenderObject o = w.objects[0];
    o.id = 971 + i;
    o.mesh = 970;
    o.castsShadows = false; /* or WARP draws them once more for each side of each lamp */
    o.world = Mat4d::translation(double3(3.0, 2.0, 1.0)) * Mat4d::scaling(double3(0.3, 0.3, 0.3));
    w.objects.append(o);
  }
  w.whole = w.bounds();
  w.wholeTriangles = 1000;
  RenderCache cache(b.dev);
  const FrameOutputs without = drawWarned(b, cache, w, off, __LINE__);
  for (int i = 0; i < 2; i++) {
    const FrameOutputs f = drawWarned(b, cache, w, s, __LINE__);
    says(f, "because of the cut", __LINE__);
    CHECK(f.counts.gatherRays == 0);
    CHECK(sameBytes(f, without));
  }
}

} // namespace bounced
