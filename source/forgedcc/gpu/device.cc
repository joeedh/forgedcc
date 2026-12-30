#include "forgedcc/gpu/device.h"

#include "forgedcc/gpu/disk_cache.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgi1_4.h>

#include <cstdio>

namespace forgedcc::gpu {

using coredcc::Status;
using coredcc::StatusCode;
using litestl::util::string;

namespace {

/* Dawn's dawn::native::d3d::RequestAdapterOptionsLUID, in C: a chained struct and the LUID. */
struct RequestAdapterOptionsLuid {
  WGPUChainedStruct chain;
  LUID adapterLUID;
};
static_assert(sizeof(RequestAdapterOptionsLuid) == sizeof(void *) + 8 + sizeof(LUID));

constexpr uint32_t kMicrosoftVendor = 0x1414;
constexpr uint32_t kWarpDevice = 0x8c; /* "Microsoft Basic Render Driver" */

const char *adapterTypeName(WGPUAdapterType t)
{
  switch (t) {
    case WGPUAdapterType_DiscreteGPU:
      return "discrete GPU";
    case WGPUAdapterType_IntegratedGPU:
      return "integrated GPU";
    case WGPUAdapterType_CPU:
      return "CPU";
    default:
      return "unknown";
  }
}

const char *backendName(WGPUBackendType b)
{
  switch (b) {
    case WGPUBackendType_D3D12:
      return "D3D12";
    case WGPUBackendType_D3D11:
      return "D3D11";
    case WGPUBackendType_Vulkan:
      return "Vulkan";
    case WGPUBackendType_Null:
      return "Null";
    default:
      return "other";
  }
}

const char *errorTypeName(WGPUErrorType t)
{
  switch (t) {
    case WGPUErrorType_Validation:
      return "validation";
    case WGPUErrorType_OutOfMemory:
      return "out of memory";
    case WGPUErrorType_Internal:
      return "internal";
    default:
      return "unknown";
  }
}

Status warpLuid(LUID *out)
{
  IDXGIFactory4 *factory = nullptr;
  if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory4), reinterpret_cast<void **>(&factory)))) {
    return Status::error(StatusCode::Unsupported, "no DXGI 1.4 factory");
  }
  IDXGIAdapter1 *warp = nullptr;
  const HRESULT hr = factory->EnumWarpAdapter(__uuidof(IDXGIAdapter1), reinterpret_cast<void **>(&warp));
  factory->Release();
  if (FAILED(hr)) {
    return Status::error(StatusCode::Unsupported, "this system has no WARP adapter");
  }
  DXGI_ADAPTER_DESC1 desc;
  const HRESULT got = warp->GetDesc1(&desc);
  warp->Release();
  if (FAILED(got)) {
    return Status::error(StatusCode::Internal, "can't describe the WARP adapter");
  }
  *out = desc.AdapterLuid;
  return Status();
}

} // namespace

string toString(WGPUStringView view)
{
  string s;
  if (view.data == nullptr) {
    return s;
  }
  const size_t n = view.length == WGPU_STRLEN ? strlen(view.data) : view.length;
  for (size_t i = 0; i < n; i++) {
    s += view.data[i];
  }
  return s;
}

string AdapterIdentity::toString() const
{
  char buf[160];
  snprintf(buf, sizeof(buf), " (vendor 0x%x, device 0x%x, %s, %s)", vendorId, deviceId,
           adapterTypeName(type), backendName(backend));
  return device + buf;
}

Device::~Device()
{
  if (queue_) {
    wgpuQueueRelease(queue_);
  }
  if (device_) {
    wgpuDeviceDestroy(device_);
    wgpuDeviceRelease(device_);
  }
  if (adapter_) {
    wgpuAdapterRelease(adapter_);
  }
  if (instance_) {
    wgpuInstanceRelease(instance_);
  }
}

Status Device::wait(WGPUFuture future, const char *what, double seconds)
{
  WGPUFutureWaitInfo info = {future, false};
  const WGPUWaitStatus s = wgpuInstanceWaitAny(instance_, 1, &info, uint64_t(seconds * 1e9));
  if (s == WGPUWaitStatus_Success && info.completed) {
    return Status();
  }
  return Status::error(StatusCode::Internal, string("waiting for ") + what +
                                                 (s == WGPUWaitStatus_TimedOut ? ": timed out" : ": failed"));
}

Status Device::requestAdapter(AdapterChoice choice, WGPUAdapter *out)
{
  RequestAdapterOptionsLuid luid = {};
  WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
  options.backendType = WGPUBackendType_D3D12;
  if (choice == AdapterChoice::Warp) {
    Status s = warpLuid(&luid.adapterLUID);
    if (!s.ok()) {
      return s;
    }
    luid.chain.sType = WGPUSType_RequestAdapterOptionsLUID;
    options.nextInChain = &luid.chain;
  } else {
    options.powerPreference = WGPUPowerPreference_HighPerformance;
  }

  struct Got {
    WGPURequestAdapterStatus status = WGPURequestAdapterStatus_Error;
    WGPUAdapter adapter = nullptr;
    string message;
  } got;
  WGPURequestAdapterCallbackInfo cb = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
  cb.mode = WGPUCallbackMode_WaitAnyOnly;
  cb.callback = [](WGPURequestAdapterStatus status, WGPUAdapter adapter, WGPUStringView message, void *u1, void *) {
    Got &g = *static_cast<Got *>(u1);
    g.status = status;
    g.adapter = adapter;
    g.message = gpu::toString(message);
  };
  cb.userdata1 = &got;
  Status s = wait(wgpuInstanceRequestAdapter(instance_, &options, cb), "an adapter");
  if (!s.ok()) {
    return s;
  }
  if (got.status != WGPURequestAdapterStatus_Success || got.adapter == nullptr) {
    return Status::error(StatusCode::Unsupported, string("no adapter: ") + got.message.c_str());
  }
  *out = got.adapter;
  return Status();
}

Status Device::init(AdapterChoice choice, DiskCache *cache)
{
  cache_ = cache;
  const WGPUInstanceFeatureName features[] = {WGPUInstanceFeatureName_TimedWaitAny};
  WGPUInstanceDescriptor desc = WGPU_INSTANCE_DESCRIPTOR_INIT;
  desc.requiredFeatureCount = 1;
  desc.requiredFeatures = features;
  instance_ = wgpuCreateInstance(&desc);
  if (instance_ == nullptr) {
    return Status::error(StatusCode::Internal, "Dawn made no instance");
  }

  Status s = requestAdapter(choice, &adapter_);
  if (!s.ok()) {
    return s;
  }
  WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
  if (wgpuAdapterGetInfo(adapter_, &info) != WGPUStatus_Success) {
    return Status::error(StatusCode::Internal, "no adapter information");
  }
  identity_.device = toString(info.device);
  identity_.description = toString(info.description);
  identity_.vendorId = info.vendorID;
  identity_.deviceId = info.deviceID;
  identity_.type = info.adapterType;
  identity_.backend = info.backendType;
  wgpuAdapterInfoFreeMembers(info);
  /* Without a graphics card D3D12's default adapter is WARP too, but Dawn calls it an integrated GPU then. */
  if (identity_.vendorId == kMicrosoftVendor && identity_.deviceId == kWarpDevice) {
    identity_.type = WGPUAdapterType_CPU;
  }
  if (choice == AdapterChoice::Warp &&
      (identity_.type != WGPUAdapterType_CPU || identity_.vendorId != kMicrosoftVendor)) {
    return Status::error(StatusCode::Internal, string("asked for WARP, got ") + identity_.toString().c_str());
  }

  WGPULimits adapterLimits = WGPU_LIMITS_INIT;
  if (wgpuAdapterGetLimits(adapter_, &adapterLimits) != WGPUStatus_Success) {
    return Status::error(StatusCode::Internal, "no adapter limits");
  }
  WGPULimits required = WGPU_LIMITS_INIT;
  required.maxTextureDimension2D = adapterLimits.maxTextureDimension2D;
  /* Room for the renderer's later targets and lights in one stage (renderer pipeline plan, stage 1). */
  required.maxSampledTexturesPerShaderStage = adapterLimits.maxSampledTexturesPerShaderStage < 48
                                                  ? adapterLimits.maxSampledTexturesPerShaderStage
                                                  : 48;
  WGPUDeviceDescriptor dd = WGPU_DEVICE_DESCRIPTOR_INIT;
  dd.requiredLimits = &required;
  dd.uncapturedErrorCallbackInfo.callback = [](WGPUDevice const *, WGPUErrorType type, WGPUStringView message,
                                               void *u1, void *) {
    static_cast<Device *>(u1)->errors_.append(string(errorTypeName(type)) + ": " + gpu::toString(message).c_str());
  };
  dd.uncapturedErrorCallbackInfo.userdata1 = this;
  dd.deviceLostCallbackInfo.mode = WGPUCallbackMode_AllowSpontaneous;
  dd.deviceLostCallbackInfo.callback = [](WGPUDevice const *, WGPUDeviceLostReason reason, WGPUStringView message,
                                          void *u1, void *) {
    if (reason == WGPUDeviceLostReason_Destroyed || reason == WGPUDeviceLostReason_CallbackCancelled) {
      return;
    }
    Device &d = *static_cast<Device *>(u1);
    d.lost_ = true;
    d.errors_.append(string("device lost: ") + gpu::toString(message).c_str());
  };
  dd.deviceLostCallbackInfo.userdata1 = this;

  /* Called from Dawn's worker threads too; destroying the device waits for them. */
  WGPUDawnCacheDeviceDescriptor kept = WGPU_DAWN_CACHE_DEVICE_DESCRIPTOR_INIT;
  const std::string pins = std::string(gpuPinsHash().hex().c_str()).substr(0, 8);
  if (cache != nullptr) {
    kept.isolationKey = {pins.c_str(), pins.size()};
    kept.dawnLoadCacheDataCallbackInfo.callback = [](size_t keySize, const uint8_t *key, size_t size, uint8_t *value,
                                                     void *u1, void *) {
      return static_cast<DiskCache *>(u1)->load(CacheKind::Dawn, key, keySize, value, size);
    };
    kept.dawnLoadCacheDataCallbackInfo.userdata1 = cache;
    kept.dawnStoreCacheDataCallbackInfo.callback = [](size_t keySize, const uint8_t *key, size_t size,
                                                      const uint8_t *value, void *u1, void *) {
      static_cast<DiskCache *>(u1)->store(CacheKind::Dawn, key, keySize, value, size);
    };
    kept.dawnStoreCacheDataCallbackInfo.userdata1 = cache;
    dd.nextInChain = &kept.chain;
  }

  struct Got {
    WGPURequestDeviceStatus status = WGPURequestDeviceStatus_Error;
    WGPUDevice device = nullptr;
    string message;
  } got;
  WGPURequestDeviceCallbackInfo cb = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
  cb.mode = WGPUCallbackMode_WaitAnyOnly;
  cb.callback = [](WGPURequestDeviceStatus status, WGPUDevice device, WGPUStringView message, void *u1, void *) {
    Got &g = *static_cast<Got *>(u1);
    g.status = status;
    g.device = device;
    g.message = gpu::toString(message);
  };
  cb.userdata1 = &got;
  s = wait(wgpuAdapterRequestDevice(adapter_, &dd, cb), "a device");
  if (!s.ok()) {
    return s;
  }
  if (got.status != WGPURequestDeviceStatus_Success || got.device == nullptr) {
    return Status::error(StatusCode::Unsupported, string("no device on ") + identity_.toString().c_str() + ": " +
                                                      got.message.c_str());
  }
  device_ = got.device;
  queue_ = wgpuDeviceGetQueue(device_);
  if (wgpuDeviceGetLimits(device_, &limits_) != WGPUStatus_Success) {
    return Status::error(StatusCode::Internal, "no device limits");
  }

  WGPULoggingCallbackInfo logging = WGPU_LOGGING_CALLBACK_INFO_INIT;
  logging.callback = [](WGPULoggingType, WGPUStringView message, void *u1, void *) {
    static_cast<Device *>(u1)->log_.append(gpu::toString(message));
  };
  logging.userdata1 = this;
  wgpuDeviceSetLoggingCallback(device_, logging);
  return takeErrors();
}

void Device::pushErrorScopes()
{
  wgpuDevicePushErrorScope(device_, WGPUErrorFilter_Validation);
  wgpuDevicePushErrorScope(device_, WGPUErrorFilter_OutOfMemory);
  wgpuDevicePushErrorScope(device_, WGPUErrorFilter_Internal);
}

Status Device::popErrorScopes(const char *what)
{
  string errors;
  for (int i = 0; i < 3; i++) {
    struct Got {
      WGPUErrorType type = WGPUErrorType_NoError;
      string message;
      bool popped = false;
    } got;
    WGPUPopErrorScopeCallbackInfo cb = WGPU_POP_ERROR_SCOPE_CALLBACK_INFO_INIT;
    cb.mode = WGPUCallbackMode_WaitAnyOnly;
    cb.callback = [](WGPUPopErrorScopeStatus status, WGPUErrorType type, WGPUStringView message, void *u1, void *) {
      Got &g = *static_cast<Got *>(u1);
      g.popped = status == WGPUPopErrorScopeStatus_Success;
      g.type = type;
      g.message = gpu::toString(message);
    };
    cb.userdata1 = &got;
    Status s = wait(wgpuDevicePopErrorScope(device_, cb), "an error scope");
    if (!s.ok()) {
      return s;
    }
    if (!got.popped) {
      return Status::error(StatusCode::Internal, string("no error scope to pop for ") + what);
    }
    if (got.type != WGPUErrorType_NoError) {
      errors += string(errorTypeName(got.type)) + ": " + got.message.c_str() + "\n";
    }
  }
  if (errors.size() > 0) {
    return Status::error(StatusCode::InvalidArgument, string(what) + " failed:\n" + errors.c_str());
  }
  return takeErrors();
}

Status Device::takeErrors()
{
  if (instance_) {
    wgpuInstanceProcessEvents(instance_);
  }
  if (errors_.isEmpty()) {
    return Status();
  }
  string all;
  for (const string &e : errors_) {
    all += e + "\n";
  }
  errors_.clear();
  return Status::error(lost_ ? StatusCode::Cancelled : StatusCode::Internal, all);
}

} // namespace forgedcc::gpu
