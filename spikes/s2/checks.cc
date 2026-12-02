#include "checks.h"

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

constexpr int kSamples = 1024;
constexpr int kPerStratum = kSamples / 2;

struct Sample {
  float dots[4];  /* NoV, NoL, NoH, VoH */
  float extra[4]; /* 1 - NoH^2, roughness, f0, unused */
};
static_assert(sizeof(Sample) == 32);

struct Terms {
  double d, v, f, lambert;
};

/* brdf.slang in float, in the shader's operation order. */
Terms termsFloat(const Sample &s)
{
  const float kPi = 3.14159265358979f;
  const float r = std::fmax(s.extra[1], 0.02f);
  const float alpha = r * r;
  const float NoV = s.dots[0], NoL = s.dots[1], NoH = s.dots[2], VoH = s.dots[3];
  const float a = NoH * alpha;
  const float k = alpha / (s.extra[0] + a * a);
  const float d = k * k * (1.0f / kPi);
  const float a2 = alpha * alpha;
  const float ggxL = NoV * std::sqrt((NoL - NoL * a2) * NoL + a2);
  const float ggxV = NoL * std::sqrt((NoV - NoV * a2) * NoV + a2);
  const float v = 0.5f / (ggxV + ggxL);
  const float f5 = std::pow(1.0f - VoH, 5.0f);
  const float f = f5 + s.extra[2] * (1.0f - f5);
  return {d, v, f, 1.0f / kPi};
}

/* The same formulas in double, from exact inputs: 1 - NoH^2 is `sin2`, not the rounded float. */
Terms termsDouble(const Sample &s, double sin2)
{
  const double kPi = 3.14159265358979323846;
  const double r = std::fmax(double(s.extra[1]), 0.02);
  const double alpha = r * r;
  const double NoV = s.dots[0], NoL = s.dots[1], NoH = std::sqrt(1.0 - sin2), VoH = s.dots[3];
  const double a = NoH * alpha;
  const double k = alpha / (sin2 + a * a);
  const double a2 = alpha * alpha;
  const double v = 0.5 / (NoL * std::sqrt((NoV - NoV * a2) * NoV + a2) + NoV * std::sqrt((NoL - NoL * a2) * NoL + a2));
  const double f5 = std::pow(1.0 - VoH, 5.0);
  return {k * k / kPi, v, f5 + double(s.extra[2]) * (1.0 - f5), 1.0 / kPi};
}

/* Draft 1's GGX, f = (NoH a2 - NoH) NoH + 1, in float: the form the pressure test measured. */
double unstableD(const Sample &s)
{
  const float kPi = 3.14159265358979f;
  const float r = std::fmax(s.extra[1], 0.02f);
  const float alpha = r * r;
  const float a2 = alpha * alpha;
  const float NoH = s.dots[2];
  const float f = (NoH * a2 - NoH) * NoH + 1.0f;
  return a2 / (kPi * f * f);
}

struct Rng {
  uint64_t s;
  double uniform()
  {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    return double(s >> 11) * (1.0 / 9007199254740992.0);
  }
};

double relErr(double got, double want, double absFloor)
{
  const double e = std::fabs(got - want);
  return e <= absFloor ? 0.0 : e / std::fmax(std::fabs(want), 1e-30);
}

const ShaderBinding *findBinding(const CompiledProgram &p, const char *name)
{
  for (const ShaderBinding &b : p.bindings) {
    if (strcmp(b.name.c_str(), name) == 0) {
      return &b;
    }
  }
  return nullptr;
}

} // namespace

Status numericCheck(Device &dev, const CompiledProgram &program)
{
  /* The inputs. */
  Vector<Sample> samples;
  Vector<double> sin2s;
  Rng rng{12345};
  for (int i = 0; i < kSamples; i++) {
    Sample s{};
    double sin2;
    if (i < kPerStratum) {
      const double NoH = 0.001 + 0.999 * rng.uniform();
      sin2 = 1.0 - NoH * NoH;
      s.dots[2] = float(NoH);
      s.extra[1] = float(0.02 + 0.98 * rng.uniform());
    } else {
      const double theta = 0.0141 * rng.uniform(); /* NoH above 0.9999 */
      sin2 = std::sin(theta) * std::sin(theta);
      s.dots[2] = float(std::cos(theta));
      s.extra[1] = float(0.02 + 0.08 * rng.uniform());
    }
    s.dots[0] = float(0.01 + 0.99 * rng.uniform());
    s.dots[1] = float(0.01 + 0.99 * rng.uniform());
    s.dots[3] = float(0.01 + 0.99 * rng.uniform());
    s.extra[0] = float(sin2);
    s.extra[2] = 0.04f;
    samples.append(s);
    sin2s.append(sin2);
  }

  /* The kernel. */
  Result<WGPUShaderModule> module = createModule(dev, program.wgsl, nullptr);
  if (!module.ok()) {
    return module.status();
  }
  forgedcc::gpu::ProgramLayout layout;
  Status s = layout.init(dev, program);
  Result<WGPUComputePipeline> pipeline = s.ok() ? createComputePipeline(dev, module.value(), layout.pipelineLayout(), "brdfEval")
                                                : Result<WGPUComputePipeline>(Status::error(StatusCode::Internal, "no layout"));
  wgpuShaderModuleRelease(module.value());
  if (!s.ok()) {
    return s;
  }
  if (!pipeline.ok()) {
    return pipeline.status();
  }
  const ShaderBinding *in = findBinding(program, "samples");
  const ShaderBinding *out = findBinding(program, "terms");
  if (in == nullptr || out == nullptr || in->group != 0 || out->group != 0) {
    wgpuComputePipelineRelease(pipeline.value());
    return Status::error(StatusCode::NotFound, "brdf_eval's bindings aren't samples and terms in group 0");
  }

  WGPUDevice d = dev.device();
  const uint64_t inBytes = sizeof(Sample) * kSamples, outBytes = 16ull * kSamples;
  WGPUBufferDescriptor bd = WGPU_BUFFER_DESCRIPTOR_INIT;
  bd.size = inBytes;
  bd.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;
  WGPUBuffer inBuf = wgpuDeviceCreateBuffer(d, &bd);
  bd.size = outBytes;
  bd.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc;
  WGPUBuffer outBuf = wgpuDeviceCreateBuffer(d, &bd);
  bd.usage = WGPUBufferUsage_MapRead | WGPUBufferUsage_CopyDst;
  WGPUBuffer readback = wgpuDeviceCreateBuffer(d, &bd);
  wgpuQueueWriteBuffer(dev.queue(), inBuf, 0, samples.data(), inBytes);

  WGPUBindGroupEntry entries[2] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
  entries[0].binding = in->binding;
  entries[0].buffer = inBuf;
  entries[0].size = inBytes;
  entries[1].binding = out->binding;
  entries[1].buffer = outBuf;
  entries[1].size = outBytes;
  WGPUBindGroupDescriptor gd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
  gd.layout = layout.group(0);
  gd.entryCount = 2;
  gd.entries = entries;
  WGPUBindGroup group = wgpuDeviceCreateBindGroup(d, &gd);

  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(d, nullptr);
  WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(enc, nullptr);
  wgpuComputePassEncoderSetPipeline(pass, pipeline.value());
  wgpuComputePassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
  wgpuComputePassEncoderDispatchWorkgroups(pass, kSamples / 64, 1, 1);
  wgpuComputePassEncoderEnd(pass);
  wgpuCommandEncoderCopyBufferToBuffer(enc, outBuf, 0, readback, 0, outBytes);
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
  s = dev.wait(wgpuBufferMapAsync(readback, WGPUMapMode_Read, 0, outBytes, cb), "the BRDF readback");
  if (s.ok() && mapped.status != WGPUMapAsyncStatus_Success) {
    s = Status::error(StatusCode::Internal, "mapping the BRDF readback failed");
  }

  /* The comparison: per stratum and term, the worst GPU-vs-float error (checked), float-vs-double
   * and the unstable form's error (printed). */
  int failures = 0;
  if (s.ok()) {
    const float *g = static_cast<const float *>(wgpuBufferGetConstMappedRange(readback, 0, outBytes));
    const char *strata[2] = {"uniform", "near the peak"};
    const char *names[4] = {"D", "V", "F", "Lambert"};
    for (int stratum = 0; stratum < 2; stratum++) {
      double gpuWorst[4] = {}, doubleWorst[4] = {}, unstableWorst = 0;
      for (int i = stratum * kPerStratum; i < (stratum + 1) * kPerStratum; i++) {
        const Terms f = termsFloat(samples[i]);
        const Terms e = termsDouble(samples[i], sin2s[i]);
        const double fv[4] = {f.d, f.v, f.f, f.lambert}, ev[4] = {e.d, e.v, e.f, e.lambert};
        for (int t = 0; t < 4; t++) {
          const double err = relErr(double(g[i * 4 + t]), fv[t], 1e-7);
          failures += err >= 1e-5;
          gpuWorst[t] = std::fmax(gpuWorst[t], err);
          doubleWorst[t] = std::fmax(doubleWorst[t], relErr(fv[t], ev[t], 0.0));
        }
        unstableWorst = std::fmax(unstableWorst, relErr(unstableD(samples[i]), e.d, 0.0));
      }
      for (int t = 0; t < 4; t++) {
        printf("[s2]   %-13s %-7s GPU vs float %.2e   float vs double %.2e\n", strata[stratum], names[t], gpuWorst[t],
               doubleWorst[t]);
      }
      printf("[s2]   %-13s D in draft 1's unstable form, float vs double: %.2e\n", strata[stratum], unstableWorst);
    }
    wgpuBufferUnmap(readback);
  }

  wgpuCommandBufferRelease(cmds);
  wgpuComputePassEncoderRelease(pass);
  wgpuCommandEncoderRelease(enc);
  wgpuBindGroupRelease(group);
  for (WGPUBuffer b : {readback, outBuf, inBuf}) {
    wgpuBufferDestroy(b);
    wgpuBufferRelease(b);
  }
  wgpuComputePipelineRelease(pipeline.value());
  if (!s.ok()) {
    return s;
  }
  if (failures > 0) {
    char buf[96];
    snprintf(buf, sizeof(buf), "%d of %d GPU terms differ from C++ float by 1e-5 or more", failures, kSamples * 4);
    return Status::error(StatusCode::Internal, buf);
  }
  return dev.takeErrors();
}

} // namespace s2
