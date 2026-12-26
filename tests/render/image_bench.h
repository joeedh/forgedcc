#pragma once

/* What the tests of nodes that read images share, on node_bench.h: a folder of small images, written as the test asks,
 * opened and set on a node (test_image_nodes.cc, relief/). */

#include "node_bench.h"

namespace {

float fromSrgb(uint8_t c)
{
  const float v = float(c) / 255.0f;
  return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

/* An image of @p width × @p height with @p channels, as a PNG in the bench's folder, and as the GPU holds it. */
[[maybe_unused]] nref::RefImage writePng(Bench &b, const char *name, int width, int height, int channels, const std::vector<uint8_t> &px,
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

[[maybe_unused]] bool startImages(Bench &b, const char *test)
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

[[maybe_unused]] BlockHandle openImage(Bench &b, const char *path, const char *name, const char *space = "srgb")
{
  const std::string text = std::string("render.image.open(path='") + path + "' name='" + name + "' colorSpace='" +
                           space + "')";
  checkOk(coredcc::invoke(b.host.context(), text.c_str()).status(), text.c_str());
  return b.named(renderkit::kImageType, name);
}

[[maybe_unused]] void setImage(Bench &b, NodeId n, BlockHandle image)
{
  b.set(n, "image", coredcc::detail::pointerTo(*b.host.context().library(), image));
}

} // namespace
