/* Copies (RenderPlacements) drawn, on WARP or the hardware adapter (stage 1 of docs/plans/2026-12-25-draw-instances.md,
 * section 7; docs/renderer/copies.md).
 *
 * - match: copies against an object for each: turned, uneven, sheared and mirrored, in two materials, under a turned and
 *   a mirrored object, scattering, and in a list 100 km away.
 * - counts: 1, 256 and 257 copies.
 * - box: box projection, a normal map by it, and the object's space in a material's program, on turned and mirrored copies.
 * - flat: flat copies have finite normals and colors, those of copies almost flat.
 * - shadows: the sun's map, texel by texel, and a point light's shadows.
 * - rules: what each change writes and encodes, and that the frame after it is the one a new cache draws.
 * - random: the same after changes made at random.
 * - power_line: the power line, in parts and with whole poles.
 * - guards: bounced light, the cut view and lines with copies, and objects past the limits.
 * - draw <adapter> <file.png>: a picture of a power line, by hand. */
#include "copies.h"
#include "power_line.h"

#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/render/cut.h"
#include "forgedcc/render/images/decode.h"
#include "forgedcc/render/output/files.h"
#include "forgedcc/render/testing/meshes.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>

using namespace forgedcc;
using namespace copies;
using rtest::failures;

namespace {

constexpr uint32_t kCopies = 2;    /* the object with copies */
constexpr uint32_t kObjects = 100; /* the first of the objects in their place */
constexpr uint64_t kSlot = 176, kCopy = 48;

Mat4d at(double x, double y, double z)
{
  return Mat4d::translation(double3(x, y, z));
}
Mat4d turn(double x, double y, double z, double angle)
{
  double3 axis(x, y, z);
  axis.normalize();
  return Mat4d::rotation(axis, angle);
}
Mat4d scale(double x, double y, double z)
{
  return Mat4d::scaling(double3(x, y, z));
}

/* A shape whose mirror image and whose sides are all different: a box with a smaller one on two of its sides. */
RenderMesh hook(uint64_t id)
{
  RenderMesh m = testing::makeBox(id, float3(0.4f, 0.25f, 0.2f));
  int part = 0;
  for (const float3 &by : {float3(0.3f, 0.35f, 0.05f), float3(-0.25f, 0.05f, 0.35f)}) {
    const RenderMesh small = testing::makeBox(1, part == 0 ? float3(0.1f, 0.15f, 0.12f) : float3(0.12f, 0.1f, 0.2f));
    const uint32_t base = m.vertexCount();
    for (int i = 0; i < int(small.positions.size()); i++) {
      m.positions.append(small.positions[i] + by[i % 3]);
      m.normals.append(small.normals[i]);
    }
    for (uint32_t i : small.indices) {
      m.indices.append(base + i);
    }
    part++;
  }
  m.faces.clear();
  m.computeBounds();
  return m;
}

/* Hooks and balls over the floor, moved every way. */
CopyModel assorted(int32_t shader = -1)
{
  CopyModel m;
  m.addMesh(hook(10), {material(float3(0.8f, 0.3f, 0.2f), 0.0f, 0.5f, shader)});
  m.addMesh(testing::makeUvSphere(11, 0.35f, 32, 16), {material(float3(0.3f, 0.5f, 0.8f), 0.0f, 0.35f, shader)});
  m.own = {material(float3(0.9f, 0.7f, 0.3f), 1.0f, 0.4f)};
  const Mat4d forms[] = {Mat4d(),
                         turn(1, 2, 3, 1.1),
                         turn(0, 1, 1, 2.0) * scale(1.4, 0.6, 0.9),
                         scale(1.3, 0.7, 1.0) * turn(1, 0.3, 0.4, 0.8),
                         scale(-1, 1, 1),
                         turn(1, 1, 0, 0.7) * scale(1, 1, -0.8),
                         turn(1, 0, 0, 0.5) * scale(1.2, -0.6, 1) * turn(0, 0, 1, 0.9),
                         scale(0.02, 0.02, 0.02) * turn(1, 1, 1, 1) * scale(40, 40, 40)};
  for (int i = 0; i < 24; i++) {
    m.add(i % 5 == 4 ? 1 : 0, at(-2.8 + 1.1 * (i % 6), -1.8 + 1.2 * (i / 6), 0.6 + 0.13 * (i % 3)) * forms[i % 8],
          i % 3 == 2 ? 0 : -1);
  }
  return m;
}

/* The floor, with the copies as one object or as many. */
RenderWorld worldOf(const CopyModel &m, const Mat4d &world, bool asCopies, bool pointLight = false)
{
  RenderWorld w = floorWorld(pointLight);
  if (asCopies) {
    addCopies(&w, m, kCopies, world);
  }
  else {
    addObjects(&w, m, kObjects, world);
  }
  return w;
}

/* Draws both ways and compares; @p change is made to both worlds and to the settings. */
template <typename Fn>
bool matches(Renderer &r, const char *name, const CopyModel &m, const Mat4d &world, double share, int least, Fn &&change,
             FrameOutputs *copiesOut = nullptr)
{
  RenderWorld a = worldOf(m, world, true), b = worldOf(m, world, false);
  FrameSettings s = settings();
  change(a, s);
  change(b, s);
  FrameOutputs oa, ob;
  if (!drawNew(r, a, s, &oa) || !drawNew(r, b, s, &ob)) {
    return false;
  }
  Difference d = compare(oa, kCopies, ob, kObjects, uint32_t(m.copies.size()));
  if (oa.shadow.split && ob.shadow.split) {
    /* Clumps' boxes give the split map other sizes than objects' do, so only what it does to the picture is compared. */
    d.map = 0;
  }
  printf("%s: %d pixels; differ: %d ids, %d depths (%.2g at most), %d normals, %d colors, %d texels; %d broken; %u slots "
         "and %u copies written\n",
         name, d.pixels, d.ids, d.depth, d.mostDepth, d.normals, d.colors, d.map, d.broken, oa.counts.objectsWritten,
         oa.counts.copiesWritten);
  rtest::check(d.within(share) && d.pixels >= least, name, __LINE__);
  CHECK(oa.counts.objectsDrawn == a.objects.size() && oa.ids.size() == a.objects.size());
  CHECK(oa.counts.copiesWritten == m.copies.size() && oa.problems.size() == ob.problems.size());
  if (copiesOut != nullptr) {
    *copiesOut = oa;
  }
  return true;
}

const auto nothing = [](RenderWorld &, FrameSettings &) {};

void testMatch(Renderer &r)
{
  CopyModel m = assorted();
  matches(r, "as they are", m, Mat4d(), 0.002, 6000, nothing);
  /* The floor's edge and the maps' fit move with a turned object, so shadows are left out here. */
  const auto noShadows = [](RenderWorld &w, FrameSettings &s) {
    w.lights.sun.shadowed = false;
    s.outputs.sunMap = false;
  };
  matches(r, "a turned object", m, at(0.1, 0.2, 0.3) * turn(0.2, 0.1, 1, 0.4) * scale(0.9, 1.1, 1), 0.002, 6000, noShadows);
  matches(r, "a mirrored object", m, scale(-1, 1, 1), 0.002, 6000, noShadows);
  matches(r, "a sheared and mirrored object", m, scale(1, -0.8, 1) * turn(0, 0, 1, 0.5), 0.002, 6000, noShadows);
  matches(r, "one sample, AO, accumulated", m, Mat4d(), 0.004, 6000, [](RenderWorld &, FrameSettings &s) {
    s.accumulate = 4;
    s.ao.on = true;
  });
  CopyModel soft = m;
  for (auto &list : soft.materials) {
    for (RenderMaterial &x : list) {
      x.subsurface = 0.8f;
      x.scatterDistance = scatterDistanceOf(float3(1.0f, 0.4f, 0.2f), 0.5f);
    }
  }
  FrameOutputs out;
  /* Light scatters from a copy into one that touches it, as between the parts of an object, and not between objects. */
  matches(r, "scattering", soft, Mat4d(), 0.03, 6000, [](RenderWorld &, FrameSettings &s) { s.scatter.on = true; }, &out);
  CHECK(out.counts.scatterObjects == 1);

  /* The whole scene 100 km away: the list's origin takes the distance, and its transforms stay small. */
  CopyModel far = m;
  far.origin = double3(1e5, -8e4, 50.0);
  matches(r, "100 km away", far, Mat4d(), 0.002, 6000, [](RenderWorld &w, FrameSettings &) {
    const Mat4d there = at(1e5, -8e4, 50.0);
    w.objects[0].world = there;
    w.camera.world = there * w.camera.world;
  });
}

/* @p n small boxes side by side, which are one clump up to 256, and two far off that make the list wide enough. */
CopyModel block(int n)
{
  CopyModel m;
  m.addMesh(testing::makeBox(10, float3(0.05f, 0.05f, 0.05f)), {material(float3(0.8f, 0.3f, 0.2f), 0, 0.5f)});
  m.addMesh(testing::makeBox(11, float3(0.05f, 0.05f, 0.05f)), {material(float3(0.8f, 0.3f, 0.2f), 0, 0.5f)});
  for (int i = 0; i < n; i++) {
    m.add(0, at(-1.0 + 0.13 * (i % 16), -1.0 + 0.13 * (i / 16), 0.06 + 0.02 * (i % 5)) * turn(0, 0, 1, 0.3 * i));
  }
  m.add(1, at(-5.5, 5, 0.1));
  m.add(1, at(5.5, 5, 0.1));
  return m;
}

void testCounts(Renderer &r)
{
  for (int n : {1, 256, 257}) {
    char name[32];
    snprintf(name, sizeof(name), "%d copies", n);
    FrameOutputs out;
    matches(r, name, block(n), Mat4d(), 0.01, n == 1 ? 10 : 3000, nothing, &out);
    CHECK(out.counts.objectsWritten == uint32_t(n == 257 ? 5 : 4));
  }
}

/* A program that shows an image by box projection, and the normal and place in the object's space. */
const char *kBoxText = R"(import mesh_interface;
import nodes;
Lit litAt(FragmentIn i, Shading shading)
{
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    float3 n = normalize(objectNormal(i));
    float3 p = i.local * 1.7;
    float4 t = imageBox(image0, imageRepeat, p, n, ddx(p), ddy(p), 0.0, 0, float2(1.0, 0.0));
    s.baseColor = t.rgb * (0.7 + 0.3 * n);
    s.metallic = 0.0;
    s.roughness = 0.6;
    s.emission = 0.2 * abs(i.local);
    s.subsurface = 0.0;
    s.scatterDistance = float3(1e-6);
    return litBy(s, reachingAt(i, shading), shading);
}
)";

const images::DecodedImage &pattern()
{
  static images::DecodedImage image;
  if (image.width == 0) {
    image.width = image.height = 4;
    for (int i = 0; i < 16; i++) {
      for (int c : {40 + i * 13, 240 - i * 12, (i % 4) * 70 + 20, 255}) {
        image.pixels.append(uint8_t(c));
      }
    }
  }
  return image;
}

/* The same with relief: the pattern read as a normal map, whose directions each copy's own transform turns and mirrors. */
std::string reliefText()
{
  std::string text = kBoxText;
  const auto put = [&](const std::string &from, const std::string &to) { text.replace(text.find(from), from.size(), to); };
  put("import nodes;", "import relief;");
  put("    return litBy", R"(    s = bentTo(s, normalMapBox(image0, imageRepeat, p, n, ddx(p), ddy(p), 0.0, 0, float2(1.0, 0.0), i.normal,
                               ddx(i.position), ddy(i.position), 0.5, false));
    return litBy)");
  return text;
}

/* With the pattern read as heights, as the compiler writes a Bump node: places moved along the surface, in pixels. */
std::string bumpText()
{
  std::string text = kBoxText;
  const auto put = [&](const std::string &from, const std::string &to) { text.replace(text.find(from), from.size(), to); };
  put("import nodes;", "import bump;");
  put("    return litBy", R"(    Moves m = movesOf(ddx(i.position), ddy(i.position));
    float size = stepOf(m, texelsBox(m, image0, p, n, ddx(p), ddy(p), 0.0, float2(1.0, 0.0)));
    float4 h;
    for (int k = 0; k < 4; k++)
    {
        float2 by = (k < 2 ? m.alongPixels : m.besidePixels) * ((k & 1) == 0 ? 0.5 : -0.5) * size;
        float3 q = p + ddx(p) * by.x + ddy(p) * by.y;
        h[k] = imageBoxBeside(image0, imageRepeat, q, p, n, ddx(p), ddy(p), 0.0, 0, float2(1.0, 0.0)).g;
    }
    s = bentTo(s, bumped(m, size, h, 1.0, 0.08, i.normal, float3(0.0)));
    return litBy)");
  return text;
}

enum class Relief { None, Map, Bump };

void addBoxShader(RenderWorld &w, Relief relief)
{
  RenderShader shader;
  const std::string text = relief == Relief::None ? std::string(kBoxText) : relief == Relief::Map ? reliefText() : bumpText();
  shader.source = text.c_str();
  for (int i = 0; i < 4; i++) {
    shader.values.append(i == 0 ? 1.0f : 0.0f);
  }
  RenderImage image;
  image.pixels = &pattern();
  image.generation = 1;
  shader.images.append(image);
  w.shaders.append(shader);
}

void testBox(Renderer &r)
{
  Relief relief = Relief::None;
  const auto withShader = [&](RenderWorld &w, FrameSettings &s) {
    w.lights.sun.shadowed = false;
    s.outputs.sunMap = false;
    addBoxShader(w, relief);
  };
  const CopyModel m = assorted(0);
  FrameOutputs plain, bent;
  matches(r, "box projection", m, Mat4d(), 0.004, 6000, withShader, &plain);
  matches(r, "box projection, a mirrored object", m, turn(0, 0, 1, 0.3) * scale(-1, 1, 1), 0.004, 6000, withShader);
  for (Relief kind : {Relief::Map, Relief::Bump}) {
    relief = kind;
    const std::string what = kind == Relief::Map ? "a normal map" : "a bump";
    matches(r, what.c_str(), m, Mat4d(), 0.004, 6000, withShader, &bent);
    const Difference d = compare(plain, kCopies, bent, kCopies, 1);
    printf("  %s changes %d colors\n", what.c_str(), d.colors);
    CHECK(d.colors > 3000);
    matches(r, (what + ", a mirrored object").c_str(), m, turn(0, 0, 1, 0.3) * scale(-1, 1, 1), 0.004, 6000, withShader);
  }
}

void testFlat(Renderer &r)
{
  /* Pressed flat along each axis and along a slanted one, mirrored or not, and copies pressed to a line and to nothing.
   * Beside them the same almost flat, by a part in 10,000: they have the normals that the flat ones should. */
  const auto model = [](double thin) {
    CopyModel m;
    m.addMesh(testing::makeBox(10, float3(0.4f, 0.4f, 0.4f)), {material(float3(0.8f, 0.3f, 0.2f), 0, 0.5f)});
    m.addMesh(testing::makeUvSphere(11, 0.45f, 32, 16), {material(float3(0.3f, 0.5f, 0.8f), 0.0f, 0.35f)});
    const Mat4d forms[] = {scale(1, 1, thin), scale(1, thin, 1), turn(1, 0.4, 0, 0.6) * scale(1, 1, thin) * turn(1, 1, 0, 0.7),
                           scale(-1, 1, thin), turn(1, 0, 0, 0.5) * scale(1, 1, -thin)};
    for (int i = 0; i < 10; i++) {
      m.add(i % 2, at(-2.2 + 1.1 * (i % 5), -1.0 + 1.4 * (i / 5), 0.8) * forms[i / 2]);
    }
    return m;
  };
  CopyModel flat = model(0.0), thin = model(1e-4);
  for (CopyModel *m : {&flat, &thin}) {
    m->add(0, at(-2, 2.4, 0.5) * scale(1, m == &flat ? 0.0 : 1e-4, m == &flat ? 0.0 : 1e-4));
    m->add(1, at(2, 2.4, 0.5) * scale(m == &flat ? 0.0 : 1e-4, m == &flat ? 0.0 : 1e-4, m == &flat ? 0.0 : 1e-4));
  }
  /* One map: flat copies are in other clumps than almost flat ones, and the split map is fitted to the clumps' boxes. */
  FrameSettings s = settings();
  s.sunShadowSplit = SunShadowSplit::Never;
  FrameOutputs a, b;
  if (!drawNew(r, worldOf(flat, Mat4d(), true), s, &a) || !drawNew(r, worldOf(thin, Mat4d(), true), s, &b)) {
    return;
  }
  const Difference d = compare(a, kCopies, b, kCopies, 1);
  printf("flat: %d pixels, %d broken; against almost flat: %d ids, %d normals, %d colors\n", d.pixels, d.broken, d.ids,
         d.normals, d.colors);
  CHECK(d.broken == 0 && d.pixels > 2500 && d.ids < d.pixels / 50 && d.normals < d.pixels / 50 && d.colors < d.pixels / 20);
  /* The same in a flat object. */
  FrameOutputs c;
  if (drawNew(r, worldOf(assorted(), scale(1, 1, 0) * at(0, 0, 0.2), true), settings(), &c)) {
    CHECK(compare(c, kCopies, c, kCopies, 1).broken == 0);
  }
}

void testShadows(Renderer &r)
{
  CopyModel m = assorted();
  matches(r, "the sun's shadows", m, Mat4d(), 0.002, 6000, nothing);
  /* Copies that reach past the picture still cast into it. */
  CopyModel wide = m;
  wide.add(0, at(-9, -4, 6) * scale(4, 4, 1));
  matches(r, "a caster outside the picture", wide, Mat4d(), 0.01, 6000,
          [](RenderWorld &, FrameSettings &s) { s.sunShadowSplit = SunShadowSplit::Never; });
  matches(r, "the same with the map split", wide, Mat4d(), 0.01, 6000,
          [](RenderWorld &, FrameSettings &s) { s.sunShadowSplit = SunShadowSplit::Always; });
  const auto pointOnly = [](RenderWorld &w, FrameSettings &s) {
    w.lights.sun.intensity = 0.0f;
    s.outputs.sunMap = false;
    PointLight p;
    p.position = double3(-1.5, -3.0, 4.0);
    p.intensity = 30.0f;
    p.shadowed = true;
    w.lights.points.append(p);
  };
  FrameOutputs lit, dark;
  /* A cube is fitted to the casters' boxes, which clumps share, so its texels are a little different. */
  matches(r, "a point light's shadows", m, Mat4d(), 0.03, 6000, pointOnly, &dark);
  RenderWorld w = worldOf(m, Mat4d(), true);
  FrameSettings s = settings();
  pointOnly(w, s);
  CHECK(dark.counts.shadowedLights == 1);
  w.objects[1].castsShadows = false;
  if (drawNew(r, w, s, &lit)) {
    const Difference d = compare(dark, kCopies, lit, kCopies, 1);
    printf("without the copies' shadows %d pixels have another color\n", d.colors);
    CHECK(d.colors > 3000);
  }
}

/* A frame kept up to date by one cache, and what each change to its world did. */
struct Kept {
  Renderer &r;
  RenderCache cache;
  RenderWorld w;
  FrameSettings s = settings();
  FrameOutputs out;
  bool ok = true;

  Kept(Renderer &renderer, const RenderWorld &world) : r(renderer), cache(renderer.device()), w(world)
  {
    ok = rtest::checkOk(w.validate(), "the world") && draw(r, cache, w, s, &out);
  }
  /* The next frame, which must be the one a new cache draws. */
  const FrameCounts &next(const char *what)
  {
    FrameOutputs fresh;
    ok = ok && rtest::checkOk(w.validate(), what) && draw(r, cache, w, s, &out) && drawNew(r, w, s, &fresh);
    const std::string other = ok ? differing(out, fresh) : "";
    const FrameCounts &c = out.counts;
    printf("%s: %u slots, %u copies, %u meshes, %llu bytes, %u buffers, %u bundles; %u objects in %u lists\n", what,
           c.objectsWritten, c.copiesWritten, c.meshesUploaded, (unsigned long long)c.bytesUploaded, c.buffersCreated,
           c.bundlesEncoded, c.objectsDrawn, c.lists);
    if (!other.empty()) {
      printf("  not what a new cache draws: %s\n", other.c_str());
    }
    rtest::check(other.empty(), what, __LINE__);
    return c;
  }
  /* Puts @p m's list in the place of object kCopies's. Its groups have to have the materials they had. */
  void replace(const CopyModel &m)
  {
    for (const RenderMesh &mesh : m.meshes) {
      if (w.findMesh(mesh.id) == nullptr) {
        w.meshes.append(mesh);
      }
    }
    const uint64_t version = w.placements[0].version;
    placementsOf(m, kCopies, &w.placements[0]);
    w.placements[0].version = version + 1;
  }
};

void testRules(Renderer &r)
{
  CopyModel m = block(256);
  Kept k(r, worldOf(m, Mat4d(), true, true));
  if (!k.ok) {
    return;
  }
  CHECK(k.out.counts.copiesWritten == 258 && k.out.counts.objectsWritten == 4);
  FrameCounts c = k.next("nothing changed");
  CHECK(c.objectsWritten == 0 && c.copiesWritten == 0 && c.bytesUploaded == 0 && c.bundlesEncoded == 0);
  CHECK(c.objectsDrawn == 2);

  k.w.camera.world = at(0.02, 0.01, 0) * k.w.camera.world;
  c = k.next("the camera moved");
  CHECK(c.objectsWritten == 4 && c.copiesWritten == 0 && c.bytesUploaded < 4 * kSlot + 4096 && c.bundlesEncoded == 0);
  k.w.objects[1].world = at(0.05, 0, 0);
  c = k.next("the object moved");
  CHECK(c.objectsWritten == 3 && c.copiesWritten == 0 && c.bundlesEncoded == 0);
  k.w.partMaterials[0].baseColor = float3(0.2f, 0.7f, 0.2f);
  c = k.next("a new color for one mesh's copies");
  CHECK(c.objectsWritten == 1 && c.copiesWritten == 0 && c.bundlesEncoded == 0);
  k.w.objects[1].visible = false;
  c = k.next("hidden");
  CHECK(c.objectsWritten == 0 && c.copiesWritten == 0 && c.objectsDrawn == 1);
  k.w.objects[1].visible = true;
  c = k.next("shown again");
  CHECK(c.objectsWritten == 0 && c.copiesWritten == 0 && c.objectsDrawn == 2);

  /* One copy moves within its clump: every transform is written, and no bundle is encoded. */
  m.copies[100].at = at(0.01, 0.0, 0.03) * m.copies[100].at;
  k.replace(m);
  c = k.next("one copy moved");
  CHECK(c.copiesWritten == 258 && c.meshesUploaded == 0 && c.buffersCreated == 0 && c.bundlesEncoded == 0);
  CHECK(c.bytesUploaded <= 258 * kCopy + 4 * kSlot);

  /* Fewer copies in the same clump and slot: the bundles that draw it are encoded again, the shadows' too. */
  const int slot = k.cache.slotOf(1);
  CopyModel fewer = m;
  fewer.copies.erase(fewer.copies.begin() + 200, fewer.copies.begin() + 256);
  k.replace(fewer);
  c = k.next("200 copies in the clump");
  CHECK(c.copiesWritten == 202 && c.meshesUploaded == 0 && c.buffersCreated == 0 && c.bundlesEncoded >= 3);
  k.replace(m);
  c = k.next("and 256 again");
  CHECK(c.copiesWritten == 258 && c.buffersCreated == 0 && c.bundlesEncoded >= 3 && k.cache.slotOf(1) == slot);

  /* Another mesh for one of the outer copies: that mesh is new, and nothing else is. */
  CopyModel other = m;
  const int ball = other.addMesh(testing::makeUvSphere(12, 0.06f, 16, 8), {material(float3(0.5f, 0.5f, 0.5f), 0, 0.5f)});
  other.copies.back().mesh = ball;
  k.w.partMaterials.append(material(float3(0.5f, 0.5f, 0.5f), 0, 0.5f));
  k.replace(other);
  c = k.next("a new mesh for one copy");
  CHECK(c.meshesUploaded == 1 && c.copiesWritten == 258);

  /* A second object shares the list: its transforms are there already. */
  RenderObject twin = k.w.objects[1];
  twin.id = 3;
  twin.world = at(0, 2.5, 0) * scale(-1, 1, 1);
  k.w.objects.append(twin);
  c = k.next("a mirrored twin with the same list");
  CHECK(c.copiesWritten == 0 && c.objectsWritten == 3 && c.objectsDrawn == 3);
  k.w.objects.pop_back();
  k.next("without it");

  /* More copies than the buffer has room for. */
  k.replace(block(700));
  c = k.next("700 copies");
  CHECK(c.copiesWritten == 702 && c.buffersCreated == 1);
  k.w.objects.pop_back();
  k.w.placements.clear();
  c = k.next("no copies");
  CHECK(c.copiesWritten == 0 && c.objectsDrawn == 1);

  /* A world without copies has no buffer for them. */
  RenderCache plain(r.device());
  FrameOutputs out;
  CHECK(draw(r, plain, k.w, k.s, &out));
  const uint32_t buffers = out.counts.buffersCreated;
  addCopies(&k.w, block(3), kCopies, Mat4d());
  RenderCache with(r.device());
  CHECK(draw(r, with, k.w, k.s, &out) && out.counts.buffersCreated == buffers + 1);
}

void testRandom(Renderer &r, uint32_t seed)
{
  std::mt19937 rng(seed);
  const auto below = [&](int n) { return int(rng() % uint32_t(n)); };
  const auto share = [&]() { return double(rng() % 10000) / 10000.0; };
  CopyModel m;
  const RenderMaterial grey = material(float3(0.6f, 0.6f, 0.6f), 0, 0.5f);
  m.addMesh(hook(10), {grey});
  m.addMesh(testing::makeUvSphere(11, 0.3f, 12, 6), {grey});
  m.addMesh(testing::makeBox(12, float3(0.2f, 0.2f, 0.2f)), {grey});
  const auto place = [&]() {
    return at(-3 + 6 * share(), -3 + 6 * share(), 0.3 + share()) * turn(share(), share(), 1, 6 * share()) *
           scale(0.4 + 0.5 * share(), 0.4 + 0.5 * share(), below(4) == 0 ? -0.6 : 0.6);
  };
  for (int i = 0; i < 40; i++) {
    m.add(below(3), place());
  }
  RenderWorld w = floorWorld(true);
  addCopies(&w, m, kCopies, Mat4d());
  w.objects[1].placementMaterials = -1;
  w.objects.append(rtest::object(3, 11, at(0, 0, 2), float3(0.7f, 0.3f, 0.3f), 0, 0.4f));
  Kept k(r, w);
  for (int step = 0; step < 24 && k.ok && failures == 0; step++) {
    std::string what = "step " + std::to_string(step) + ":";
    bool list = false;
    for (int n = 1 + below(3); n > 0; n--) {
      const int which = below(8);
      switch (which) {
        case 0:
          for (int i = below(400); i > 0; i--) {
            m.add(below(3), place());
          }
          list = true;
          break;
        case 1:
          m.copies.resize(m.copies.size() * size_t(below(4)) / 4);
          list = true;
          break;
        case 2:
          for (CopyModel::Copy &c : m.copies) {
            c.mesh = below(5) == 0 ? below(3) : c.mesh;
          }
          list = true;
          break;
        case 3: k.w.objects[1].visible = !k.w.objects[1].visible; break;
        case 4: k.w.objects[1].world = k.w.objects[1].world * scale(-1, 1, 1); break;
        case 5: k.w.objects[1].castsShadows = !k.w.objects[1].castsShadows; break;
        case 6: k.w.objects[1].mesh = k.w.objects[1].mesh == 0 ? 12 : 0; break;
        default: k.w.objects[1].material.baseColor = float3(float(share()), float(share()), float(share()));
      }
      what += " " + std::to_string(which);
    }
    if (list) {
      k.replace(m);
    }
    k.next(what.c_str());
  }
}

/* Copies and objects are fitted by different boxes, a clump's and each object's. The one map is snapped to its texels, so
 * that both draw the same map. With the map split, which this line would get by itself, the boxes choose the slices, so
 * then only the pictures are compared. */
void testPowerLine(Renderer &r)
{
  for (const bool whole : {false, true}) {
    const int poles = 90;
    const PowerLine line = powerLine(poles, whole);
    FrameSettings s = settings();
    s.width = s.height = 512;
    s.shadowMapSize = 2048;
    s.sunShadowSplit = SunShadowSplit::Never;
    RenderWorld a = powerLineWorld(poles, true, 512, 512), b = a;
    a.camera.world = b.camera.world = lookAt(double3(12, -24, 20), double3(95, 18, 12), double3(0, 0, 1));
    a.camera.nearClip = b.camera.nearClip = 0.5;
    a.camera.farClip = b.camera.farClip = 3000.0;
    addCopies(&a, line.model, kCopies, Mat4d());
    addObjects(&b, line.model, kObjects, Mat4d());
    FrameOutputs oa, ob;
    if (!drawNew(r, a, s, &oa) || !drawNew(r, b, s, &ob)) {
      return;
    }
    const Difference d = compare(oa, kCopies, ob, kObjects, uint32_t(line.model.copies.size()));
    printf("%s: %zu copies of %zu meshes, %d pixels; differ: %d ids, %d depths, %d normals, %d colors, %d texels\n",
           whole ? "whole poles" : "poles in parts", line.model.copies.size(), line.model.meshes.size(), d.pixels, d.ids,
           d.depth, d.normals, d.colors, d.map);
    CHECK(d.pixels > 1500 && d.broken == 0);
    /* Most of these pixels are at an edge: the wires are thinner than one. */
    CHECK(d.ids <= d.pixels / 100 && d.depth <= d.pixels / 100 && d.normals <= d.pixels / 50 && d.map < 2048 * 2048 / 1000);
    CHECK(d.colors < 512 * 512 / 500);
    s.sunShadowSplit = SunShadowSplit::Auto;
    if (!drawNew(r, a, s, &oa) || !drawNew(r, b, s, &ob)) {
      return;
    }
    const Difference split = compare(oa, kCopies, ob, kObjects, uint32_t(line.model.copies.size()));
    printf("  with the map split: %d colors differ\n", split.colors);
    CHECK(oa.shadow.split && ob.shadow.split && split.broken == 0 && split.colors < 512 * 512 / 500);
  }
}

void testGuards(Renderer &r)
{
  const auto says = [](const FrameOutputs &out, const char *text) {
    for (const litestl::util::string &p : out.problems) {
      printf("  %s\n", p.c_str());
      if (std::string(p.c_str()).find(text) != std::string::npos) {
        return true;
      }
    }
    return false;
  };
  /* Bounced light: with other objects, and with copies alone. It says nothing, and is seen on the copies. */
  RenderWorld w = worldOf(assorted(), Mat4d(), true, true);
  FrameSettings s = settings(), dark = s;
  s.bouncedLight.on = true;
  s.bouncedLight.rays = 8;
  FrameOutputs out, again;
  for (const bool floor : {true, false}) {
    w.objects[0].visible = floor;
    CHECK(drawNew(r, w, s, &out) && out.bouncedLight && drawNew(r, w, dark, &again));
    const Difference d = compare(out, kCopies, again, kCopies, 1);
    printf("bounced light%s changes %d of %d pixels of copies\n", floor ? "" : " without a floor", d.colors, d.pixels);
    CHECK(d.pixels > 6000 && d.broken == 0 && d.colors > d.pixels / 4 && !says(out, "copies"));
  }

  /* Lines, face numbers, back faces and shadows from the environment. */
  w.objects[0].visible = true;
  s = settings();
  s.outline.on = s.cavity.on = s.sharpen.on = s.backFaces = s.environmentShadows = true;
  s.outputs.face = true;
  s.accumulate = 2;
  CHECK(drawNew(r, w, s, &out) && !says(out, "copies"));

  /* The cut view, and the picture after it. */
  s = settings();
  RenderCache cache(r.device());
  CHECK(draw(r, cache, w, s, &out));
  RenderCutSettings cs;
  cs.on = true;
  cs.point = double3(0, -0.6, 0); /* through a row of them */
  cs.normal = double3(0, -1, 0);
  SceneCut cut;
  FrameOutputs sliced;
  CHECK(rtest::checkOk(cut.apply(cs, &w), "cutting") && rtest::checkOk(w.validate(), "the cut world"));
  CHECK(draw(r, cache, w, s, &sliced));
  const uint32_t face = kCopies | kCutFaceBit;
  const int whole = compare(out, kCopies, out, kCopies, 1).pixels;
  const int left = compare(sliced, kCopies, sliced, kCopies, 1).pixels, cutFaces = compare(sliced, face, sliced, face, 1).pixels;
  printf("copies on %d pixels, in the cut view on %d and their cut faces on %d\n", whole, left, cutFaces);
  CHECK(cutFaces > 100 && left > 1000 && left < whole);
  cut.restore(&w);
  CHECK(draw(r, cache, w, s, &again) && differing(out, again).empty());

  /* Too many slots: a clump for each copy, and 256 materials each. The object that is too much is left out whole. */
  RenderMesh ball = testing::makeUvSphere(20, 0.1f, 16, 16);
  const uint32_t triangles = uint32_t(ball.indices.size() / 3);
  std::vector<RenderMaterial> many;
  for (uint32_t i = 0; i < 256; i++) {
    const uint32_t from = triangles * i / 256, to = triangles * (i + 1) / 256;
    ball.parts.append({from * 3, (to - from) * 3});
    many.push_back(material(float3(0.5f, 0.5f, 0.5f), 0, 0.5f));
  }
  CopyModel crowd;
  crowd.addMesh(ball, many);
  for (int i = 0; i < 2100; i++) {
    crowd.add(0, at(-3 + 0.1 * (i % 50), -3 + 0.1 * (i / 50), 0.2));
  }
  addCopies(&w, crowd, 30, Mat4d());
  RenderPlacements &list = w.placements.last();
  litestl::util::Vector<RenderPlacements::Clump> single;
  for (const RenderPlacements::Clump &c : list.clumps) {
    for (uint32_t i = 0; i < c.count; i++) {
      RenderPlacements::Clump one = c;
      one.first = c.first + i;
      one.count = 1;
      one.number = uint32_t(single.size());
      single.append(one);
    }
  }
  list.clumps = single;
  CHECK(drawNew(r, w, s, &out) && says(out, "Object 30 isn't drawn: with it the scene would have 5"));
  CHECK(out.ids.size() == 2 && out.counts.objectsDrawn == 2 && differing(out, again).empty());

  /* Too many copies: two lists of 600,000, of which the first is hidden. */
  w.objects.pop_back();
  w.placements.pop_back();
  CopyModel grains;
  grains.addMesh(testing::makePlane(21, 0.001f, 0.001f), {material(float3(0.5f, 0.5f, 0.5f), 0, 0.5f)});
  for (int i = 0; i < 600000; i++) {
    grains.add(0, at(-3 + 0.007 * (i % 800), -3 + 0.007 * (i / 800), 0.2));
  }
  addCopies(&w, grains, 31, Mat4d());
  w.objects.last().visible = false;
  addCopies(&w, grains, 32, Mat4d());
  CHECK(drawNew(r, w, s, &out) && says(out, "Object 32 isn't drawn: with it the scene would have 1200024 copies"));
  CHECK(out.ids.size() == 2 && differing(out, again).empty());
}

/* A picture for people: a power line over hills, poles in three materials. */
void drawPicture(Renderer &r, const char *path)
{
  const int poles = 200;
  FrameSettings s;
  s.width = 1600;
  s.height = 900;
  s.accumulate = 32;
  s.shadowMapSize = 4096;
  s.ao.on = true;
  RenderWorld w = powerLineWorld(poles, true, s.width, s.height);
  w.camera.world = lookAt(double3(905, 22, 21), double3(1010, 62, 9), double3(0, 0, 1));
  w.camera.fovY = 0.8;
  w.camera.nearClip = 0.5;
  w.camera.farClip = 3000.0;
  w.lights.sun.direction = float3(0.55f, 0.35f, -0.6f);
  w.lights.sun.intensity = 3.5f;
  addCopies(&w, powerLine(poles, true).model, kCopies, Mat4d());
  FrameOutputs out;
  if (drawNew(r, w, s, &out)) {
    rtest::checkOk(output::writeDisplay(path, out.display, false), "writing the picture");
  }
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string which = argc > 1 ? argv[1] : "";
  const bool hardware = argc > 2 && strcmp(argv[2], "hardware") == 0;
  if (!rtest::checkOk(gpu::loadLibraries(), "loading the GPU DLLs")) {
    return 1;
  }
  gpu::Device dev;
  const coredcc::Status s = dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp, gpu::processDiskCache());
  if (hardware && (!s.ok() || dev.adapter().type == WGPUAdapterType_CPU)) {
    printf("no hardware adapter: %s\n", s.ok() ? dev.adapter().toString().c_str() : s.message());
    return 77;
  }
  if (!rtest::checkOk(s, "the device")) {
    return 1;
  }
  printf("%s on %s\n", which.c_str(), dev.adapter().toString().c_str());
  {
    Renderer r(dev);
    if (!rtest::checkOk(r.init(), "the renderer")) {
      return 1;
    }
    if (which == "match") {
      testMatch(r);
    }
    else if (which == "counts") {
      testCounts(r);
    }
    else if (which == "box") {
      testBox(r);
    }
    else if (which == "flat") {
      testFlat(r);
    }
    else if (which == "shadows") {
      testShadows(r);
    }
    else if (which == "rules") {
      testRules(r);
    }
    else if (which == "random") {
      testRandom(r, argc > 3 ? uint32_t(atoi(argv[3])) : 1); /* another seed, by hand */
    }
    else if (which == "power_line") {
      testPowerLine(r);
    }
    else if (which == "guards") {
      testGuards(r);
    }
    else if (which == "draw" && argc > 3) {
      drawPicture(r, argv[3]);
    }
    else {
      printf("usage: forgedcc_copies_tests match|counts|box|flat|shadows|rules|random|power_line|guards|draw "
             "[warp|hardware] [seed or file]\n");
      return 1;
    }
  }
  rtest::checkOk(dev.takeErrors(), "uncaptured errors");
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
