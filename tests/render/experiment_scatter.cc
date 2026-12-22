/* Experiments B12 to B15 of docs/plans/2026-12-21-subsurface-scattering.md ("Before building"): a prototype of the
 * pass `scatter_blur` on surfaces made on the CPU, without the renderer. Run by hand; not a test.
 *
 *   forgedcc_experiment_scatter warp|hardware cost [size]   B12: the blur's time for 12 to 63 taps
 *   forgedcc_experiment_scatter warp|hardware edge [width]  B13: a sharp shadow edge against the profile, per channel
 *   forgedcc_experiment_scatter warp|hardware tilt          B14: the edge on a plane seen at 15°, 45° and 80°,
 *                                                           taps on the tangent plane or on a disc on the screen
 *   forgedcc_experiment_scatter warp|hardware blend         B15: additive blending into rgba16float
 *
 * The inputs are the plan's targets after the resolve: `light` (rgb w·D, a w), `shape` (rgb w·d), and the prepass's
 * depth (linear here), normal and id. The camera sits at the origin looking down -z, `focal` pixels for a unit at
 * depth 1. The surface is a plane, lit (D = 1) on one side of a line and dark on the other, with w = 1 and the
 * default subsurface (radius (1, 0.2, 0.1) × 0.05 m) through d = ℓ / 4π, which B17 found matches Cycles.
 *
 * The reference for a plane: a normalized blur of a step with Burley's profile R(r) = (e^(-r/d) + e^(-r/3d)) /
 * (8π d r) gives, at a distance a from the line on the lit side, 1 − T(a), and T(a) on the dark side, where T(a) is
 * the share of R beyond a line at distance a. R's marginal across the line is (K0(x/d) + K0(x/3d)) / (4π d), and
 * ∫_A^∞ K0(z) dz = ∫_0^∞ e^(−A cosh t) / cosh t dt =: J(A), so T(a) = (J(a/d) + 3 J(a/3d)) / (4π). J(0) = π/2. */
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/gpu/pipelines.h"
#include "forgedcc/gpu/readback.h"
#include "forgedcc/gpu/textures.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace forgedcc;
using coredcc::Status;

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kMaxTaps = 64;

const char *kBlurWgsl = R"(
struct Params {
  size: vec2u,
  taps: u32,
  mode: u32,
  focal: f32,
  turn: f32,
  pad0: f32,
  pad1: f32,
  table: array<vec4f, 64>,
};
@group(0) @binding(0) var<uniform> u: Params;
@group(0) @binding(1) var lightTex: texture_2d<f32>;
@group(0) @binding(2) var shapeTex: texture_2d<f32>;
@group(0) @binding(3) var depthTex: texture_2d<f32>;
@group(0) @binding(4) var normalTex: texture_2d<f32>;
@group(0) @binding(5) var idTex: texture_2d<u32>;

@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}

fn viewPos(p: vec2f, z: f32) -> vec3f {
  let c = vec2f(u.size) * 0.5;
  return vec3f((p.x - c.x) / u.focal * z, (c.y - p.y) / u.focal * z, -z);
}

fn project(q: vec3f) -> vec2f {
  let c = vec2f(u.size) * 0.5;
  let z = -q.z;
  return vec2f(c.x + q.x / z * u.focal, c.y - q.y / z * u.focal);
}

fn burley(r: f32, d: f32) -> f32 {
  return (exp(-r / d) + exp(-r / (3.0 * d))) / (8.0 * 3.14159265 * d * max(r, 1e-4 * d));
}

fn hash(p: vec2u) -> f32 {
  var h = p.x * 1973u + p.y * 9277u + 26699u;
  h = (h ^ (h >> 13u)) * 1274126177u;
  h = h ^ (h >> 16u);
  return f32(h & 0xffffffu) / 16777216.0;
}

@fragment fn blur(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let p = vec2i(pos.xy);
  let centre = textureLoad(lightTex, p, 0);
  // Not discard: WARP runs a discarded pixel on as a helper, through the whole loop.
  if (centre.a <= 0.0) {
    return vec4f(0.0);
  }
  let own = centre.rgb / centre.a;
  let d = max(textureLoad(shapeTex, p, 0).rgb / centre.a, vec3f(1e-6));
  let z = textureLoad(depthTex, p, 0).r;
  let n = normalize(textureLoad(normalTex, p, 0).xyz);
  let id = textureLoad(idTex, p, 0).r;
  let c = viewPos(pos.xy, z);
  let other = select(vec3f(1.0, 0.0, 0.0), vec3f(0.0, 1.0, 0.0), abs(n.x) > 0.9);
  let t = normalize(cross(n, other));
  let b = cross(n, t);
  let spin = hash(vec2u(p)) * 6.2831853 + u.turn;
  var sum = vec3f(0.0);
  var weights = vec3f(0.0);
  for (var i = 0u; i < u.taps; i++) {
    let e = u.table[i];
    let r = e.x * d[u32(e.y)];
    let angle = spin + f32(i) * 2.39996323;
    let dir = vec2f(cos(angle), sin(angle));
    var q: vec2f;
    if (u.mode == 0u) {
      q = project(c + r * (dir.x * t + dir.y * b));
    } else {
      q = pos.xy + r * u.focal / z * vec2f(dir.x, -dir.y);
    }
    let qi = vec2i(floor(q));
    if (any(qi < vec2i(0)) || any(qi >= vec2i(u.size))) {
      continue;
    }
    let tap = textureLoad(lightTex, qi, 0);
    if (tap.a <= 0.0 || textureLoad(idTex, qi, 0).r != id) {
      continue;
    }
    // The centre's tangent plane's depth along the ray through the tap's pixel centre.
    let ray = viewPos(vec2f(qi) + 0.5, 1.0);
    let along = dot(n, ray);
    let expected = select(1e30, dot(n, c) / along, abs(along) > 1e-6);
    if (abs(textureLoad(depthTex, qi, 0).r - expected) > 0.5 * r) {
      continue;
    }
    let density = vec3f(burley(r, d.x), burley(r, d.y), burley(r, d.z));
    let w = density / max((density.x + density.y + density.z) / 3.0, 1e-30);
    sum += w * tap.rgb / tap.a;
    weights += w;
  }
  var res = select(own, sum / weights, weights > vec3f(0.0));
  // A channel whose d is under half a pixel isn't blurred.
  let pixel = z / u.focal;
  res = select(res, own, d < vec3f(0.5 * pixel));
  return vec4f(res * centre.a, 0.0);
}
)";

/* ---- Halves ------------------------------------------------------------------------------------ */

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
    return uint16_t(sign | 0x7bff);
  }
  uint32_t h = sign | (uint32_t(exp) << 10) | (mant >> 13);
  const uint32_t rest = mant & 0x1fff;
  if (rest > 0x1000 || (rest == 0x1000 && (h & 1))) {
    h++;
  }
  return uint16_t(h);
}

float fromHalf(uint16_t h)
{
  const uint32_t sign = uint32_t(h & 0x8000) << 16;
  const int exp = (h >> 10) & 0x1f;
  const uint32_t mant = h & 0x3ff;
  if (exp == 0) {
    const float v = std::ldexp(float(mant), -24);
    return sign ? -v : v;
  }
  const uint32_t x = sign | (uint32_t(exp - 15 + 127) << 23) | (mant << 13);
  float f;
  memcpy(&f, &x, 4);
  return f;
}

/* ---- The profile ------------------------------------------------------------------------------- */

/* J(A) = ∫_0^∞ e^(−A cosh t) / cosh t dt, by the trapezoid rule. */
double integralJ(double a)
{
  const int n = 6000;
  const double top = 25.0, h = top / n;
  double s = 0.0;
  for (int i = 0; i <= n; i++) {
    const double t = i * h, ch = std::cosh(t);
    const double v = a * ch > 700.0 ? 0.0 : std::exp(-a * ch) / ch;
    s += (i == 0 || i == n) ? 0.5 * v : v;
  }
  return s * h;
}

/* The blurred step at signed distance @p x from the line (lit where x > 0), for a profile of width @p d. */
double stepResponse(double x, double d)
{
  const double a = std::fabs(x);
  const double tail = (integralJ(a / d) + 3.0 * integralJ(a / (3.0 * d))) / (4.0 * kPi);
  return x > 0 ? 1.0 - tail : tail;
}

/* The radius, in units of d, below which a share @p share of the profile lies: 1 − e^(−x)/4 − 3e^(−x/3)/4 = share. */
double inverseShare(double share)
{
  double lo = 0.0, hi = 200.0;
  for (int i = 0; i < 100; i++) {
    const double mid = 0.5 * (lo + hi);
    const double f = 1.0 - 0.25 * std::exp(-mid) - 0.75 * std::exp(-mid / 3.0);
    (f < share ? lo : hi) = mid;
  }
  return 0.5 * (lo + hi);
}

/* ---- The GPU side ------------------------------------------------------------------------------ */

struct Params {
  uint32_t size[2];
  uint32_t taps;
  uint32_t mode;
  float focal;
  float turn;
  float pad[2];
  float table[kMaxTaps][4];
};
static_assert(sizeof(Params) == 32 + 16 * kMaxTaps);

struct Gpu {
  gpu::Device dev;
  WGPURenderPipeline pipeline = nullptr;
  WGPUBuffer params = nullptr;
};

WGPUTexture makeTexture(Gpu &g, uint32_t w, uint32_t h, WGPUTextureFormat format, WGPUTextureUsage extra = {})
{
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.size = {w, h, 1};
  td.format = format;
  td.usage = WGPUTextureUsage(WGPUTextureUsage_CopyDst | WGPUTextureUsage_CopySrc | WGPUTextureUsage_TextureBinding |
                              extra);
  return wgpuDeviceCreateTexture(g.dev.device(), &td);
}

Status setUp(Gpu &g)
{
  coredcc::Result<WGPUShaderModule> m = gpu::createModule(g.dev, kBlurWgsl, nullptr, "scatter blur");
  if (!m.ok()) {
    return m.status();
  }
  WGPUBlendState blend;
  blend.color = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_One};
  blend.alpha = {WGPUBlendOperation_Add, WGPUBlendFactor_One, WGPUBlendFactor_One};
  WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
  target.format = WGPUTextureFormat_RGBA16Float;
  target.blend = &blend;
  target.writeMask = WGPUColorWriteMask(WGPUColorWriteMask_Red | WGPUColorWriteMask_Green | WGPUColorWriteMask_Blue);
  WGPUFragmentState frag = WGPU_FRAGMENT_STATE_INIT;
  frag.module = *m;
  frag.entryPoint = {"blur", WGPU_STRLEN};
  frag.targetCount = 1;
  frag.targets = &target;
  WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
  desc.vertex.module = *m;
  desc.vertex.entryPoint = {"vs", WGPU_STRLEN};
  desc.fragment = &frag;
  g.dev.pushErrorScopes();
  g.pipeline = wgpuDeviceCreateRenderPipeline(g.dev.device(), &desc);
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.size = sizeof(Params);
  bd.usage = WGPUBufferUsage(WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
  g.params = wgpuDeviceCreateBuffer(g.dev.device(), &bd);
  wgpuShaderModuleRelease(*m);
  return g.dev.popErrorScopes("the blur's pipeline");
}

/* A plane through (0, 0, −distance) whose normal is turned by @p tilt from the view about the x axis; lit where the
 * in-plane coordinate across the x axis, v, is above 0. */
struct Scene {
  uint32_t width = 512, height = 512;
  double focal = 1000.0;
  /* 0.13 mm a pixel at the centre: the default red d is 30 pixels, a close-up. */
  double distance = 0.13;
  double tilt = 0.0;
  double d[3] = {0, 0, 0};
  bool edge = true;
  /* Nothing scatters: every pixel's weight is 0. */
  bool none = false;
  /* Per pixel: v, or NaN where the plane isn't seen. */
  std::vector<double> v;
};

struct Inputs {
  WGPUTexture tex[5] = {};
  WGPUTextureView views[5] = {};
  WGPUBindGroup group = nullptr;
};

Status makeInputs(Gpu &g, Scene &s, Inputs *in)
{
  const uint32_t w = s.width, h = s.height;
  std::vector<uint16_t> light(size_t(w) * h * 4, 0), shape(size_t(w) * h * 4, 0), normal(size_t(w) * h * 4, 0);
  std::vector<float> depth(size_t(w) * h, 0.0f);
  std::vector<uint32_t> ids(size_t(w) * h, 0);
  s.v.assign(size_t(w) * h, NAN);
  const double ny = std::sin(s.tilt), nz = std::cos(s.tilt);
  const double vy = std::cos(s.tilt), vz = -std::sin(s.tilt);
  for (uint32_t py = 0; py < h; py++) {
    for (uint32_t px = 0; px < w; px++) {
      const double rx = (px + 0.5 - 0.5 * w) / s.focal, ry = (0.5 * h - py - 0.5) / s.focal, rz = -1.0;
      const double along = ny * ry + nz * rz;
      if (along >= -1e-9 || s.none) {
        continue;
      }
      const double t = (nz * -s.distance) / along;
      const double y = t * ry, z = t * rz + s.distance;
      (void)rx;
      const size_t i = size_t(py) * w + px;
      s.v[i] = vy * y + vz * z;
      const float lit = !s.edge || s.v[i] > 0 ? 1.0f : 0.0f;
      for (int c = 0; c < 3; c++) {
        light[i * 4 + c] = toHalf(lit);
        shape[i * 4 + c] = toHalf(float(s.d[c]));
      }
      light[i * 4 + 3] = toHalf(1.0f);
      normal[i * 4 + 1] = toHalf(float(ny));
      normal[i * 4 + 2] = toHalf(float(nz));
      depth[i] = float(t);
      ids[i] = 1;
    }
  }
  const WGPUTextureFormat formats[5] = {WGPUTextureFormat_RGBA16Float, WGPUTextureFormat_RGBA16Float,
                                        WGPUTextureFormat_R32Float, WGPUTextureFormat_RGBA16Float,
                                        WGPUTextureFormat_R32Uint};
  const void *data[5] = {light.data(), shape.data(), depth.data(), normal.data(), ids.data()};
  const size_t bytes[5] = {light.size() * 2, shape.size() * 2, depth.size() * 4, normal.size() * 2, ids.size() * 4};
  WGPUBindGroupEntry entries[6];
  for (WGPUBindGroupEntry &e : entries) {
    e = WGPU_BIND_GROUP_ENTRY_INIT;
  }
  entries[0].binding = 0;
  entries[0].buffer = g.params;
  entries[0].size = sizeof(Params);
  for (int k = 0; k < 5; k++) {
    in->tex[k] = makeTexture(g, w, h, formats[k]);
    CDCC_TRY(gpu::uploadTexture(g.dev, {in->tex[k]}, data[k], bytes[k]));
    in->views[k] = wgpuTextureCreateView(in->tex[k], nullptr);
    entries[k + 1].binding = uint32_t(k + 1);
    entries[k + 1].textureView = in->views[k];
  }
  WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
  gd.layout = wgpuRenderPipelineGetBindGroupLayout(g.pipeline, 0);
  gd.entryCount = 6;
  gd.entries = entries;
  in->group = wgpuDeviceCreateBindGroup(g.dev.device(), &gd);
  return Status();
}

void release(Inputs &in)
{
  wgpuBindGroupRelease(in.group);
  for (int k = 0; k < 5; k++) {
    wgpuTextureViewRelease(in.views[k]);
    wgpuTextureDestroy(in.tex[k]);
    wgpuTextureRelease(in.tex[k]);
  }
}

/* The taps' radii (in units of d) and channels: a third a channel, each third at stratified shares offset by
 * @p offset in [0, 1). */
void fillTable(Params *p, uint32_t taps, double offset)
{
  int count[3] = {0, 0, 0};
  for (uint32_t i = 0; i < taps; i++) {
    count[i % 3]++;
  }
  int seen[3] = {0, 0, 0};
  for (uint32_t i = 0; i < taps; i++) {
    const int c = int(i % 3);
    const double share = (seen[c]++ + offset) / count[c];
    p->table[i][0] = float(inverseShare(std::min(share, 0.9995)));
    p->table[i][1] = float(c);
    p->table[i][2] = p->table[i][3] = 0.0f;
  }
}

Status waitIdle(Gpu &g)
{
  WGPUQueueWorkDoneCallbackInfo cb = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
  cb.mode = WGPUCallbackMode_WaitAnyOnly;
  cb.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void *, void *) {};
  return g.dev.wait(wgpuQueueOnSubmittedWorkDone(g.dev.queue(), cb), "the queue", 600.0);
}

/* Runs the blur @p passes times into @p target, loaded or cleared to @p base. */
void encodeBlur(Gpu &g, WGPUCommandEncoder enc, WGPUTextureView target, const Inputs &in, int passes, bool clear,
                const float base[4])
{
  for (int k = 0; k < passes; k++) {
    WGPURenderPassColorAttachment c = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    c.view = target;
    c.loadOp = clear && k == 0 ? WGPULoadOp_Clear : WGPULoadOp_Load;
    c.storeOp = WGPUStoreOp_Store;
    c.clearValue = {base[0], base[1], base[2], base[3]};
    WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    rp.colorAttachmentCount = 1;
    rp.colorAttachments = &c;
    WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(enc, &rp);
    wgpuRenderPassEncoderSetPipeline(p, g.pipeline);
    wgpuRenderPassEncoderSetBindGroup(p, 0, in.group, 0, nullptr);
    wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(p);
    wgpuRenderPassEncoderRelease(p);
  }
}

void submit(Gpu &g, WGPUCommandEncoder enc)
{
  WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
  wgpuQueueSubmit(g.dev.queue(), 1, &cmd);
  wgpuCommandBufferRelease(cmd);
  wgpuCommandEncoderRelease(enc);
}

coredcc::Result<gpu::Readback> readBack(Gpu &g, WGPUTexture t)
{
  gpu::ReadbackRing ring(g.dev, 1);
  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(g.dev.device(), nullptr);
  coredcc::Result<int> ticket = ring.copy(enc, {t});
  submit(g, enc);
  if (!ticket.ok()) {
    return ticket.status();
  }
  ring.submitted();
  gpu::Readback out;
  CDCC_TRY(ring.take(*ticket, &out));
  return out;
}

void writeParams(Gpu &g, const Scene &s, uint32_t taps, uint32_t mode, double offset, float turn)
{
  Params p = {};
  p.size[0] = s.width;
  p.size[1] = s.height;
  p.taps = taps;
  p.mode = mode;
  p.focal = float(s.focal);
  p.turn = turn;
  fillTable(&p, taps, offset);
  wgpuQueueWriteBuffer(g.dev.queue(), g.params, 0, &p, sizeof(p));
}

/* The blurred light, averaged over @p samples samples, each with its own offset and turn, as doubles per pixel. */
coredcc::Result<std::vector<double>> blurred(Gpu &g, const Scene &s, const Inputs &in, uint32_t taps, uint32_t mode,
                                             int samples)
{
  std::vector<double> sum(size_t(s.width) * s.height * 3, 0.0);
  WGPUTexture target = makeTexture(g, s.width, s.height, WGPUTextureFormat_RGBA16Float,
                                   WGPUTextureUsage_RenderAttachment);
  WGPUTextureView view = wgpuTextureCreateView(target, nullptr);
  uint64_t state = 0x853c49e6748fea9bull;
  const float zero[4] = {0, 0, 0, 0};
  for (int k = 0; k < samples; k++) {
    state = state * 6364136223846793005ull + 1442695040888963407ull;
    const double offset = samples == 1 ? 0.5 : double(state >> 11) / double(1ull << 53);
    writeParams(g, s, taps, mode, offset, float(2.0 * kPi * k * 0.6180339887));
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(g.dev.device(), nullptr);
    encodeBlur(g, enc, view, in, 1, true, zero);
    submit(g, enc);
    coredcc::Result<gpu::Readback> r = readBack(g, target);
    if (!r.ok()) {
      return r.status();
    }
    const uint16_t *h = reinterpret_cast<const uint16_t *>(r->data.data());
    for (size_t i = 0; i < size_t(s.width) * s.height; i++) {
      for (int c = 0; c < 3; c++) {
        sum[i * 3 + c] += fromHalf(h[i * 4 + c]) / samples;
      }
    }
  }
  wgpuTextureViewRelease(view);
  wgpuTextureDestroy(target);
  wgpuTextureRelease(target);
  return sum;
}

/* The default subsurface's d per channel, in metres: ℓ / 4π (B17). */
void defaultD(double d[3])
{
  const double radius[3] = {1.0, 0.2, 0.1};
  for (int c = 0; c < 3; c++) {
    d[c] = radius[c] * 0.05 / (4.0 * kPi);
  }
}



struct Errors {
  /* The row-averaged profile's largest error, and the pixels' root mean square error, per channel. */
  double profile[3] = {0, 0, 0};
  double pixels[3] = {0, 0, 0};
};

/* Compares rows (v is constant along a row) against the step response, over the middle half of the columns and the
 * rows within 4 d of the line for each channel. */
Errors compareEdge(const Scene &s, const std::vector<double> &got)
{
  Errors e;
  const uint32_t x0 = s.width / 4, x1 = s.width - s.width / 4;
  for (int c = 0; c < 3; c++) {
    double squares = 0.0;
    int count = 0;
    for (uint32_t py = 0; py < s.height; py++) {
      const double v = s.v[size_t(py) * s.width + s.width / 2];
      if (std::isnan(v) || std::fabs(v) > 4.0 * s.d[c]) {
        continue;
      }
      const double want = stepResponse(v, s.d[c]);
      double mean = 0.0;
      for (uint32_t px = x0; px < x1; px++) {
        const double g = got[(size_t(py) * s.width + px) * 3 + c];
        mean += g;
        squares += (g - want) * (g - want);
        count++;
      }
      mean /= (x1 - x0);
      e.profile[c] = std::max(e.profile[c], std::fabs(mean - want));
    }
    e.pixels[c] = count > 0 ? std::sqrt(squares / count) : 0.0;
  }
  return e;
}

/* ---- The experiments --------------------------------------------------------------------------- */

bool runEdge(Gpu &g, uint32_t width)
{
  Scene s;
  s.width = width;
  s.height = 1024;
  defaultD(s.d);
  const double px = s.distance / s.focal;
  printf("B13: a sharp shadow edge on a plane facing the camera, %.3f mm a pixel; d = %.1f, %.1f, %.1f pixels\n",
         1000 * px, s.d[0] / px, s.d[1] / px, s.d[2] / px);
  Inputs in;
  if (!makeInputs(g, s, &in).ok()) {
    return false;
  }
  printf("  %u by %u pixels\n", s.width, s.height);
  printf("  taps  samples   profile error r g b (%%)      pixel rms r g b (%%)\n");
  for (uint32_t taps : {12u, 24u, 36u, 48u, 63u}) {
    for (int samples : {1, 64}) {
      coredcc::Result<std::vector<double>> got = blurred(g, s, in, taps, 0, samples);
      if (!got.ok()) {
        printf("FAILED: %s\n", got.status().message());
        return false;
      }
      const Errors e = compareEdge(s, *got);
      printf("  %4u  %7d   %5.2f %5.2f %5.2f          %5.2f %5.2f %5.2f\n", taps, samples, 100 * e.profile[0],
             100 * e.profile[1], 100 * e.profile[2], 100 * e.pixels[0], 100 * e.pixels[1], 100 * e.pixels[2]);
    }
  }
  release(in);
  return true;
}

bool runTilt(Gpu &g)
{
  printf("B14: the edge on a tilted plane, 36 taps, 64 samples; profile error r g b (%%), and an evenly lit plane's "
         "largest change (%%)\n");
  for (double degrees : {15.0, 45.0, 80.0}) {
    for (uint32_t mode : {0u, 1u}) {
      Scene s;
      s.width = 1024;
      s.height = 1024;
      s.tilt = degrees * kPi / 180.0;
      defaultD(s.d);
      Inputs in;
      if (!makeInputs(g, s, &in).ok()) {
        return false;
      }
      coredcc::Result<std::vector<double>> got = blurred(g, s, in, 36, mode, 64);
      release(in);
      if (!got.ok()) {
        printf("FAILED: %s\n", got.status().message());
        return false;
      }
      const Errors e = compareEdge(s, *got);
      Scene flat = s;
      flat.edge = false;
      Inputs fin;
      if (!makeInputs(g, flat, &fin).ok()) {
        return false;
      }
      coredcc::Result<std::vector<double>> even = blurred(g, flat, fin, 36, mode, 1);
      release(fin);
      double worst = 0.0;
      for (uint32_t py = flat.height / 8; even.ok() && py < flat.height - flat.height / 8; py++) {
        for (uint32_t px = flat.width / 4; px < flat.width - flat.width / 4; px++) {
          for (int c = 0; c < 3; c++) {
            if (!std::isnan(flat.v[size_t(py) * flat.width + px])) {
              worst = std::max(worst, std::fabs((*even)[(size_t(py) * flat.width + px) * 3 + c] - 1.0));
            }
          }
        }
      }
      printf("  %2.0f°  %-14s  %6.2f %6.2f %6.2f    %5.2f\n", degrees, mode == 0 ? "tangent plane" : "screen disc",
             100 * e.profile[0], 100 * e.profile[1], 100 * e.profile[2], 100 * worst);
    }
  }
  return true;
}

bool runBlend(Gpu &g)
{
  Scene s;
  s.width = s.height = 64;
  defaultD(s.d);
  s.edge = false;
  Inputs in;
  if (!makeInputs(g, s, &in).ok()) {
    return false;
  }
  WGPUTexture target = makeTexture(g, s.width, s.height, WGPUTextureFormat_RGBA16Float,
                                   WGPUTextureUsage_RenderAttachment);
  WGPUTextureView view = wgpuTextureCreateView(target, nullptr);
  writeParams(g, s, 24, 0, 0.5, 0.0f);
  const float base[4] = {0.25f, 0.5f, 0.75f, 0.6f};
  g.dev.pushErrorScopes();
  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(g.dev.device(), nullptr);
  encodeBlur(g, enc, view, in, 1, true, base);
  submit(g, enc);
  const Status scope = g.dev.popErrorScopes("blending");
  coredcc::Result<gpu::Readback> r = readBack(g, target);
  bool ok = scope.ok() && r.ok();
  int wrong = 0;
  if (ok) {
    const uint16_t *h = reinterpret_cast<const uint16_t *>(r->data.data());
    for (size_t i = 0; i < size_t(s.width) * s.height; i++) {
      for (int c = 0; c < 4; c++) {
        const float want = c < 3 ? base[c] + 1.0f : base[3];
        wrong += std::fabs(fromHalf(h[i * 4 + c]) - want) > 2e-3f ? 1 : 0;
      }
    }
  }
  printf("B15: blending into rgba16float on %s: %s; %d values of %d off (rgb should be the base plus 1, alpha the "
         "base's)\n",
         g.dev.adapter().toString().c_str(), scope.ok() ? "no validation error" : scope.message(), wrong,
         int(s.width * s.height * 4));
  wgpuTextureViewRelease(view);
  wgpuTextureDestroy(target);
  wgpuTextureRelease(target);
  release(in);
  return ok && wrong == 0;
}

bool runCost(Gpu &g, uint32_t size)
{
  printf("B12: the blur's time at %u², a full screen of scattering surface with the default subsurface\n", size);
  for (int mode = 0; mode < 3; mode++) {
    Scene s;
    s.width = s.height = size;
    defaultD(s.d);
    /* A close-up (red d 30 pixels), a head filling the picture (0.5 mm a pixel, red d 8 pixels), and nothing. */
    s.distance = mode == 1 ? 0.5 : 0.13;
    if (mode == 2) {
      /* Nothing scatters: every pixel leaves at once. The pass's own cost. */
      s.none = true;
    }
    Inputs in;
    if (!makeInputs(g, s, &in).ok()) {
      return false;
    }
    WGPUTexture target = makeTexture(g, size, size, WGPUTextureFormat_RGBA16Float, WGPUTextureUsage_RenderAttachment);
    WGPUTextureView view = wgpuTextureCreateView(target, nullptr);
    const float zero[4] = {0, 0, 0, 0};
    for (uint32_t taps : mode < 2 ? std::vector<uint32_t>{12, 24, 36, 48, 63} : std::vector<uint32_t>{36}) {
      writeParams(g, s, taps, 0, 0.5, 0.0f);
      WGPUCommandEncoder warm = wgpuDeviceCreateCommandEncoder(g.dev.device(), nullptr);
      encodeBlur(g, warm, view, in, 2, true, zero);
      submit(g, warm);
      (void)waitIdle(g);
      std::vector<double> times;
      for (int round = 0; round < 5; round++) {
        const int passes = 10;
        const auto t0 = std::chrono::steady_clock::now();
        WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(g.dev.device(), nullptr);
        encodeBlur(g, enc, view, in, passes, true, zero);
        submit(g, enc);
        (void)waitIdle(g);
        times.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() /
                        passes);
      }
      std::sort(times.begin(), times.end());
      const char *names[3] = {"close-up", "whole head", "nothing scatters"};
      printf("  %-16s %2u taps: best %.3f ms, median %.3f ms a pass\n", names[mode],
             taps, times[0], times[2]);
    }
    wgpuTextureViewRelease(view);
    wgpuTextureDestroy(target);
    wgpuTextureRelease(target);
    release(in);
  }
  return true;
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc < 3) {
    printf("usage: forgedcc_experiment_scatter warp|hardware cost [size] | edge | tilt | blend\n");
    return 1;
  }
  if (!gpu::loadLibraries().ok()) {
    printf("FAILED: loading the GPU DLLs\n");
    return 1;
  }
  Gpu g;
  const bool hardware = strcmp(argv[1], "hardware") == 0;
  Status s = g.dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp);
  if (s.ok()) {
    s = setUp(g);
  }
  if (!s.ok()) {
    printf("FAILED: %s\n", s.message());
    return 1;
  }
  printf("on %s\n", g.dev.adapter().toString().c_str());
  const char *what = argv[2];
  bool ok = false;
  if (strcmp(what, "cost") == 0) {
    ok = runCost(g, argc > 3 ? uint32_t(atoi(argv[3])) : 512);
  }
  else if (strcmp(what, "edge") == 0) {
    ok = runEdge(g, argc > 3 ? uint32_t(atoi(argv[3])) : 1024);
  }
  else if (strcmp(what, "tilt") == 0) {
    ok = runTilt(g);
  }
  else if (strcmp(what, "blend") == 0) {
    ok = runBlend(g);
  }
  const Status errors = g.dev.takeErrors();
  if (!errors.ok()) {
    printf("FAILED: %s\n", errors.message());
    ok = false;
  }
  wgpuBufferRelease(g.params);
  wgpuRenderPipelineRelease(g.pipeline);
  return ok ? 0 : 1;
}
