#pragma once

/** \file
 * A Dawn device on an explicitly chosen adapter (S2, docs/plans/2026-12-01-s2-slang-wgsl-dawn.md).
 *
 * - **WARP** is chosen by its LUID (`IDXGIFactory4::EnumWarpAdapter`), never by
 *   `forceFallbackAdapter`, which gives no WARP on D3D12 and a hardware Vulkan adapter on a
 *   machine with the Vulkan SDK. The adapter is checked to be a CPU adapter from Microsoft.
 * - **Hardware** is the high-performance D3D12 adapter.
 * - The instance requires `TimedWaitAny`, so every asynchronous call is waited on with a timeout.
 * - The device asks for the adapter's largest 2D texture size (C2's environment images); the
 *   other limits are WebGPU's defaults.
 * - With a DiskCache, Dawn keeps what it compiles (shader bytecode, pipelines) in it. Dawn's keys name its own
 *   version, the adapter and the driver; ours adds the pinned DXC, which they leave out.
 * - Uncaptured errors and Dawn's log messages are kept, not printed; takeErrors() turns the
 *   errors into a Status.
 *
 * Call gpu::loadLibraries() first.
 */

#include "coredcc/base/status.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <webgpu/webgpu.h>

#include <cstdint>

namespace forgedcc::gpu {

class DiskCache;

enum class AdapterChoice { Warp, Hardware };

struct AdapterIdentity {
  litestl::util::string device;
  litestl::util::string description;
  uint32_t vendorId = 0;
  uint32_t deviceId = 0;
  WGPUAdapterType type = WGPUAdapterType_Unknown;
  WGPUBackendType backend = WGPUBackendType_Undefined;

  /** "device (vendor 0x1414, device 0x8c, CPU, D3D12)". */
  litestl::util::string toString() const;
};

/** A string view from webgpu.h as a string. */
litestl::util::string toString(WGPUStringView view);

class Device {
public:
  Device() = default;
  ~Device();
  /* Callbacks hold `this`. */
  Device(const Device &) = delete;
  Device &operator=(const Device &) = delete;

  /** @p cache may be null, and must outlive the device. */
  coredcc::Status init(AdapterChoice choice, DiskCache *cache = nullptr);

  WGPUInstance instance() const
  {
    return instance_;
  }
  WGPUDevice device() const
  {
    return device_;
  }
  WGPUQueue queue() const
  {
    return queue_;
  }
  const AdapterIdentity &adapter() const
  {
    return identity_;
  }
  /** What init() was given: null for none. */
  DiskCache *cache() const
  {
    return cache_;
  }
  /** The device's limits. */
  const WGPULimits &limits() const
  {
    return limits_;
  }

  /** Waits for @p future, at most @p seconds. */
  coredcc::Status wait(WGPUFuture future, const char *what, double seconds = 30.0);

  /** Opens error scopes for validation, out-of-memory and internal errors. */
  void pushErrorScopes();
  /** Closes pushErrorScopes()'s scopes: an error in any of them fails, naming @p what. */
  coredcc::Status popErrorScopes(const char *what);

  /** The uncaptured errors since the last call (or a lost device), as one Status. */
  coredcc::Status takeErrors();

  /** Dawn's log messages so far. */
  const litestl::util::Vector<litestl::util::string> &log() const
  {
    return log_;
  }

private:
  coredcc::Status requestAdapter(AdapterChoice choice, WGPUAdapter *out);

  WGPUInstance instance_ = nullptr;
  WGPUAdapter adapter_ = nullptr;
  WGPUDevice device_ = nullptr;
  WGPUQueue queue_ = nullptr;
  DiskCache *cache_ = nullptr;
  AdapterIdentity identity_;
  WGPULimits limits_ = WGPU_LIMITS_INIT;
  litestl::util::Vector<litestl::util::string> errors_;
  litestl::util::Vector<litestl::util::string> log_;
  bool lost_ = false;
};

} // namespace forgedcc::gpu
