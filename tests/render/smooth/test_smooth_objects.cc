/* Averaged normals as objects ask for them (render.object.setSmoothNormals), in the extractor. No GPU.
 *
 *   forgedcc_smooth_objects_tests <case>
 *
 * Cases: asked, shared, parts, copies, lists, saved. Exits 0 on success, 1 on a failure. */
#include "../extract_doc.h"
#include "../instances/copies_block.h"
#include "shapes.h"

#include "forgedcc/render/extract/instances.h"
#include "forgedcc/render/extract/smooth_normals.h"

#include "coredcc/api/library_io.h"
#include "coredcc/api/ref_text.h"

#include <cstring>

using namespace extractdoc;
using copiesblock::Copies;
using copiesblock::kBoth;
using copiesblock::kPlaced;
using smoothTests::Shape;

namespace {

constexpr double kDegree = 3.14159265358979323846 / 180.0;

struct SmoothDoc : Doc {
  SmoothDoc()
  {
    checkOk(copiesblock::addKit(host), "the kit of copies");
  }
  /* An object with a block of @p shape's triangles. */
  meshblock::Mesh *add(const char *name, BlockHandle *data, const Shape &shape)
  {
    meshblock::Mesh *m = meshblock::addMesh(host, name, data);
    m->positions.assign(shape.mesh.positions.begin(), shape.mesh.positions.end());
    m->normals.assign(shape.mesh.normals.begin(), shape.mesh.normals.end());
    m->indices.assign(shape.mesh.indices.begin(), shape.mesh.indices.end());
    return m;
  }
  void limit(const char *name, double degrees)
  {
    run(renderkit::kSetSmoothNormalsCommand, {{"object", to(object(name))}, {"angle", PropValue::ofFloat(degrees * kDegree)}});
  }
  void hide(const char *name, bool hidden)
  {
    checkOk(coredcc::writeFlags(ctx(), object(name), hidden ? coredcc::ObjectFlags::Hidden : coredcc::ObjectFlags(0)), name);
  }
  void undo()
  {
    checkOk(ctx().executor()->undo(ctx()), "undo");
  }
  void redo()
  {
    checkOk(ctx().executor()->redo(ctx()), "redo");
  }
  /* The mesh that the first group of the object's copies shows. */
  const RenderMesh *copied(const char *name)
  {
    const RenderObject *o = drawn(name);
    for (const RenderPlacements &p : world.placements) {
      for (const RenderMesh &m : world.meshes) {
        if (o != nullptr && p.id == o->placements && p.groups.size() > 0 && m.id == p.groups[0].mesh) {
          return &m;
        }
      }
    }
    return nullptr;
  }
};

bool sameNormals(const RenderMesh *m, const RenderMesh &want)
{
  return m != nullptr && m->normals.size() == want.normals.size() &&
         memcmp(m->normals.data(), want.normals.data(), want.normals.size() * sizeof(float)) == 0;
}

RenderMesh smoothed(const Shape &shape, double degrees)
{
  RenderMesh m = shape.mesh;
  extract::smoothNormals(float(degrees * kDegree), &m);
  return m;
}

/* A limit is asked for, changed, taken away, undone and redone; the mesh is made again for each, and only then. */
void testAsked()
{
  SmoothDoc d;
  BlockHandle data;
  const Shape ball = smoothTests::ball(4);
  const RenderMesh at25 = smoothed(ball, 25.0), at40 = smoothed(ball, 40.0);
  CHECK(!sameNormals(&at25, ball.mesh) && !sameNormals(&at25, at40));
  meshblock::Mesh *m = d.add("Ball", &data, ball);
  uint64_t version = 0;
  int fills = 0;
  const auto look = [&](const RenderMesh &want, bool again, int line) {
    if (!d.extract()) {
      return;
    }
    const RenderMesh *mesh = d.mesh("Ball");
    check(sameNormals(mesh, want), "the normals", line);
    check((mesh->version != version) == again && (m->fills > fills) == again && (d.counts.meshesBuilt == 1) == again, "made again", line);
    version = mesh->version;
    fills = m->fills;
    SAID(d, "");
  };
  look(ball.mesh, true, __LINE__);
  d.limit("Ball", 0.0);
  look(ball.mesh, false, __LINE__);
  d.limit("Ball", 25.0);
  look(at25, true, __LINE__);
  look(at25, false, __LINE__);
  d.limit("Ball", 25.0); /* no step */
  d.limit("Ball", 40.0);
  look(at40, true, __LINE__);
  d.undo();
  look(at25, true, __LINE__);
  d.undo();
  look(ball.mesh, true, __LINE__);
  d.redo();
  look(at25, true, __LINE__);
  d.redo();
  look(at40, true, __LINE__);
  d.limit("Ball", 0.0);
  look(ball.mesh, true, __LINE__);
  d.undo();
  look(at40, true, __LINE__);
  m->current++;
  look(at40, true, __LINE__);
}

/* Objects that share a block: the smallest limit counts, whatever their order, and hidden ones don't. */
void testShared()
{
  SmoothDoc d;
  BlockHandle data;
  const Shape ball = smoothTests::ball(4);
  const RenderMesh at25 = smoothed(ball, 25.0), at40 = smoothed(ball, 40.0);
  d.add("A", &data, ball);
  checkOk(meshblock::addObject(d.host, "B", data), "B");
  checkOk(meshblock::addObject(d.host, "C", data), "C");
  const char *const rest = " Give each the same limit with render.object.setSmoothNormals, or data of its own.";
  const std::string who = "'A', 'B', 'C' share their data but not one limit for averaged normals, so all are drawn ";
  const auto look = [&](const RenderMesh &want, const std::string &said, int line) {
    CHECK(d.extract());
    check(sameNormals(d.mesh("A"), want) && d.mesh("A") == d.mesh("B"), "the normals", line);
    checkText(d.said(), said, "the warnings", line);
  };
  look(ball.mesh, "", __LINE__);
  d.limit("A", 25.0);
  look(ball.mesh, who + "flat." + rest, __LINE__);
  look(ball.mesh, who + "flat." + rest, __LINE__); /* said again when nothing is built */
  d.limit("A", 0.0);
  d.limit("C", 25.0);
  look(ball.mesh, who + "flat." + rest, __LINE__);
  d.limit("A", 40.0);
  d.limit("B", 30.0);
  look(at25, who + "with the smallest, 25 degrees." + rest, __LINE__);
  d.hide("C", true);
  d.limit("B", 40.0);
  look(at40, "", __LINE__);
  d.hide("C", false);
  d.limit("C", 40.0);
  look(at40, "", __LINE__);
}

/* A border between materials isn't an edge: the parts' normals are those of the mesh without them. */
void testParts()
{
  SmoothDoc d;
  BlockHandle data;
  const Shape ball = smoothTests::ball(4);
  d.material("red");
  d.material("blue");
  meshblock::Mesh *m = d.add("Ball", &data, ball);
  m->names = {"red", "blue"};
  for (size_t t = 0; t < ball.mesh.triangleCount(); t++) {
    m->materials.push_back(uint32_t(t % 2));
  }
  d.limit("Ball", 25.0);
  CHECK(d.extract());
  LOOK(d, "Ball", "red: red blue");
  CHECK(sameNormals(d.mesh("Ball"), smoothed(ball, 25.0)));
}

copiesblock::Shape block(const Shape &shape)
{
  copiesblock::Shape s = copiesblock::triangles({});
  s.positions.assign(shape.mesh.positions.begin(), shape.mesh.positions.end());
  s.normals.assign(shape.mesh.normals.begin(), shape.mesh.normals.end());
  s.indices.assign(shape.mesh.indices.begin(), shape.mesh.indices.end());
  s.faces.assign(shape.mesh.faces.begin(), shape.mesh.faces.end());
  s.materials.assign(shape.mesh.triangleCount(), 0);
  return s;
}

/* A block that gives copies beside its own mesh: both follow the object's limit, also with undo, and only then. */
void testCopies()
{
  SmoothDoc d;
  BlockHandle data;
  const Shape ball = smoothTests::ball(4), post = smoothTests::twistedPost(2);
  Copies *c = copiesblock::addCopies(d.host, kBoth, "Line", &data);
  c->shapes[1] = block(ball);
  c->own = block(post);
  const uint32_t kind = c->prototype(1);
  c->addAt(kind, 0);
  c->addAt(kind, 5);
  const auto look = [&](double degrees, bool again, int line) {
    if (!d.extract()) {
      return;
    }
    check(sameNormals(d.copied("Line"), degrees > 0.0 ? smoothed(ball, degrees) : ball.mesh), "the copies", line);
    check(sameNormals(d.mesh("Line"), degrees > 0.0 ? smoothed(post, degrees) : post.mesh), "its own mesh", line);
    check((d.counts.meshesBuilt == 2) == again && (again || d.counts.meshesBuilt == 0), "made again", line);
    SAID(d, "");
  };
  look(0.0, true, __LINE__);
  look(0.0, false, __LINE__);
  d.limit("Line", 25.0);
  look(25.0, true, __LINE__);
  look(25.0, false, __LINE__);
  d.limit("Line", 40.0);
  look(40.0, true, __LINE__);
  d.undo();
  look(25.0, true, __LINE__);
  d.undo();
  look(0.0, true, __LINE__);
  d.redo();
  look(25.0, true, __LINE__);
  /* Another object with the block, without a limit: one warning for the mesh and the list. */
  checkOk(meshblock::addObject(d.host, "Other", data), "Other");
  CHECK(d.extract());
  CHECK(sameNormals(d.copied("Line"), ball.mesh) && sameNormals(d.mesh("Line"), post.mesh));
  SAID(d, "'Line', 'Other' share their data but not one limit for averaged normals, so all are drawn flat. Give each the same limit "
          "with render.object.setSmoothNormals, or data of its own.");
}

/* Two lists with one prototype, whose mesh they share: each has its own limit. */
void testLists()
{
  SmoothDoc d;
  const Shape ball = smoothTests::ball(4);
  BlockHandle a, b;
  Copies *lists[2] = {copiesblock::addCopies(d.host, kPlaced, "A", &a), copiesblock::addCopies(d.host, kPlaced, "B", &b)};
  for (Copies *c : lists) {
    c->shapes[1] = block(ball);
    c->addAt(c->prototype(1), 0);
  }
  CHECK(d.extract());
  CHECK(d.copied("A") == d.copied("B") && d.counts.meshesBuilt == 1);
  d.limit("A", 25.0);
  CHECK(d.extract());
  CHECK(sameNormals(d.copied("A"), smoothed(ball, 25.0)) && sameNormals(d.copied("B"), ball.mesh));
  SAID(d, "");
  d.limit("B", 25.0);
  CHECK(d.extract());
  CHECK(d.copied("A") == d.copied("B") && sameNormals(d.copied("B"), smoothed(ball, 25.0)) && d.counts.meshesBuilt == 0);
  checkOk(meshblock::addObject(d.host, "C", a), "C");
  CHECK(d.extract());
  CHECK(sameNormals(d.copied("A"), ball.mesh) && sameNormals(d.copied("B"), smoothed(ball, 25.0)));
  SAID(d, "'A', 'C' share their data but not one limit for averaged normals, so all are drawn flat. Give each the same limit with "
          "render.object.setSmoothNormals, or data of its own.");
}

/* A document from before this attachment: nothing in it has a limit, and all its normals are its faces' own. */
void testSaved()
{
  std::vector<uint8_t> bytes;
  FILE *f = fopen(FORGEDCC_TEST_DATA "/scene_materials_v1.coredcc", "rb");
  if (!CHECK(f != nullptr)) {
    return;
  }
  for (int c = fgetc(f); c != EOF; c = fgetc(f)) {
    bytes.push_back(uint8_t(c));
  }
  fclose(f);
  Host *saved = forgedcc::newEmptyDocument();
  extract::Extractor extractor;
  RenderWorld world;
  extract::ExtractCounts counts;
  if (checkOk(coredcc::loadLibrary(saved->context(), std::span<const uint8_t>(bytes.data(), bytes.size())).status(), "loading it") &&
      checkOk(forgedcc::useFirstScene(*saved), "its scene") &&
      checkOk(extractor.extract(saved->context(), &world, &counts), "extracting it"))
  {
    CHECK(world.objects.size() > 0);
    for (const RenderObject &o : world.objects) {
      CHECK(renderkit::smoothNormalsAngle(*saved->context().library(), extractor.objectOf(o.id)) == 0.0f);
    }
    for (const RenderMesh &m : world.meshes) {
      for (uint32_t t = 0; t < m.triangleCount(); t++) {
        const float *n[3];
        for (uint32_t k = 0; k < 3; k++) {
          n[k] = m.normals.data() + m.indices[t * 3 + k] * 3;
        }
        CHECK(memcmp(n[0], n[1], 12) == 0 && memcmp(n[0], n[2], 12) == 0);
      }
    }
  }
  litestl::alloc::Delete(saved);
}

} // namespace

int main(int argc, char **argv)
{
  const struct {
    const char *name;
    void (*run)();
  } cases[] = {{"asked", testAsked},   {"shared", testShared}, {"parts", testParts},
               {"copies", testCopies}, {"lists", testLists},   {"saved", testSaved}};
  for (const auto &c : cases) {
    if (argc == 2 && strcmp(argv[1], c.name) == 0) {
      c.run();
      printf(failures == 0 ? "passed\n" : "%d failed\n", failures);
      return failures == 0 ? 0 : 1;
    }
  }
  printf("usage: forgedcc_smooth_objects_tests asked|shared|parts|copies|lists|saved\n");
  return 1;
}
