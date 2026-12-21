/* The Image Texture node on the GPU against node_reference.cc (C4b, docs/plans/2026-12-20-c4b-image-textures.md,
 * "Tests"): the cases `nodes_image*` of forgedcc_network_tests, through node_bench.h's box seen from above. */
#include "node_bench.h"
#include "test_nodes.h"

namespace {

V3 splat(float v)
{
  return V3{v, v, v};
}

/* ---- Image Texture (C4b stage 2) ---- */

/* A closest read is exact but for the sRGB decode on the GPU; a linear one has the filter's weights, which WebGPU leaves
 * open (8 bits of a texel on some adapters). */
constexpr double kClosest = 2e-3, kLinear = 1.5e-2;

float fromSrgb(uint8_t c)
{
  const float v = float(c) / 255.0f;
  return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

/* An image of @p width × @p height with @p channels, as a PNG in the bench's folder, and as the GPU holds it. */
nref::RefImage writePng(Bench &b, const char *name, int width, int height, int channels, const std::vector<uint8_t> &px,
                        bool srgb)
{
  const imageTests::Bytes bytes = imageTests::png(width, height, channels, px.data());
  FILE *f = fopen((b.folder + "/" + name).c_str(), "wb");
  CHECK(f != nullptr && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  if (f != nullptr) {
    fclose(f);
  }
  nref::RefImage r;
  r.width = width;
  r.height = height;
  for (int i = 0; i < width * height; i++) {
    const uint8_t *p = &px[size_t(i * channels)];
    auto c = [&](int k) { return srgb ? fromSrgb(p[k]) : float(p[k]) / 255.0f; };
    const float a = channels == 4 ? float(p[3]) / 255.0f : 1.0f;
    r.premultiplied = r.premultiplied || (srgb && a < 1.0f);
    r.texels.push_back({c(0), c(1), c(2), a});
  }
  if (r.premultiplied) {
    for (nref::V4 &t : r.texels) {
      t = {t.r * t.a, t.g * t.a, t.b * t.a, t.a};
    }
  }
  return r;
}

/* 4 × 4 texels, each its own color, as a 3-channel PNG. */
std::vector<uint8_t> gridPixels()
{
  std::vector<uint8_t> px;
  for (int row = 0; row < 4; row++) {
    for (int col = 0; col < 4; col++) {
      px.push_back(uint8_t(30 + 60 * col));
      px.push_back(uint8_t(30 + 60 * row));
      px.push_back(uint8_t(220 - 25 * (row + col)));
    }
  }
  return px;
}

bool startImages(Bench &b, const char *test)
{
  namespace fs = std::filesystem;
  std::error_code ec;
  /* Its own folder: the WARP and hardware runs of a case run beside each other. */
  const fs::path dir = fs::temp_directory_path(ec) / (std::string("forgedcc_") + test + "_" + std::to_string(_getpid()));
  fs::remove_all(dir, ec);
  fs::create_directories(dir, ec);
  b.folder = dir.string();
  return !ec;
}

BlockHandle openImage(Bench &b, const char *path, const char *name, const char *space = "srgb")
{
  const std::string text = std::string("render.image.open(path='") + path + "' name='" + name + "' colorSpace='" +
                           space + "')";
  checkOk(coredcc::invoke(b.host.context(), text.c_str()).status(), text.c_str());
  return b.named(renderkit::kImageType, name);
}

void setImage(Bench &b, NodeId n, BlockHandle image)
{
  b.set(n, "image", coredcc::detail::pointerTo(*b.host.context().library(), image));
}

V3 rgbOf(nref::V4 c, bool edge)
{
  return edge ? V3{NAN, 0.0f, 0.0f} : V3{c.r, c.g, c.b};
}

/* Every extension and interpolation on the top face, whose own position is (x + 1, y + 1, 2); then Flat, Data, Alpha. */
void testImage(Bench &b)
{
  if (!startImages(b, "image_nodes")) {
    return;
  }
  const nref::RefImage grid = writePng(b, "grid.png", 4, 4, 3, gridPixels(), true);
  const NodeId n = b.add(renderkit::kShaderImageTextureNode);
  setImage(b, n, openImage(b, "grid.png", "Grid"));
  b.link(n, "color", b.principled, "emission");
  Linear img;
  for (int extension = 0; extension < 3; extension++) {
    for (int closest = 0; closest < 2; closest++) {
      b.set(n, "extension", PropValue::ofEnum(extension));
      b.set(n, "interpolation", PropValue::ofEnum(closest));
      char what[64];
      snprintf(what, sizeof(what), "box, extension %d, %s", extension, closest ? "closest" : "linear");
      if (b.frame(0.0, &img)) {
        compare(img, 0.0, [&](V3 w) {
          bool edge = false;
          const nref::V4 c = nref::imageBox(grid, {w.x + 1, w.y + 1, 2}, {0, 0, 1}, 0, extension, closest, true, &edge);
          return rgbOf(c, edge);
        }, what, closest ? kClosest : kLinear);
      }
    }
  }
  /* Flat with the object's position: the same as the top side. */
  b.set(n, "extension", PropValue::ofEnum(0));
  b.set(n, "interpolation", PropValue::ofEnum(1));
  b.set(n, "projection", PropValue::ofEnum(1));
  b.link(b.add(renderkit::kShaderGeometryNode), "objectPosition", n, "vector");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [&](V3 w) {
      bool edge = false;
      return rgbOf(nref::imageRead(grid, w.x + 1, w.y + 1, 0, true, true, &edge), edge);
    }, "flat", kClosest);
  }
  /* The same file as data: its numbers as they are. */
  const nref::RefImage data = writePng(b, "grid.png", 4, 4, 3, gridPixels(), false);
  setImage(b, n, openImage(b, "grid.png", "Numbers", "data"));
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [&](V3 w) {
      bool edge = false;
      return rgbOf(nref::imageRead(data, w.x + 1, w.y + 1, 0, true, true, &edge), edge);
    }, "data", kClosest);
  }
  b.link(n, "alpha", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [](V3) { return splat(1.0f); }, "alpha of an opaque image");
  }
}

/* Each side of a cube from 0 to 1 (Vector Scale 0.5 of its own position), turned up in turn, mirrored, and turned about
 * z: Clip, with an image whose corners differ, so a side the wrong way round or mirrored shows. */
void testImageSides(Bench &b)
{
  if (!startImages(b, "image_sides")) {
    return;
  }
  const std::vector<uint8_t> px = {230, 40, 40, 40, 200, 60, 50, 70, 220, 230, 210, 60};
  const nref::RefImage corners = writePng(b, "corners.png", 2, 2, 3, px, true);
  const NodeId n = b.add(renderkit::kShaderImageTextureNode), s = b.add(renderkit::kShaderVectorMathNode);
  setImage(b, n, openImage(b, "corners.png", "Corners"));
  b.set(n, "extension", PropValue::ofEnum(2));
  b.set(n, "interpolation", PropValue::ofEnum(1));
  b.set(s, "operation", PropValue::ofEnum(4));
  b.literal(s, "scale", PropValue::ofFloat(0.5));
  b.link(b.add(renderkit::kShaderGeometryNode), "objectPosition", s, "a");
  b.link(s, "vector", n, "vector");
  b.link(n, "color", b.principled, "emission");
  using render::double3;
  using render::Mat4d;
  const double pi = 3.14159265358979323846, q = pi / 2;
  struct Turn {
    const char *what;
    Mat4d m;
  };
  const Turn turns[] = {{"+z up", Mat4d()},
                        {"+y up", Mat4d::rotation(double3(1, 0, 0), q)},
                        {"-y up", Mat4d::rotation(double3(1, 0, 0), -q)},
                        {"-x up", Mat4d::rotation(double3(0, 1, 0), q)},
                        {"+x up", Mat4d::rotation(double3(0, 1, 0), -q)},
                        {"-z up", Mat4d::rotation(double3(1, 0, 0), 2 * q)},
                        {"+z up, turned 30 degrees", Mat4d::rotation(double3(0, 0, 1), pi / 6)},
                        {"mirrored", Mat4d::scaling(double3(-1, 1, 1))},
                        {"+x up, mirrored", Mat4d::rotation(double3(0, 1, 0), -q) * Mat4d::scaling(double3(1, -1, 1))}};
  b.placed = true;
  for (const Turn &t : turns) {
    b.placement = t.m * Mat4d::translation(double3(-1, -1, -1));
    /* The matrix is orthogonal: its inverse is its transpose (columns m[0..2], m[4..6], m[8..10]). */
    auto back = [&](V3 w) {
      const double *m = t.m.m;
      return V3{float(m[0] * w.x + m[1] * w.y + m[2] * w.z), float(m[4] * w.x + m[5] * w.y + m[6] * w.z),
                float(m[8] * w.x + m[9] * w.y + m[10] * w.z)};
    };
    Linear img;
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 w) {
        const V3 l = back(w), up = back(V3{0, 0, 1});
        bool edge = false;
        const nref::V4 c = nref::imageBox(corners, {(l.x + 1) * 0.5f, (l.y + 1) * 0.5f, (l.z + 1) * 0.5f}, up, 0, 2,
                                          true, true, &edge);
        return rgbOf(c, edge);
      }, t.what, kClosest);
    }
  }
}

/* Box with a fixed slanted Normal: the three sides' weights at blend 0, 0.5 and 1. */
void testImageBlend(Bench &b)
{
  if (!startImages(b, "image_blend")) {
    return;
  }
  const nref::RefImage grid = writePng(b, "grid.png", 4, 4, 3, gridPixels(), true);
  const NodeId n = b.add(renderkit::kShaderImageTextureNode), rgb = b.add(renderkit::kShaderRgbNode);
  setImage(b, n, openImage(b, "grid.png", "Grid"));
  b.set(rgb, "color", PropValue::ofVec3(0.6, 0.3, 0.75));
  b.link(rgb, "color", n, "normal");
  b.link(n, "color", b.principled, "emission");
  for (float blend : {0.0f, 0.5f, 1.0f}) {
    b.set(n, "blend", PropValue::ofFloat(blend));
    Linear img;
    char what[32];
    snprintf(what, sizeof(what), "blend %g", double(blend));
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 w) {
        bool edge = false;
        return rgbOf(nref::imageBox(grid, {w.x + 1, w.y + 1, 2}, {0.6f, 0.3f, 0.75f}, blend, 0, false, true, &edge),
                     edge);
      }, what, kLinear);
    }
  }
  /* A 45 degree slope's normal has two equal parts: at blend 0, z wins over x and x over y. */
  const float h = 0.70710678f;
  const V3 ties[] = {{h, 0.0f, h}, {h, h, 0.0f}, {0.0f, h, h}, {0.57735027f, 0.57735027f, 0.57735027f}};
  b.set(n, "blend", PropValue::ofFloat(0.0));
  for (const V3 &t : ties) {
    b.set(rgb, "color", PropValue::ofVec3(t.x, t.y, t.z));
    Linear img;
    char what[64];
    snprintf(what, sizeof(what), "a tie, normal (%.2f, %.2f, %.2f)", double(t.x), double(t.y), double(t.z));
    if (b.frame(0.0, &img)) {
      compare(img, 0.0, [&](V3 w) {
        bool edge = false;
        return rgbOf(nref::imageBox(grid, {w.x + 1, w.y + 1, 2}, t, 0.0f, 0, false, true, &edge), edge);
      }, what, kLinear);
    }
  }
}

/* Magenta with a warning: no image, and a file that isn't there, which is read once it is. */
void testImageMissing(Bench &b)
{
  if (!startImages(b, "image_missing")) {
    return;
  }
  const NodeId n = b.add(renderkit::kShaderImageTextureNode);
  b.link(n, "color", b.principled, "emission");
  const auto magenta = [](V3) { return V3{1.0f, 0.0f, 1.0f}; };
  Linear img;
  b.allowed = {"has no image, so it gives magenta"};
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, magenta, "no image");
  }
  setImage(b, n, openImage(b, "later.png", "Later"));
  b.allowed = {"couldn't be read, so it gives magenta"};
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, magenta, "a file that isn't there");
    CHECK(b.extracted.warnings.size() == 1 && b.counts.imagesUploaded == 0);
  }
  const nref::RefImage grid = writePng(b, "later.png", 4, 4, 3, gridPixels(), true);
  b.allowed.clear();
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [&](V3 w) {
      bool edge = false;
      return rgbOf(nref::imageRead(grid, w.x + 1, w.y + 1, 0, false, true, &edge), edge);
    }, "the file, once it is there", kLinear);
    CHECK(b.counts.imagesUploaded == 1);
  }
}

/* A transparent texel's hidden color doesn't reach its opaque neighbour, and Alpha is the image's. */
void testImageTransparent(Bench &b)
{
  if (!startImages(b, "image_transparent")) {
    return;
  }
  const std::vector<uint8_t> px = {255, 0, 0, 255, 0, 255, 0, 0, 0, 0, 255, 128, 255, 255, 255, 255};
  const nref::RefImage image = writePng(b, "clear.png", 2, 2, 4, px, true);
  CHECK(image.premultiplied);
  const NodeId n = b.add(renderkit::kShaderImageTextureNode);
  setImage(b, n, openImage(b, "clear.png", "Clear"));
  b.link(n, "color", b.principled, "emission");
  Linear img;
  auto read = [&](V3 w) {
    bool edge = false;
    return nref::imageBox(image, {w.x + 1, w.y + 1, 2}, {0, 0, 1}, 0, 0, false, true, &edge);
  };
  if (b.frame(0.0, &img)) {
    /* Not where alpha is small: dividing by it magnifies the filter's rounding. A hidden green would show above it. */
    compare(img, 0.0, [&](V3 w) { return rgbOf(read(w), read(w).a < 0.25f); }, "color under transparency", kLinear);
  }
  b.link(n, "alpha", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [&](V3 w) { return splat(read(w).a); }, "alpha", kLinear);
  }
}

/* Two nodes on one image, mixed; one pointed at another image draws it without compiling; nothing is made again for an
 * unchanged frame, and a changed file is read again. */
void testImageKept(Bench &b)
{
  if (!startImages(b, "image_kept")) {
    return;
  }
  const nref::RefImage grid = writePng(b, "grid.png", 4, 4, 3, gridPixels(), true);
  std::vector<uint8_t> other = gridPixels();
  std::reverse(other.begin(), other.end());
  nref::RefImage second = writePng(b, "other.png", 4, 4, 3, other, true);
  const BlockHandle a = openImage(b, "grid.png", "Grid"), c = openImage(b, "other.png", "Other");
  const NodeId n1 = b.add(renderkit::kShaderImageTextureNode), n2 = b.add(renderkit::kShaderImageTextureNode);
  const NodeId mix = b.add(renderkit::kShaderMixColorNode);
  for (NodeId n : {n1, n2}) {
    setImage(b, n, a);
    b.set(n, "interpolation", PropValue::ofEnum(1));
  }
  b.literal(mix, "factor", PropValue::ofFloat(0.5));
  b.link(n1, "color", mix, "a");
  b.link(n2, "color", mix, "b");
  b.link(mix, "color", b.principled, "emission");
  auto mixed = [&](const nref::RefImage &x, const nref::RefImage &y) {
    return [&x, &y](V3 w) {
      bool edge = false;
      const nref::V4 p = nref::imageRead(x, w.x + 1, w.y + 1, 0, true, true, &edge);
      const nref::V4 q = nref::imageRead(y, w.x + 1, w.y + 1, 0, true, true, &edge);
      return rgbOf({(p.r + q.r) / 2, (p.g + q.g) / 2, (p.b + q.b) / 2, 1}, edge);
    };
  };
  Linear img;
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, mixed(grid, grid), "two nodes on one image", kClosest);
    CHECK(b.counts.imagesUploaded == 1);
  }
  setImage(b, n2, c);
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, mixed(grid, second), "one pointed at another", kClosest);
    CHECK(b.extracted.networksRefilled == 1 && b.extracted.networksCompiled == 0);
    CHECK(b.counts.programsCompiled == 0 && b.counts.imagesUploaded == 1);
  }
  if (b.frame(0.0, &img)) {
    CHECK(b.counts.imagesUploaded == 0 && b.counts.bundlesEncoded == 0 && b.counts.programsCompiled == 0);
  }
  /* A larger file in its place: read again. */
  std::vector<uint8_t> big;
  for (int row = 0; row < 8; row++) {
    for (int col = 0; col < 8; col++) {
      const uint8_t *t = &other[size_t((row / 2 * 4 + col / 2) * 3)];
      big.insert(big.end(), t, t + 3);
    }
  }
  second = writePng(b, "other.png", 8, 8, 3, big, true);
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, mixed(grid, second), "the file changed", kClosest);
    CHECK(b.counts.imagesUploaded == 1);
  }
  /* Calls of other documents let go of both textures; this document's groups still name them, and must not be drawn. */
  for (uint64_t i = 0; i <= render::ImageTextures::kUnusedCalls; i++) {
    b.renderer->imageTextures().beginCall();
  }
  CHECK(b.renderer->imageTextures().count() == 0);
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, mixed(grid, second), "after its textures were let go of", kClosest);
    CHECK(b.counts.imagesUploaded == 2);
  }
}

void writeFile(Bench &b, const char *name, const imageTests::Bytes &bytes)
{
  FILE *f = fopen((b.folder + "/" + name).c_str(), "wb");
  CHECK(f != nullptr && fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size());
  if (f != nullptr) {
    fclose(f);
  }
}

/* Through the shader: a 16-bit PNG, whose sRGB curve is undone on the CPU, and a .hdr whose largest value is past the
 * largest half float, which is drawn as 65,504 and not as infinity. Scale 1e-5 brings the .hdr's values below 1. */
void testImageRange(Bench &b)
{
  if (!startImages(b, "image_range")) {
    return;
  }
  const uint16_t deep[12] = {1000, 20000, 65535, 40000, 300, 9000, 0, 65535, 32768, 52000, 12000, 4000};
  std::vector<uint8_t> raw;
  for (int row = 0; row < 2; row++) {
    raw.push_back(0);
    for (int i = 0; i < 6; i++) {
      const uint16_t v = deep[row * 6 + i];
      raw.push_back(uint8_t(v >> 8));
      raw.push_back(uint8_t(v & 0xff));
    }
  }
  writeFile(b, "deep.png", imageTests::rawPng(2, 2, 16, 2, raw.data(), raw.size()));
  nref::RefImage deepRef;
  deepRef.width = deepRef.height = 2;
  for (int i = 0; i < 4; i++) {
    auto c = [&](int k) {
      const float v = float(deep[i * 3 + k]) / 65535.0f;
      return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    };
    deepRef.texels.push_back({c(0), c(1), c(2), 1.0f});
  }
  const NodeId n = b.add(renderkit::kShaderImageTextureNode), s = b.add(renderkit::kShaderVectorMathNode);
  setImage(b, n, openImage(b, "deep.png", "Deep"));
  b.set(n, "interpolation", PropValue::ofEnum(1));
  b.link(n, "color", b.principled, "emission");
  Linear img;
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [&](V3 w) {
      bool edge = false;
      return rgbOf(nref::imageRead(deepRef, w.x + 1, w.y + 1, 0, true, true, &edge), edge);
    }, "a 16-bit PNG", kClosest);
  }
  /* Each exact in RGBE and in a half float; 1e6 is past 65,504. */
  const float bright[12] = {40960, 20480, 12288, 57344, 1.0e6f, 24576, 16384, 32768, 49152, 28672, 36864, 61440};
  writeFile(b, "bright.hdr", imageTests::hdr(2, 2, bright));
  nref::RefImage brightRef;
  brightRef.width = brightRef.height = 2;
  for (int i = 0; i < 4; i++) {
    auto c = [&](int k) { return std::min(bright[i * 3 + k], 65504.0f); };
    brightRef.texels.push_back({c(0), c(1), c(2), 1.0f});
  }
  setImage(b, n, openImage(b, "bright.hdr", "Bright"));
  b.set(s, "operation", PropValue::ofEnum(4));
  b.literal(s, "scale", PropValue::ofFloat(1.0e-5));
  b.link(n, "color", s, "a");
  b.link(s, "vector", b.principled, "emission");
  if (b.frame(0.0, &img)) {
    compare(img, 0.0, [&](V3 w) {
      bool edge = false;
      const nref::V4 c = nref::imageRead(brightRef, w.x + 1, w.y + 1, 0, true, true, &edge);
      return rgbOf({c.r * 1.0e-5f, c.g * 1.0e-5f, c.b * 1.0e-5f, 1.0f}, edge);
    }, "a .hdr past the largest half float", kClosest);
  }
}

/* Clip at 4 samples: a pixel on the silhouette is shaded at its centre, which can lie outside the face. Its color must be
 * what Extend gives there, with no dark line. The view is wider than the box, so its edges show. */
void testImageClipEdge(Bench &b)
{
  if (!startImages(b, "image_clip_edge")) {
    return;
  }
  const std::vector<uint8_t> grey(12, 200);
  writePng(b, "grey.png", 2, 2, 3, grey, true);
  const NodeId n = b.add(renderkit::kShaderImageTextureNode), s = b.add(renderkit::kShaderVectorMathNode);
  setImage(b, n, openImage(b, "grey.png", "Grey"));
  b.set(s, "operation", PropValue::ofEnum(4));
  b.literal(s, "scale", PropValue::ofFloat(0.5));
  b.link(b.add(renderkit::kShaderGeometryNode), "objectPosition", s, "a");
  b.link(s, "vector", n, "vector");
  b.link(n, "color", b.principled, "emission");
  b.placed = true; /* the box's object space is 0 to 2: centred, so its four edges are in view */
  b.placement = render::Mat4d::translation(render::double3(-1, -1, -1));
  b.viewHeight = 2.5;
  b.samples = 4;
  Linear extended, clipped;
  b.set(n, "extension", PropValue::ofEnum(1));
  const bool ok = b.frame(0.0, &extended);
  b.set(n, "extension", PropValue::ofEnum(2));
  if (ok && b.frame(0.0, &clipped)) {
    float worst = 0.0f;
    size_t at = 0;
    int edge = 0;
    for (size_t i = 0; i < clipped.rgb.size(); i++) {
      if (extended.rgb[i] - clipped.rgb[i] > worst) {
        worst = extended.rgb[i] - clipped.rgb[i];
        at = i / 3;
      }
      edge += extended.rgb[i] > 0.01f && extended.rgb[i] < 0.5f ? 1 : 0; /* partly covered */
    }
    printf("clip at 4 samples: %d partly covered values; the most Clip is darker than Extend: %g (pixel %zu, %zu)\n",
           edge, double(worst), at % kSize, at / kSize);
    CHECK(edge > 0 && worst <= float(kClosest));
  }
}

} // namespace

int runImageNodeCase(const char *which, bool hardware)
{
  struct Case {
    const char *name;
    void (*fn)(Bench &);
  };
  const Case cases[] = {{"nodes_image", testImage},
                        {"nodes_image_sides", testImageSides},
                        {"nodes_image_blend", testImageBlend},
                        {"nodes_image_missing", testImageMissing},
                        {"nodes_image_transparent", testImageTransparent},
                        {"nodes_image_kept", testImageKept},
                        {"nodes_image_range", testImageRange},
                        {"nodes_image_clip_edge", testImageClipEdge}};
  for (const Case &c : cases) {
    if (strcmp(c.name, which) == 0) {
      /* On the heap: MSVC reserves a block's locals in the function's frame, and two Benches overflowed its 1 MB stack. */
      const std::unique_ptr<Bench> b = std::make_unique<Bench>();
      if (b->start(hardware)) {
        c.fn(*b);
      }
      return failures;
    }
  }
  return -1;
}
