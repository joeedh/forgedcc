#include "forgedcc/render/environment.h"

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace forgedcc::render {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::Vector;

namespace {

constexpr double kPi = 3.14159265358979323846;
/* The real harmonics' constants: Y00, the band-1 one, and band 2's for xy (and yz, xz), 3z² − 1, x² − y². */
constexpr double kY0 = 0.28209479177387814;
constexpr double kY1 = 0.48860251190291992;
constexpr double kY2xy = 1.0925484305920792;
constexpr double kY2zz = 0.31539156525252005;
constexpr double kY2xx = 0.54627421529603959;
/* Rows and columns limit: an image larger than this is refused rather than allocated. */
constexpr uint32_t kMaxSide = 1u << 16;

#if defined(__clang__)
#define FORGEDCC_PRINTF(f, a) __attribute__((format(printf, f, a)))
#else
#define FORGEDCC_PRINTF(f, a)
#endif

FORGEDCC_PRINTF(2, 3) Status failure(StatusCode code, const char *format, ...)
{
  char buf[256];
  va_list args;
  va_start(args, format);
  vsnprintf(buf, sizeof(buf), format, args);
  va_end(args);
  return Status::error(code, buf);
}

/* A cursor over a .hdr file's bytes. */
struct Reader {
  const uint8_t *data;
  size_t size;
  size_t pos = 0;

  /* The next line, without its '\n'; false at the end. */
  bool line(const char **text, size_t *length)
  {
    if (pos >= size) {
      return false;
    }
    const size_t start = pos;
    while (pos < size && data[pos] != '\n') {
      pos++;
    }
    *text = reinterpret_cast<const char *>(data + start);
    *length = pos - start;
    if (pos < size) {
      pos++;
    }
    return true;
  }
};

bool startsWith(const char *text, size_t length, const char *prefix)
{
  const size_t n = strlen(prefix);
  return length >= n && memcmp(text, prefix, n) == 0;
}

/* One scanline's RGBE bytes, flat or run-length encoded by channel. */
Status readScanline(Reader &r, uint32_t width, uint32_t row, uint8_t *rgbe)
{
  const uint8_t *d = r.data;
  const bool encoded = width >= 8 && width < 32768 && r.pos + 4 <= r.size && d[r.pos] == 2 && d[r.pos + 1] == 2 &&
                       ((uint32_t(d[r.pos + 2]) << 8) | d[r.pos + 3]) == width;
  if (!encoded) {
    if (r.size - r.pos < size_t(width) * 4) {
      return failure(StatusCode::InvalidArgument, "the image ends in row %u", row);
    }
    memcpy(rgbe, d + r.pos, size_t(width) * 4);
    r.pos += size_t(width) * 4;
    return Status();
  }
  r.pos += 4;
  for (int channel = 0; channel < 4; channel++) {
    uint32_t x = 0;
    while (x < width) {
      if (r.pos >= r.size) {
        return failure(StatusCode::InvalidArgument, "the image ends in row %u", row);
      }
      const uint32_t count = d[r.pos++];
      const bool run = count > 128;
      const uint32_t n = run ? count - 128 : count;
      if (n == 0 || x + n > width) {
        return failure(StatusCode::InvalidArgument, "a run of %u in row %u doesn't fit its %u pixels", n, row, width);
      }
      if (r.size - r.pos < (run ? 1 : size_t(n))) {
        return failure(StatusCode::InvalidArgument, "the image ends in row %u", row);
      }
      for (uint32_t i = 0; i < n; i++) {
        rgbe[(x + i) * 4 + uint32_t(channel)] = run ? d[r.pos] : d[r.pos + i];
      }
      r.pos += run ? 1 : n;
      x += n;
    }
  }
  return Status();
}

/* A .hdr file's header: @p r is left at the first scanline. */
Status readHeader(Reader &r, uint32_t *outWidth, uint32_t *outHeight)
{
  const char *text;
  size_t length;
  if (!r.line(&text, &length) || !startsWith(text, length, "#?")) {
    return Status::error(StatusCode::InvalidArgument, "not a Radiance .hdr file: it doesn't start with #?");
  }
  for (;;) {
    if (!r.line(&text, &length)) {
      return Status::error(StatusCode::InvalidArgument, "the header doesn't end");
    }
    if (length == 0 || (length == 1 && text[0] == '\r')) {
      break;
    }
    if (startsWith(text, length, "FORMAT=")) {
      const char *value = text + 7;
      size_t n = length - 7;
      while (n > 0 && (value[n - 1] == '\r' || value[n - 1] == ' ')) {
        n--;
      }
      if (!(n == 15 && memcmp(value, "32-bit_rle_rgbe", 15) == 0)) {
        return failure(StatusCode::Unsupported, "the pixel format is %.*s; only 32-bit_rle_rgbe is read", int(n),
                       value);
      }
    }
  }
  if (!r.line(&text, &length) || length >= 64) {
    return Status::error(StatusCode::InvalidArgument, "the size line is missing");
  }
  char line[64];
  memcpy(line, text, length);
  line[length] = '\0';
  char ya[3], xa[3];
  unsigned height = 0, width = 0;
  if (sscanf(line, "%2s %u %2s %u", ya, &height, xa, &width) != 4) {
    return failure(StatusCode::InvalidArgument, "the size line \"%s\" can't be read", line);
  }
  if (strcmp(ya, "-Y") != 0 || strcmp(xa, "+X") != 0) {
    return failure(StatusCode::Unsupported, "the orientation %s %s isn't read; only -Y and +X", ya, xa);
  }
  if (width == 0 || height == 0 || width > kMaxSide || height > kMaxSide) {
    return failure(StatusCode::InvalidArgument, "an image of %ux%u: each side goes from 1 to %u", width, height,
                   kMaxSide);
  }
  *outWidth = width;
  *outHeight = height;
  return Status();
}

/* Spherical harmonics, without the cosine's convolution, of unit @p n. */
void basis(const double3 &n, double y[9])
{
  const double x = n[0], yy = n[1], z = n[2];
  y[0] = kY0;
  y[1] = kY1 * yy;
  y[2] = kY1 * z;
  y[3] = kY1 * x;
  y[4] = kY2xy * x * yy;
  y[5] = kY2xy * yy * z;
  y[6] = kY2zz * (3.0 * z * z - 1.0);
  y[7] = kY2xy * x * z;
  y[8] = kY2xx * (x * x - yy * yy);
}

/* The integrals over z of the harmonics' factors in z, from 0 to z: 1, z, s, z s, s², 3z² − 1, where
 * s = √(1 − z²). */
struct ZIntegrals {
  double one, z, s, zs, s2, q;
};

ZIntegrals zIntegrals(double z)
{
  const double s = std::sqrt(std::fmax(0.0, 1.0 - z * z));
  return {z, 0.5 * z * z, 0.5 * (z * s + std::asin(z)), -(s * s * s) / 3.0, z - z * z * z / 3.0, z * z * z - z};
}

/* The integrals over φ from 0 to φ of 1, cos φ, sin φ, cos 2φ, sin 2φ. */
struct PhiIntegrals {
  double one, c, s, c2, s2;
};

PhiIntegrals phiIntegrals(double phi)
{
  return {phi, std::sin(phi), -std::cos(phi), 0.5 * std::sin(2.0 * phi), -0.5 * std::cos(2.0 * phi)};
}

} // namespace

/* ---- Radiance .hdr ---- */

Result<HdrImage> readHdr(const uint8_t *data, size_t size)
{
  Reader r{data, size};
  uint32_t width = 0, height = 0;
  Status header = readHeader(r, &width, &height);
  if (!header.ok()) {
    return header;
  }
  HdrImage image;
  image.width = width;
  image.height = height;
  image.rgb.resize(size_t(width) * height * 3);
  Vector<uint8_t> rgbe;
  rgbe.resize(size_t(width) * 4);
  for (uint32_t y = 0; y < height; y++) {
    Status s = readScanline(r, width, y, rgbe.data());
    if (!s.ok()) {
      return s;
    }
    float *out = image.rgb.data() + size_t(y) * width * 3;
    for (uint32_t x = 0; x < width; x++) {
      const uint8_t *p = rgbe.data() + size_t(x) * 4;
      const float f = p[3] == 0 ? 0.0f : std::ldexp(1.0f, int(p[3]) - 136);
      out[x * 3 + 0] = float(p[0]) * f;
      out[x * 3 + 1] = float(p[1]) * f;
      out[x * 3 + 2] = float(p[2]) * f;
    }
  }
  return image;
}

Status readHdrSize(const uint8_t *data, size_t size, uint32_t *width, uint32_t *height)
{
  Reader r{data, size};
  return readHeader(r, width, height);
}

Result<HdrImage> readHdrFile(const char *path)
{
  FILE *f = nullptr;
#ifdef _WIN32
  wchar_t wide[1024];
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, 1024) > 0) {
    f = _wfopen(wide, L"rb");
  }
#else
  f = fopen(path, "rb");
#endif
  if (f == nullptr) {
    return failure(StatusCode::NotFound, "can't open %s", path);
  }
  Vector<uint8_t> bytes;
  uint8_t chunk[65536];
  size_t n;
  while ((n = fread(chunk, 1, sizeof(chunk), f)) > 0) {
    const size_t at = bytes.size();
    bytes.resize(at + n);
    memcpy(bytes.data() + at, chunk, n);
  }
  const bool failed = ferror(f) != 0;
  fclose(f);
  if (failed) {
    return failure(StatusCode::Internal, "can't read %s", path);
  }
  return readHdr(bytes.data(), bytes.size());
}

/* ---- Irradiance ---- */

double3 IrradianceSh::irradiance(const double3 &n) const
{
  double y[9];
  basis(n, y);
  double3 e(0.0, 0.0, 0.0);
  for (int i = 0; i < 9; i++) {
    e += c[i] * y[i];
  }
  for (int k = 0; k < 3; k++) {
    e[k] = std::fmax(e[k], 0.0);
  }
  return e;
}

IrradianceSh projectIrradiance(const float *rgb, uint32_t width, uint32_t height)
{
  /* Each pixel's integral of each harmonic: a product of an integral over z (its row, from the top
   * z = cos(πr/H) down) and one over φ (its column, φ = 2π(u − 1/2)), both exact. */
  Vector<double> rows, columns;
  rows.resize(size_t(height) * 6);
  columns.resize(size_t(width) * 5);
  for (uint32_t r = 0; r < height; r++) {
    const ZIntegrals top = zIntegrals(std::cos(kPi * r / height));
    const ZIntegrals bottom = zIntegrals(std::cos(kPi * (r + 1) / height));
    double *o = rows.data() + size_t(r) * 6;
    o[0] = top.one - bottom.one;
    o[1] = top.z - bottom.z;
    o[2] = top.s - bottom.s;
    o[3] = top.zs - bottom.zs;
    o[4] = top.s2 - bottom.s2;
    o[5] = top.q - bottom.q;
  }
  for (uint32_t c = 0; c < width; c++) {
    const PhiIntegrals a = phiIntegrals(2.0 * kPi * (double(c) / width - 0.5));
    const PhiIntegrals b = phiIntegrals(2.0 * kPi * (double(c + 1) / width - 0.5));
    double *o = columns.data() + size_t(c) * 5;
    o[0] = b.one - a.one;
    o[1] = b.c - a.c;
    o[2] = b.s - a.s;
    o[3] = b.c2 - a.c2;
    o[4] = b.s2 - a.s2;
  }
  double sums[9][3] = {};
  for (uint32_t r = 0; r < height; r++) {
    const double *z = rows.data() + size_t(r) * 6;
    for (uint32_t c = 0; c < width; c++) {
      const double *p = columns.data() + size_t(c) * 5;
      const double w[9] = {kY0 * z[0] * p[0],   kY1 * z[2] * p[2],   kY1 * z[1] * p[0],
                           kY1 * z[2] * p[1],   kY2xx * z[4] * p[4], kY2xy * z[3] * p[2],
                           kY2zz * z[5] * p[0], kY2xy * z[3] * p[1], kY2xx * z[4] * p[3]};
      const float *L = rgb + (size_t(r) * width + c) * 3;
      for (int i = 0; i < 9; i++) {
        sums[i][0] += w[i] * L[0];
        sums[i][1] += w[i] * L[1];
        sums[i][2] += w[i] * L[2];
      }
    }
  }
  /* The clamped cosine's convolution: π, 2π/3 and π/4 for bands 0, 1 and 2. */
  const double band[9] = {kPi, 2.0 * kPi / 3.0, 2.0 * kPi / 3.0, 2.0 * kPi / 3.0, kPi / 4.0,
                          kPi / 4.0, kPi / 4.0, kPi / 4.0, kPi / 4.0};
  IrradianceSh sh;
  for (int i = 0; i < 9; i++) {
    sh.c[i] = double3(sums[i][0], sums[i][1], sums[i][2]) * band[i];
  }
  return sh;
}

/* ---- Fitting and half floats ---- */

HdrImage fitImage(const HdrImage &image, uint32_t maxSize)
{
  HdrImage out = image;
  while (out.width > maxSize || out.height > maxSize) {
    HdrImage half;
    half.width = (out.width + 1) / 2;
    half.height = (out.height + 1) / 2;
    half.rgb.resize(size_t(half.width) * half.height * 3);
    for (uint32_t y = 0; y < half.height; y++) {
      for (uint32_t x = 0; x < half.width; x++) {
        double sum[3] = {0, 0, 0};
        int count = 0;
        for (uint32_t j = 2 * y; j < 2 * y + 2 && j < out.height; j++) {
          for (uint32_t i = 2 * x; i < 2 * x + 2 && i < out.width; i++) {
            const float *p = out.rgb.data() + (size_t(j) * out.width + i) * 3;
            sum[0] += p[0];
            sum[1] += p[1];
            sum[2] += p[2];
            count++;
          }
        }
        float *q = half.rgb.data() + (size_t(y) * half.width + x) * 3;
        for (int k = 0; k < 3; k++) {
          q[k] = float(sum[k] / count);
        }
      }
    }
    out = static_cast<HdrImage &&>(half);
  }
  return out;
}

uint16_t floatToHalf(float f)
{
  uint32_t x;
  memcpy(&x, &f, 4);
  const uint16_t sign = uint16_t((x >> 16) & 0x8000);
  x &= 0x7fffffff;
  if (x > 0x7f800000) {
    return uint16_t(sign | 0x7e00); /* NaN */
  }
  if (x >= 0x477ff000) {
    return uint16_t(sign | 0x7c00); /* 65520 and up round to infinity */
  }
  if (x < 0x38800000) {
    /* Below 2^-14: a subnormal half, m · 2^-24. */
    if (x <= 0x33000000) {
      return sign;
    }
    const uint32_t shift = 126 - (x >> 23);
    const uint32_t m = (x & 0x7fffff) | 0x800000;
    uint32_t h = m >> shift;
    const uint32_t rest = m & ((1u << shift) - 1), halfway = 1u << (shift - 1);
    if (rest > halfway || (rest == halfway && (h & 1))) {
      h++;
    }
    return uint16_t(sign | h);
  }
  uint32_t h = (x - 0x38000000) >> 13;
  const uint32_t rest = x & 0x1fff;
  if (rest > 0x1000 || (rest == 0x1000 && (h & 1))) {
    h++;
  }
  return uint16_t(sign | h);
}

/* ---- The environment ---- */

uint64_t environmentHash(const Environment &e)
{
  uint64_t h = 0xcbf29ce484222325ull;
  auto add = [&](const void *data, size_t n) {
    const uint8_t *p = static_cast<const uint8_t *>(data);
    for (size_t i = 0; i < n; i++) {
      h = (h ^ p[i]) * 0x100000001b3ull;
    }
  };
  add(&e.kind, sizeof(e.kind));
  if (e.kind == EnvironmentKind::Constant) {
    add(&e.color, sizeof(e.color));
  }
  else {
    add(&e.width, sizeof(e.width));
    add(&e.height, sizeof(e.height));
    add(e.image.data(), e.image.size() * sizeof(float));
  }
  return h;
}

Status prepareEnvironment(const Environment &e, uint32_t maxSize, PreparedEnvironment *out)
{
  HdrImage image;
  if (e.kind == EnvironmentKind::Constant) {
    image.width = 8;
    image.height = 4;
    image.rgb.resize(8 * 4 * 3);
    for (int i = 0; i < 8 * 4; i++) {
      for (int k = 0; k < 3; k++) {
        image.rgb[i * 3 + k] = e.color[k];
      }
    }
  }
  else {
    if (e.width == 0 || e.height == 0 || e.image.size() != size_t(e.width) * e.height * 3) {
      return failure(StatusCode::InvalidArgument, "the environment image has %zu floats for %ux%u rgb",
                     e.image.size(), e.width, e.height);
    }
    image.width = e.width;
    image.height = e.height;
    image.rgb = e.image;
  }
  for (size_t i = 0; i < image.rgb.size(); i++) {
    float &v = image.rgb[int(i)];
    if (std::isnan(v) || v < 0.0f) {
      const size_t pixel = i / 3;
      return failure(StatusCode::InvalidArgument, "the environment's pixel (%zu, %zu) is %g; it must be 0 or more",
                     pixel % image.width, pixel / image.width, double(v));
    }
    v = v > kHalfMax ? kHalfMax : v;
  }
  out->sh = projectIrradiance(image.rgb.data(), image.width, image.height);
  const HdrImage fitted = fitImage(image, maxSize < 1 ? 1 : maxSize);
  out->width = fitted.width;
  out->height = fitted.height;
  out->rgba.resize(size_t(fitted.width) * fitted.height * 4);
  const uint16_t one = floatToHalf(1.0f);
  for (size_t i = 0; i < size_t(fitted.width) * fitted.height; i++) {
    for (int k = 0; k < 3; k++) {
      out->rgba[int(i * 4 + k)] = floatToHalf(fitted.rgb[int(i * 3 + k)]);
    }
    out->rgba[int(i * 4 + 3)] = one;
  }
  return Status();
}

} // namespace forgedcc::render
