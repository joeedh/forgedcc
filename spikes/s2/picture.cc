#include "picture.h"

#include "pipelines.h"

#include "forgedcc/gpu/layouts.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace s2 {

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using forgedcc::gpu::CompiledProgram;
using forgedcc::gpu::Device;
using forgedcc::gpu::ShaderBinding;
using litestl::util::string;
using litestl::util::Vector;

namespace {

/* ---- The scene, in double (a 4x4 matrix is row-major and acts on column vectors). ---- */

struct V3 {
  double x, y, z;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
V3 operator*(V3 a, V3 b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
V3 normalize(V3 a) { return a * (1.0 / std::sqrt(dot(a, a))); }
double saturate(double v) { return v < 0 ? 0 : v > 1 ? 1 : v; }

struct M4 {
  double m[4][4];
};
M4 mul(const M4 &a, const M4 &b)
{
  M4 r{};
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++)
      for (int k = 0; k < 4; k++)
        r.m[i][j] += a.m[i][k] * b.m[k][j];
  return r;
}
void transform(const M4 &a, const double v[4], double out[4])
{
  for (int i = 0; i < 4; i++)
    out[i] = a.m[i][0] * v[0] + a.m[i][1] * v[1] + a.m[i][2] * v[2] + a.m[i][3] * v[3];
}
/** Gauss-Jordan with partial pivoting. */
M4 inverse(const M4 &in)
{
  double a[4][8];
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 8; j++)
      a[i][j] = j < 4 ? in.m[i][j] : (j - 4 == i ? 1.0 : 0.0);
  for (int c = 0; c < 4; c++) {
    int p = c;
    for (int r = c + 1; r < 4; r++)
      if (std::fabs(a[r][c]) > std::fabs(a[p][c]))
        p = r;
    for (int j = 0; j < 8; j++)
      std::swap(a[c][j], a[p][j]);
    const double d = a[c][c];
    for (int j = 0; j < 8; j++)
      a[c][j] /= d;
    for (int r = 0; r < 4; r++)
      if (r != c) {
        const double f = a[r][c];
        for (int j = 0; j < 8; j++)
          a[r][j] -= f * a[c][j];
      }
  }
  M4 out{};
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++)
      out.m[i][j] = a[i][j + 4];
  return out;
}
M4 lookAt(V3 eye, V3 target, V3 up)
{
  const V3 f = normalize(target - eye), r = normalize(cross(f, up)), u = cross(r, f);
  return M4{{{r.x, r.y, r.z, -dot(r, eye)}, {u.x, u.y, u.z, -dot(u, eye)}, {-f.x, -f.y, -f.z, dot(f, eye)}, {0, 0, 0, 1}}};
}
/** WebGPU clip space: z from 0 (near) to 1 (far). */
M4 perspective(double fovY, double aspect, double n, double f)
{
  const double t = 1.0 / std::tan(fovY / 2);
  return M4{{{t / aspect, 0, 0, 0}, {0, t, 0, 0}, {0, 0, f / (n - f), n * f / (n - f)}, {0, 0, -1, 0}}};
}

constexpr int kSize = 256;
constexpr int kShadowSize = 512;
constexpr double kShadowExtent = 3.0, kShadowSpan = 20.0;

struct Scene {
  V3 eye{0.0, 1.0, 5.0};
  V3 target{0.0, -0.3, 0.0};
  double exposure = 1.0;
  V3 sunDir = normalize(V3{0.4, 1.0, 0.3}); /* towards the sun */
  double sunIntensity = 3.0;
  V3 sunColor{1.0, 0.95, 0.9};
  double envIntensity = 1.0;
  V3 pointPos{2.0, 2.0, 2.0};
  double pointIntensity = 6.0;
  V3 pointColor{1.0, 0.9, 0.8};
  V3 env{0.2, 0.25, 0.3};      /* the constant environment */
  double lutA = 0.9, lutB = 0.05; /* the constant BRDF lookup */
  V3 baseColor{0.8, 0.3, 0.2};
  double metallic = 0.1, roughness = 0.4;

  M4 viewProj, invViewProj, sunViewProj, invSunViewProj;

  Scene()
  {
    viewProj = mul(perspective(40.0 * 3.14159265358979 / 180.0, 1.0, 0.1, 20.0), lookAt(eye, target, {0, 1, 0}));
    invViewProj = inverse(viewProj);
    /* The sun's orthographic shadow camera: x, y over +-3, depth over 20 from 10 towards the sun. */
    const V3 f = sunDir * -1.0, r = normalize(cross(f, {0, 1, 0})), u = cross(r, f), e = sunDir * 10.0;
    const double s = 1.0 / kShadowExtent, z = 1.0 / kShadowSpan;
    sunViewProj = M4{{{r.x * s, r.y * s, r.z * s, -dot(r, e) * s},
                      {u.x * s, u.y * s, u.z * s, -dot(u, e) * s},
                      {f.x * z, f.y * z, f.z * z, -dot(f, e) * z},
                      {0, 0, 0, 1}}};
    invSunViewProj = inverse(sunViewProj);
  }
};

struct Hit {
  bool found = false, sphere = false;
  double t = 1e30;
  V3 p{}, n{0, 1, 0};
};

/* pbr.slang's traceScene: a unit sphere at the origin, the plane y = -1. */
Hit trace(V3 o, V3 d)
{
  Hit h;
  const double b = dot(o, d), c = dot(o, o) - 1.0, disc = b * b - c;
  if (disc >= 0) {
    const double t = -b - std::sqrt(disc);
    if (t > 0) {
      h = {true, true, t, o + d * t, normalize(o + d * t)};
    }
  }
  if (std::fabs(d.y) > 1e-6) {
    const double t = (-1.0 - o.y) / d.y;
    if (t > 0 && t < h.t) {
      h = {true, false, t, o + d * t, {0, 1, 0}};
    }
  }
  return h;
}

/** The pixel's ray, as shadeFragment builds it. */
void pixelRay(const Scene &sc, int px, int py, V3 *origin, V3 *dir)
{
  const double nx = (px + 0.5) / kSize * 2 - 1, ny = 1 - (py + 0.5) / kSize * 2;
  const double nearC[4] = {nx, ny, 0, 1}, farC[4] = {nx, ny, 1, 1};
  double a[4], b[4];
  transform(sc.invViewProj, nearC, a);
  transform(sc.invViewProj, farC, b);
  *origin = V3{a[0] / a[3], a[1] / a[3], a[2] / a[3]};
  *dir = normalize(V3{b[0] / b[3], b[1] / b[3], b[2] / b[3]} - *origin);
}

/** How far the sun's ray from @p p passes from the sphere's center; > 1 means lit by margin. */
double sunRayClearance(const Scene &sc, V3 p)
{
  const V3 toCenter = V3{0, 0, 0} - p;
  const double along = dot(toCenter, sc.sunDir);
  if (along <= 0) {
    return 1e9;
  }
  const V3 off = toCenter - sc.sunDir * along;
  return std::sqrt(dot(off, off));
}

V3 directLight(const Scene &sc, V3 n, V3 v, V3 l, V3 radiance)
{
  const double kPi = 3.14159265358979;
  const V3 h = normalize(v + l);
  const double NoV = std::fabs(dot(n, v)) + 1e-5, NoL = saturate(dot(n, l)), NoH = saturate(dot(n, h)),
               VoH = saturate(dot(v, h));
  const V3 nxh = cross(n, h);
  const double r = std::fmax(sc.roughness, 0.02), alpha = r * r;
  const double a = NoH * alpha, k = alpha / (dot(nxh, nxh) + a * a), D = k * k / kPi;
  const double a2 = alpha * alpha;
  const double V = 0.5 / (NoL * std::sqrt((NoV - NoV * a2) * NoV + a2) + NoV * std::sqrt((NoL - NoL * a2) * NoL + a2));
  const V3 f0 = V3{0.04, 0.04, 0.04} * (1 - sc.metallic) + sc.baseColor * sc.metallic;
  const double f5 = std::pow(1 - VoH, 5.0);
  const V3 F = V3{f5, f5, f5} + f0 * (1 - f5);
  const V3 specular = F * (D * V);
  const V3 diffuse = (V3{1, 1, 1} - F) * sc.baseColor * ((1 - sc.metallic) / kPi);
  return (diffuse + specular) * radiance * NoL;
}

/** pbr.slang's shade and toneMap, with the shadow decided analytically. */
V3 referenceColor(const Scene &sc, const Hit &h, bool sunLit)
{
  const V3 v = normalize(sc.eye - h.p);
  const V3 f0 = V3{0.04, 0.04, 0.04} * (1 - sc.metallic) + sc.baseColor * sc.metallic;
  const V3 ambSpec = sc.env * (f0 * sc.lutA + V3{sc.lutB, sc.lutB, sc.lutB});
  const V3 ambDiff = sc.env * sc.baseColor * (1 - sc.metallic);
  V3 color = (ambSpec + ambDiff) * sc.envIntensity;
  if (sunLit) {
    color = color + directLight(sc, h.n, v, sc.sunDir, sc.sunColor * sc.sunIntensity);
  }
  const V3 toPoint = sc.pointPos - h.p;
  const double d2 = dot(toPoint, toPoint);
  color = color + directLight(sc, h.n, v, toPoint * (1 / std::sqrt(d2)), sc.pointColor * (sc.pointIntensity / d2));
  const V3 x = color * sc.exposure;
  return {x.x / (1 + x.x), x.y / (1 + x.y), x.z / (1 + x.z)};
}

struct Probe {
  int px, py;
  const char *what;
  bool sunLit;
};

/** Five pixels away from shadow edges: two lit on the sphere, one lit on the plane, two in shadow. */
Vector<Probe> choosePixels(const Scene &sc)
{
  Probe best[5] = {{-1, -1, "sphere, lit, near the center", true},
                   {-1, -1, "sphere, lit, upper", true},
                   {-1, -1, "plane, lit", true},
                   {-1, -1, "plane, deepest shadow", false},
                   {-1, -1, "plane, shadow", false}};
  double score[5] = {1e9, 1e9, 1e9, 1e9, 1e9};
  const auto consider = [&](int i, int px, int py, double s) {
    if (s < score[i]) {
      score[i] = s;
      best[i].px = px;
      best[i].py = py;
    }
  };
  for (int py = 2; py < kSize; py += 4) {
    for (int px = 2; px < kSize; px += 4) {
      V3 o, d;
      pixelRay(sc, px, py, &o, &d);
      const Hit h = trace(o, d);
      if (!h.found) {
        continue;
      }
      const double cx = px - kSize / 2.0, cy = py - kSize / 2.0;
      if (h.sphere && dot(h.n, sc.sunDir) > 0.5) {
        consider(0, px, py, cx * cx + cy * cy);
        consider(1, px, py, cx * cx + (cy + 40) * (cy + 40));
      } else if (!h.sphere) {
        const double clear = sunRayClearance(sc, h.p);
        if (clear > 1.3) {
          consider(2, px, py, (px - 40.0) * (px - 40.0) + (py - 220.0) * (py - 220.0));
        } else if (clear < 0.7) {
          consider(3, px, py, clear);
        }
      }
    }
  }
  /* The second shadowed pixel: still deep, but at least 16 pixels from the first. */
  for (int py = 2; py < kSize; py += 4) {
    for (int px = 2; px < kSize; px += 4) {
      V3 o, d;
      pixelRay(sc, px, py, &o, &d);
      const Hit h = trace(o, d);
      const int dx = px - best[3].px, dy = py - best[3].py;
      if (h.found && !h.sphere && dx * dx + dy * dy >= 256 && sunRayClearance(sc, h.p) < 0.7) {
        consider(4, px, py, std::fabs(dx) + std::fabs(dy) > 40 ? 1e8 : sunRayClearance(sc, h.p));
      }
    }
  }
  Vector<Probe> out;
  for (const Probe &p : best) {
    if (p.px >= 0) {
      out.append(p);
    }
  }
  return out;
}

/* ---- The GPU side. ---- */

void store(float *dst, const M4 &m)
{
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++)
      dst[i * 4 + j] = float(m.m[i][j]);
}
void store(float *dst, V3 v, double w)
{
  dst[0] = float(v.x);
  dst[1] = float(v.y);
  dst[2] = float(v.z);
  dst[3] = float(w);
}

uint16_t toHalf(float f)
{
  uint32_t x;
  memcpy(&x, &f, 4);
  const uint32_t sign = (x >> 16) & 0x8000;
  const int exp = int((x >> 23) & 0xff) - 127 + 15;
  uint32_t mant = x & 0x7fffff;
  if (exp <= 0) {
    return uint16_t(sign);
  }
  if (exp >= 31) {
    return uint16_t(sign | 0x7c00);
  }
  mant += 0x1000; /* round to nearest */
  if (mant & 0x800000) {
    mant = 0;
    return uint16_t(sign | ((exp + 1) << 10));
  }
  return uint16_t(sign | (exp << 10) | (mant >> 13));
}
float fromHalf(uint16_t h)
{
  const uint32_t sign = uint32_t(h & 0x8000) << 16, exp = (h >> 10) & 0x1f, mant = h & 0x3ff;
  uint32_t x;
  if (exp == 0) {
    const float f = std::ldexp(float(mant), -24);
    return sign ? -f : f;
  }
  x = exp == 31 ? (sign | 0x7f800000 | (mant << 13)) : (sign | ((exp - 15 + 127) << 23) | (mant << 13));
  float f;
  memcpy(&f, &x, 4);
  return f;
}

int entryIndex(const CompiledProgram &p, const char *name)
{
  for (int i = 0; i < int(p.entryPoints.size()); i++) {
    if (strcmp(p.entryPoints[i].name.c_str(), name) == 0) {
      return i;
    }
  }
  return -1;
}

/** What each binding name of pbr_main is bound to. */
struct Resources {
  WGPUBuffer camera, lights, material, shadowView;
  WGPUTextureView shadowMap, environment, brdfLut;
  WGPUSampler comparison, linear;

  bool entryFor(const ShaderBinding &b, WGPUBindGroupEntry *e) const
  {
    const char *n = b.name.c_str();
    *e = WGPU_BIND_GROUP_ENTRY_INIT;
    e->binding = b.binding;
    if (strcmp(n, "camera") == 0) e->buffer = camera;
    else if (strcmp(n, "lights") == 0) e->buffer = lights;
    else if (strcmp(n, "material") == 0) e->buffer = material;
    else if (strcmp(n, "shadowView") == 0) e->buffer = shadowView;
    else if (strcmp(n, "lights.shadowMap") == 0) e->textureView = shadowMap;
    else if (strcmp(n, "lights.environment") == 0) e->textureView = environment;
    else if (strcmp(n, "lights.brdfLut") == 0) e->textureView = brdfLut;
    else if (strcmp(n, "lights.shadowSampler") == 0) e->sampler = comparison;
    else if (strcmp(n, "lights.linearSampler") == 0) e->sampler = linear;
    else return false;
    if (e->buffer != nullptr) {
      e->size = b.size;
    }
    return true;
  }
};

/** One bind group per group of @p layout, for the bindings the masked entry points use. */
Status makeBindGroups(Device &dev, const CompiledProgram &p, const forgedcc::gpu::ProgramLayout &layout, uint32_t mask,
                      const Resources &res, Vector<WGPUBindGroup> *out)
{
  for (int g = 0; g < layout.groupCount(); g++) {
    Vector<WGPUBindGroupEntry> entries;
    for (const ShaderBinding &b : p.bindings) {
      if (int(b.group) != g || (b.usedBy & mask) == 0) {
        continue;
      }
      WGPUBindGroupEntry e;
      if (!res.entryFor(b, &e)) {
        return Status::error(StatusCode::NotFound, string("nothing to bind to ") + b.name.c_str());
      }
      entries.append(e);
    }
    WGPUBindGroupDescriptor desc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    desc.layout = layout.group(g);
    desc.entryCount = entries.size();
    desc.entries = entries.size() ? entries.data() : nullptr;
    out->append(wgpuDeviceCreateBindGroup(dev.device(), &desc));
  }
  return Status();
}

WGPUBuffer uniformBuffer(Device &dev, const void *data, uint64_t bytes)
{
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.size = bytes;
  bd.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
  WGPUBuffer b = wgpuDeviceCreateBuffer(dev.device(), &bd);
  wgpuQueueWriteBuffer(dev.queue(), b, 0, data, bytes);
  return b;
}

/** A 1x1 rgba16float texture (or cube, six layers) of one color. */
WGPUTexture constantTexture(Device &dev, const float rgba[4], bool cube, WGPUTextureView *view)
{
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.size = {1, 1, cube ? 6u : 1u};
  td.format = WGPUTextureFormat_RGBA16Float;
  td.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
  WGPUTexture t = wgpuDeviceCreateTexture(dev.device(), &td);
  uint16_t texel[4];
  for (int i = 0; i < 4; i++) {
    texel[i] = toHalf(rgba[i]);
  }
  for (uint32_t layer = 0; layer < td.size.depthOrArrayLayers; layer++) {
    WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dst.texture = t;
    dst.origin = {0, 0, layer};
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.bytesPerRow = 8;
    layout.rowsPerImage = 1;
    const WGPUExtent3D one = {1, 1, 1};
    wgpuQueueWriteTexture(dev.queue(), &dst, texel, 8, &layout, &one);
  }
  WGPUTextureViewDescriptor vd = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
  vd.dimension = cube ? WGPUTextureViewDimension_Cube : WGPUTextureViewDimension_2D;
  *view = wgpuTextureCreateView(t, &vd);
  return t;
}

Status writePfm(const char *path, const Vector<float> &rgba)
{
  FILE *f = fopen(path, "wb");
  if (f == nullptr) {
    return Status::error(StatusCode::NotFound, string("can't write ") + path);
  }
  fprintf(f, "PF\n%d %d\n-1.0\n", kSize, kSize);
  for (int y = kSize - 1; y >= 0; y--) {
    for (int x = 0; x < kSize; x++) {
      fwrite(&rgba[(y * kSize + x) * 4], sizeof(float), 3, f);
    }
  }
  fclose(f);
  return Status();
}

} // namespace

Status pictureCheck(Device &dev, const CompiledProgram &program, const char *pfmPath)
{
  const Scene sc;
  const int vs = entryIndex(program, "fullscreenVertex"), fs = entryIndex(program, "shadeFragment"),
            sfs = entryIndex(program, "shadowFragment");
  if (vs < 0 || fs < 0 || sfs < 0) {
    return Status::error(StatusCode::NotFound, "pbr_main lacks an entry point");
  }
  const uint32_t shadeMask = 1u << vs | 1u << fs, shadowMask = 1u << vs | 1u << sfs;

  /* The uniform blocks, laid out as WGSL's uniform rules place them; sizes checked against the
   * reflection. */
  float camera[20] = {}, lights[32] = {}, material[12] = {}, shadowView[20] = {};
  store(camera, sc.invViewProj);
  store(camera + 16, sc.eye, sc.exposure);
  store(lights, sc.sunDir, sc.sunIntensity);
  store(lights + 4, sc.sunColor, sc.envIntensity);
  store(lights + 8, sc.pointPos, sc.pointIntensity);
  store(lights + 12, sc.pointColor, 0.0 /* envMaxMip */);
  store(lights + 16, sc.sunViewProj);
  store(material, sc.baseColor, sc.metallic);
  material[4] = float(sc.roughness);
  store(shadowView, sc.invSunViewProj);
  store(shadowView + 16, sc.sunDir * -1.0, 0.0);
  const struct {
    const char *name;
    uint64_t bytes;
  } sizes[] = {{"camera", sizeof(camera)}, {"lights", sizeof(lights)}, {"material", sizeof(material)},
               {"shadowView", sizeof(shadowView)}};
  for (const auto &want : sizes) {
    for (const ShaderBinding &b : program.bindings) {
      if (strcmp(b.name.c_str(), want.name) == 0 && b.size != want.bytes) {
        char buf[96];
        snprintf(buf, sizeof(buf), "%s is %llu bytes in the reflection, %llu here", want.name,
                 (unsigned long long)b.size, (unsigned long long)want.bytes);
        return Status::error(StatusCode::Internal, buf);
      }
    }
  }

  WGPUDevice d = dev.device();
  dev.pushErrorScopes();
  Resources res{};
  res.camera = uniformBuffer(dev, camera, sizeof(camera));
  res.lights = uniformBuffer(dev, lights, sizeof(lights));
  res.material = uniformBuffer(dev, material, sizeof(material));
  res.shadowView = uniformBuffer(dev, shadowView, sizeof(shadowView));

  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.size = {kShadowSize, kShadowSize, 1};
  td.format = WGPUTextureFormat_Depth32Float;
  td.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
  WGPUTexture shadowTex = wgpuDeviceCreateTexture(d, &td);
  res.shadowMap = wgpuTextureCreateView(shadowTex, nullptr);
  const float env[4] = {float(sc.env.x), float(sc.env.y), float(sc.env.z), 1.0f};
  const float lut[4] = {float(sc.lutA), float(sc.lutB), 0.0f, 1.0f};
  WGPUTexture envTex = constantTexture(dev, env, true, &res.environment);
  WGPUTexture lutTex = constantTexture(dev, lut, false, &res.brdfLut);
  WGPUSamplerDescriptor sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
  sd.compare = WGPUCompareFunction_LessEqual;
  res.comparison = wgpuDeviceCreateSampler(d, &sd);
  sd = WGPU_SAMPLER_DESCRIPTOR_INIT;
  sd.magFilter = WGPUFilterMode_Linear;
  sd.minFilter = WGPUFilterMode_Linear;
  res.linear = wgpuDeviceCreateSampler(d, &sd);

  td.size = {kSize, kSize, 1};
  td.format = WGPUTextureFormat_RGBA16Float;
  td.usage = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_CopySrc;
  WGPUTexture colorTex = wgpuDeviceCreateTexture(d, &td);
  WGPUTextureView colorView = wgpuTextureCreateView(colorTex, nullptr);
  const uint64_t rowBytes = kSize * 8, imageBytes = rowBytes * kSize;
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.size = imageBytes;
  bd.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
  WGPUBuffer readback = wgpuDeviceCreateBuffer(d, &bd);
  Status s = dev.popErrorScopes("the picture's resources");

  /* The two pipelines, each with layouts for only what it reads. */
  Result<WGPUShaderModule> module = s.ok() ? createModule(dev, program.wgsl, nullptr)
                                           : Result<WGPUShaderModule>(Status::error(StatusCode::Internal, "no resources"));
  forgedcc::gpu::ProgramLayout shadeLayout, shadowLayout;
  WGPURenderPipeline shade = nullptr, shadow = nullptr;
  Vector<WGPUBindGroup> shadeGroups, shadowGroups;
  if (!module.ok()) {
    s = module.status();
  }
  if (s.ok()) {
    s = shadeLayout.init(dev, program, shadeMask);
  }
  if (s.ok()) {
    s = shadowLayout.init(dev, program, shadowMask);
  }
  if (s.ok()) {
    Result<WGPURenderPipeline> r = createRenderPipeline(dev, module.value(), shadeLayout.pipelineLayout(), "fullscreenVertex",
                                                        "shadeFragment", WGPUTextureFormat_RGBA16Float,
                                                        WGPUTextureFormat_Undefined);
    s = r.status();
    shade = r.ok() ? r.value() : nullptr;
  }
  if (s.ok()) {
    Result<WGPURenderPipeline> r = createRenderPipeline(dev, module.value(), shadowLayout.pipelineLayout(),
                                                        "fullscreenVertex", "shadowFragment",
                                                        WGPUTextureFormat_Undefined, WGPUTextureFormat_Depth32Float);
    s = r.status();
    shadow = r.ok() ? r.value() : nullptr;
  }
  if (s.ok()) {
    dev.pushErrorScopes();
    s = makeBindGroups(dev, program, shadeLayout, shadeMask, res, &shadeGroups);
    if (s.ok()) {
      s = makeBindGroups(dev, program, shadowLayout, shadowMask, res, &shadowGroups);
    }
    Status scopes = dev.popErrorScopes("the picture's bind groups");
    if (s.ok()) {
      s = std::move(scopes);
    }
  }

  /* The frame: shadow pass, shading pass, copy out. */
  Vector<float> image;
  if (s.ok()) {
    dev.pushErrorScopes();
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(d, nullptr);
    WGPURenderPassDepthStencilAttachment depth = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
    depth.view = res.shadowMap;
    depth.depthLoadOp = WGPULoadOp_Clear;
    depth.depthStoreOp = WGPUStoreOp_Store;
    depth.depthClearValue = 1.0f;
    WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rp.depthStencilAttachment = &depth;
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
    wgpuRenderPassEncoderSetPipeline(pass, shadow);
    for (int g = 0; g < int(shadowGroups.size()); g++) {
      wgpuRenderPassEncoderSetBindGroup(pass, uint32_t(g), shadowGroups[g], 0, nullptr);
    }
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);

    WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    color.view = colorView;
    color.loadOp = WGPULoadOp_Clear;
    color.storeOp = WGPUStoreOp_Store;
    color.clearValue = {0, 0, 0, 1};
    rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rp.colorAttachmentCount = 1;
    rp.colorAttachments = &color;
    pass = wgpuCommandEncoderBeginRenderPass(enc, &rp);
    wgpuRenderPassEncoderSetPipeline(pass, shade);
    for (int g = 0; g < int(shadeGroups.size()); g++) {
      wgpuRenderPassEncoderSetBindGroup(pass, uint32_t(g), shadeGroups[g], 0, nullptr);
    }
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);

    WGPUTexelCopyTextureInfo src = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    src.texture = colorTex;
    WGPUTexelCopyBufferInfo dst = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
    dst.buffer = readback;
    dst.layout.bytesPerRow = uint32_t(rowBytes);
    dst.layout.rowsPerImage = kSize;
    const WGPUExtent3D size = {kSize, kSize, 1};
    wgpuCommandEncoderCopyTextureToBuffer(enc, &src, &dst, &size);
    WGPUCommandBuffer cmds = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(dev.queue(), 1, &cmds);
    wgpuCommandBufferRelease(cmds);
    wgpuCommandEncoderRelease(enc);
    s = dev.popErrorScopes("the picture's frame");

    struct Mapped {
      WGPUMapAsyncStatus status = WGPUMapAsyncStatus_Error;
    } mapped;
    WGPUBufferMapCallbackInfo cb = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
    cb.mode = WGPUCallbackMode_WaitAnyOnly;
    cb.callback = [](WGPUMapAsyncStatus st, WGPUStringView, void *u1, void *) { static_cast<Mapped *>(u1)->status = st; };
    cb.userdata1 = &mapped;
    if (s.ok()) {
      s = dev.wait(wgpuBufferMapAsync(readback, WGPUMapMode_Read, 0, imageBytes, cb), "the picture's readback");
    }
    if (s.ok() && mapped.status == WGPUMapAsyncStatus_Success) {
      const uint16_t *h = static_cast<const uint16_t *>(wgpuBufferGetConstMappedRange(readback, 0, imageBytes));
      for (int i = 0; i < kSize * kSize * 4; i++) {
        image.append(fromHalf(h[i]));
      }
      wgpuBufferUnmap(readback);
    } else if (s.ok()) {
      s = Status::error(StatusCode::Internal, "mapping the picture's readback failed");
    }
  }

  /* The check. */
  int wrong = 0;
  if (s.ok()) {
    for (const Probe &p : choosePixels(sc)) {
      V3 o, dir;
      pixelRay(sc, p.px, p.py, &o, &dir);
      const V3 want = referenceColor(sc, trace(o, dir), p.sunLit);
      const float *got = &image[(p.py * kSize + p.px) * 4];
      const double err = std::fmax(std::fabs(got[0] - want.x), std::fmax(std::fabs(got[1] - want.y), std::fabs(got[2] - want.z)));
      wrong += err > 2e-3;
      printf("[s2]   pixel (%3d,%3d) %-28s GPU (%.4f %.4f %.4f) C++ (%.4f %.4f %.4f) error %.1e\n", p.px, p.py, p.what,
             got[0], got[1], got[2], want.x, want.y, want.z, err);
    }
    Status w = writePfm(pfmPath, image);
    if (!w.ok()) {
      s = std::move(w);
    }
  }

  for (WGPUBindGroup g : shadeGroups) wgpuBindGroupRelease(g);
  for (WGPUBindGroup g : shadowGroups) wgpuBindGroupRelease(g);
  if (shade) wgpuRenderPipelineRelease(shade);
  if (shadow) wgpuRenderPipelineRelease(shadow);
  if (module.ok()) wgpuShaderModuleRelease(module.value());
  for (WGPUBuffer b : {readback, res.camera, res.lights, res.material, res.shadowView}) {
    wgpuBufferDestroy(b);
    wgpuBufferRelease(b);
  }
  for (WGPUTextureView v : {colorView, res.shadowMap, res.environment, res.brdfLut}) wgpuTextureViewRelease(v);
  for (WGPUTexture t : {colorTex, shadowTex, envTex, lutTex}) {
    wgpuTextureDestroy(t);
    wgpuTextureRelease(t);
  }
  wgpuSamplerRelease(res.comparison);
  wgpuSamplerRelease(res.linear);
  if (!s.ok()) {
    return s;
  }
  if (wrong > 0) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%d of the pixels differ from C++ by more than 2e-3", wrong);
    return Status::error(StatusCode::Internal, buf);
  }
  return dev.takeErrors();
}

} // namespace s2
