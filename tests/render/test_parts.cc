/* Objects in several materials (RenderObject::partMaterials), on WARP or the hardware adapter (stage 1 of
 * docs/plans/2026-12-24-object-materials.md, section 8).
 *
 * - pictures: one object of three boxes in three materials is drawn as three objects of one box each: the same
 *   bytes of colors, depth, normals, face numbers and shadows, for fixed, network and image materials. Only ids differ.
 * - rotated: one surface in three materials, turned, has the depth, normals and shadows it has in one.
 * - rules: what each change writes and encodes, and that the frame after it is the one a new cache draws.
 * - random: the same after changes made at random.
 * - cut: the cut view of such an object, against three objects and against the object in one material.
 * - draw <adapter> <file>: a picture for people, by hand. */
#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/host/render/cut.h"
#include "forgedcc/render/images/decode.h"
#include "forgedcc/render/testing/meshes.h"
#include "harness.h"
#include "scene.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

using namespace forgedcc;
using namespace forgedcc::render;

namespace {

using rtest::check;
using rtest::checkOk;
using rtest::failures;

constexpr uint32_t kFrame = 192;
constexpr uint32_t kHouse = 2; /* the id of the object in parts */
constexpr uint64_t kHouseMesh = 10;
constexpr uint64_t kSlot = 176; /* a GpuObject's bytes */

/* A program that shades with the color in its values. */
const char *kNetworkText = R"(import mesh_interface;
Lit litAt(FragmentIn i, Shading shading)
{
    float4 a = materialValues[objects[i.slot].id.y];
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = a.rgb;
    s.metallic = 0.0;
    s.roughness = a.a;
    s.emission = float3(0.0);
    s.subsurface = 0.0;
    s.scatterDistance = float3(1e-6);
    return litBy(s, reachingAt(i, shading), shading);
}
)";
/* One that shades with its image, by the UV set "map". */
const char *kImageText = R"(import mesh_interface;
static float2 uv0;
Lit litAt(FragmentIn i, Shading shading)
{
    Surface s;
    s.position = i.position;
    s.normal = normalize(i.normal);
    s.baseColor = image0.Sample(imageRepeat, uv0).rgb;
    s.metallic = 0.0;
    s.roughness = 0.6;
    s.emission = float3(0.0);
    s.subsurface = 0.0;
    s.scatterDistance = float3(1e-6);
    return litBy(s, reachingAt(i, shading), shading);
}
)";

/* The shaders of partWorld(). */
enum : int32_t { kFixed = -1, kRed = 0, kGreen = 1, kPicture = 2 };

const images::DecodedImage &checkered()
{
  static images::DecodedImage image;
  if (image.width == 0) {
    image.width = image.height = 8;
    for (int i = 0; i < 64; i++) {
      const bool light = ((i & 7) + (i >> 3)) % 2 == 0;
      for (int c : {light ? 240 : 30, 40 + i * 3, light ? 60 : 200, 255}) {
        image.pixels.append(uint8_t(c));
      }
    }
  }
  return image;
}

/* @p m with each vertex moved by @p by, @p face added to its face numbers, and the UV set "map". */
RenderMesh placed(RenderMesh m, uint64_t id, const float3 &by, int face)
{
  m.id = id;
  m.uvSets.append(RenderUvSet());
  m.uvSets[0].name = "map";
  m.faces.clear();
  for (uint32_t v = 0; v < m.vertexCount(); v++) {
    for (int c = 0; c < 3; c++) {
      m.positions[int(v) * 3 + c] += by[c];
    }
    const float3 p = m.position(v);
    m.uvSets[0].uvs.append(p[0] + 0.3f * p[2]);
    m.uvSets[0].uvs.append(p[1] - 0.7f * p[2]);
    m.faces.append(float(face + int(v / 4)));
  }
  m.computeBounds();
  return m;
}

/* One mesh of all of @p pieces, a part each. */
RenderMesh joined(const std::vector<RenderMesh> &pieces, uint64_t id)
{
  RenderMesh all;
  all.id = id;
  all.version = 1;
  all.uvSets.append(RenderUvSet());
  all.uvSets[0].name = "map";
  for (const RenderMesh &m : pieces) {
    const uint32_t base = all.vertexCount();
    all.parts.append({uint32_t(all.indices.size()), uint32_t(m.indices.size())});
    for (float v : m.positions) {
      all.positions.append(v);
    }
    for (float v : m.normals) {
      all.normals.append(v);
    }
    for (float v : m.faces) {
      all.faces.append(v);
    }
    for (float v : m.uvSets[0].uvs) {
      all.uvSets[0].uvs.append(v);
    }
    for (uint32_t i : m.indices) {
      all.indices.append(base + i);
    }
  }
  all.computeBounds();
  return all;
}

/* A sill, a wall and a tower, apart from each other and of different heights. */
std::vector<RenderMesh> threeBoxes()
{
  return {placed(testing::makeBox(1, float3(0.4f, 0.5f, 0.2f)), 11, float3(-1.2f, 0.1f, 0.25f), 0),
          placed(testing::makeBox(1, float3(0.5f, 0.3f, 0.5f)), 12, float3(0.0f, 0.0f, 0.55f), 6),
          placed(testing::makeBox(1, float3(0.3f, 0.35f, 0.8f)), 13, float3(1.1f, -0.2f, 0.85f), 12)};
}

RenderMaterial material(int32_t shader, const float3 &color, float metallic, float roughness)
{
  RenderMaterial m;
  m.shader = shader;
  m.baseColor = color;
  m.metallic = metallic;
  m.roughness = roughness;
  return m;
}

/* A floor (id 1), the lights and the shaders. */
RenderWorld partWorld()
{
  RenderWorld w;
  RenderShader red, green, picture;
  red.source = green.source = kNetworkText;
  for (float v : {0.8f, 0.2f, 0.1f, 0.4f}) {
    red.values.append(v);
  }
  for (float v : {0.1f, 0.7f, 0.2f, 0.7f}) {
    green.values.append(v);
  }
  picture.source = kImageText;
  for (int i = 0; i < 4; i++) {
    picture.values.append(i == 0 ? 1.0f : 0.0f);
  }
  picture.uvSets.append("map");
  RenderImage image;
  image.pixels = &checkered();
  image.generation = 1;
  picture.images.append(image);
  for (const RenderShader &s : {red, green, picture}) {
    w.shaders.append(s);
  }
  w.meshes.append(testing::makePlane(1, 4, 3));
  w.objects.append(rtest::object(1, 1, Mat4d(), float3(0.5f, 0.5f, 0.5f), 0.0f, 0.8f));
  w.camera.world = lookAt(double3(0.8, -5.0, 3.2), double3(0, 0, 0.5), double3(0, 0, 1));
  w.camera.fovY = 0.7;
  w.lights.sun.direction = float3(0.5f, 0.4f, -1.0f);
  w.lights.environment.color = float3(0.25f, 0.3f, 0.4f);
  PointLight p;
  p.position = double3(-2.5, -2.0, 2.5);
  p.intensity = 6.0f;
  p.shadowed = true;
  w.lights.points.append(p);
  return w;
}

/* Gives @p o's parts these materials, which come after the world's others; its own is the last of them. */
void giveParts(RenderWorld *w, RenderObject *o, const std::vector<RenderMaterial> &materials)
{
  o->partMaterials = int32_t(w->partMaterials.size());
  for (const RenderMaterial &m : materials) {
    w->partMaterials.append(m);
  }
  o->material = materials.back();
}

FrameSettings partSettings()
{
  FrameSettings s;
  s.width = s.height = kFrame;
  s.shadowMapSize = 512;
  s.pointShadowSize = 128;
  s.outputs.id = s.outputs.depth = s.outputs.normal = s.outputs.face = s.outputs.sunMap = true;
  return s;
}

/* Draws until every program is ready. */
bool draw(Renderer &r, RenderCache &cache, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out)
{
  for (int i = 0; i < 400; i++) {
    if (!checkOk(r.render(cache, w, s, out), "rendering")) {
      return false;
    }
    if (out->counts.programsPending == 0) {
      check(out->counts.programsFailed == 0, "the programs work", __LINE__);
      return true;
    }
  }
  check(false, "the programs are ready", __LINE__);
  return false;
}

bool drawNew(Renderer &r, const RenderWorld &w, const FrameSettings &s, FrameOutputs *out)
{
  RenderCache cache(r.device());
  return draw(r, cache, w, s, out);
}

enum : uint32_t { kIds = 1, kDepth = 2, kNormals = 4, kFaces = 8, kSunMap = 16, kColors = 32, kAll = 63 };

/* The names of the outputs among @p which that aren't the same bytes; "" when all are. */
std::string differing(const FrameOutputs &a, const FrameOutputs &b, uint32_t which)
{
  struct Pair {
    uint32_t bit;
    const char *name;
    const gpu::Readback &a, &b;
  };
  const Pair pairs[] = {{kIds, "ids ", a.id, b.id},
                        {kDepth, "depth ", a.depth, b.depth},
                        {kNormals, "normals ", a.normal, b.normal},
                        {kFaces, "faces ", a.face, b.face},
                        {kSunMap, "sun_map ", a.sunMap, b.sunMap},
                        {kColors, "tone_mapped ", a.toneMapped, b.toneMapped},
                        {kColors, "display ", a.display, b.display}};
  std::string names;
  for (const Pair &p : pairs) {
    if ((which & p.bit) != 0 && (p.a.data.size() == 0 || p.a.data.size() != p.b.data.size() ||
                                 memcmp(p.a.data.data(), p.b.data.data(), p.a.data.size()) != 0))
    {
      names += p.name;
    }
  }
  return names;
}

/* How many pixels of two 8-bit pictures have a channel more than @p limit apart; all of them when the sizes differ. */
int pixelsApart(const gpu::Readback &a, const gpu::Readback &b, int limit)
{
  if (a.data.size() != b.data.size()) {
    return int(kFrame * kFrame);
  }
  int n = 0;
  for (int i = 0; i + 3 < int(a.data.size()); i += 4) {
    bool apart = false;
    for (int k = 0; k < 4; k++) {
      apart = apart || std::abs(int(a.data[i + k]) - int(b.data[i + k])) > limit;
    }
    n += apart;
  }
  return n;
}

uint32_t idAt(const FrameOutputs &out, uint32_t x, uint32_t y)
{
  uint32_t id;
  memcpy(&id, out.id.data.data() + (size_t(y) * out.id.width + x) * 4, 4);
  return id;
}

/* Whether @p parts shows object kHouse just where @p separate shows object 2, 3 or 4, and the same ids elsewhere. */
bool idsMatch(const FrameOutputs &parts, const FrameOutputs &separate, int *seen)
{
  bool ok = true;
  for (uint32_t y = 0; y < kFrame; y++) {
    for (uint32_t x = 0; x < kFrame; x++) {
      const uint32_t id = idAt(separate, x, y);
      const uint32_t high = id & ~0xffu, low = id & 0xffu;
      ok = ok && idAt(parts, x, y) == (low >= 2 && low <= 4 ? (high | kHouse) : id);
      if (low >= 2 && low <= 4) {
        seen[low - 2]++;
      }
    }
  }
  return ok;
}

/* The three boxes as one object in @p materials, or as three objects. */
RenderWorld boxesWorld(const std::vector<RenderMaterial> &materials, const Mat4d &at, bool asParts)
{
  RenderWorld w = partWorld();
  const std::vector<RenderMesh> boxes = threeBoxes();
  if (asParts) {
    w.meshes.append(joined(boxes, kHouseMesh));
    RenderObject o = rtest::object(kHouse, kHouseMesh, at, float3(), 0, 0);
    giveParts(&w, &o, materials);
    w.objects.append(o);
    return w;
  }
  for (int i = 0; i < 3; i++) {
    w.meshes.append(boxes[size_t(i)]);
    RenderObject o = rtest::object(kHouse + uint32_t(i), boxes[size_t(i)].id, at, float3(), 0, 0);
    o.material = materials[size_t(i)];
    w.objects.append(o);
  }
  return w;
}

const std::vector<RenderMaterial> &fixedThree()
{
  static const std::vector<RenderMaterial> m = {material(kFixed, float3(0.8f, 0.3f, 0.2f), 0.0f, 0.6f),
                                                material(kFixed, float3(0.2f, 0.4f, 0.8f), 0.0f, 0.3f),
                                                material(kFixed, float3(0.9f, 0.7f, 0.3f), 1.0f, 0.4f)};
  return m;
}
const std::vector<RenderMaterial> &mixedThree()
{
  static const std::vector<RenderMaterial> m = {material(kPicture, float3(0.5f, 0.5f, 0.5f), 0.0f, 0.6f),
                                                material(kFixed, float3(0.2f, 0.4f, 0.8f), 0.0f, 0.3f),
                                                material(kGreen, float3(0.1f, 0.7f, 0.2f), 0.0f, 0.7f)};
  return m;
}

void testPictures(Renderer &r)
{
  const std::vector<RenderMaterial> networks = {material(kRed, float3(0.8f, 0.2f, 0.1f), 0.0f, 0.4f),
                                                material(kGreen, float3(0.1f, 0.7f, 0.2f), 0.0f, 0.7f),
                                                material(kRed, float3(0.8f, 0.2f, 0.1f), 0.0f, 0.4f)};
  const Mat4d up = Mat4d::translation(double3(0.1, 0.05, 0.0));
  const Mat4d mirrored = up * Mat4d::scaling(double3(-1, 1, 1));
  struct Case {
    const char *name;
    std::vector<RenderMaterial> materials;
    Mat4d at;
    bool soft;
  };
  const Case cases[] = {{"fixed materials", fixedThree(), up, false},
                        {"networks", networks, up, false},
                        {"an image, a fixed material and a network", mixedThree(), up, false},
                        {"the same, mirrored", mixedThree(), mirrored, false},
                        {"the same, accumulated with a soft sun and AO", mixedThree(), up, true}};
  for (const Case &c : cases) {
    RenderWorld one = boxesWorld(c.materials, c.at, true), three = boxesWorld(c.materials, c.at, false);
    FrameSettings s = partSettings();
    s.sunShadowSplit = SunShadowSplit::Never;
    if (c.soft) {
      s.accumulate = 4;
      s.ao.on = true;
      one.lights.sun.angle = three.lights.sun.angle = 0.05f;
    }
    FrameOutputs a, b;
    if (!checkOk(one.validate(), "the world") || !drawNew(r, one, s, &a) || !drawNew(r, three, s, &b)) {
      return;
    }
    int seen[3] = {0, 0, 0};
    const std::string other = differing(a, b, kAll & ~uint32_t(kIds));
    const bool ids = idsMatch(a, b, seen);
    printf("%s: %d, %d and %d pixels; differing: %s\n", c.name, seen[0], seen[1], seen[2],
           other.empty() ? "nothing" : other.c_str());
    check(other.empty(), c.name, __LINE__);
    check(ids, "the ids", __LINE__);
    check(seen[0] > 300 && seen[1] > 300 && seen[2] > 300, "each box is in the picture", __LINE__);
    CHECK(a.counts.objectsDrawn == 2 && b.counts.objectsDrawn == 4 && a.counts.objectsWritten == 4);
    CHECK(a.counts.lists == b.counts.lists);
    /* The split map is fitted to the objects' boxes, and one box around all three gives a map another size than three do.
     * So only the edges of shadows may differ, and by little. */
    s.sunShadowSplit = SunShadowSplit::Always;
    if (!drawNew(r, one, s, &a) || !drawNew(r, three, s, &b)) {
      return;
    }
    const int edges = pixelsApart(a.display, b.display, 8);
    printf("  with the map split: %d pixels are more than 8 of 255 apart\n", edges);
    CHECK(a.shadow.split && b.shadow.split && edges < int(kFrame * kFrame / 200));
    check(differing(a, b, kDepth | kNormals | kFaces).empty(), "the same surfaces with the map split", __LINE__);
  }
}

void testRotated(Renderer &r)
{
  /* A ball in three belts, which meet all around it. */
  const Mat4d turned = Mat4d::translation(double3(0.1, 0.0, 1.0)) * Mat4d::rotation(double3(0.6, 0.64, 0.48), 0.9) *
                       Mat4d::scaling(double3(1.0, 0.7, 0.8));
  RenderWorld one = partWorld();
  RenderMesh ball = placed(testing::makeUvSphere(1, 1.0f, 48, 24), kHouseMesh, float3(0, 0, 0), 0);
  ball.faces.clear();
  one.meshes.append(ball);
  RenderObject o = rtest::object(kHouse, kHouseMesh, turned, float3(0.7f, 0.7f, 0.7f), 0.0f, 0.5f);
  one.objects.append(o);
  RenderWorld three = one;
  RenderMesh &m = three.meshes[1];
  const uint32_t n = uint32_t(m.indices.size()), a = n / 9 * 3, b = n / 5 * 3;
  m.parts.append({0, a});
  m.parts.append({a, b - a});
  m.parts.append({b, n - b});
  giveParts(&three, &three.objects[1], mixedThree());
  FrameOutputs plain, parted;
  if (!checkOk(three.validate(), "the world") || !drawNew(r, one, partSettings(), &plain) ||
      !drawNew(r, three, partSettings(), &parted))
  {
    return;
  }
  const std::string other = differing(plain, parted, kAll & ~uint32_t(kColors));
  printf("rotated: differing: %s\n", other.empty() ? "nothing" : other.c_str());
  check(other.empty(), "a surface in parts has the shape it has whole", __LINE__);
  check(!differing(plain, parted, kColors).empty(), "and other colors", __LINE__);
}

/* A frame kept up to date by one cache, and what each change to its world did. */
struct Kept {
  Renderer &r;
  RenderCache cache;
  RenderWorld w;
  FrameSettings s = partSettings();
  FrameOutputs out;
  bool ok = true;

  Kept(Renderer &renderer, const RenderWorld &world) : r(renderer), cache(renderer.device()), w(world)
  {
    ok = checkOk(w.validate(), "the world") && draw(r, cache, w, s, &out);
  }
  RenderObject &house()
  {
    return w.objects[1];
  }
  /* The next frame, which must be the one a new cache draws. */
  const FrameCounts &next(const char *what)
  {
    FrameOutputs fresh;
    ok = ok && checkOk(w.validate(), what) && draw(r, cache, w, s, &out) && drawNew(r, w, s, &fresh);
    const std::string other = ok ? differing(out, fresh, kAll) : "";
    printf("%s: %u slots, %llu bytes, %u bundles; %u objects in %u lists\n", what, out.counts.objectsWritten,
           (unsigned long long)out.counts.bytesUploaded, out.counts.bundlesEncoded, out.counts.objectsDrawn,
           out.counts.lists);
    if (!other.empty()) {
      printf("  not what a new cache draws: %s\n", other.c_str());
    }
    check(other.empty(), what, __LINE__);
    return out.counts;
  }
};

void testRules(Renderer &r)
{
  Kept k(r, boxesWorld(mixedThree(), Mat4d(), true));
  if (!k.ok) {
    return;
  }
  const int32_t start = k.house().partMaterials;
  FrameCounts c = k.next("nothing changed");
  CHECK(c.objectsWritten == 0 && c.bytesUploaded == 0 && c.bundlesEncoded == 0 && c.objectsDrawn == 2 && c.lists == 3);

  k.w.partMaterials[start + 1].baseColor = float3(0.9f, 0.9f, 0.1f);
  c = k.next("a new color on one part");
  CHECK(c.objectsWritten == 1 && c.bytesUploaded == kSlot && c.bundlesEncoded == 0);
  k.house().material.baseColor = float3(0.1f, 0.1f, 0.1f);
  c = k.next("a new color of the whole object, which its parts don't show");
  CHECK(c.objectsWritten == 0 && c.bundlesEncoded == 0);

  const int first = k.cache.slotOf(kHouse), last = k.cache.slotOf(kHouse, 2);
  CHECK(first >= 0 && last >= 0 && first != last && k.cache.slotOf(kHouse, 3) == -1);
  k.house().world = Mat4d::translation(double3(0.05, 0.0, 0.0));
  c = k.next("moved");
  CHECK(c.objectsWritten == 3 && c.bundlesEncoded == 0);

  /* The border between two parts moves by two triangles. The mesh keeps its size and its place in the buffers, so only
   * the parts' own ranges tell the lists. */
  const uint64_t generation = k.cache.mesh(kHouseMesh)->generation;
  RenderMesh &m = k.w.meshes[1];
  m.parts[0].indexCount -= 6;
  m.parts[1].firstIndex -= 6;
  m.parts[1].indexCount += 6;
  m.version++;
  c = k.next("a border moved");
  CHECK(k.cache.mesh(kHouseMesh)->generation == generation);
  CHECK(c.objectsWritten == 0 && c.bundlesEncoded == 4); /* both parts' lists, in the prepass and the main pass */

  /* The middle part loses its triangles to the first, and gets them back. */
  const MeshPart before[2] = {m.parts[0], m.parts[1]};
  m.parts[0].indexCount += m.parts[1].indexCount;
  m.parts[1] = {m.parts[0].indexCount, 0};
  m.version++;
  c = k.next("a part without triangles");
  CHECK(k.cache.slotOf(kHouse, 1) == -1 && c.objectsDrawn == 2 && c.lists == 3);
  m.parts[0] = before[0];
  m.parts[1] = before[1];
  m.version++;
  c = k.next("and with them again");
  CHECK(k.cache.slotOf(kHouse, 1) >= 0 && c.objectsWritten <= 1);

  /* The first part is empty: it keeps the slot that the shadow maps draw with. */
  m.parts[0].indexCount = 0;
  m.parts[1] = {0, before[1].firstIndex + before[1].indexCount};
  m.version++;
  k.next("an empty first part");
  CHECK(k.cache.slotOf(kHouse) == first);
  m.parts[0] = before[0];
  m.parts[1] = before[1];
  m.version++;
  k.next("as it was");

  k.house().visible = false;
  c = k.next("hidden");
  CHECK(c.objectsWritten == 0 && c.objectsDrawn == 1 && k.cache.slotOf(kHouse, 2) == last);
  k.house().visible = true;
  c = k.next("shown");
  CHECK(c.objectsWritten == 0 && c.objectsDrawn == 2);

  k.house().partMaterials = -1;
  c = k.next("in one material");
  CHECK(c.objectsWritten == 1 && c.objectsDrawn == 2 && k.cache.slotOf(kHouse) == first && k.cache.slotOf(kHouse, 2) == -1);
  k.house().partMaterials = start;
  c = k.next("in three again");
  CHECK(c.objectsWritten <= 3 && k.cache.slotOf(kHouse) == first);

  /* A copy in one of the first one's materials: parts and whole objects in one list, counted once each. */
  RenderObject copy = k.house();
  copy.id = 9;
  copy.partMaterials = -1;
  copy.material = k.w.partMaterials[start + 1];
  copy.world = Mat4d::translation(double3(0.0, 1.4, 0.0)) * Mat4d::scaling(double3(-1, 1, 1));
  k.w.objects.append(copy);
  c = k.next("a mirrored copy in one material");
  CHECK(c.objectsDrawn == 3 && c.objectsWritten == 1);
  k.w.objects.remove_at(1);
  c = k.next("the first one gone");
  CHECK(c.objectsDrawn == 2 && k.cache.slotOf(kHouse) == -1 && k.cache.slotOf(kHouse, 2) == -1);
}

void testRandom(Renderer &r, uint32_t seed)
{
  std::mt19937 random(seed);
  auto below = [&](int n) { return int(random() % uint32_t(n)); };
  const RenderMaterial palette[] = {fixedThree()[0], fixedThree()[1], fixedThree()[2], mixedThree()[0], mixedThree()[2],
                                    material(kRed, float3(0.8f, 0.2f, 0.1f), 0.0f, 0.4f)};
  auto divide = [&](RenderMesh &m) {
    const uint32_t triangles = m.triangleCount();
    m.parts.clear();
    uint32_t at = 0;
    const int count = 1 + below(6);
    for (int i = 0; i < count; i++) {
      const uint32_t end = i + 1 == count ? triangles : std::min(triangles, at + uint32_t(below(20)));
      m.parts.append({at * 3, (end - at) * 3});
      at = end;
    }
    m.version++;
  };
  RenderWorld w = partWorld();
  for (int i = 0; i < 3; i++) {
    w.meshes.append(joined(threeBoxes(), kHouseMesh + uint64_t(i)));
    divide(w.meshes.last());
  }
  /* Every object's part materials are made anew each step, in an order of its own. */
  std::vector<std::vector<RenderMaterial>> given;
  for (int i = 0; i < 5; i++) {
    given.push_back({palette[below(6)]});
  }
  for (int i = 0; i < 5; i++) {
    w.objects.append(rtest::object(uint32_t(2 + i), kHouseMesh + uint64_t(i % 3),
                                   Mat4d::translation(double3(-0.8 + 0.4 * i, -1.5 + 0.7 * i, 0.1 * i)),
                                   float3(0.6f, 0.6f, 0.6f), 0.0f, 0.5f));
  }
  auto store = [&]() {
    w.partMaterials.clear();
    for (int i = 4; i >= 0; i--) {
      RenderObject &o = w.objects[i + 1];
      std::vector<RenderMaterial> &mine = given[size_t(i)];
      o.partMaterials = -1;
      const int parts = int(w.findMesh(o.mesh)->parts.size());
      if (mine.empty() || parts == 0) {
        continue;
      }
      while (int(mine.size()) < parts) {
        mine.push_back(palette[below(6)]);
      }
      o.partMaterials = int32_t(w.partMaterials.size());
      for (int k = 0; k < parts; k++) {
        w.partMaterials.append(mine[size_t(k)]);
      }
    }
  };
  store();
  Kept k(r, w);
  for (int step = 0; step < 24 && k.ok && failures == 0; step++) {
    std::string what = "step " + std::to_string(step) + ":";
    for (int n = 1 + below(3); n > 0; n--) {
      const int i = below(5), which = below(7);
      RenderObject &o = w.objects[i + 1];
      switch (which) {
        case 0:
        case 1: divide(w.meshes[1 + below(3)]); break;
        case 2: given[size_t(i)].assign(1, palette[below(6)]); break;
        case 3:
          /* Back to one material, but not for long. */
          if (given[size_t(i)].empty() || below(2) == 0) {
            given[size_t(i)].assign(1, palette[below(6)]);
          }
          else {
            given[size_t(i)].clear();
          }
          break;
        case 4: o.visible = !o.visible || below(3) > 0; break;
        case 5: o.world = o.world * Mat4d::scaling(double3(-1, 1, 1)); break;
        default:
          o.material = palette[below(6)];
          if (!given[size_t(i)].empty()) {
            given[size_t(i)][0] = palette[below(6)];
          }
      }
      what += " " + std::to_string(which);
    }
    store();
    k.w = w;
    const FrameCounts c = k.next(what.c_str());
    uint32_t visible = 0;
    for (const RenderObject &o : w.objects) {
      visible += o.visible ? 1 : 0;
    }
    CHECK(c.objectsDrawn == visible || c.listsCulled > 0);
  }
}

/* @p w cut and drawn; its world is put back. */
bool drawCut(Renderer &r, RenderWorld w, const RenderCutSettings &cs, FrameOutputs *out)
{
  SceneCut cut;
  const uint32_t objects = uint32_t(w.objects.size());
  const bool ok = checkOk(cut.apply(cs, &w), "cutting") && checkOk(w.validate(), "the cut world") &&
                  drawNew(r, w, partSettings(), out);
  cut.restore(&w);
  CHECK(w.objects.size() == objects && w.validate().ok());
  return ok;
}

struct CutDifference {
  int cutPixels = 0; /* in both */
  int other = 0;     /* one shows a cut face and the other doesn't */
  int kept = 0;      /* pixels of the kept part with another depth, normal or color */
  int face = 0;      /* pixels inside cut faces with another color, by more than a rounding */
  double depth = 0.0; /* the largest difference of a cut face's depth */
};

/* Whether the pixel and the 8 around it show a cut face: one at its edge has some of what is beside it. */
bool insideCut(const FrameOutputs &out, uint32_t x, uint32_t y)
{
  bool all = x > 0 && y > 0 && x + 1 < kFrame && y + 1 < kFrame;
  for (uint32_t i = 0; all && i < 9; i++) {
    all = (idAt(out, x + i % 3 - 1, y + i / 3 - 1) & kCutFaceBit) != 0;
  }
  return all;
}

CutDifference compareCut(const FrameOutputs &a, const FrameOutputs &b, bool colors)
{
  CutDifference d;
  for (uint32_t y = 0; y < kFrame; y++) {
    for (uint32_t x = 0; x < kFrame; x++) {
      const bool cutA = (idAt(a, x, y) & kCutFaceBit) != 0, cutB = (idAt(b, x, y) & kCutFaceBit) != 0;
      if (cutA != cutB) {
        d.other++;
        continue;
      }
      const size_t i = size_t(y) * kFrame + x;
      const auto same = [i](const gpu::Readback &p, const gpu::Readback &q, size_t bytes) {
        return memcmp(p.data.data() + i * bytes, q.data.data() + i * bytes, bytes) == 0;
      };
      if (!cutA) {
        d.kept += !same(a.depth, b.depth, 4) || !same(a.normal, b.normal, 8) ||
                  (colors && !same(a.toneMapped, b.toneMapped, 8));
        continue;
      }
      d.cutPixels++;
      float za, zb;
      memcpy(&za, a.depth.data.data() + i * 4, 4);
      memcpy(&zb, b.depth.data.data() + i * 4, 4);
      d.depth = std::fmax(d.depth, std::fabs(double(za) - double(zb)));
      if (!insideCut(a, x, y)) {
        continue;
      }
      double most = 0.0;
      for (int c = 0; c < 3; c++) {
        most = std::fmax(most, std::fabs(rtest::halfAt(a.toneMapped, x, y, c) - rtest::halfAt(b.toneMapped, x, y, c)));
      }
      d.face += most > 0.004;
    }
  }
  return d;
}

void testCut(Renderer &r)
{
  struct Case {
    const char *name;
    double3 point, normal;
    bool faces;
  };
  /* The boxes reach from 0.05 up to 0.45, 1.05 and 1.65; the second from x = -0.5 to 0.5. */
  const Case boxes[] = {{"through all three parts", double3(0, 0, 0.3), double3(0, 0, 1), true},
                        {"through one, the others whole or gone", double3(0.1, 0, 0), double3(1, 0, 0), true},
                        {"along a side of one", double3(0.5, 0, 0), double3(1, 0, 0), true}};
  RenderCutSettings cs;
  cs.on = true;
  for (const Case &c : boxes) {
    cs.point = c.point;
    cs.normal = c.normal;
    cs.colorFrom = "settings";
    const RenderWorld one = boxesWorld(mixedThree(), Mat4d(), true), three = boxesWorld(mixedThree(), Mat4d(), false);
    FrameOutputs a, b;
    if (!drawCut(r, one, cs, &a) || !drawCut(r, three, cs, &b)) {
      return;
    }
    const CutDifference d = compareCut(a, b, true);
    printf("boxes, %s: %d pixels of cut faces; %d kept pixels differ, %d cut or not, %d in color, depth %g\n", c.name,
           d.cutPixels, d.kept, d.other, d.face, d.depth);
    CHECK(d.kept == 0 && d.other == 0 && d.face == 0 && d.depth < 1e-5);
    CHECK((d.cutPixels > 0) == c.faces);
  }

  /* One post in three bands, whose borders are at z = 0.6 and 1.0: against the same post in one material. */
  std::vector<RenderMesh> pieces;
  RenderMesh post = placed(testing::makeBox(1, float3(0.5f, 0.4f, 0.2f)), 1, float3(0.0f, 0.0f, 0.4f), 0);
  RenderMesh middle = placed(testing::makeBox(1, float3(0.5f, 0.4f, 0.2f)), 1, float3(0.0f, 0.0f, 0.8f), 6);
  RenderMesh top = placed(testing::makeBox(1, float3(0.5f, 0.4f, 0.2f)), 1, float3(0.0f, 0.0f, 1.2f), 12);
  auto dropSide = [](RenderMesh &m, float z) {
    /* Takes out the lid or the floor: the triangles whose normal points along z that way. */
    litestl::util::Vector<uint32_t> left;
    for (int t = 0; t < int(m.indices.size()); t += 3) {
      if (m.normal(m.indices[t])[2] * z <= 0.5f) {
        for (int k = 0; k < 3; k++) {
          left.append(m.indices[t + k]);
        }
      }
    }
    m.indices = left;
  };
  dropSide(post, 1.0f);
  dropSide(middle, 1.0f);
  dropSide(middle, -1.0f);
  dropSide(top, -1.0f);
  /* The bands' borders have to be the same floats for the post to be closed. */
  for (RenderMesh *m : {&post, &middle, &top}) {
    for (int v = 2; v < int(m->positions.size()); v += 3) {
      for (float z : {0.6f, 1.0f}) {
        m->positions[v] = std::fabs(m->positions[v] - z) < 1e-3f ? z : m->positions[v];
      }
    }
    m->computeBounds();
    pieces.push_back(*m);
  }
  RenderWorld parted = partWorld();
  parted.meshes.append(joined(pieces, kHouseMesh));
  RenderObject o = rtest::object(kHouse, kHouseMesh, Mat4d::rotation(double3(0, 0, 1), 0.4), float3(), 0, 0);
  giveParts(&parted, &o, fixedThree());
  o.material = fixedThree()[1]; /* another than the first and the last, so a mistake shows */
  parted.objects.append(o);
  RenderWorld plain = parted;
  plain.objects[1].partMaterials = -1;
  const Case post3[] = {{"a cut through the middle band", double3(0, 0, 0.8), double3(0, 0, 1), true},
                        {"along the border of two bands", double3(0, 0, 0.6), double3(0, 0, 1), true},
                        {"down through all three", double3(0, 0, 0), double3(0.3, -1, 0), true}};
  for (const Case &c : post3) {
    cs.point = c.point;
    cs.normal = c.normal;
    cs.colorFrom = "object";
    FrameOutputs a, b;
    if (!drawCut(r, parted, cs, &a) || !drawCut(r, plain, cs, &b)) {
      return;
    }
    const CutDifference d = compareCut(a, b, false);
    printf("a post, %s: %d pixels of cut faces; %d kept pixels differ, %d cut or not, %d in color, depth %g\n", c.name,
           d.cutPixels, d.kept, d.other, d.face, d.depth);
    CHECK(d.kept == 0 && d.other == 0 && d.face == 0 && d.depth == 0.0 && d.cutPixels > 300);
    CHECK(differing(a, b, kDepth | kNormals | kIds | kFaces | kSunMap).empty() && !differing(a, b, kColors).empty());
  }
}

/* A picture for people: the boxes and a ball in three materials, whole above and cut below. */
void drawPicture(Renderer &r, const char *path)
{
  RenderWorld w = boxesWorld(mixedThree(), Mat4d::translation(double3(-1.1, 0, 0)), true);
  RenderMesh ball = placed(testing::makeUvSphere(1, 0.9f, 96, 48), 20, float3(0, 0, 0), 0);
  ball.faces.clear();
  const uint32_t n = uint32_t(ball.indices.size()), a = n / 9 * 3, b = n / 9 * 6;
  ball.parts.append({0, a});
  ball.parts.append({a, b - a});
  ball.parts.append({b, n - b});
  w.meshes.append(ball);
  RenderObject o = rtest::object(3, 20, Mat4d::translation(double3(1.5, 0.2, 0.9)) *
                                            Mat4d::rotation(double3(1, 0, 0), 0.5), float3(), 0, 0);
  giveParts(&w, &o, fixedThree());
  w.objects.append(o);
  FrameSettings s;
  s.width = 1200;
  s.height = 640;
  s.accumulate = 16;
  s.ao.on = true;
  RenderCutSettings cs;
  cs.on = true;
  cs.point = double3(0, -0.05, 0);
  cs.normal = double3(0, -1, 0);
  cs.colorFrom = "object";
  FrameOutputs whole, sliced;
  SceneCut cut;
  if (!drawNew(r, w, s, &whole) || !checkOk(cut.apply(cs, &w), "cutting") || !drawNew(r, w, s, &sliced)) {
    return;
  }
  cut.restore(&w);
  rtest::writePpm((std::string(path) + "_whole.ppm").c_str(), whole.display);
  rtest::writePpm((std::string(path) + "_cut.ppm").c_str(), sliced.display);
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
    if (which == "pictures") {
      testPictures(r);
    }
    else if (which == "rotated") {
      testRotated(r);
    }
    else if (which == "rules") {
      testRules(r);
    }
    else if (which == "random") {
      testRandom(r, argc > 3 ? uint32_t(atoi(argv[3])) : 1); /* another seed, by hand */
    }
    else if (which == "cut") {
      testCut(r);
    }
    else if (which == "draw" && argc > 3) {
      drawPicture(r, argv[3]);
    }
    else {
      printf("usage: forgedcc_parts_tests pictures|rotated|rules|random|cut|draw [warp|hardware] [seed or file]\n");
      return 1;
    }
  }
  checkOk(dev.takeErrors(), "uncaptured errors");
  printf(failures ? "%d failed\n" : "passed\n", failures);
  return failures ? 1 : 0;
}
