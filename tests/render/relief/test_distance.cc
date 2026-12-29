/* Relief that is smaller than a pixel makes a surface rougher (section 8 of docs/plans/2026-12-26-normal-and-height-maps.md):
 * the cases of forgedcc_relief_tests about what a normal map's mipmaps average away. */
#include "bump_bench.h"
#include "cases.h"

/* harness.h has it, whose CHECK is node_bench.h's too. */
namespace rtest {
bool readLut(render::Renderer &r, render::reference::Lut *lut);
}

namespace {

/* As test_light.cc's: the table of the split sum is filtered with 8 bits, and the radiance has 11. */
constexpr double kShade = 8e-3;
const double3 kEye(0.0, 0.0, 5.0);

/* Object Position × a scale → Image Texture → Normal Map → Principled. */
struct Nodes {
  NodeId place, image, map;
};

Nodes makeNodes(Bench &b)
{
  Nodes n;
  n.place = b.add(renderkit::kShaderVectorMathNode);
  b.set(n.place, "operation", PropValue::ofEnum(4));
  b.literal(n.place, "scale", PropValue::ofFloat(1.0));
  b.link(b.add(renderkit::kShaderGeometryNode), "objectPosition", n.place, "a");
  n.image = b.add(renderkit::kShaderImageTextureNode);
  b.link(n.place, "vector", n.image, "vector");
  n.map = b.add(renderkit::kShaderNormalMapNode);
  b.link(n.image, "color", n.map, "color");
  b.link(n.map, "normal", b.principled, "normal");
  b.placed = true;
  b.placement = centred(Mat4d());
  return n;
}

/* Puts a Mix Color that changes nothing between the image and the map, so nothing is known of what the image lost. */
NodeId unknown(Bench &b, const Nodes &n)
{
  const NodeId mix = b.add(renderkit::kShaderMixColorNode);
  b.literal(mix, "factor", PropValue::ofFloat(0.0));
  b.link(n.image, "color", mix, "a");
  b.link(mix, "color", n.map, "color");
  return mix;
}

/* ---- The rule, by an image of one color whose normal is short ---- */

/* @p roughness with the rule of section 8, at @p texels to a pixel. */
double rougher(double roughness, double length, double strength, double texels)
{
  const double share = std::min(std::max(std::log2(texels), 0.0), 1.0);
  const double lost = share * std::max(1.0 - length - 0.004, 0.0) / length * strength * strength;
  return std::pow(std::min(std::pow(roughness, 4.0) + 2.0 * lost, 1.0), 0.25);
}

/* An image that is the same all over has the same short normal in every mipmap, so only the texels to a pixel count. */
void testLost(Bench &b)
{
  render::reference::Lut lut;
  if (!startImages(b, "relief_lost") || !rtest::readLut(*b.renderer, &lut)) {
    CHECK(false);
    return;
  }
  const Nodes n = makeNodes(b);
  render::RenderMaterial m = paint(b, 1.0f, 0.3f);
  render::RenderLights lights;
  lights.environment.color = render::float3(0.3f, 0.4f, 0.5f);
  lights.sun.intensity = 3.0f;
  lights.sun.shadowed = false;
  lights.sun.direction = render::float3(-0.7f, -0.3f, -1.0f);
  /* The normal (0.2, 0.1, 0.92), 0.95 long. */
  constexpr uint8_t kShort[3] = {153, 140, 245};
  double length = 0.0;
  for (uint8_t c : kShort) {
    const double v = c / 255.0 * 2.0 - 1.0;
    length += v * v;
  }
  length = std::sqrt(length);
  relief::Map map;
  std::vector<std::pair<int, BlockHandle>> images;
  const auto show = [&](int size) {
    for (const auto &[have, image] : images) {
      if (have == size) {
        setImage(b, n.image, image);
        return;
      }
    }
    std::vector<uint8_t> px;
    for (int i = 0; i < size * size; i++) {
      px.insert(px.end(), kShort, kShort + 3);
    }
    const std::string file = "short" + std::to_string(size) + ".png";
    map.image = writePng(b, file.c_str(), size, size, 3, px, false);
    images.push_back({size, openImage(b, file.c_str(), file.c_str(), "data")});
    setImage(b, n.image, images.back().second);
  };
  const auto expect = [&](double roughness, const char *what) {
    Linear ignored;
    Light img;
    if (!b.frame(0.0, &ignored)) {
      return;
    }
    b.world.lights = lights;
    if (!shoot(b, plainFrame(), &img)) {
      return;
    }
    m.roughness = float(roughness);
    differs(b, img, [&](const Hit &h) {
      bool edge = false;
      return relief::lit(lights, lut, m, h, relief::usable(relief::boxNormal(map, h, &edge), h, kEye), kEye);
    }, what, kShade, 1e-2);
  };
  char what[96];
  /* A pixel is 1/24 of a unit, which an image covers once. */
  for (int size : {8, 24, 34, 48, 96}) {
    show(size);
    const double r = rougher(0.3, length, 1.0, size / 24.0);
    snprintf(what, sizeof(what), "%.2f texels to a pixel, roughness %.3f", size / 24.0, r);
    expect(r, what);
  }
  const double all = rougher(0.3, length, 1.0, 4.0);
  CHECK(all > 0.5);
  for (double strength : {0.5, 2.0, 0.0}) {
    b.literal(n.map, "strength", PropValue::ofFloat(strength));
    map.strength = strength;
    snprintf(what, sizeof(what), "strength %g", strength);
    expect(rougher(0.3, length, strength, 4.0), what);
  }
  b.literal(n.map, "strength", PropValue::ofFloat(1.0));
  map.strength = 1.0;
  b.set(n.image, "projection", PropValue::ofEnum(1));
  expect(all, "projected flat");
  b.set(n.image, "projection", PropValue::ofEnum(0));
  b.set(n.image, "blend", PropValue::ofFloat(1.0));
  map.blend = 1.0;
  b.placement = centred(lies()[9].m);
  expect(all, "slanted, three sides blended");
  b.set(n.image, "blend", PropValue::ofFloat(0.0));
  map.blend = 0.0;
  b.placement = centred(Mat4d());

  /* Through the Normals of two Bumps that add no relief. */
  const NodeId noise = b.add(renderkit::kShaderNoiseNode);
  const NodeId bumps[] = {b.add(renderkit::kShaderBumpNode), b.add(renderkit::kShaderBumpNode)};
  for (NodeId bump : bumps) {
    b.link(noise, "factor", bump, "height");
    b.literal(bump, "distance", PropValue::ofFloat(0.0));
  }
  b.link(n.map, "normal", bumps[0], "normal");
  b.link(bumps[0], "normal", bumps[1], "normal");
  b.link(bumps[1], "normal", b.principled, "normal");
  expect(all, "through two Bumps");

  /* What isn't known to be an average of normals changes nothing. */
  const NodeId math = b.add(renderkit::kShaderVectorMathNode);
  b.set(math, "operation", PropValue::ofEnum(4));
  b.literal(math, "scale", PropValue::ofFloat(1.0));
  b.link(n.map, "normal", math, "a");
  b.link(math, "vector", b.principled, "normal");
  expect(0.3, "Normal through Vector Math");
  b.link(n.map, "normal", b.principled, "normal");
  unknown(b, n);
  expect(0.3, "Color through Mix Color");
}

/* ---- A floor of small waves, near and far ---- */

/* The normals of waves in every direction, whose slopes are typically @p slope along each axis, with @p bits a channel. */
void writeWaves(Bench &b, const char *name, int size, double slope, int bits = 8)
{
  const Waves w = manyWaves(8);
  const auto each = [&](const std::function<void(const double3 &)> &fn) {
    for (int y = 0; y < size; y++) {
      for (int x = 0; x < size; x++) {
        fn(w.slope((x + 0.5) / size, 1.0 - (y + 0.5) / size));
      }
    }
  };
  double sum = 0.0;
  each([&](const double3 &g) { sum += g.dot(g); });
  const double k = slope / std::sqrt(sum / (2.0 * size * size));
  std::vector<uint8_t> px;
  int count = 0;
  each([&](const double3 &g) {
    const double3 v = relief::unit(double3(-g[0] * k, -g[1] * k, 1.0));
    if (bits == 16 && count++ % size == 0) {
      px.push_back(0); /* the row's filter */
    }
    for (int c = 0; c < 3; c++) {
      const long all = std::lround((v[c] * 0.5 + 0.5) * (bits == 8 ? 255.0 : 65535.0));
      if (bits == 16) {
        px.push_back(uint8_t(all >> 8));
      }
      px.push_back(uint8_t(all & 255));
    }
  });
  if (bits == 8) {
    writePng(b, name, size, size, 3, px, false);
    return;
  }
  const imageTests::Bytes bytes = imageTests::rawPng(uint32_t(size), uint32_t(size), 16, 2, px.data(), px.size());
  FILE *f = fopen((b.folder + "/" + name).c_str(), "wb");
  CHECK(f != nullptr && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  if (f != nullptr) {
    fclose(f);
  }
}

/* The radiance of the box's top at 30 degrees above it, @p size pixels square. The sun stands where a mirror would show it in
 * the middle. The box, the camera and the sun are turned by @p turned. */
bool lowView(Bench &b, uint32_t size, const Mat4d &turned, std::vector<double> *rgb)
{
  Linear ignored;
  b.placement = centred(turned);
  if (!b.frame(0.0, &ignored)) {
    return false;
  }
  const double low = 3.14159265358979 / 6.0;
  const double3 back(0.0, -std::cos(low), std::sin(low));
  b.world.camera = render::RenderCamera();
  b.world.camera.fovY = 0.26;
  b.world.camera.world = turned * Mat4d::translation(double3(0.0, 0.0, 1.0) + back * 3.0) *
                         Mat4d::rotation(double3(1, 0, 0), 3.14159265358979 / 2.0 - low);
  b.world.lights = render::RenderLights();
  b.world.lights.environment.color = render::float3(0.1f, 0.1f, 0.1f);
  b.world.lights.sun.intensity = 3.0f;
  b.world.lights.sun.shadowed = false;
  const double *m = turned.m;
  const double3 sun = double3(m[4], m[5], m[6]) * -std::cos(low) - double3(m[8], m[9], m[10]) * std::sin(low);
  b.world.lights.sun.direction = render::float3(float(sun[0]), float(sun[1]), float(sun[2]));
  render::FrameSettings fs = plainFrame();
  fs.width = fs.height = size;
  fs.outputs.hdr = true;
  render::FrameOutputs o;
  if (!checkOk(b.renderer->render(*b.cache, b.world, fs, &o), "rendering")) {
    return false;
  }
  CHECK(o.problems.size() == 0 && o.hdr.data.size() == size_t(size) * size * 8);
  rgb->resize(size_t(size) * size * 3);
  for (size_t i = 0; i < rgb->size(); i++) {
    uint16_t h;
    memcpy(&h, &o.hdr.data[int(i / 3 * 8 + i % 3 * 2)], 2);
    (*rgb)[i] = double(halfToFloat(h)) * o.hdrScale;
  }
  return true;
}

/* The mean of each block of @p k × @p k pixels of a square picture @p size wide. */
std::vector<double> means(const std::vector<double> &img, uint32_t size, uint32_t k)
{
  const uint32_t small = size / k;
  std::vector<double> out(size_t(small) * small * 3, 0.0);
  for (uint32_t y = 0; y < size; y++) {
    for (uint32_t x = 0; x < size; x++) {
      for (int c = 0; c < 3; c++) {
        out[(size_t(y / k) * small + x / k) * 3 + c] += img[(size_t(y) * size + x) * 3 + c] / (k * k);
      }
    }
  }
  return out;
}

/* How far @p img is from @p truth, all pixels' differences added, as a share of the truth's light. */
double errorOf(const std::vector<double> &img, const std::vector<double> &truth)
{
  double off = 0.0, sum = 0.0;
  for (size_t i = 0; i < truth.size(); i++) {
    off += std::fabs(img[i] - truth[i]);
    sum += truth[i];
  }
  return off / sum;
}

/* A far floor against the mean of the same one drawn 16 times larger, with what the mipmaps lost and without. */
void testDistant(Bench &b)
{
  if (!startImages(b, "relief_distant")) {
    CHECK(false);
    return;
  }
  const Nodes n = makeNodes(b);
  constexpr uint32_t kLarger = 16;
  writeWaves(b, "gentle.png", 64, 0.1);
  writeWaves(b, "steep.png", 64, 0.25);
  writeWaves(b, "gentle16.png", 64, 0.1, 16);
  const BlockHandle maps[] = {openImage(b, "gentle.png", "Gentle", "data"), openImage(b, "steep.png", "Steep", "data"),
                              openImage(b, "gentle16.png", "Gentle16", "data")};
  /* About 9 texels to a pixel across the floor, 17 along it. */
  b.literal(n.place, "scale", PropValue::ofFloat(8.0));
  const NodeId mix = unknown(b, n);
  struct Look {
    const char *what;
    int map;
    float metallic, roughness;
    /* The most that is left of the difference there is without the rule. Measured: 0.21 to 0.32, 0.07 for the glossy paint
     * and 0.63 for the dull one. */
    double left = 0.4;
    bool blended = false;
  };
  const Mat4d slanted = Mat4d::rotation(double3(1, 0, 0), 3.14159265358979 / 4.0);
  const NodeId world = b.add(renderkit::kShaderGeometryNode);
  for (const Look &look : {Look{"polished metal, gentle", 0, 1.0f, 0.2f}, Look{"the same with 16 bits", 2, 1.0f, 0.2f},
                           Look{"polished metal, steep", 1, 1.0f, 0.2f},
                           Look{"glossy paint, steep", 1, 0.0f, 0.35f}, Look{"dull paint, steep", 1, 0.0f, 0.8f, 0.75},
                           Look{"polished metal, steep, two sides blended", 1, 1.0f, 0.2f, 0.4, true}})
  {
    if (look.blended) { /* the world's place and normal, so that a face lies between two sides */
      b.link(world, "position", n.place, "a");
      b.link(world, "normal", n.image, "normal");
      b.set(n.image, "blend", PropValue::ofFloat(0.5));
    }
    const Mat4d turned = look.blended ? slanted : Mat4d();
    setImage(b, n.image, maps[look.map]);
    paint(b, look.metallic, look.roughness);
    std::vector<double> with, without, large;
    b.link(mix, "color", n.map, "color");
    bool ok = lowView(b, kSize, turned, &without);
    b.link(n.image, "color", n.map, "color");
    ok = ok && lowView(b, kSize, turned, &with) && lowView(b, kSize * kLarger, turned, &large);
    if (!ok) {
      return;
    }
    const std::vector<double> truth = means(large, kSize * kLarger, kLarger);
    const double off = errorOf(with, truth), before = errorOf(without, truth);
    printf("%s: %.1f%% off the large picture, and %.1f%% without the rule\n", look.what, off * 100, before * 100);
    /* A mipmap also blurs the pattern that is left. Over 8 pixels only the shine's shape counts. */
    const std::vector<double> shape = means(truth, kSize, 8);
    printf("  over 8 x 8 pixels: %.1f%%, and %.1f%% without\n", errorOf(means(with, kSize, 8), shape) * 100,
           errorOf(means(without, kSize, 8), shape) * 100);
    const auto most = [](const std::vector<double> &v) { return *std::max_element(v.begin(), v.end()); };
    printf("  the brightest: %.3f, %.3f without, %.3f in truth\n", most(with), most(without), most(truth));
    CHECK(off < look.left * before);
  }
}

/* Close up, where an image is only magnified, a polished surface is the same to the last bit as without the rule. The map's
 * normals have 8 bits, so they aren't exactly 1 long. */
void testPolished(Bench &b)
{
  if (!startImages(b, "relief_polished")) {
    CHECK(false);
    return;
  }
  const Nodes n = makeNodes(b);
  writeWaves(b, "waves.png", 64, 0.25);
  setImage(b, n.image, openImage(b, "waves.png", "Waves", "data"));
  paint(b, 1.0f, 0.05f);
  b.lit = true;
  const NodeId mix = unknown(b, n);
  for (double height : {0.1, 0.7, 6.0}) {
    b.viewHeight = height;
    Linear with, without;
    b.link(n.image, "color", n.map, "color");
    bool ok = b.frame(0.0, &with);
    b.link(mix, "color", n.map, "color");
    ok = ok && b.frame(0.0, &without);
    int differ = 0;
    for (size_t i = 0; ok && i < with.rgb.size(); i++) {
      differ += with.rgb[i] != without.rgb[i] ? 1 : 0;
    }
    const double texels = height / kSize * 64.0;
    printf("%.2f texels to a pixel: %d of %d values differ\n", texels, differ, int(with.rgb.size()));
    CHECK(ok && (texels < 1.0 ? differ == 0 : differ > 100));
  }
}

} // namespace

int runDistanceCase(const char *which, bool hardware)
{
  struct Case {
    const char *name;
    void (*fn)(Bench &);
  };
  const Case cases[] = {{"lost", testLost}, {"distant", testDistant}, {"polished", testPolished}};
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
