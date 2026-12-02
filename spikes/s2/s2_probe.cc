/** \file
 * S2's probe (docs/plans/2026-12-01-s2-slang-wgsl-dawn.md). Step 2: the DLLs load by full path,
 * Slang compiles a trivial compute kernel to WGSL, and Dawn runs it on WARP (and on the
 * hardware adapter when there is one), with the result read back and checked.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/gpu/shader_compiler.h"

#include <cstdio>
#include <cstring>

using coredcc::Status;
using coredcc::StatusCode;
using forgedcc::gpu::AdapterChoice;
using forgedcc::gpu::Device;
using litestl::util::string;

namespace {

const char *kDoubler = R"(
RWStructuredBuffer<float> values;

[shader("compute")]
[numthreads(64, 1, 1)]
void doubler(uint3 id : SV_DispatchThreadID)
{
    values[id.x] = float(id.x) * 2.0 + 0.5;
}
)";

constexpr uint32_t kCount = 1024;

/** Runs @p wgsl's `doubler` over kCount floats and checks them. */
Status runDoubler(Device &dev, const string &wgsl)
{
  WGPUDevice d = dev.device();
  dev.pushErrorScopes();
  WGPUShaderSourceWGSL src = WGPU_SHADER_SOURCE_WGSL_INIT;
  src.code = {wgsl.c_str(), WGPU_STRLEN};
  WGPUShaderModuleDescriptor md = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
  md.nextInChain = &src.chain;
  WGPUShaderModule module = wgpuDeviceCreateShaderModule(d, &md);
  WGPUComputePipelineDescriptor pd = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
  pd.compute.module = module;
  pd.compute.entryPoint = {"doubler", WGPU_STRLEN};
  WGPUComputePipeline pipeline = wgpuDeviceCreateComputePipeline(d, &pd);
  Status s = dev.popErrorScopes("the doubler pipeline");
  if (!s.ok()) {
    wgpuComputePipelineRelease(pipeline);
    wgpuShaderModuleRelease(module);
    return s;
  }

  const uint64_t bytes = kCount * sizeof(float);
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.size = bytes;
  bd.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc;
  WGPUBuffer storage = wgpuDeviceCreateBuffer(d, &bd);
  bd.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
  WGPUBuffer readback = wgpuDeviceCreateBuffer(d, &bd);

  WGPUBindGroupLayout layout = wgpuComputePipelineGetBindGroupLayout(pipeline, 0);
  WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
  entry.binding = 0;
  entry.buffer = storage;
  entry.size = bytes;
  WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
  gd.layout = layout;
  gd.entryCount = 1;
  gd.entries = &entry;
  WGPUBindGroup group = wgpuDeviceCreateBindGroup(d, &gd);

  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(d, nullptr);
  WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, nullptr);
  wgpuComputePassEncoderSetPipeline(pass, pipeline);
  wgpuComputePassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuComputePassEncoderDispatchWorkgroups(pass, kCount / 64, 1, 1);
  wgpuComputePassEncoderEnd(pass);
  wgpuCommandEncoderCopyBufferToBuffer(enc, storage, 0, readback, 0, bytes);
  WGPUCommandBuffer cmds = wgpuCommandEncoderFinish(enc, nullptr);
  wgpuQueueSubmit(dev.queue(), 1, &cmds);

  struct Mapped {
    WGPUMapAsyncStatus status = WGPUMapAsyncStatus_Error;
  } mapped;
  WGPUBufferMapCallbackInfo cb = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
  cb.mode = WGPUCallbackMode_WaitAnyOnly;
  cb.callback = [](WGPUMapAsyncStatus status, WGPUStringView, void *u1, void *) {
    static_cast<Mapped *>(u1)->status = status;
  };
  cb.userdata1 = &mapped;
  s = dev.wait(wgpuBufferMapAsync(readback, WGPUMapMode_Read, 0, bytes, cb), "the readback");
  int wrong = 0;
  if (s.ok() && mapped.status == WGPUMapAsyncStatus_Success) {
    const float *v = static_cast<const float *>(wgpuBufferGetConstMappedRange(readback, 0, bytes));
    for (uint32_t i = 0; i < kCount; i++) {
      wrong += v[i] != float(i) * 2.0f + 0.5f;
    }
    wgpuBufferUnmap(readback);
  } else if (s.ok()) {
    s = Status::error(StatusCode::Internal, "mapping the readback failed");
  }

  wgpuCommandBufferRelease(cmds);
  wgpuComputePassEncoderRelease(pass);
  wgpuCommandEncoderRelease(enc);
  wgpuBindGroupRelease(group);
  wgpuBindGroupLayoutRelease(layout);
  wgpuBufferDestroy(readback);
  wgpuBufferRelease(readback);
  wgpuBufferDestroy(storage);
  wgpuBufferRelease(storage);
  wgpuComputePipelineRelease(pipeline);
  wgpuShaderModuleRelease(module);
  if (!s.ok()) {
    return s;
  }
  if (wrong > 0) {
    char buf[64];
    snprintf(buf, sizeof(buf), "%d of %u values wrong", wrong, kCount);
    return Status::error(StatusCode::Internal, buf);
  }
  return dev.takeErrors();
}

bool report(const char *what, const Status &s)
{
  printf("[s2] %s: %s\n", what, s.ok() ? "ok" : s.toString().c_str());
  return s.ok();
}

} // namespace

int main()
{
  bool ok = report("load the GPU DLLs", forgedcc::gpu::loadLibraries());
  if (!ok) {
    return 1;
  }
  for (const auto &lib : forgedcc::gpu::loadedLibraries()) {
    printf("[s2]   %s from %s\n", lib.name.c_str(), lib.path.c_str());
  }

  forgedcc::gpu::ShaderCompiler slang;
  if (!report("Slang's global session", slang.init())) {
    return 1;
  }
  printf("[s2]   Slang %s\n", slang.buildTag());
  string diag;
  coredcc::Result<string> wgsl = slang.compileWgsl("doubler", kDoubler, {"doubler"}, &diag);
  if (!report("Slang to WGSL", wgsl.status())) {
    return 1;
  }
  if (diag.size() > 0) {
    printf("[s2]   diagnostics: %s\n", diag.c_str());
  }

  for (AdapterChoice choice : {AdapterChoice::Warp, AdapterChoice::Hardware}) {
    const char *name = choice == AdapterChoice::Warp ? "WARP" : "hardware";
    Device dev;
    Status s = dev.init(choice);
    char what[64];
    snprintf(what, sizeof(what), "%s device", name);
    if (!report(what, s)) {
      ok = ok && choice != AdapterChoice::Warp;
      continue;
    }
    printf("[s2]   %s\n", dev.adapter().toString().c_str());
    snprintf(what, sizeof(what), "%s doubler", name);
    ok = report(what, runDoubler(dev, wgsl.value())) && ok;
    const string dxc = forgedcc::gpu::modulePath("dxcompiler.dll");
    const string fxc = forgedcc::gpu::modulePath("d3dcompiler_47.dll");
    printf("[s2]   HLSL compiler: %s\n", dxc.size() ? dxc.c_str() : fxc.size() ? fxc.c_str() : "none loaded");
    for (const string &line : dev.log()) {
      printf("[s2]   dawn: %s\n", line.c_str());
    }
  }
  printf("[s2] %s\n", ok ? "passed" : "FAILED");
  return ok ? 0 : 1;
}
