#include "timing.h"

#include "networks.h"
#include "pipelines.h"

#include "forgedcc/gpu/layouts.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace s2 {

using coredcc::Result;
using coredcc::Status;
using forgedcc::gpu::CompiledProgram;
using forgedcc::gpu::Device;
using forgedcc::gpu::ShaderCompiler;
using litestl::util::string;
using litestl::util::Vector;

namespace {

constexpr int kRuns = 10;

double median(Vector<double> v)
{
  std::sort(v.data(), v.data() + v.size());
  return v.size() == 0 ? 0 : v[int(v.size()) / 2];
}

/** A network whose source no compiler has seen: a nonce, and a name of its own. */
NetworkSource freshNetwork(uint64_t nonce)
{
  const Vector<NetworkSource> nets = generatedNetworks();
  NetworkSource n = nets[int(nonce % uint64_t(nets.size()))];
  char name[48];
  snprintf(name, sizeof(name), "%s_t%llu", n.name.c_str(), (unsigned long long)nonce);
  return NetworkSource{string(name), withNonce(n.source, nonce)};
}

uint64_t g_nonce = 1000;

} // namespace

double now()
{
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

Status timeSlang(ShaderCompiler &slang, const string &shaderDir, SlangTimes *out)
{
  /* The global session: a new compiler each run. */
  Vector<double> times;
  for (int i = 0; i <= kRuns; i++) {
    ShaderCompiler fresh;
    const double t0 = now();
    Status s = fresh.init();
    const double t = now() - t0;
    if (!s.ok()) {
      return s;
    }
    if (i == 0) {
      out->globalSessionFirst = t;
    } else {
      times.append(t);
    }
  }
  out->globalSessionMedian = median(times);

  /* pbr_main in a new session: every module parsed again. */
  times = Vector<double>();
  const Vector<string> paths = {shaderDir};
  for (int i = 0; i <= kRuns; i++) {
    Status s = slang.newSession(paths);
    const double t0 = now();
    Result<CompiledProgram> r =
        s.ok() ? slang.compileModule("pbr_main", {"fullscreenVertex", "shadeFragment", "shadowFragment"}) : Result<CompiledProgram>(s);
    const double t = now() - t0;
    if (!r.ok()) {
      return r.status();
    }
    if (i == 0) {
      out->pbrFirst = t;
    } else {
      times.append(t);
    }
  }
  out->pbrMedian = median(times);

  /* A new network in a session that has `nodes` and `pbr`: editing a network. */
  times = Vector<double>();
  for (int i = 0; i <= kRuns; i++) {
    const NetworkSource n = freshNetwork(g_nonce++);
    const double t0 = now();
    Result<CompiledProgram> r = slang.compileSource(n.name.c_str(), n.source.c_str(), {kNetworkVertex, kNetworkFragment});
    const double t = now() - t0;
    if (!r.ok()) {
      return r.status();
    }
    if (i == 0) {
      out->networkFirst = t;
    } else {
      times.append(t);
    }
  }
  out->networkMedian = median(times);
  return Status();
}

void printSlangTimes(const SlangTimes &t)
{
  printf("[s2]   time: Slang's DLL load                         %7.1f ms\n", t.dllLoad * 1e3);
  printf("[s2]   time: Slang global session      first %7.1f ms, median %7.1f ms\n", t.globalSessionFirst * 1e3,
         t.globalSessionMedian * 1e3);
  printf("[s2]   time: pbr_main, new session     first %7.1f ms, median %7.1f ms\n", t.pbrFirst * 1e3,
         t.pbrMedian * 1e3);
  printf("[s2]   time: a new network, warm       first %7.1f ms, median %7.1f ms\n", t.networkFirst * 1e3,
         t.networkMedian * 1e3);
}

Status timeDawn(Device &dev, ShaderCompiler &slang, const char *adapter, const SlangTimes &st)
{
  Vector<double> modules, pipelines, edits;
  double moduleFirst = 0, pipelineFirst = 0, editFirst = 0;
  for (int i = 0; i <= kRuns; i++) {
    const NetworkSource n = freshNetwork(g_nonce++);
    const double t0 = now();
    Result<CompiledProgram> r = slang.compileSource(n.name.c_str(), n.source.c_str(), {kNetworkVertex, kNetworkFragment});
    if (!r.ok()) {
      return r.status();
    }
    const double t1 = now();
    Result<WGPUShaderModule> m = createModule(dev, r.value().wgsl, nullptr);
    if (!m.ok()) {
      return m.status();
    }
    const double t2 = now();
    forgedcc::gpu::ProgramLayout layout;
    Status s = layout.init(dev, r.value());
    Result<WGPURenderPipeline> p =
        s.ok() ? createRenderPipeline(dev, m.value(), layout.pipelineLayout(), kNetworkVertex, kNetworkFragment,
                                      WGPUTextureFormat_RGBA16Float, WGPUTextureFormat_Undefined)
               : Result<WGPURenderPipeline>(s);
    const double t3 = now();
    wgpuShaderModuleRelease(m.value());
    if (!p.ok()) {
      return p.status();
    }
    wgpuRenderPipelineRelease(p.value());
    if (i == 0) {
      moduleFirst = t2 - t1;
      pipelineFirst = t3 - t2;
      editFirst = t3 - t0;
    } else {
      modules.append(t2 - t1);
      pipelines.append(t3 - t2);
      edits.append(t3 - t0);
    }
  }
  (void)st;
  printf("[s2]   time: %-8s CreateShaderModule  first %7.1f ms, median %7.1f ms\n", adapter, moduleFirst * 1e3,
         median(modules) * 1e3);
  printf("[s2]   time: %-8s pipeline (DXC)      first %7.1f ms, median %7.1f ms\n", adapter, pipelineFirst * 1e3,
         median(pipelines) * 1e3);
  printf("[s2]   time: %-8s an edited network   first %7.1f ms, median %7.1f ms  (Slang + module + pipeline)\n",
         adapter, editFirst * 1e3, median(edits) * 1e3);
  return dev.takeErrors();
}

} // namespace s2
