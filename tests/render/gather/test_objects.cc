#include "gather_cases.h"

#include "forgedcc/render/testing/meshes.h"

#include <algorithm>

namespace forgedcc::render::gather {

namespace {

/* The largest difference between two gatherings, as a share of the first one's mean light. */
double difference(const Gathered &a, const Gathered &b)
{
  double mean = 0.0, most = 0.0;
  CHECK(a.points.size() == b.points.size());
  for (int i = 0; i < int(a.points.size()); i++) {
    CHECK((a.points[i].triangle < 0) == (b.points[i].triangle < 0));
    mean += lightAt(a, i) / double(a.points.size());
    most = std::fmax(most, std::fabs(lightAt(a, i) - lightAt(b, i)));
  }
  return most / mean;
}

/* The room with a lamp, and a big box in it; the camera doesn't see it if @p behind. */
RenderWorld roomWithBox(bool behind, RenderObject **box)
{
  RenderWorld w = emptyRoom(RoomLight::Lamp);
  RenderObject o = w.objects[0];
  o.id = 1000;
  o.world = behind ? Mat4d::translation(double3(0.45, 4.3, 0.5)) * Mat4d::scaling(double3(0.6, 0.6, 0.6)) :
                     Mat4d::translation(double3(3.5, 3.0, 0.5));
  o.material.baseColor = float3(0.1f, 0.1f, 0.9f);
  w.objects.append(o);
  *box = &w.objects.last();
  return w;
}

} // namespace

/* A hidden object changes nothing, not one byte: neither the camera nor light meets it. */
void testHidden()
{
  const uint64_t without = gathered(emptyRoom(RoomLight::Lamp), 256, 192).hash();
  RenderObject *box;
  RenderWorld world = roomWithBox(false, &box);
  CHECK(gathered(world, 256, 192).hash() != without);
  box->visible = false;
  CHECK(gathered(world, 256, 192).hash() == without);
  /* Also one that glows, far outside of the rest. */
  box->material.emission = float3(9.0f, 9.0f, 9.0f);
  box->world = Mat4d::translation(double3(500.0, 0.0, 0.0));
  CHECK(gathered(world, 256, 192).hash() == without);
}

/* One object with a material for each part has the light of an object for each: the same bytes. A panel glows, and the
 * walls don't. */
void testParts()
{
  const RenderWorld apart = inPlace(emptyRoom(RoomLight::Panel, 0.6, 0.5));
  const uint64_t right = gathered(apart, 256, 192).hash();
  CHECK(right != gathered(emptyRoom(RoomLight::Lamp), 256, 192).hash());
  for (const bool shattered : {false, true}) {
    const RenderWorld one = inOne(apart, shattered);
    CHECK(one.validate().ok() && one.objects.size() == 1);
    printf("%d parts\n", int(one.meshes[0].parts.size()));
    CHECK(gathered(one, 256, 192).hash() == right);
    const Traced traced(one);
    CHECK(traced.scene().glowing.size() == 12);
    /* Each triangle's own part, from the first to the last. */
    const RenderMesh &mesh = one.meshes[0];
    for (int p = 0; p < int(mesh.parts.size()); p++) {
      const MeshPart &part = mesh.parts[p];
      for (uint32_t t = part.firstIndex / 3; t < (part.firstIndex + part.indexCount) / 3; t++) {
        CHECK(&materialOfTriangle(one, one.objects[0].material, one.objects[0].partMaterials, mesh, t) == &one.partMaterials[p]);
      }
    }
  }
}

/* An object left out of shadows is seen and gets light, and light passes through it. */
void testShadowless()
{
  RenderObject *box;
  RenderWorld world = roomWithBox(true, &box);
  const Gathered empty = gathered(emptyRoom(RoomLight::Lamp), 256, 192);
  const Gathered solid = gathered(world, 256, 192);
  CHECK(difference(empty, solid) > 0.05);
  box->castsShadows = false;
  box->material.emission = float3(9.0f, 9.0f, 9.0f);
  /* Out of the camera's sight, so all that it could change is the light elsewhere. */
  CHECK(gathered(world, 256, 192).hash() == empty.hash());

  world = roomWithBox(false, &box);
  box->castsShadows = false;
  const Gathered g = gathered(world, 512, 384);
  const Traced traced(world);
  Errors errors;
  int on = 0;
  const Reference reference(traced.scene(), g, 13, 2048, true, 8);
  for (int k = 0; k < int(reference.places().size()); k++) {
    const int i = reference.places()[k];
    if (traced.scene().object(g.points[i]) == uint32_t(world.objects.size()) - 1) {
      on++;
      const double right = meanOf(reference.light(k));
      errors.add(std::fabs(lightAt(g, i) - right) / (right + reference.direct(k)));
    }
  }
  errors.sort();
  CHECK(on > 50);
  within("light on the object itself, median", errors.at(0.5), 0.03);
  within("  95% below", errors.at(0.95), 0.1);
}

namespace {

/* A wedge that is not like its mirror image, pointing along x; `mirrored` along -x. */
RenderMesh wedge(bool mirrored)
{
  const float s = mirrored ? -1.0f : 1.0f;
  const float3 p[4] = {{0.0f, 0.0f, 0.0f}, {1.2f * s, 0.0f, 0.0f}, {0.0f, 0.8f, 0.0f}, {0.0f, 0.1f, 1.5f}};
  const int faces[4][3] = {{0, 2, 1}, {0, 1, 3}, {0, 3, 2}, {1, 2, 3}};
  RenderMesh m;
  m.id = 1;
  m.version = 1;
  for (const auto &f : faces) {
    const int a = f[0], b = mirrored ? f[2] : f[1], c = mirrored ? f[1] : f[2];
    float3 n = (p[b] - p[a]).cross(p[c] - p[a]);
    n.normalize();
    for (const int k : f) {
      for (int x = 0; x < 3; x++) {
        m.positions.append(p[k][x]);
        m.normals.append(n[x]);
      }
    }
    const uint32_t first = m.vertexCount() - 3;
    m.indices.append(first);
    m.indices.append(first + (mirrored ? 2 : 1));
    m.indices.append(first + (mirrored ? 1 : 2));
  }
  m.computeBounds();
  return m;
}

} // namespace

/* An object mirrored by its matrix, against a mesh made mirrored. It glows a little: only its fronts do. */
void testMirrored()
{
  Gathered g[2];
  for (const bool byMatrix : {false, true}) {
    Maker m;
    m.sheet({-3.0, -3.0, 0.0}, {3.0, 3.0, 0.0}, true, kGrey);
    const Mat4d place = Mat4d::translation({0.3, -0.2, 0.05}) * Mat4d::rotation({0.0, 0.0, 1.0}, 0.4);
    m.put(m.add(wedge(!byMatrix)), byMatrix ? place * Mat4d::scaling({-1.0, 1.0, 1.0}) : place, kWall).material.emission =
        float3(1.0f, 0.5f, 0.2f);
    m.sky();
    m.lamp({-1.5, 1.0, 1.4}, 2.0f);
    m.look({-2.5, -2.8, 2.2}, {0.0, 0.0, 0.4}, 0.9);
    g[byMatrix ? 1 : 0] = gathered(m.done(), 256, 256);
  }
  CHECK(g[0].counts.points > 1000);
  within("the most difference, of the mean light", difference(g[0], g[1]), 1e-4);
  double turned = 0.0;
  for (int i = 0; i < int(g[0].points.size()); i++) {
    turned = std::fmax(turned, double((g[0].points[i].normal - g[1].points[i].normal).length()));
  }
  within("the most difference of a normal", turned, 1e-5);
}

/* Open meshes: light meets both sides of one, and only the front glows or is seen. */
void testOpen()
{
  Gathered g[2];
  for (const bool front : {false, true}) {
    Maker m;
    m.sheet({-3.0, -3.0, 0.0}, {3.0, 3.0, 0.0}, true, kGrey);
    m.sheet({-1.0, -1.0, 1.5}, {1.0, 1.0, 1.5}, !front, kWall);
    m.lamp({0.2, -0.3, 0.9}, 2.0f);
    m.look({-2.5, -2.8, 1.2}, {0.0, 0.0, 0.0}, 0.9);
    g[front ? 1 : 0] = gathered(m.done(), 256, 256);
  }
  /* From above the sheet's front, or through its back, the camera may see it or not: only the ground is compared. */
  double mean = 0.0, most = 0.0;
  int ground = 0;
  for (int i = 0; i < int(g[0].points.size()); i++) {
    const GatherPoint &a = g[0].points[i], &b = g[1].points[i];
    if (a.triangle >= 0 && b.triangle >= 0 && (a.position + g[0].centre)[2] < 0.1 &&
        (b.position + g[1].centre)[2] < 0.1)
    {
      ground++;
      mean += lightAt(g[0], i);
      most = std::fmax(most, std::fabs(lightAt(g[0], i) - lightAt(g[1], i)));
    }
  }
  CHECK(ground > 1000);
  mean /= ground;
  CHECK(mean > 0.01);
  within("the ground below a sheet's back against below its front, of the mean light", most / mean, 0.02);

  /* A sheet that glows downwards lights the ground below it, and one that glows upwards doesn't. */
  double light[2];
  for (const bool up : {false, true}) {
    Maker m;
    m.sheet({-2.0, -2.0, 0.0}, {2.0, 2.0, 0.0}, true, float3(0.0f, 0.0f, 0.0f));
    RenderObject &sheet = m.sheet({-0.5, -0.5, 1.0}, {0.5, 0.5, 1.0}, up, float3(0.0f, 0.0f, 0.0f));
    sheet.material.emission = float3(5.0f, 5.0f, 5.0f);
    m.look({0.01, 0.0, 0.9}, {0.0, 0.0, 0.0}, 0.05);
    const Gathered below = gathered(m.done(), 64, 64);
    light[up ? 1 : 0] = lightAt(below, int(below.points.size()) / 2);
  }
  /* A square of side 1 at a distance of 1, seen from below its middle: four times the known light of a quarter. */
  const double side = 0.5 / std::sqrt(1.25), exact = 5.0 * 4.0 * side * std::atan(side);
  within("light below the middle of a glowing sheet", std::fabs(light[0] / exact - 1.0), 0.02);
  CHECK(light[1] == 0.0);
}

/* A sphere with 16 sides and smooth normals, high above black ground that hides the lower half of an even sky. A point
 * whose normal's cosine with up is z gets half of pi (1 + z) of it. */
void testSphere()
{
  for (const int sides : {16, 128}) {
    Maker m;
    m.sheet({-400.0, -400.0, 0.0}, {400.0, 400.0, 0.0}, true, float3(0.0f, 0.0f, 0.0f));
    m.put(m.add(testing::makeUvSphere(1, 1.0f, sides, sides / 2)), Mat4d::translation({0.0, 0.0, 3.0}), kGrey);
    m.world.lights.environment.color = float3(1.0f, 1.0f, 1.0f);
    m.look({4.0, 1.0, 3.0}, {0.0, 0.0, 3.0}, 0.6);
    const Gathered g = gathered(m.done(), 512, 512);
    Errors errors;
    for (int i = 0; i < int(g.points.size()); i++) {
      if (g.points[i].triangle >= 0 && (g.points[i].position + g.centre)[2] > 1.5) {
        errors.add(std::fabs(lightAt(g, i) - 0.5 * kPi * (1.0 + double(g.points[i].normal[2]))) / kPi);
      }
    }
    errors.sort();
    CHECK(errors.all.size() > 1000);
    printf("%d sides, of an open sky's light: ", sides);
    within("median", errors.at(0.5), 0.02);
    within("  worst", errors.at(1.0), sides == 16 ? 0.1 : 0.05);
  }
}

} // namespace forgedcc::render::gather
