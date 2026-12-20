/* Image files as pixels (C4b stage 1, docs/plans/2026-12-20-c4b-image-textures.md §3): render/images/.
 *
 *   forgedcc_image_tests <case>
 *
 * Cases: formats, colors, refused, paths, kept. No GPU. Exits 0 on success, 1 on a failure. */
#include "forgedcc/render/environment.h"
#include "forgedcc/render/images/files.h"
#include "forgedcc/render/images/stb_decode.h"

#include "writers.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

using namespace forgedcc::render;
using namespace forgedcc::render::images;
using namespace imageTests;
using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Vector;

namespace {

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

void refused(const Status &s, StatusCode code, const char *fragment, int line)
{
  if (s.ok() || s.code() != code || strstr(s.message(), fragment) == nullptr) {
    printf("FAILED (line %d): %s \"%s\", expected a refusal with \"%s\"\n", line, s.ok() ? "accepted" : "refused with",
           s.message(), fragment);
    failures++;
  }
}
#define REFUSED(expr, code, fragment) refused((expr), code, fragment, __LINE__)

Result<DecodedImage> decode(const Bytes &b, ColorSpace space = ColorSpace::Srgb, const DecodeLimits &l = DecodeLimits())
{
  return decodeImage(b.data(), b.size(), space, l);
}

double half(const DecodedImage &i, size_t pixel, int channel)
{
  uint16_t h;
  memcpy(&h, i.pixels.data() + pixel * 8 + size_t(channel) * 2, 2);
  const int e = (h >> 10) & 31, m = h & 1023;
  const double v = e == 0 ? std::ldexp(m, -24) : e == 31 ? INFINITY : std::ldexp(1024 + m, e - 25);
  return (h & 0x8000) != 0 ? -v : v;
}

double fromSrgb(double v)
{
  return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

bool close(double a, double b)
{
  return std::fabs(a - b) <= 0.0006 * std::fmax(1.0, std::fabs(b));
}

/* 3 by 2, no two pixels alike, rows from the top. */
const uint8_t kRgb[18] = {255, 0, 0, 0, 255, 0, 0, 0, 255, 10, 20, 30, 128, 64, 32, 250, 240, 230};

/** That an 8-bit image holds @p rgb with alpha 255. */
bool holds(const Result<DecodedImage> &r, const uint8_t *rgb, size_t count, int tolerance = 0)
{
  if (!r.ok()) {
    printf("  %s\n", r.status().message());
    return false;
  }
  bool ok = r->pixels.size() == count * 4;
  for (size_t i = 0; ok && i < count; i++) {
    for (int c = 0; c < 3; c++) {
      ok = ok && std::abs(int(r->pixels.data()[i * 4 + c]) - int(rgb[i * 3 + c])) <= tolerance;
    }
    ok = ok && r->pixels.data()[i * 4 + 3] == 255;
  }
  return ok;
}

void caseFormats()
{
  for (const Bytes &file : {png(3, 2, 3, kRgb), bmp(3, 2, 3, kRgb)}) {
    Result<DecodedImage> r = decode(file);
    CHECK(holds(r, kRgb, 6));
    CHECK(r.ok() && r->width == 3 && r->height == 2 && r->format == PixelFormat::Rgba8Srgb && !r->premultiplied);
  }
  CHECK(decode(png(3, 2, 3, kRgb), ColorSpace::Data)->format == PixelFormat::Rgba8);
  CHECK(decode(png(3, 2, 3, kRgb), ColorSpace::Linear)->format == PixelFormat::Rgba8);

  /* A JPEG is close, not exact: one flat color, wider than a block. */
  Bytes flat;
  for (int i = 0; i < 20 * 9; i++) {
    for (int v : {200, 100, 50}) {
      flat.append(uint8_t(v));
    }
  }
  CHECK(holds(decode(jpeg(20, 9, 3, flat.data())), flat.data(), 20 * 9, 3));

  const uint8_t grey[4] = {0, 85, 170, 255};
  const uint8_t greyRgb[12] = {0, 0, 0, 85, 85, 85, 170, 170, 170, 255, 255, 255};
  CHECK(holds(decode(png(2, 2, 1, grey)), greyRgb, 4));
  /* The same grey at 2 bits a pixel, and through a palette. */
  const uint8_t packed[4] = {0, 0x10, 0, 0xb0};
  CHECK(holds(decode(rawPng(2, 2, 2, 0, packed, 4)), greyRgb, 4));
  const uint8_t palette[12] = {9, 8, 7, 255, 0, 0, 0, 255, 0, 1, 2, 3};
  const uint8_t indexed[6] = {0, 1, 2, 0, 3, 0};
  const uint8_t fromPalette[12] = {255, 0, 0, 0, 255, 0, 1, 2, 3, 9, 8, 7};
  CHECK(holds(decode(rawPng(2, 2, 8, 3, indexed, 6, palette, 4)), fromPalette, 4));

  /* 16 bits: the high byte first. Half floats keep 11 bits. */
  const uint8_t deep[7] = {0, 0x80, 0x00, 0x00, 0x00, 0xff, 0xff};
  Result<DecodedImage> r = decode(rawPng(1, 1, 16, 2, deep, 7), ColorSpace::Data);
  CHECK(r.ok() && r->format == PixelFormat::Rgba16Float && close(half(*r, 0, 0), 32768.0 / 65535.0) &&
        half(*r, 0, 1) == 0.0 && half(*r, 0, 2) == 1.0 && half(*r, 0, 3) == 1.0);
  r = decode(rawPng(1, 1, 16, 2, deep, 7), ColorSpace::Srgb);
  CHECK(r.ok() && close(half(*r, 0, 0), fromSrgb(32768.0 / 65535.0)));

  /* .hdr, linear whatever is asked, with a value no half float holds. */
  const float light[6] = {0.5f, 2.0f, 0.0f, 1.0e6f, 1.0f, 1.0f};
  r = decode(hdr(2, 1, light), ColorSpace::Srgb);
  CHECK(r.ok() && r->format == PixelFormat::Rgba16Float && close(half(*r, 0, 0), 0.5) && close(half(*r, 0, 1), 2.0) &&
        half(*r, 1, 0) == 65504.0 && half(*r, 1, 3) == 1.0);
}

/* Transparency: multiplied in linear light, so a hidden color is gone; a data image keeps its four numbers. */
void caseColors()
{
  const uint8_t rgba[12] = {255, 128, 0, 255, 255, 128, 0, 128, 255, 0, 255, 0};
  Result<DecodedImage> r = decode(png(3, 1, 4, rgba));
  CHECK(r.ok() && r->premultiplied && r->format == PixelFormat::Rgba16Float);
  if (r.ok() && r->format == PixelFormat::Rgba16Float) {
    const double a = 128.0 / 255.0;
    CHECK(half(*r, 0, 0) == 1.0 && close(half(*r, 0, 1), fromSrgb(128.0 / 255.0)) && half(*r, 0, 3) == 1.0);
    CHECK(close(half(*r, 1, 0), a) && close(half(*r, 1, 1), a * fromSrgb(a)) && close(half(*r, 1, 3), a));
    CHECK(half(*r, 2, 0) == 0.0 && half(*r, 2, 2) == 0.0 && half(*r, 2, 3) == 0.0);
  }
  r = decode(png(3, 1, 4, rgba), ColorSpace::Linear);
  CHECK(r.ok() && r->premultiplied && close(half(*r, 1, 1), 128.0 / 255.0 * 128.0 / 255.0));
  r = decode(png(3, 1, 4, rgba), ColorSpace::Data);
  CHECK(r.ok() && !r->premultiplied && r->format == PixelFormat::Rgba8 && r->pixels.size() == 12 &&
        memcmp(r->pixels.data(), rgba, 12) == 0);
  /* An alpha channel that is full everywhere changes nothing. */
  const uint8_t opaque[8] = {1, 2, 3, 255, 4, 5, 6, 255};
  r = decode(png(2, 1, 4, opaque));
  CHECK(r.ok() && !r->premultiplied && r->format == PixelFormat::Rgba8Srgb);
}

Bytes cut(const Bytes &b, size_t size)
{
  Bytes out;
  out.resize(size);
  memcpy(out.data(), b.data(), size);
  return out;
}

void caseRefused()
{
  Bytes empty;
  REFUSED(decode(empty).status(), StatusCode::Unsupported, "isn't a PNG, JPEG, BMP");
  REFUSED(decode(tga(3, 2, 3, kRgb)).status(), StatusCode::Unsupported, "isn't a PNG, JPEG, BMP");

  /* Cut off anywhere, every format fails. The picture is noise, so that its data is most of the file. */
  Bytes noise;
  uint32_t seed = 1;
  for (int i = 0; i < 40 * 40 * 3; i++) {
    seed = seed * 1664525u + 1013904223u;
    noise.append(uint8_t(seed >> 24));
  }
  Vector<float> light;
  for (int i = 0; i < 40 * 40 * 3; i++) {
    light.append(float(noise[i]) / 64.0f);
  }
  const Bytes files[4] = {png(40, 40, 3, noise.data()), jpeg(40, 40, 3, noise.data()), bmp(40, 40, 3, noise.data()),
                          hdr(40, 40, light.data())};
  for (int f = 0; f < 4; f++) {
    CHECK(decode(files[f]).ok());
    int accepted = 0;
    for (size_t n = 0; n < files[f].size(); n += 1 + n / 60) {
      accepted += decode(cut(files[f], n)).ok() ? 1 : 0;
    }
    const size_t last = files[f].size() - 1;
    accepted += decode(cut(files[f], last)).ok() ? 1 : 0;
    if (accepted != 0) {
      printf("FAILED: format %d cut off was accepted %d times\n", f, accepted);
      failures++;
    }
    /* Changed bytes may give a picture or an error, and nothing worse. */
    for (int k = 0; k < 400; k++) {
      Bytes hurt = cut(files[f], files[f].size());
      for (int j = 0; j < 4; j++) {
        seed = seed * 1664525u + 1013904223u;
        hurt[int((seed >> 8) % hurt.size())] = uint8_t(seed >> 24);
      }
      (void)decode(hurt).ok();
    }
  }

  /* Sizes: in the header alone, over a side, and over the bytes. */
  const uint8_t row[4] = {0, 1, 2, 3};
  REFUSED(decode(rawPng(65535, 65535, 8, 2, row, 4)).status(), StatusCode::OutOfRange, "65535x65535; the largest side");
  const char *big = "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 65535 +X 65535\n";
  REFUSED(decodeImage(reinterpret_cast<const uint8_t *>(big), strlen(big), ColorSpace::Linear).status(),
          StatusCode::OutOfRange, "65535x65535; the largest side");
  DecodeLimits wide;
  wide.maxSide = 16384;
  REFUSED(decode(rawPng(16384, 16384, 8, 2, row, 4), ColorSpace::Srgb, wide).status(), StatusCode::OutOfRange,
          "MiB on the GPU");
  CHECK(textureBytes(8192, 8192, PixelFormat::Rgba8) == 357913940ull);
  CHECK(textureBytes(5, 3, PixelFormat::Rgba16Float) == (15 + 2 + 1) * 8ull);
  /* Transparency doubles it, after decoding. */
  Bytes clear;
  clear.resize(64 * 64 * 4);
  DecodeLimits small;
  small.maxTextureBytes = 30000;
  CHECK(decode(png(64, 64, 4, clear.data()), ColorSpace::Data, small).ok());
  REFUSED(decode(png(64, 64, 4, clear.data()), ColorSpace::Srgb, small).status(), StatusCode::OutOfRange, "MiB on the GPU");

  /* 256 MiB of zeros behind a header of 1x1: refused with bounded memory. */
  Bytes zeros;
  zeros.resize(size_t(256) << 20);
  const Bytes bomb = rawPng(1, 1, 8, 2, zeros.data(), zeros.size());
  zeros = Bytes();
  CHECK(!decode(bomb).ok());
  const size_t peak = stb::lastPeak(), limit = 24 + bomb.size() * 4 + (size_t(16) << 20);
  printf("a %zu KiB file that unpacks to 256 MiB: the decoder held at most %zu KiB\n", bomb.size() >> 10, peak >> 10);
  CHECK(peak > 0 && peak <= limit);
}

std::string temporaryFolder()
{
  const std::filesystem::path p = std::filesystem::temp_directory_path() / "forgedcc_image_tests";
  std::error_code e;
  std::filesystem::create_directories(p, e);
  const std::u8string u = p.u8string();
  return std::string(reinterpret_cast<const char *>(u.data()), u.size());
}

std::filesystem::path pathOf(const std::string &utf8)
{
  return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(utf8.data()), utf8.size()));
}

void save(const std::string &path, const Bytes &b)
{
#ifdef _WIN32
  FILE *f = _wfopen(pathOf(path).c_str(), L"wb");
#else
  FILE *f = fopen(path.c_str(), "wb");
#endif
  CHECK(f != nullptr);
  if (f != nullptr) {
    CHECK(fwrite(b.data(), 1, b.size(), f) == b.size());
    fclose(f);
  }
}

void casePaths()
{
  const std::string folder = temporaryFolder();
  Result<litestl::util::string> a = fullPath("x/../bricks.png", folder.c_str());
  Result<litestl::util::string> b = fullPath((folder + "/./bricks.png").c_str(), "");
  CHECK(a.ok() && b.ok() && strcmp(a->c_str(), b->c_str()) == 0);

  REFUSED(fullPath("", "C:/").status(), StatusCode::InvalidArgument, "no path");
  REFUSED(fullPath("bricks.png", "").status(), StatusCode::FailedPrecondition, "no image folder");
  REFUSED(fullPath("bricks.png", "textures").status(), StatusCode::InvalidArgument, "isn't a complete path");
  const char *servers[] = {"\\\\server\\share\\a.png", "//server/share/a.png", "\\/server/a.png", "\\\\?\\C:\\a.png",
                           "\\\\.\\pipe\\x"};
  for (const char *s : servers) {
    REFUSED(fullPath(s, "C:/").status(), StatusCode::InvalidArgument, "on a server");
    REFUSED(fullPath("a.png", s).status(), StatusCode::InvalidArgument, "on a server");
  }
#ifdef _WIN32
  REFUSED(fullPath("\\a.png", "C:/").status(), StatusCode::InvalidArgument, "neither complete");
  REFUSED(fullPath("C:a.png", "C:/").status(), StatusCode::InvalidArgument, "neither complete");
  REFUSED(fullPath("a\xff.png", "C:/").status(), StatusCode::InvalidArgument, "UTF-8");
#endif

  ImageFiles files;
  /* A name that isn't ASCII, and a path over 260 characters. */
  const std::string name = "zi\xc3\xa4gel \xe7\xa0\x96.png";
  save(folder + "/" + name, png(3, 2, 3, kRgb));
  Result<const LoadedImage *> r = files.load(name.c_str(), folder.c_str(), ColorSpace::Srgb);
  CHECK(r.ok() && (*r)->image.width == 3);
#ifdef _WIN32
  std::string deep = folder;
  std::error_code e;
  std::filesystem::path wide = L"\\\\?\\" + pathOf(folder).wstring();
  for (int i = 0; i < 6; i++) {
    deep += "\\" + std::string(50, char('a' + i));
    wide /= std::wstring(50, wchar_t(L'a' + i));
    std::filesystem::create_directory(wide, e);
  }
  FILE *f = _wfopen((wide / L"far.png").c_str(), L"wb");
  CHECK(f != nullptr && deep.size() > 260);
  if (f != nullptr) {
    const Bytes p = png(3, 2, 3, kRgb);
    fwrite(p.data(), 1, p.size(), f);
    fclose(f);
  }
  CHECK(files.load((deep + "\\far.png").c_str(), "", ColorSpace::Srgb).ok());
#endif
  REFUSED(files.load("nothing.png", folder.c_str(), ColorSpace::Srgb).status(), StatusCode::NotFound, "no such file");
  REFUSED(files.load(".", folder.c_str(), ColorSpace::Srgb).status(), StatusCode::InvalidArgument, "a folder");
}

void caseKept()
{
  const std::string folder = temporaryFolder();
  const std::string file = folder + "/kept.png";
  std::error_code e;
  save(file, png(3, 2, 3, kRgb));
  ImageFiles files;
  auto load = [&](const char *path, ColorSpace space) { return files.load(path, folder.c_str(), space); };

  Result<const LoadedImage *> first = load("kept.png", ColorSpace::Srgb);
  Result<const LoadedImage *> again = load("./x/../kept.png", ColorSpace::Srgb);
  CHECK(first.ok() && again.ok() && *first == *again && files.filesRead() == 1);
#ifdef _WIN32
  CHECK(*load("KEPT.PNG", ColorSpace::Srgb) == *first && files.filesRead() == 1);
#endif
  const uint64_t generation = first.ok() ? (*first)->generation : 0;
  /* Another color space is another image. */
  Result<const LoadedImage *> data = load("kept.png", ColorSpace::Data);
  CHECK(data.ok() && (*data)->generation != generation && files.filesRead() == 2);

  files.beginCall();
  CHECK(load("kept.png", ColorSpace::Srgb).ok() && files.filesRead() == 2);
  /* Changed within a call: the call goes on with what it has; the next one reads it. */
  save(file, png(2, 3, 3, kRgb));
  std::filesystem::last_write_time(pathOf(file), std::filesystem::file_time_type::clock::now() + std::chrono::seconds(5), e);
  CHECK((*load("kept.png", ColorSpace::Srgb))->image.width == 3);
  files.beginCall();
  Result<const LoadedImage *> changed = load("kept.png", ColorSpace::Srgb);
  CHECK(changed.ok() && (*changed)->image.width == 2 && (*changed)->generation > generation && files.filesRead() == 3);

  /* Gone, then back. */
  std::filesystem::remove(pathOf(file), e);
  files.beginCall();
  REFUSED(load("kept.png", ColorSpace::Srgb).status(), StatusCode::NotFound, "no such file");
  save(file, png(3, 2, 3, kRgb));
  REFUSED(load("kept.png", ColorSpace::Srgb).status(), StatusCode::NotFound, "no such file"); /* the same call */
  files.beginCall();
  CHECK(load("kept.png", ColorSpace::Srgb).ok());
  std::filesystem::remove(pathOf(file), e);
}

} // namespace

int main(int argc, char **argv)
{
  const char *name = argc == 2 ? argv[1] : "";
  struct {
    const char *name;
    void (*run)();
  } cases[] = {{"formats", caseFormats}, {"colors", caseColors}, {"refused", caseRefused}, {"paths", casePaths},
               {"kept", caseKept}};
  for (const auto &c : cases) {
    if (strcmp(name, c.name) == 0) {
      c.run();
      printf("%s: %s\n", name, failures == 0 ? "passed" : "FAILED");
      return failures == 0 ? 0 : 1;
    }
  }
  printf("usage: forgedcc_image_tests <formats|colors|refused|paths|kept>\n");
  return 1;
}
