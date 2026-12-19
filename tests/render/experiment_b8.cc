/* Experiment B8 of docs/plans/2026-12-17-renderer-pipeline-implementation.md ("Before building", claim 28): whether
 * 64 samples at 4096², one submit each with a wait every 8th, stay clear of Windows' limit on a GPU job, and what
 * the other ways of submitting cost. Run by hand; not a test.
 *
 *   forgedcc_experiment_b8 warp|hardware [iterations] [size]
 *
 * A sample is a full-screen pass into `rgba16float` whose fragment shader runs `iterations` steps of arithmetic
 * (the cost of a sample's own passes), then the average's pass: the running sum in `rgba32float`, read from one
 * texture and written to the other. For each way of submitting it prints the whole time, the longest wait (what
 * one GPU job took at most), the process's private bytes at their highest, and any error or lost device. */
#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/gpu/pipelines.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <psapi.h>
#endif

using namespace forgedcc;
using coredcc::Status;

namespace {

const char *kSampleWgsl = R"(
struct U { index: u32, iterations: u32, a: u32, b: u32 };
@group(0) @binding(0) var<uniform> u: U;
@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn fs(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  var v = vec3f(pos.xy * 0.001, f32(u.index) * 0.1);
  for (var k = 0u; k < u.iterations; k++) {
    v = sin(v.yzx * 1.3 + v * 0.7);
  }
  return vec4f(v, 1.0);
}
)";

const char *kAverageWgsl = R"(
@group(0) @binding(0) var previous: texture_2d<f32>;
@group(0) @binding(1) var drawn: texture_2d<f32>;
@vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
  let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u));
  return vec4f(p * 2.0 - 1.0, 0.0, 1.0);
}
@fragment fn fs(@builtin(position) pos: vec4f) -> @location(0) vec4f {
  let c = vec2i(pos.xy);
  return textureLoad(previous, c, 0) + textureLoad(drawn, c, 0);
}
)";

double privateGb()
{
#ifdef _WIN32
  PROCESS_MEMORY_COUNTERS_EX pmc = {};
  GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc), sizeof(pmc));
  return double(pmc.PrivateUsage) / double(1ull << 30);
#else
  return 0.0;
#endif
}

struct Gpu {
  gpu::Device dev;
  WGPUTexture sample = nullptr, sums[2] = {nullptr, nullptr};
  WGPUTextureView sampleView = nullptr, sumViews[2] = {nullptr, nullptr};
  WGPURenderPipeline samplePipeline = nullptr, averagePipeline = nullptr;
  WGPUBuffer uniforms = nullptr;
  WGPUBindGroup sampleGroup = nullptr, averageGroups[2] = {nullptr, nullptr};
};

WGPUTexture makeTexture(gpu::Device &dev, uint32_t size, WGPUTextureFormat format, WGPUTextureView *view)
{
  WGPUTextureDescriptor td = WGPU_TEXTURE_DESCRIPTOR_INIT;
  td.size = {size, size, 1};
  td.format = format;
  td.usage = WGPUTextureUsage(WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding);
  WGPUTexture t = wgpuDeviceCreateTexture(dev.device(), &td);
  *view = wgpuTextureCreateView(t, nullptr);
  return t;
}

Status setUp(Gpu &g, uint32_t size)
{
  g.dev.pushErrorScopes();
  g.sample = makeTexture(g.dev, size, WGPUTextureFormat_RGBA16Float, &g.sampleView);
  for (int i = 0; i < 2; i++) {
    g.sums[i] = makeTexture(g.dev, size, WGPUTextureFormat_RGBA32Float, &g.sumViews[i]);
  }
  coredcc::Result<WGPUShaderModule> sm = gpu::createModule(g.dev, kSampleWgsl, nullptr, "b8 sample");
  coredcc::Result<WGPUShaderModule> am = gpu::createModule(g.dev, kAverageWgsl, nullptr, "b8 average");
  if (!sm.ok() || !am.ok()) {
    return sm.ok() ? am.status() : sm.status();
  }
  coredcc::Result<WGPURenderPipeline> sp =
      gpu::createRenderPipeline(g.dev, *sm, nullptr, "vs", "fs", WGPUTextureFormat_RGBA16Float, WGPUTextureFormat_Undefined);
  coredcc::Result<WGPURenderPipeline> ap =
      gpu::createRenderPipeline(g.dev, *am, nullptr, "vs", "fs", WGPUTextureFormat_RGBA32Float, WGPUTextureFormat_Undefined);
  if (!sp.ok() || !ap.ok()) {
    return sp.ok() ? ap.status() : sp.status();
  }
  g.samplePipeline = *sp;
  g.averagePipeline = *ap;
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.size = 16;
  bd.usage = WGPUBufferUsage(WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst);
  g.uniforms = wgpuDeviceCreateBuffer(g.dev.device(), &bd);
  WGPUBindGroupEntry e = WGPU_BIND_GROUP_ENTRY_INIT;
  e.binding = 0;
  e.buffer = g.uniforms;
  e.size = 16;
  WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
  gd.layout = wgpuRenderPipelineGetBindGroupLayout(g.samplePipeline, 0);
  gd.entryCount = 1;
  gd.entries = &e;
  g.sampleGroup = wgpuDeviceCreateBindGroup(g.dev.device(), &gd);
  for (int i = 0; i < 2; i++) {
    WGPUBindGroupEntry es[2] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
    es[0].binding = 0;
    es[0].textureView = g.sumViews[i];
    es[1].binding = 1;
    es[1].textureView = g.sampleView;
    gd.layout = wgpuRenderPipelineGetBindGroupLayout(g.averagePipeline, 0);
    gd.entryCount = 2;
    gd.entries = es;
    g.averageGroups[i] = wgpuDeviceCreateBindGroup(g.dev.device(), &gd);
  }
  return g.dev.popErrorScopes("B8's set-up");
}

void pass(WGPUCommandEncoder enc, WGPUTextureView target, WGPURenderPipeline pipeline, WGPUBindGroup group, bool clear)
{
  WGPURenderPassColorAttachment c = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
  c.view = target;
  c.loadOp = clear ? WGPULoadOp_Clear : WGPULoadOp_Load;
  c.storeOp = WGPUStoreOp_Store;
  c.clearValue = {0, 0, 0, 0};
  WGPURenderPassDescriptor rp = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
  rp.colorAttachmentCount = 1;
  rp.colorAttachments = &c;
  WGPURenderPassEncoder p = wgpuCommandEncoderBeginRenderPass(enc, &rp);
  wgpuRenderPassEncoderSetPipeline(p, pipeline);
  wgpuRenderPassEncoderSetBindGroup(p, 0, group, 0, nullptr);
  wgpuRenderPassEncoderDraw(p, 3, 1, 0, 0);
  wgpuRenderPassEncoderEnd(p);
  wgpuRenderPassEncoderRelease(p);
}

Status waitIdle(Gpu &g, double *ms)
{
  const auto t0 = std::chrono::steady_clock::now();
  WGPUQueueWorkDoneCallbackInfo cb = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
  cb.mode = WGPUCallbackMode_WaitAnyOnly;
  cb.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void *, void *) {};
  Status s = g.dev.wait(wgpuQueueOnSubmittedWorkDone(g.dev.queue(), cb), "the queue", 600.0);
  *ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  return s;
}

struct Way {
  const char *name;
  int perSubmit; /* samples in one command buffer */
  int waitEvery; /* submits between waits; 0: only at the end */
};

void run(Gpu &g, const Way &w, uint32_t iterations, int samples)
{
  double longest = 0.0, ms = 0.0, peak = privateGb();
  const auto t0 = std::chrono::steady_clock::now();
  Status s;
  int submits = 0;
  for (int i = 0; i < samples && s.ok();) {
    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(g.dev.device(), nullptr);
    for (int k = 0; k < w.perSubmit && i < samples; k++, i++) {
      /* A sample's index. Queue writes land before the submit, so samples that share one see the last index; the
       * cost is the same. */
      const uint32_t u[4] = {uint32_t(i), iterations, 0, 0};
      wgpuQueueWriteBuffer(g.dev.queue(), g.uniforms, 0, u, sizeof(u));
      pass(enc, g.sampleView, g.samplePipeline, g.sampleGroup, true);
      pass(enc, g.sumViews[(i + 1) % 2], g.averagePipeline, g.averageGroups[i % 2], true);
    }
    WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, nullptr);
    wgpuQueueSubmit(g.dev.queue(), 1, &cmd);
    wgpuCommandBufferRelease(cmd);
    wgpuCommandEncoderRelease(enc);
    submits++;
    peak = std::max(peak, privateGb());
    if (w.waitEvery > 0 && submits % w.waitEvery == 0) {
      s = waitIdle(g, &ms);
      longest = std::max(longest, ms);
    }
  }
  if (s.ok()) {
    s = waitIdle(g, &ms);
    longest = std::max(longest, ms);
  }
  const Status errors = g.dev.takeErrors();
  const double total = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  printf("%-34s %3d submits: %9.1f ms in all, longest wait %8.1f ms, private %.2f GB at most; %s%s%s\n", w.name,
         submits, total, longest, peak, s.ok() ? "" : s.toString().c_str(), errors.ok() ? "" : " errors: ",
         errors.ok() ? "no error" : errors.toString().c_str());
}

} // namespace

int main(int argc, char **argv)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const bool hardware = argc > 1 && strcmp(argv[1], "hardware") == 0;
  const uint32_t iterations = argc > 2 ? uint32_t(atoi(argv[2])) : 64;
  const uint32_t size = argc > 3 ? uint32_t(atoi(argv[3])) : 4096;
  if (!gpu::loadLibraries().ok()) {
    printf("loading the GPU DLLs failed\n");
    return 1;
  }
  Gpu g;
  Status s = g.dev.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp);
  if (s.ok()) {
    s = setUp(g, size);
  }
  if (!s.ok()) {
    printf("%s\n", s.toString().c_str());
    return 1;
  }
  printf("B8 on %s: %u² , %u steps a pixel, 64 samples\n", g.dev.adapter().toString().c_str(), size, iterations);
  const Way ways[] = {{"one sample alone (warm-up)", 1, 1},
                      {"one submit a sample, wait each", 1, 1},
                      {"one submit a sample, wait every 8th", 1, 8},
                      {"one submit a sample, wait at the end", 1, 0},
                      {"8 samples a submit, wait each", 8, 1}};
  /* Twice, the second time in the other order, since a laptop's GPU speeds up under a steady load. */
  run(g, ways[0], iterations, 1);
  for (int round = 0; round < 2; round++) {
    for (int k = 1; k < 5; k++) {
      run(g, ways[round == 0 ? k : 5 - k], iterations, 64);
    }
  }
  return 0;
}
