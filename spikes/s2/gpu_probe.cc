#include "gpu_probe.h"

#include "checks.h"
#include "networks.h"
#include "pipelines.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/gpu/shader_compiler.h"

#include "coredcc/bind/manager.h"

#include "litestl/binding/manager.h"

#include <cstring>

namespace forgedcc {

using coredcc::Result;
using coredcc::Status;
using gpu::CompiledProgram;
using litestl::util::string;
using litestl::util::Vector;

namespace {

/** The module's pipelines, each with layouts for what it reads. */
Status pipelinesOf(gpu::Device &dev, const CompiledProgram &p)
{
  Result<WGPUShaderModule> m = s2::createModule(dev, p.wgsl, nullptr);
  if (!m.ok()) {
    return m.status();
  }
  Status s;
  for (int e = 0; s.ok() && e < int(p.entryPoints.size()); e++) {
    if (p.entryPoints[e].stage == WGPUShaderStage_Vertex) {
      continue;
    }
    uint32_t mask = 1u << e;
    const char *vertex = nullptr;
    for (int v = 0; v < int(p.entryPoints.size()); v++) {
      if (p.entryPoints[v].stage == WGPUShaderStage_Vertex) {
        mask |= 1u << v;
        vertex = p.entryPoints[v].name.c_str();
      }
    }
    gpu::ProgramLayout layout;
    s = layout.init(dev, p, mask);
    const char *name = p.entryPoints[e].name.c_str();
    if (s.ok() && p.entryPoints[e].stage == WGPUShaderStage_Compute) {
      Result<WGPUComputePipeline> c = s2::createComputePipeline(dev, m.value(), layout.pipelineLayout(), name);
      s = c.status();
      if (c.ok()) {
        wgpuComputePipelineRelease(c.value());
      }
    } else if (s.ok()) {
      const bool shadow = strcmp(name, "shadowFragment") == 0;
      Result<WGPURenderPipeline> r = s2::createRenderPipeline(
          dev, m.value(), layout.pipelineLayout(), vertex, name,
          shadow ? WGPUTextureFormat_Undefined : WGPUTextureFormat_RGBA16Float,
          shadow ? WGPUTextureFormat_Depth32Float : WGPUTextureFormat_Undefined);
      s = r.status();
      if (r.ok()) {
        wgpuRenderPipelineRelease(r.value());
      }
    }
  }
  wgpuShaderModuleRelease(m.value());
  return s;
}

} // namespace

string gpuProbe(const string &shaderDir)
{
  string report;
  bool ok = true;
  const auto step = [&](const char *what, const Status &s) {
    report += string(what) + ": " + (s.ok() ? string("ok") : s.toString()).c_str() + "\n";
    ok = ok && s.ok();
    return s.ok();
  };
  if (!step("load the GPU DLLs", gpu::loadLibraries())) {
    return report + "FAILED\n";
  }
  for (const gpu::LoadedLibrary &lib : gpu::loadedLibraries()) {
    report += string("  ") + lib.name.c_str() + " from " + lib.path.c_str() + "\n";
  }
  gpu::ShaderCompiler slang;
  if (!step("Slang", slang.init()) || !step("Slang's session", slang.newSession({shaderDir}))) {
    return report + "FAILED\n";
  }
  report += string("  Slang ") + slang.buildTag() + "\n";

  Vector<CompiledProgram> programs;
  const s2::NetworkSource coverage = s2::coverageNetwork();
  const struct {
    const char *name;
    const char *source;
    Vector<const char *> entryPoints;
  } wanted[] = {{"brdf_eval", nullptr, {"brdfEval"}},
                {"pbr_main", nullptr, {"fullscreenVertex", "shadeFragment", "shadowFragment"}},
                {coverage.name.c_str(), coverage.source.c_str(), {s2::kNetworkVertex, s2::kNetworkFragment}}};
  for (const auto &w : wanted) {
    Result<CompiledProgram> r = w.source ? slang.compileSource(w.name, w.source, w.entryPoints)
                                         : slang.compileModule(w.name, w.entryPoints);
    const string what = string("Slang to WGSL, ") + w.name;
    if (step(what.c_str(), r.status())) {
      programs.append(std::move(r).value());
      step((string("bindings against the WGSL, ") + w.name).c_str(), s2::checkBindingsAgainstWgsl(programs[int(programs.size()) - 1]));
    }
  }

  gpu::Device dev;
  if (step("a WARP device", dev.init(gpu::AdapterChoice::Warp))) {
    report += string("  ") + dev.adapter().toString().c_str() + "\n";
    for (const CompiledProgram &p : programs) {
      step((string("pipelines, ") + p.entryPoints[0].name.c_str()).c_str(), pipelinesOf(dev, p));
    }
    if (programs.size() > 0) {
      step("BRDF numbers", s2::numericCheck(dev, programs[0]));
    }
    const string dxc = gpu::modulePath("dxcompiler.dll");
    report += string("  HLSL compiler: ") + (dxc.size() ? dxc.c_str() : "DXC not loaded") + "\n";
  }
  return report + (ok ? "passed\n" : "FAILED\n");
}

void addGpuBindings(litestl::binding::BindingManager *mgr)
{
  BIND_FUNCTION(mgr, "forgedcc::gpuProbe", forgedcc::gpuProbe, MARGS("shaderDir"));
}

} // namespace forgedcc
