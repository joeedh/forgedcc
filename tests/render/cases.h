#pragma once

/* What the main functions of the GPU tests share: `<program> CASE[,CASE...] warp|hardware`. The cases of one call run
 * one after the other in this process and share its renderer, because making one takes longer than most cases do. */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/disk_cache.h"
#include "forgedcc/gpu/loader.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace rtest {

/** Whether the argument after the cases asks for the hardware adapter. */
inline bool wantsHardware(int argc, char **argv)
{
  return argc > 2 && strcmp(argv[2], "hardware") == 0;
}

/** Calls @p run(name) for each case of argv[1], which returns whether it knows the case, and tells how each one ended.
 * @p failures is what the checks count up; it starts at 0 for each case. Returns main's result. */
template <class Run> int runCases(int argc, char **argv, int &failures, Run &&run)
{
  setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string list = argc > 1 ? argv[1] : "";
  std::string failed;
  for (size_t at = 0; at <= list.size();) {
    const size_t end = std::min(list.find(',', at), list.size());
    const std::string name = list.substr(at, end - at);
    at = end + 1;
    failures = 0;
    const auto start = std::chrono::steady_clock::now();
    if (!run(name.c_str())) {
      return 1;
    }
    const std::chrono::duration<double> took = std::chrono::steady_clock::now() - start;
    printf("%s: %s, %d checks failed, %.1f s\n", name.c_str(), failures == 0 ? "passed" : "FAILED", failures, took.count());
    if (failures != 0) {
      failed += " " + name;
    }
  }
  if (!failed.empty()) {
    printf("failed:%s\n", failed.c_str());
  }
  return failed.empty() ? 0 : 1;
}

/** Makes the process's renderer, forgedcc::render's, use the adapter that the arguments ask for. Returns 0, or main's
 * result: 77, which ctest takes as skipped, without a graphics card. */
inline int chooseAdapter(int argc, char **argv)
{
  const bool hardware = wantsHardware(argc, argv);
  if (hardware) {
    const coredcc::Status loaded = forgedcc::gpu::loadLibraries();
    if (!loaded.ok()) {
      printf("FAILED: the GPU libraries: %s\n", loaded.message());
      return 1;
    }
    forgedcc::gpu::Device probe;
    const coredcc::Status s = probe.init(forgedcc::gpu::AdapterChoice::Hardware);
    if (!s.ok() || probe.adapter().type == WGPUAdapterType_CPU) {
      printf("no hardware adapter: %s\n", s.ok() ? probe.adapter().toString().c_str() : s.message());
      return 77;
    }
  }
#ifdef _WIN32
  _putenv_s("FORGEDCC_ADAPTER", hardware ? "hardware" : "warp");
#endif
  return 0;
}

/** runCases for tests that draw with forgedcc::render. */
template <class Run> int runSceneCases(int argc, char **argv, int &failures, Run &&run)
{
  const int unable = chooseAdapter(argc, argv);
  return unable != 0 ? unable : runCases(argc, argv, failures, run);
}

/** runCases for tests that draw with a renderer of their own: @p run(renderer, name). Errors that the GPU reports count
 * as failures of the case that made them. */
template <class Renderer, class Run> int runRendererCases(int argc, char **argv, int &failures, Run &&run)
{
  using namespace forgedcc;
  const bool hardware = wantsHardware(argc, argv);
  const auto ok = [](const coredcc::Status &s, const char *what) {
    if (!s.ok()) {
      printf("FAILED: %s: %s\n", what, s.message());
    }
    return s.ok();
  };
  if (!ok(gpu::loadLibraries(), "the GPU libraries")) {
    return 1;
  }
  gpu::Device device;
  const coredcc::Status s = device.init(hardware ? gpu::AdapterChoice::Hardware : gpu::AdapterChoice::Warp, gpu::processDiskCache());
  if (hardware && (!s.ok() || device.adapter().type == WGPUAdapterType_CPU)) {
    printf("no hardware adapter: %s\n", s.ok() ? device.adapter().toString().c_str() : s.message());
    return 77;
  }
  if (!ok(s, "the device")) {
    return 1;
  }
  printf("on %s\n", device.adapter().toString().c_str());
  Renderer renderer(device);
  if (!ok(renderer.init(), "the renderer")) {
    return 1;
  }
  return runCases(argc, argv, failures, [&](const char *name) {
    const bool known = run(renderer, name);
    failures += !ok(device.takeErrors(), "uncaptured errors");
    return known;
  });
}

} // namespace rtest
