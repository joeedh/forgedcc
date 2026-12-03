/* Image-based lighting's CPU half (C2 step 6, docs/plans/2026-12-01-c2-offscreen-pbr.md): render/environment.h.
 *
 *   forgedcc_environment_tests <case>
 *
 * Cases: hdr, sh, fit, prepare. No GPU. Exits 0 on success, 1 on a failure. */
#include "forgedcc/render/environment.h"

#include <cmath>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

using namespace forgedcc::render;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Vector;

namespace {

constexpr double kPi = 3.14159265358979323846;

int failures = 0;

void check(bool ok, const char *what, int line)
{
  if (!ok) {
    printf("FAILED (line %d): %s\n", line, what);
    failures++;
  }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

/** That @p s failed with @p code, with @p fragment in its message. */
void refused(const Status &s, StatusCode code, const char *fragment, int line)
{
  if (s.ok()) {
    printf("FAILED (line %d): accepted, expected a refusal naming \"%s\"\n", line, fragment);
    failures++;
  }
  else if (s.code() != code || strstr(s.message(), fragment) == nullptr) {
    printf("FAILED (line %d): refused with \"%s\", expected \"%s\" in it\n", line, s.message(), fragment);
    failures++;
  }
}
#define REFUSED(expr, code, fragment) refused((expr), code, fragment, __LINE__)

/* ---- .hdr files, written here ---- */

void append(Vector<uint8_t> &out, const char *text)
{
  for (const char *p = text; *p; p++) {
    out.append(uint8_t(*p));
  }
}

Vector<uint8_t> header(uint32_t width, uint32_t height, const char *format = "32-bit_rle_rgbe")
{
  Vector<uint8_t> out;
  char line[128];
  append(out, "#?RADIANCE\n# made by forgedcc's tests\n");
  snprintf(line, sizeof(line), "FORMAT=%s\nEXPOSURE=2.0\n\n-Y %u +X %u\n", format, height, width);
  append(out, line);
  return out;
}

/* One channel of a scanline, run-length encoded: runs of 3 or more as (128 + n, value), the rest as
 * literals of up to 128. */
void encodeChannel(Vector<uint8_t> &out, const uint8_t *values, uint32_t width)
{
  uint32_t x = 0;
  while (x < width) {
    uint32_t run = 1;
    while (x + run < width && run < 127 && values[x + run] == values[x]) {
      run++;
    }
    if (run >= 3) {
      out.append(uint8_t(128 + run));
      out.append(values[x]);
      x += run;
      continue;
    }
    uint32_t n = 0;
    while (x + n < width && n < 128) {
      if (x + n + 2 < width && values[x + n] == values[x + n + 1] && values[x + n] == values[x + n + 2]) {
        break;
      }
      n++;
    }
    out.append(uint8_t(n));
    for (uint32_t i = 0; i < n; i++) {
      out.append(values[x + i]);
    }
    x += n;
  }
}

/* An image's RGBE bytes, with runs in every channel, and the floats they stand for. */
struct Pixels {
  uint32_t width = 40, height = 5;
  Vector<uint8_t> rgbe;
  Vector<float> rgb;
};

Pixels makePixels(uint32_t width, uint32_t height)
{
  Pixels p;
  p.width = width;
  p.height = height;
  for (uint32_t y = 0; y < height; y++) {
    for (uint32_t x = 0; x < width; x++) {
      const bool flat = x >= 5 && x < 20; /* a stretch of one value, for the runs */
      uint8_t px[4] = {uint8_t(flat ? 200 : (x * 37 + y * 11) % 256), uint8_t(flat ? 100 : (x * 5 + 3) % 256),
                       uint8_t(flat ? 7 : 255 - x), uint8_t(flat ? 131 : 120 + (x + y) % 20)};
      if (x == 0 && y == 0) {
        px[0] = 128, px[1] = 64, px[2] = 32, px[3] = 129; /* (1, 0.5, 0.25) */
      }
      if (x == 1 && y == 0) {
        px[0] = px[1] = px[2] = 50, px[3] = 0; /* black, whatever the mantissas */
      }
      for (int k = 0; k < 4; k++) {
        p.rgbe.append(px[k]);
      }
      const float f = px[3] == 0 ? 0.0f : float(std::ldexp(1.0, int(px[3]) - 136));
      for (int k = 0; k < 3; k++) {
        p.rgb.append(float(px[k]) * f);
      }
    }
  }
  return p;
}

Vector<uint8_t> flatFile(const Pixels &p)
{
  Vector<uint8_t> out = header(p.width, p.height);
  for (size_t i = 0; i < p.rgbe.size(); i++) {
    out.append(p.rgbe[int(i)]);
  }
  return out;
}

Vector<uint8_t> rleFile(const Pixels &p)
{
  Vector<uint8_t> out = header(p.width, p.height);
  Vector<uint8_t> channel;
  channel.resize(p.width);
  for (uint32_t y = 0; y < p.height; y++) {
    out.append(2);
    out.append(2);
    out.append(uint8_t(p.width >> 8));
    out.append(uint8_t(p.width & 0xff));
    for (int k = 0; k < 4; k++) {
      for (uint32_t x = 0; x < p.width; x++) {
        channel[int(x)] = p.rgbe[int((y * p.width + x) * 4 + k)];
      }
      encodeChannel(out, channel.data(), p.width);
    }
  }
  return out;
}

coredcc::Result<HdrImage> read(const Vector<uint8_t> &bytes)
{
  return readHdr(bytes.data(), bytes.size());
}

bool same(const HdrImage &image, const Pixels &p)
{
  return image.width == p.width && image.height == p.height && image.rgb.size() == p.rgb.size() &&
         memcmp(image.rgb.data(), p.rgb.data(), p.rgb.size() * sizeof(float)) == 0;
}

void caseHdr()
{
  /* Run-length scanlines (8 to 32767 wide), flat ones at the same width, and flat ones too narrow to encode. */
  const Pixels p = makePixels(40, 5);
  const Vector<uint8_t> rle = rleFile(p);
  CHECK(rle.size() < flatFile(p).size());
  coredcc::Result<HdrImage> r = read(rle);
  CHECK(r.ok() && same(r.value(), p));
  CHECK(r.ok() && r.value().rgb[0] == 1.0f && r.value().rgb[1] == 0.5f && r.value().rgb[2] == 0.25f);
  CHECK(r.ok() && r.value().rgb[3] == 0.0f);
  r = read(flatFile(p));
  CHECK(r.ok() && same(r.value(), p));
  const Pixels narrow = makePixels(5, 3);
  r = read(flatFile(narrow));
  CHECK(r.ok() && same(r.value(), narrow));
  /* The largest RGBE value is finite in float. */
  Pixels big = makePixels(1, 1);
  big.rgbe[0] = big.rgbe[1] = big.rgbe[2] = big.rgbe[3] = 255;
  r = read(flatFile(big));
  CHECK(r.ok() && std::isfinite(r.value().rgb[0]) && r.value().rgb[0] > 1e38f);

  /* What it refuses. */
  Vector<uint8_t> bad;
  append(bad, "P6\n40 5\n255\n");
  REFUSED(read(bad).status(), StatusCode::InvalidArgument, "not a Radiance .hdr file");
  bad = header(8, 1, "32-bit_rle_xyze");
  REFUSED(read(bad).status(), StatusCode::Unsupported, "only 32-bit_rle_rgbe is read");
  bad.clear();
  append(bad, "#?RADIANCE\n\n+Y 1 +X 8\n");
  REFUSED(read(bad).status(), StatusCode::Unsupported, "only -Y and +X");
  bad = header(0, 1);
  REFUSED(read(bad).status(), StatusCode::InvalidArgument, "each side goes from 1");
  bad.clear();
  append(bad, "#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n");
  REFUSED(read(bad).status(), StatusCode::InvalidArgument, "the header doesn't end");
  Vector<uint8_t> cut;
  for (size_t i = 0; i < rle.size() - 10; i++) {
    cut.append(rle[int(i)]);
  }
  REFUSED(read(cut).status(), StatusCode::InvalidArgument, "the image ends in row 4");
  for (uint8_t count : {uint8_t(128 + 20), uint8_t(0)}) {
    bad = header(8, 1);
    for (uint8_t b : {uint8_t(2), uint8_t(2), uint8_t(0), uint8_t(8), count, uint8_t(1)}) {
      bad.append(b);
    }
    REFUSED(read(bad).status(), StatusCode::InvalidArgument, "doesn't fit its 8 pixels");
  }

  /* From a file: a missing one, and one whose name isn't ASCII. */
  REFUSED(readHdrFile("C:/no/such/forgedcc/file.hdr").status(), StatusCode::NotFound, "can't open");
#ifdef _WIN32
  wchar_t dir[MAX_PATH];
  GetTempPathW(MAX_PATH, dir);
  wchar_t wide[MAX_PATH + 32];
  swprintf(wide, MAX_PATH + 32, L"%lsforgedcc_\u00e9t\u00e9.hdr", dir);
  FILE *f = _wfopen(wide, L"wb");
  char utf8[4 * (MAX_PATH + 32)];
  WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, sizeof(utf8), nullptr, nullptr);
#else
  const char *utf8 = "/tmp/forgedcc_\xc3\xa9t\xc3\xa9.hdr";
  FILE *f = fopen(utf8, "wb");
#endif
  CHECK(f != nullptr);
  if (f != nullptr) {
    fwrite(rle.data(), 1, rle.size(), f);
    fclose(f);
    r = readHdrFile(utf8);
    CHECK(r.ok() && same(r.value(), p));
#ifdef _WIN32
    _wremove(wide);
#else
    remove(utf8);
#endif
  }
  printf("hdr: %zu bytes run-length encoded, %zu flat\n", rle.size(), flatFile(p).size());
}

/* ---- Harmonics ---- */

/* Points spread over the sphere (a Fibonacci lattice). */
Vector<double3> spherePoints(int count)
{
  Vector<double3> points;
  for (int i = 0; i < count; i++) {
    const double z = 1.0 - 2.0 * (i + 0.5) / count;
    const double r = std::sqrt(1.0 - z * z), phi = i * 2.39996322972865332;
    points.append(double3(r * std::cos(phi), r * std::sin(phi), z));
  }
  return points;
}

Vector<float> imageOf(uint32_t width, uint32_t height, double3 (*radiance)(const double3 &))
{
  Vector<float> rgb;
  for (uint32_t y = 0; y < height; y++) {
    const double theta = kPi * (y + 0.5) / height;
    for (uint32_t x = 0; x < width; x++) {
      const double phi = 2.0 * kPi * ((x + 0.5) / width - 0.5);
      const double3 L = radiance(double3(std::sin(theta) * std::cos(phi), std::sin(theta) * std::sin(phi), std::cos(theta)));
      rgb.append(float(L[0]));
      rgb.append(float(L[1]));
      rgb.append(float(L[2]));
    }
  }
  return rgb;
}

double3 upperHemisphere(const double3 &d)
{
  return d[2] > 0.0 ? double3(1, 1, 1) : double3(0, 0, 0);
}

double3 constant(const double3 &)
{
  return double3(0.7, 0.2, 0.05);
}

/* Linear in the direction, with every component in play: a + M d. */
double3 linear(const double3 &d)
{
  return double3(0.6 + 0.3 * d[0] + 0.1 * d[1] + 0.2 * d[2], 0.5 - 0.1 * d[0] + 0.25 * d[1] + 0.15 * d[2],
                 0.4 + 0.05 * d[0] - 0.2 * d[1] + 0.3 * d[2]);
}

void caseSh()
{
  /* One bright hemisphere: the rows split at the horizon, so the pixels are the step exactly, and its
   * irradiance π(1 + z)/2 lies in the first two bands (band 2 of a step is zero). */
  const Vector<float> hemi = imageOf(128, 64, upperHemisphere);
  const IrradianceSh h = projectIrradiance(hemi.data(), 128, 64);
  /* A constant: π times it. */
  const Vector<float> flat = imageOf(8, 4, constant);
  const IrradianceSh c = projectIrradiance(flat.data(), 8, 4);
  /* Linear: π a + (2π/3) M n, up to sampling L at the pixels' centres. */
  const Vector<float> lin = imageOf(512, 256, linear);
  const IrradianceSh l = projectIrradiance(lin.data(), 512, 256);
  double worstH = 0.0, worstC = 0.0, worstL = 0.0;
  for (const double3 &n : spherePoints(200)) {
    const double3 eh = h.irradiance(n), ec = c.irradiance(n), el = l.irradiance(n);
    const double3 a = linear(double3(0, 0, 0)), mn = linear(n) - a;
    const double3 expectL = a * kPi + mn * (2.0 * kPi / 3.0);
    for (int k = 0; k < 3; k++) {
      worstH = std::fmax(worstH, std::fabs(eh[k] - kPi * (1.0 + n[2]) / 2.0));
      worstC = std::fmax(worstC, std::fabs(ec[k] - kPi * constant(n)[k]));
      worstL = std::fmax(worstL, std::fabs(el[k] - expectL[k]));
    }
  }
  printf("sh: worst irradiance error: hemisphere %.2e, constant %.2e, linear %.2e\n", worstH, worstC, worstL);
  CHECK(worstH <= 1e-6);
  CHECK(worstC <= 1e-6);
  CHECK(worstL <= 1e-4);
}

/* ---- Fitting and half floats ---- */

void caseFit()
{
  HdrImage im;
  im.width = 4;
  im.height = 2;
  for (uint32_t y = 0; y < 2; y++) {
    for (uint32_t x = 0; x < 4; x++) {
      for (int k = 0; k < 3; k++) {
        im.rgb.append(float(x + 10 * y + 100 * k));
      }
    }
  }
  HdrImage f = fitImage(im, 2);
  CHECK(f.width == 2 && f.height == 1);
  CHECK(f.rgb[0] == 5.5f && f.rgb[3] == 7.5f && f.rgb[5] == 207.5f);
  f = fitImage(im, 4);
  CHECK(f.width == 4 && f.height == 2 && f.rgb[3] == im.rgb[3]);
  /* Odd sides: 5 to 3 to 2, and 3 to 2 to 1; a constant stays constant. */
  HdrImage odd;
  odd.width = 5;
  odd.height = 3;
  for (int i = 0; i < 5 * 3 * 3; i++) {
    odd.rgb.append(2.5f);
  }
  f = fitImage(odd, 2);
  CHECK(f.width == 2 && f.height == 1 && f.rgb.size() == 6);
  for (size_t i = 0; i < f.rgb.size(); i++) {
    CHECK(f.rgb[int(i)] == 2.5f);
  }

  /* Half floats round to the nearest, ties to even. */
  CHECK(floatToHalf(1.0f) == 0x3c00 && floatToHalf(-2.0f) == 0xc000 && floatToHalf(0.1f) == 0x2e66);
  CHECK(floatToHalf(65504.0f) == 0x7bff && floatToHalf(65519.0f) == 0x7bff && floatToHalf(65520.0f) == 0x7c00);
  CHECK(floatToHalf(1.0f + 1.0f / 2048) == 0x3c00 && floatToHalf(1.0f + 3.0f / 2048) == 0x3c02);
  CHECK(floatToHalf(std::ldexp(1.0f, -24)) == 0x0001 && floatToHalf(std::ldexp(1.0f, -25)) == 0x0000);
  CHECK(floatToHalf(std::ldexp(1.5f, -25)) == 0x0001 && floatToHalf(std::ldexp(1.0f, -14)) == 0x0400);
  CHECK(floatToHalf(INFINITY) == 0x7c00 && (floatToHalf(NAN) & 0x7c00) == 0x7c00 && (floatToHalf(NAN) & 0x3ff) != 0);
}

void casePrepare()
{
  /* A constant becomes a small constant image, with π times it as irradiance. */
  Environment e;
  e.color = float3(0.25f, 0.3f, 0.4f);
  PreparedEnvironment p;
  CHECK(prepareEnvironment(e, 8192, &p).ok());
  CHECK(p.width == 8 && p.height == 4 && p.rgba.size() == 8 * 4 * 4);
  bool constantTexels = true;
  for (int i = 0; i < 8 * 4; i++) {
    constantTexels = constantTexels && p.rgba[i * 4] == floatToHalf(0.25f) && p.rgba[i * 4 + 1] == floatToHalf(0.3f) &&
                     p.rgba[i * 4 + 2] == floatToHalf(0.4f) && p.rgba[i * 4 + 3] == 0x3c00;
  }
  CHECK(constantTexels);
  const double3 ec = p.sh.irradiance(double3(0.6, 0.0, 0.8));
  CHECK(std::fabs(ec[2] - kPi * double(0.4f)) < 1e-6);

  /* Above 65504, infinity included, becomes 65504; the harmonics stay finite. */
  e.kind = EnvironmentKind::Image;
  e.width = 16;
  e.height = 8;
  e.image.resize(16 * 8 * 3);
  for (int i = 0; i < 16 * 8 * 3; i++) {
    e.image[i] = 0.5f;
  }
  e.image[0] = 1e6f;
  e.image[1] = INFINITY;
  e.image[2] = 3.4e38f;
  CHECK(prepareEnvironment(e, 8192, &p).ok());
  CHECK(p.width == 16 && p.rgba[0] == 0x7bff && p.rgba[1] == 0x7bff && p.rgba[2] == 0x7bff && p.rgba[4] == floatToHalf(0.5f));
  bool finite = true;
  for (const double3 &c : p.sh.c) {
    finite = finite && std::isfinite(c[0]) && std::isfinite(c[1]) && std::isfinite(c[2]);
  }
  CHECK(finite);
  /* Fitted to the device's largest texture. */
  CHECK(prepareEnvironment(e, 4, &p).ok() && p.width == 4 && p.height == 2 && p.rgba.size() == 4 * 2 * 4);

  /* The hash: not the intensity; the constant, the kind, and every pixel. */
  const uint64_t h = environmentHash(e);
  Environment same = e;
  same.intensity = 3.0f;
  same.color = float3(1, 1, 1); /* an image's hash doesn't read the constant */
  CHECK(environmentHash(same) == h);
  same.image[100] = 0.25f;
  CHECK(environmentHash(same) != h);
  Environment k1, k2;
  k2.color = float3(0.05f, 0.05f, 0.06f);
  CHECK(environmentHash(k1) != environmentHash(k2) && environmentHash(k1) != h);

  /* What it refuses. */
  Environment nan = e;
  nan.image[(3 * 16 + 5) * 3 + 1] = NAN;
  REFUSED(prepareEnvironment(nan, 8192, &p), StatusCode::InvalidArgument, "pixel (5, 3) is");
  Environment negative = e;
  negative.image[7 * 3] = -1.0f;
  REFUSED(prepareEnvironment(negative, 8192, &p), StatusCode::InvalidArgument, "pixel (7, 0) is -1");
  Environment shortImage = e;
  shortImage.image.resize(10);
  REFUSED(prepareEnvironment(shortImage, 8192, &p), StatusCode::InvalidArgument, "10 floats for 16x8");
}

} // namespace

int main(int argc, char **argv)
{
  if (argc != 2) {
    printf("usage: forgedcc_environment_tests <hdr|sh|fit|prepare>\n");
    return 1;
  }
  const char *name = argv[1];
  if (strcmp(name, "hdr") == 0) {
    caseHdr();
  }
  else if (strcmp(name, "sh") == 0) {
    caseSh();
  }
  else if (strcmp(name, "fit") == 0) {
    caseFit();
  }
  else if (strcmp(name, "prepare") == 0) {
    casePrepare();
  }
  else {
    printf("no case \"%s\"\n", name);
    return 1;
  }
  printf("%s: %s\n", name, failures == 0 ? "passed" : "FAILED");
  return failures == 0 ? 0 : 1;
}
