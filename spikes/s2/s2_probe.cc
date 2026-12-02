/** \file
 * S2's probe (docs/plans/2026-12-01-s2-slang-wgsl-dawn.md).
 * 1. Slang to WGSL for every program, its reflected bindings checked against the WGSL text.
 * 2. On WARP and on the hardware adapter: every module through GetCompilationInfo, layouts from
 *    reflection, every pipeline in error scopes; the branching network must be rejected.
 */

#include "checks.h"
#include "networks.h"
#include "picture.h"
#include "pipelines.h"
#include "timing.h"

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/loader.h"
#include "forgedcc/gpu/shader_compiler.h"

#include <cstdio>
#include <cstring>

using coredcc::Result;
using coredcc::Status;
using coredcc::StatusCode;
using forgedcc::gpu::AdapterChoice;
using forgedcc::gpu::CompiledProgram;
using forgedcc::gpu::Device;
using forgedcc::gpu::ShaderBinding;
using litestl::util::string;
using litestl::util::Vector;

namespace {

enum class Use { Compute, PbrMain, Network, MustFail };

struct Program {
  string name;
  Use use;
  /** Empty for a module on the search path. */
  string source;
  CompiledProgram compiled;
};

bool g_ok = true;

bool report(const char *what, const Status &s)
{
  printf("[s2] %s: %s\n", what, s.ok() ? "ok" : s.toString().c_str());
  g_ok = g_ok && s.ok();
  return s.ok();
}

Vector<const char *> entryPointsOf(Use use)
{
  switch (use) {
    case Use::Compute:
      return {"brdfEval"};
    case Use::PbrMain:
      return {"fullscreenVertex", "shadeFragment", "shadowFragment"};
    default:
      return {s2::kNetworkVertex, s2::kNetworkFragment};
  }
}

Vector<Program> programs()
{
  Vector<Program> out;
  out.append(Program{string("brdf_eval"), Use::Compute, string(), {}});
  out.append(Program{string("pbr_main"), Use::PbrMain, string(), {}});
  for (const s2::NetworkSource &n : s2::generatedNetworks()) {
    out.append(Program{n.name, Use::Network, n.source, {}});
  }
  for (const s2::NetworkSource &n : {s2::conditionalNetwork(), s2::coverageNetwork()}) {
    out.append(Program{n.name, Use::Network, n.source, {}});
  }
  const s2::NetworkSource branching = s2::branchingNetwork();
  out.append(Program{branching.name, Use::MustFail, branching.source, {}});
  return out;
}

/** Step 1. */
void compileAll(forgedcc::gpu::ShaderCompiler &slang, Vector<Program> &progs)
{
  for (Program &p : progs) {
    string diag;
    Result<CompiledProgram> r = p.source.size() == 0
                                    ? slang.compileModule(p.name.c_str(), entryPointsOf(p.use), &diag)
                                    : slang.compileSource(p.name.c_str(), p.source.c_str(), entryPointsOf(p.use), &diag);
    char what[96];
    snprintf(what, sizeof(what), "slang %s", p.name.c_str());
    if (!report(what, r.status())) {
      continue;
    }
    p.compiled = std::move(r).value();
    if (diag.size() > 0) {
      printf("[s2]   diagnostics: %s\n", diag.c_str());
    }
    snprintf(what, sizeof(what), "bindings of %s against its WGSL", p.name.c_str());
    report(what, s2::checkBindingsAgainstWgsl(p.compiled));
  }
  for (const Program &p : progs) {
    if (p.use != Use::PbrMain) {
      continue;
    }
    for (const ShaderBinding &b : p.compiled.bindings) {
      printf("[s2]   pbr_main (%u,%u) %-26s %-18s stages 0x%x size %llu\n", b.group, b.binding, b.name.c_str(),
             forgedcc::gpu::bindingKindName(b.kind), unsigned(b.visibility), (unsigned long long)b.size);
    }
  }
}

/** Step 2 for one program on one device. */
Status buildPipelines(Device &dev, const Program &p)
{
  string warnings;
  Result<WGPUShaderModule> module = s2::createModule(dev, p.compiled.wgsl, &warnings);
  if (!module.ok()) {
    return module.status();
  }
  if (warnings.size() > 0) {
    printf("[s2]   %s warnings: %s", p.name.c_str(), warnings.c_str());
  }
  forgedcc::gpu::ProgramLayout layout;
  Status s = layout.init(dev, p.compiled);
  const WGPUShaderModule m = module.value();
  const WGPUPipelineLayout pl = layout.pipelineLayout();
  if (s.ok() && p.use == Use::Compute) {
    Result<WGPUComputePipeline> c = s2::createComputePipeline(dev, m, pl, "brdfEval");
    s = c.status();
    if (c.ok()) {
      wgpuComputePipelineRelease(c.value());
    }
  } else if (s.ok()) {
    struct Pass {
      const char *vertex, *fragment;
      WGPUTextureFormat color, depth;
    };
    Vector<Pass> passes;
    if (p.use == Use::PbrMain) {
      passes.append({"fullscreenVertex", "shadeFragment", WGPUTextureFormat_RGBA16Float, WGPUTextureFormat_Undefined});
      passes.append({"fullscreenVertex", "shadowFragment", WGPUTextureFormat_Undefined, WGPUTextureFormat_Depth32Float});
    } else {
      passes.append({s2::kNetworkVertex, s2::kNetworkFragment, WGPUTextureFormat_RGBA16Float,
                     WGPUTextureFormat_Undefined});
    }
    for (const Pass &pass : passes) {
      Result<WGPURenderPipeline> r = s2::createRenderPipeline(dev, m, pl, pass.vertex, pass.fragment, pass.color, pass.depth);
      if (!r.ok()) {
        s = r.status();
        break;
      }
      wgpuRenderPipelineRelease(r.value());
    }
  }
  wgpuShaderModuleRelease(m);
  return s;
}

} // namespace

/**
 * `s2_probe [wgsl|dawn|timing]`: step 1 only; steps 1 to 4; step 1 and the timing. No argument
 * runs everything. ctest runs the three modes as s2_wgsl, s2_dawn and s2_timing.
 */
int main(int argc, char **argv)
{
  const char *mode = argc > 1 ? argv[1] : "all";
  const bool all = strcmp(mode, "all") == 0;
  const bool runDawn = all || strcmp(mode, "dawn") == 0, runTiming = all || strcmp(mode, "timing") == 0;
  if (!all && !runDawn && !runTiming && strcmp(mode, "wgsl") != 0) {
    fprintf(stderr, "usage: s2_probe [wgsl|dawn|timing]\n");
    return 2;
  }
  s2::SlangTimes slangTimes;
  const double loadStart = s2::now();
  if (!report("load the GPU DLLs", forgedcc::gpu::loadLibraries())) {
    return 1;
  }
  slangTimes.dllLoad = s2::now() - loadStart;
  for (const auto &lib : forgedcc::gpu::loadedLibraries()) {
    printf("[s2]   %s from %s\n", lib.name.c_str(), lib.path.c_str());
  }

  forgedcc::gpu::ShaderCompiler slang;
  if (!report("Slang's global session", slang.init())) {
    return 1;
  }
  printf("[s2]   Slang %s\n", slang.buildTag());
  report("Slang's session", slang.newSession({string(S2_SHADER_DIR)}));
  Vector<Program> progs = programs();
  compileAll(slang, progs);
  if (runTiming && report("Slang's times", s2::timeSlang(slang, string(S2_SHADER_DIR), &slangTimes))) {
    s2::printSlangTimes(slangTimes);
  }

  for (AdapterChoice choice : {AdapterChoice::Warp, AdapterChoice::Hardware}) {
    if (!runDawn && !runTiming) {
      break;
    }
    const char *adapter = choice == AdapterChoice::Warp ? "WARP" : "hardware";
    Device dev;
    Status s = dev.init(choice);
    char what[96];
    snprintf(what, sizeof(what), "%s device", adapter);
    if (choice == AdapterChoice::Hardware && !s.ok()) {
      printf("[s2] %s: none (%s)\n", what, s.message());
      continue;
    }
    if (!report(what, s)) {
      continue;
    }
    printf("[s2]   %s\n", dev.adapter().toString().c_str());
    if (runTiming) {
      snprintf(what, sizeof(what), "%s times", adapter);
      report(what, s2::timeDawn(dev, slang, adapter, slangTimes));
    }
    for (const Program &p : progs) {
      if (!runDawn || p.compiled.wgsl.size() == 0) {
        continue;
      }
      Status built = buildPipelines(dev, p);
      if (p.use == Use::MustFail) {
        snprintf(what, sizeof(what), "%s rejects %s", adapter, p.name.c_str());
        printf("[s2]   %s's error: %.160s\n", p.name.c_str(), built.message());
        report(what, built.ok() ? Status::error(StatusCode::Internal, "it was accepted") : Status());
        continue;
      }
      snprintf(what, sizeof(what), "%s pipelines of %s", adapter, p.name.c_str());
      report(what, built);
    }
    for (const Program &p : progs) {
      if (!runDawn) {
        break;
      }
      if (p.use == Use::Compute && p.compiled.wgsl.size() > 0) {
        snprintf(what, sizeof(what), "%s BRDF numbers", adapter);
        report(what, s2::numericCheck(dev, p.compiled));
      }
      if (p.use == Use::PbrMain && p.compiled.wgsl.size() > 0) {
        char pfm[64];
        snprintf(pfm, sizeof(pfm), "s2_%s.pfm", choice == AdapterChoice::Warp ? "warp" : "hardware");
        snprintf(what, sizeof(what), "%s picture (%s)", adapter, pfm);
        report(what, s2::pictureCheck(dev, p.compiled, pfm));
      }
    }
    const string dxc = forgedcc::gpu::modulePath("dxcompiler.dll");
    printf("[s2]   HLSL compiler: %s\n", dxc.size() ? dxc.c_str() : "DXC not loaded");
    for (const string &line : dev.log()) {
      printf("[s2]   dawn: %s\n", line.c_str());
    }
  }
  printf("[s2] %s\n", g_ok ? "passed" : "FAILED");
  return g_ok ? 0 : 1;
}
