/* The Normal Map node on the GPU against relief_reference.cc: the cases of forgedcc_relief_tests that read an image. The
 * normal is drawn as an emission, 0.5 + 0.5 n, on the box seen from above. */
#include "cases.h"
#include "relief_bench.h"

#include "../uv_layouts.h"

namespace {

/* Closest texels are exact but for rounding, and the readback has 11 bits. */
constexpr double kNear = 3e-3, kFiltered = 2e-2;

struct Nodes {
  NodeId image, map, place, shown;
  relief::Map want;
};

/* Geometry's own place × a scale → Image Texture → Normal Map → the emission. */
bool makeNodes(Bench &b, const char *test, Nodes *n)
{
  if (!startImages(b, test)) {
    return false;
  }
  n->want.image = writePng(b, "lean.png", 4, 4, 3, leaningPixels(), false);
  n->image = b.add(renderkit::kShaderImageTextureNode);
  setImage(b, n->image, openImage(b, "lean.png", "Lean", "data"));
  b.set(n->image, "interpolation", PropValue::ofEnum(1));
  n->place = b.add(renderkit::kShaderVectorMathNode);
  b.set(n->place, "operation", PropValue::ofEnum(4));
  b.literal(n->place, "scale", PropValue::ofFloat(1.0));
  b.link(b.add(renderkit::kShaderGeometryNode), "objectPosition", n->place, "a");
  b.link(n->place, "vector", n->image, "vector");
  n->map = b.add(renderkit::kShaderNormalMapNode);
  b.link(n->image, "color", n->map, "color");
  const NodeId half = b.add(renderkit::kShaderVectorMathNode);
  b.set(half, "operation", PropValue::ofEnum(4));
  b.literal(half, "scale", PropValue::ofFloat(0.5));
  b.link(n->map, "normal", half, "a");
  n->shown = b.add(renderkit::kShaderVectorMathNode);
  b.set(n->shown, "operation", PropValue::ofEnum(0));
  b.literal(n->shown, "b", PropValue::ofVec3(0.5, 0.5, 0.5));
  b.link(half, "vector", n->shown, "a");
  b.link(n->shown, "vector", b.principled, "emission");
  b.placed = true;
  b.placement = centred(Mat4d());
  return true;
}

using Expected = std::function<double3(const Hit &, bool *edge)>;

/* The frame's normals against @p expected. */
void shows(Bench &b, const Expected &expected, const char *what, double tolerance = kNear)
{
  Linear img;
  if (!b.frame(0.0, &img)) {
    return;
  }
  int count = 0;
  double moved = 0.0;
  compare(img, 0.0, [&](V3 w) {
    const Hit h = relief::lookDown(b.placement, w.x, w.y);
    bool edge = !h.ok || h.edge < 0.06;
    const double3 n = edge ? double3(0, 0, 0) : expected(h, &edge);
    if (edge) {
      return V3{NAN, 0.0f, 0.0f};
    }
    count++;
    moved = std::max(moved, 1.0 - n.dot(h.normal));
    return V3{float(0.5 + 0.5 * n[0]), float(0.5 + 0.5 * n[1]), float(0.5 + 0.5 * n[2])};
  }, what, tolerance);
  printf("  %d pixels, the normal turned by up to %.0f degrees\n", count, std::acos(1.0 - moved) * 57.29578);
  CHECK(count > 300);
}

/* Every lie of the box, then conventions, strengths, a linear filter and Clip on a slanted one. */
void testBox(Bench &b)
{
  Nodes n;
  if (!makeNodes(b, "relief_box", &n)) {
    return;
  }
  const Expected box = [&](const Hit &h, bool *edge) { return relief::boxNormal(n.want, h, edge); };
  for (const Lie &lie : lies()) {
    b.placement = centred(lie.m);
    shows(b, box, lie.what);
  }
  b.set(n.map, "convention", PropValue::ofEnum(1));
  n.want.directx = true;
  shows(b, box, "DirectX");
  b.set(n.map, "convention", PropValue::ofEnum(0));
  n.want.directx = false;
  for (double strength : {0.0, 0.4, 3.0}) {
    b.literal(n.map, "strength", PropValue::ofFloat(strength));
    n.want.strength = strength;
    char what[32];
    snprintf(what, sizeof(what), "strength %g", strength);
    shows(b, box, what);
  }
  b.literal(n.map, "strength", PropValue::ofFloat(1.0));
  n.want.strength = 1.0;
  b.set(n.image, "interpolation", PropValue::ofEnum(0));
  n.want.closest = false;
  shows(b, box, "linear", kFiltered);
  b.set(n.image, "interpolation", PropValue::ofEnum(1));
  n.want.closest = true;
  b.set(n.image, "extension", PropValue::ofEnum(2));
  n.want.extension = 2;
  b.literal(n.place, "scale", PropValue::ofFloat(0.75));
  n.want.scale = 0.75;
  shows(b, box, "Clip leaves what is outside as it is");
  b.samples = 4;
  shows(b, box, "Clip, 4 samples");
}

/* Sides blended by a Normal that isn't the surface's: each leans by its share. */
void testBlend(Bench &b)
{
  Nodes n;
  if (!makeNodes(b, "relief_blend", &n)) {
    return;
  }
  const NodeId rgb = b.add(renderkit::kShaderRgbNode);
  b.set(rgb, "color", PropValue::ofVec3(0.6, 0.3, 0.75));
  b.link(rgb, "color", n.image, "normal");
  n.want.facing = {0.6f, 0.3f, 0.75f};
  /* A face is then not on the line between two texels of the sides it stands across. */
  b.literal(n.place, "scale", PropValue::ofFloat(0.9));
  n.want.scale = 0.9;
  for (double blend : {0.0, 0.5, 1.0}) {
    b.set(n.image, "blend", PropValue::ofFloat(blend));
    n.want.blend = blend;
    for (int i : {0, 9, 10}) {
      b.placement = centred(lies()[size_t(i)].m);
      char what[64];
      snprintf(what, sizeof(what), "blend %g, %s", blend, lies()[size_t(i)].what);
      shows(b, [&](const Hit &h, bool *edge) { return relief::boxNormal(n.want, h, edge); }, what);
    }
  }
}

/* UVs that are upright, mirrored, and neither square nor even; then UVs that are the same all over. */
void testFlat(Bench &b)
{
  Nodes n;
  if (!makeNodes(b, "relief_flat", &n)) {
    return;
  }
  struct Uvs {
    const char *name;
    double3 u, v;
    double u0, v0;
  };
  const Uvs sets[] = {{"Upright", double3(0.4, 0.05, 0.1), double3(-0.05, 0.4, 0.15), 0.05, 0.1},
                      {"Mirrored", double3(-0.4, 0.1, -0.15), double3(0.05, 0.3, 0.2), 0.95, 0.1},
                      {"Skewed", double3(0.3, 0.2, 0.1), double3(0.1, 0.45, -0.1), 0.0, 0.2},
                      {"Same", double3(0, 0, 0), double3(0, 0, 0), 0.3, 0.6}};
  uvtest::Block &box = *uvtest::blockNamed(b.host, "box");
  for (const Uvs &s : sets) {
    CHECK(uvtest::writeLayout(box, s.name, uvtest::byPosition([s](double x, double y, double z) {
      const double3 p(x, y, z);
      return uvtest::float2(float(s.u0 + s.u.dot(p)), float(s.v0 + s.v.dot(p)));
    })));
  }
  const NodeId uv = b.add(renderkit::kShaderUvMapNode);
  b.set(n.image, "projection", PropValue::ofEnum(1));
  b.link(uv, "uv", n.image, "vector");
  for (const Uvs &s : sets) {
    b.set(uv, "set", PropValue::ofString(s.name));
    const bool same = s.u[0] == 0.0;
    for (int i : {0, 7, 9, 10}) {
      b.placement = centred(lies()[size_t(i)].m);
      char what[80];
      snprintf(what, sizeof(what), "UVs %s, %s", s.name, lies()[size_t(i)].what);
      shows(b, [&](const Hit &h, bool *edge) {
        return same ? h.normal
                    : relief::flatNormal(n.want, h, float(s.u0 + s.u.dot(h.object)), float(s.v0 + s.v.dot(h.object)), s.u, s.v, edge);
      }, what);
    }
  }
}

/* Color through a Mix Color: the mixed color, along the first image's directions. An image in Factor is a mask. */
void testThrough(Bench &b)
{
  Nodes n;
  if (!makeNodes(b, "relief_through", &n)) {
    return;
  }
  std::vector<uint8_t> other = leaningPixels();
  for (size_t i = 0; i + 2 < other.size(); i += 3) {
    std::swap(other[i], other[i + 1]);
  }
  const nref::RefImage second = writePng(b, "other.png", 4, 4, 3, other, false);
  const NodeId image = b.add(renderkit::kShaderImageTextureNode), mix = b.add(renderkit::kShaderMixColorNode);
  setImage(b, image, openImage(b, "other.png", "Other", "data"));
  b.set(image, "interpolation", PropValue::ofEnum(1));
  b.link(n.place, "vector", image, "vector");
  b.literal(mix, "factor", PropValue::ofFloat(0.25));
  b.link(n.image, "color", mix, "a");
  b.link(image, "color", mix, "b");
  b.link(mix, "color", n.map, "color");
  for (size_t i = 0; i < 16; i++) {
    nref::V4 &t = n.want.image.texels[i];
    const nref::V4 &o = second.texels[i];
    t = {t.r * 0.75f + o.r * 0.25f, t.g * 0.75f + o.g * 0.25f, t.b * 0.75f + o.b * 0.25f, 1.0f};
  }
  const Expected box = [&](const Hit &h, bool *edge) { return relief::boxNormal(n.want, h, edge); };
  for (int i : {0, 3, 7, 9}) {
    b.placement = centred(lies()[size_t(i)].m);
    shows(b, box, lies()[size_t(i)].what);
  }
  /* A mask that projects otherwise: nothing to say. */
  const NodeId mask = b.add(renderkit::kShaderImageTextureNode);
  const std::vector<uint8_t> grey(3 * 4, 64); /* 0.251 */
  writePng(b, "mask.png", 2, 2, 3, grey, false);
  setImage(b, mask, openImage(b, "mask.png", "Mask", "data"));
  b.set(mask, "projection", PropValue::ofEnum(1));
  b.link(n.place, "vector", mask, "vector");
  b.link(mask, "color", mix, "factor");
  shows(b, box, "a mask in Factor", 6e-3);
  /* The second image otherwise than the first: a note, and still the first's directions. */
  b.set(image, "extension", PropValue::ofEnum(0));
  b.set(image, "projection", PropValue::ofEnum(1));
  b.allowed = {"It leans the surface by the directions of the first"};
  Linear img;
  CHECK(b.frame(0.0, &img) && b.extracted.warnings.size() == 1);
  /* It is a note of the values' too: after a change of only a value it is still there. */
  b.literal(n.map, "strength", PropValue::ofFloat(0.5));
  CHECK(b.frame(0.0, &img) && b.extracted.warnings.size() == 1 && b.extracted.networksRefilled == 1);
}

/* What leaves the surface as it is, each with its warning: no image behind Color, a node without one, a file that isn't
 * there; and an image open as srgb, which is still drawn. */
void testNotes(Bench &b)
{
  Nodes n;
  if (!makeNodes(b, "relief_notes", &n)) {
    return;
  }
  const Expected own = [](const Hit &h, bool *) { return h.normal; };
  b.placement = centred(lies()[9].m);
  Linear img;
  CHECK(b.frame(0.0, &img) && b.extracted.warnings.size() == 0);
  CHECK(strstr(b.world.shaders[0].source.c_str(), "import relief;") != nullptr);
  CHECK(strstr(b.world.shaders[0].source.c_str(), "bentTo") == nullptr);

  b.allowed = {"open as srgb"};
  checkOk(coredcc::invoke(b.host.context(), "render.image.open(path='lean.png' name='Wrong')").status(), "an srgb image");
  setImage(b, n.image, b.named(renderkit::kImageType, "Wrong"));
  CHECK(b.frame(0.0, &img) && b.extracted.warnings.size() == 1 && strstr(b.extracted.warnings[0].c_str(), "'Wrong'") != nullptr);

  b.allowed = {"couldn't be read"};
  setImage(b, n.image, openImage(b, "gone.png", "Gone", "data"));
  shows(b, own, "a file that isn't there");
  CHECK(b.extracted.warnings.size() == 1);

  b.allowed = {"has no image, so it gives magenta"};
  b.set(n.image, "image", PropValue::ofPointer(coredcc::StableRef()));
  shows(b, own, "a node without an image");
  CHECK(b.extracted.warnings.size() == 1);

  const NodeId rgb = b.add(renderkit::kShaderRgbNode);
  b.set(rgb, "color", PropValue::ofVec3(0.9, 0.2, 0.6));
  b.link(rgb, "color", n.map, "color");
  b.allowed = {"has no Image Texture node behind its Color, so it changes nothing"};
  shows(b, own, "no image behind Color");
  CHECK(b.extracted.warnings.size() == 1);

  /* A network without relief has the text it had. */
  b.allowed = {};
  checkOk(b.unlink(b.principled, "emission"), "nothing linked");
  CHECK(b.frame(0.0, &img) && strstr(b.world.shaders[0].source.c_str(), "import nodes;") != nullptr);
  CHECK(strstr(b.world.shaders[0].source.c_str(), "relief") == nullptr);
}

} // namespace

int runNormalMapCase(const char *which, bool hardware)
{
  struct Case {
    const char *name;
    void (*fn)(Bench &);
  };
  const Case cases[] = {{"box", testBox}, {"blend", testBlend}, {"flat", testFlat}, {"through", testThrough}, {"notes", testNotes}};
  for (const Case &c : cases) {
    if (strcmp(c.name, which) == 0) {
      failures = 0;
      const std::unique_ptr<Bench> b = std::make_unique<Bench>();
      if (b->start(hardware)) {
        c.fn(*b);
      }
      return failures;
    }
  }
  return -1;
}
