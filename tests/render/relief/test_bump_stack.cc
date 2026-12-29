/* The Bump node with other nodes: relief on relief, odd normals and heights, the notes and warnings, and what the compiler
 * writes for many nodes and images behind one Height. */
#include "bump_bench.h"
#include "cases.h"

#include <chrono>

namespace {

int countOf(const char *text, const char *what)
{
  int n = 0;
  for (const char *at = strstr(text, what); at != nullptr; at = strstr(at + 1, what)) {
    n++;
  }
  return n;
}

/* Object Position's Dot Product with @p k, as heights: a slope that is the same all over a face. */
NodeId rampNode(Bench &b, NodeId geometry, const double3 &k)
{
  const NodeId n = b.add(renderkit::kShaderVectorMathNode);
  b.set(n, "operation", PropValue::ofEnum(5));
  b.literal(n, "b", PropValue::ofVec3(k[0], k[1], k[2]));
  b.link(geometry, "objectPosition", n, "a");
  return n;
}

/* A normal's slope and the bump's add up, whether the normal is a Normal Map's or another Bump's. One without a length is
 * the surface's own. */
void testStack(Bench &b)
{
  if (!startImages(b, "relief_stack")) {
    return;
  }
  const NodeId bump = showBump(b, 1.0), geometry = b.add(renderkit::kShaderGeometryNode);
  const double3 k(0.2, -0.25, 0.3), k2(-0.1, 0.3, 0.2);
  b.link(rampNode(b, geometry, k), "value", bump, "height");
  const auto one = [&](const Hit &h) { return onSurface(h, k); };
  const auto judged = [&](const char *what, double limit, const std::function<double3(const Hit &)> &exact) {
    for (size_t i : {size_t(0), size_t(7), size_t(9)}) {
      b.placement = centred(lies()[i].m);
      Linear img;
      if (b.frame(0.0, &img)) {
        judge(against(b, img, exact), what, limit);
      }
    }
  };
  const NodeId constant = b.add(renderkit::kShaderVectorMathNode);
  b.set(constant, "operation", PropValue::ofEnum(0));
  b.link(constant, "vector", bump, "normal");
  judged("a Normal of length 0", 0.01, one);
  b.link(geometry, "normal", bump, "normal");
  judged("the own Normal", 0.01, one);

  const NodeId second = b.add(renderkit::kShaderBumpNode);
  b.literal(second, "distance", PropValue::ofFloat(0.5));
  b.link(rampNode(b, geometry, k2), "value", second, "height");
  b.link(second, "normal", bump, "normal");
  judged("a Bump on a Bump", 0.01, [&](const Hit &h) { return onSurface(h, k + k2 * 0.5); });
  CHECK(countOf(b.world.shaders[0].source.c_str(), "movesOf") == 1);

  /* A map that leans one way all over: 0.6 of its height along u, -0.8 along v at Strength 0.5. */
  std::vector<uint8_t> px;
  for (int i = 0; i < 16; i++) {
    px.insert(px.end(), {uint8_t(178), uint8_t(76), uint8_t(212)});
  }
  writePng(b, "lean.png", 4, 4, 3, px, false);
  const NodeId map = b.add(renderkit::kShaderNormalMapNode);
  b.link(heightImage(b, "lean.png", "Lean"), "color", map, "color");
  b.link(map, "normal", bump, "normal");
  relief::Map want;
  want.image.width = want.image.height = 1;
  want.image.texels = {{178 / 255.0f, 76 / 255.0f, 212 / 255.0f, 1.0f}};
  want.closest = false;
  judged("a Bump on a Normal Map", 0.02, [&](const Hit &h) {
    bool edge = false;
    return one(h) + slopeOf(h.normal, relief::boxNormal(want, h, &edge));
  });
}

/* Whatever is linked, every pixel is finite, drawn and lit. */
void testFinite(Bench &b)
{
  if (!startImages(b, "relief_finite")) {
    return;
  }
  b.lit = true;
  b.placed = true;
  b.literal(b.principled, "baseColor", PropValue::ofVec3(0.7, 0.4, 0.2));
  b.literal(b.principled, "emissionStrength", PropValue::ofFloat(0.0));
  const NodeId bump = b.add(renderkit::kShaderBumpNode), geometry = b.add(renderkit::kShaderGeometryNode);
  const NodeId ramp = rampNode(b, geometry, double3(0.3, 0.2, 0.1)), power = b.add(renderkit::kShaderMathNode);
  b.link(bump, "normal", b.principled, "normal");
  b.link(ramp, "value", power, "a");
  b.set(power, "operation", PropValue::ofEnum(4));
  const NodeId constant = b.add(renderkit::kShaderVectorMathNode);
  b.set(constant, "operation", PropValue::ofEnum(0));
  b.link(constant, "vector", bump, "normal");
  struct Odd {
    const char *what;
    double exponent, distance;
    double3 normal;
  };
  const Odd odd[] = {{"plain", 1.0, 0.3, double3(0, 0, 1)},           {"no Distance", 1.0, 0.0, double3(0, 0, 1)},
                     {"a Normal into the surface", 1.0, 0.3, double3(0, 0, -1)}, {"a Normal along it", 1.0, 0.3, double3(1, 0, 0)},
                     {"a Normal of length 0", 1.0, 0.3, double3(0, 0, 0)},       {"a huge Normal", 1.0, 0.3, double3(1e30, 0, 1e30)},
                     {"a huge Distance", 1.0, 1e30, double3(0, 0, 1)},           {"heights without end", -1e6, 1.0, double3(0, 0, 1)},
                     {"huge heights", -60.0, 1e10, double3(0, 0, 1)}};
  for (const Odd &o : odd) {
    b.literal(power, "b", PropValue::ofFloat(o.exponent));
    b.link(power, "value", bump, "height");
    b.literal(bump, "distance", PropValue::ofFloat(o.distance));
    b.literal(constant, "a", PropValue::ofVec3(o.normal[0], o.normal[1], o.normal[2]));
    for (size_t i : {size_t(0), size_t(9)}) {
      /* The second lie is seen from its edge too: a face that is only just turned to the camera. */
      b.placement = i == 0 ? centred(Mat4d()) : centred(Mat4d::rotation(double3(1, 0, 0), 1.5705));
      Linear img;
      if (!b.frame(0.0, &img)) {
        return;
      }
      int bad = 0;
      for (float v : img.rgb) {
        bad += std::isfinite(v) && v >= 0.0f ? 0 : 1;
      }
      printf("%s: %d values that aren't finite\n", o.what, bad);
      CHECK(bad == 0);
    }
  }
}

/* What the user is told, and when. */
void testNotes(Bench &b)
{
  if (!startImages(b, "relief_bump_notes")) {
    return;
  }
  writePng(b, "grey.png", 2, 2, 4, {10, 20, 30, 40, 50, 60, 70, 80, 90, 100, 110, 120, 130, 140, 150, 160}, true);
  const NodeId bump = showBump(b, 0.1), image = b.add(renderkit::kShaderImageTextureNode), noise = b.add(renderkit::kShaderNoiseNode);
  setImage(b, image, openImage(b, "grey.png", "Photo"));
  Linear img;
  const auto warns = [&](int count, const char *text) {
    b.allowed = {text};
    CHECK(b.frame(0.0, &img) && int(b.extracted.warnings.size()) == count);
  };
  const char *flat = "Height is the same all over the surface, so it changes nothing", *srgb = "'Photo' is open as srgb";
  warns(1, flat); /* nothing is linked */
  b.link(b.add(renderkit::kShaderValueNode), "value", bump, "height");
  warns(1, flat);
  b.link(noise, "factor", bump, "height");
  warns(0, "nothing");
  CHECK(strstr(b.world.shaders[0].source.c_str(), "import bump;") != nullptr);
  b.link(image, "color", bump, "height");
  warns(1, srgb);
  b.literal(bump, "strength", PropValue::ofFloat(0.5));
  warns(1, srgb);
  CHECK(b.extracted.networksRefilled == 1);
  /* Alpha is a number in a photo too, so the image may give a color elsewhere. */
  b.link(image, "alpha", bump, "height");
  warns(0, "nothing");
  /* An image that bends another's place is read as numbers as well. */
  const NodeId other = b.add(renderkit::kShaderImageTextureNode);
  setImage(b, other, openImage(b, "grey.png", "Heights", "data"));
  b.link(image, "color", other, "vector");
  b.link(other, "color", bump, "height");
  warns(1, srgb);

  /* A Bump behind another's Height, and a Geometry's Normal, don't change with the place. */
  const NodeId upper = b.add(renderkit::kShaderBumpNode);
  b.link(noise, "factor", bump, "height");
  b.link(bump, "normal", upper, "height");
  b.link(upper, "normal", b.principled, "normal");
  warns(1, flat);
  b.link(b.add(renderkit::kShaderGeometryNode), "normal", upper, "height");
  warns(1, flat);
}

/* The text grows by four copies of what is behind Height and no more, and an image keeps its one binding. */
void testGrowth(Bench &b)
{
  if (!startImages(b, "relief_growth")) {
    return;
  }
  writePng(b, "grey.png", 2, 2, 1, {30, 90, 150, 210}, false);
  const BlockHandle grey = openImage(b, "grey.png", "Grey", "data");
  const NodeId bump = showBump(b, 0.05);
  NodeId last = b.add(renderkit::kShaderNoiseNode);
  const char *out = "factor";
  Linear img;
  int images = 0, before = 0;
  for (int count : {0, 1, 2, render::network::kMaxImages}) {
    const int added = count - images;
    for (; images < count; images++) {
      const NodeId image = b.add(renderkit::kShaderImageTextureNode), sum = b.add(renderkit::kShaderMathNode);
      setImage(b, image, grey);
      b.link(last, out, sum, "a");
      b.link(image, "color", sum, "b");
      last = sum;
      out = "value";
    }
    b.link(last, out, bump, "height");
    const auto start = std::chrono::steady_clock::now();
    if (!b.frame(0.0, &img)) {
      return;
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    const char *text = b.world.shaders[0].source.c_str();
    const int lines = countOf(text, "\n");
    printf("%d images behind Height: %d lines, %d characters, the frame with its compile %.0f ms\n", images, lines, int(strlen(text)), ms);
    CHECK(int(b.world.shaders[0].images.size()) == images && countOf(text, "imageBoxBeside(") == 4 * images);
    CHECK(countOf(text, "noiseTexture(") == 5);
    /* 6 lines for the image, 1 for Math and 1 for the texels; then 4 and 1 for each of the four places. */
    CHECK(images < 2 || lines - before == added * (8 + 4 * 5));
    before = lines;
  }
}

} // namespace

int runBumpStackCase(const char *which, bool hardware)
{
  struct Case {
    const char *name;
    void (*fn)(Bench &);
  };
  const Case cases[] = {{"stack", testStack}, {"finite", testFinite}, {"bump_notes", testNotes}, {"growth", testGrowth}};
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
