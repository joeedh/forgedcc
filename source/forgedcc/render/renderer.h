#pragma once

/** \file
 * The offscreen renderer (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The shape", 3, and "The
 * frame"): it draws a RenderWorld into targets and reads them back.
 *
 * The frame so far (steps 3 to 7):
 * - the sun's shadow map, when the sun is shadowed and something in view can receive: the meshes
 *   from the sun (shadow.h's fit) into `depth32float`, reversed, with a depth bias;
 * - the prepass, when one of its outputs is asked for: one sample, with its own reversed
 *   `depth32float`, into linear view depth (`r32float`), world normals (`rgba16float`) and object
 *   ids (`r32uint`, 0 the background);
 * - the main pass: the fixed material, a sun shadowed by 3×3 filtered taps of the map, point lights and
 *   the environment by the split sum (ibl.h's cubes and harmonics), into `rgba16float` radiance with
 *   reversed `depth32float`, 4 samples a pixel by default, resolved; then the background, the environment
 *   where nothing was drawn. The fragment shader runs once a pixel, at its centre;
 * - post: exposure and a tone map (ACES fitted, or Reinhard for tests) into tone-mapped floats, and sRGB
 *   `rgba8unorm`.
 * The outputs asked for are read back. Draw lists and bundles come in a later step.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/pipelines.h"
#include "forgedcc/gpu/readback.h"
#include "forgedcc/gpu/shader_compiler.h"
#include "forgedcc/render/cache.h"
#include "forgedcc/render/ibl.h"
#include "forgedcc/render/shadow.h"
#include "forgedcc/render/world.h"

namespace forgedcc::render {

/** ACES is Stephen Hill's fit of the RRT and ODT (with its sRGB matrices); Reinhard is x / (1 + x) per channel. */
enum class ToneMap : int32_t { Reinhard, Aces };

/** Which outputs a frame reads back. */
struct OutputSet {
  bool display = true;
  bool toneMapped = true;
  bool depth = false;
  bool normal = false;
  bool id = false;
};

struct FrameSettings {
  uint32_t width = 512;
  uint32_t height = 512;
  /** Multiplies the radiance before the tone map. */
  float exposure = 1.0f;
  ToneMap toneMap = ToneMap::Aces;
  /** Samples a pixel in the main pass: 1 or 4. The prepass always has one (`r32uint` can't be multisampled). */
  uint32_t samples = 4;
  /** How long to wait for pipelines still being made: a still image must be complete. */
  double pipelineWaitSeconds = 30.0;
  /** The sun's shadow map is this many texels square. */
  uint32_t shadowMapSize = 2048;
  /** The environment cube's and the prefiltered cube's faces are this many texels square: powers of two. */
  uint32_t environmentSize = 512;
  uint32_t specularSize = 128;
  OutputSet outputs;
};

/** One row of the id table: an id in the id output, and the object it belongs to. */
struct IdEntry {
  uint32_t id = 0;
  /** The RenderObject's source. */
  uint64_t source = 0;
};

struct FrameOutputs {
  /** `rgba16float`: the tone-mapped image before encoding, kept for tests. */
  gpu::Readback toneMapped;
  /** `rgba8unorm`: the same, sRGB-encoded. */
  gpu::Readback display;
  /** `r32float`: each pixel's distance from the camera along its view direction; 0 where nothing is drawn. */
  gpu::Readback depth;
  /** `rgba16float`: each pixel's world normal in xyz, unit; 0 where nothing is drawn. */
  gpu::Readback normal;
  /** `r32uint`: each pixel's object id; 0 where nothing is drawn. */
  gpu::Readback id;
  /** Every object drawn, in the world's order. */
  litestl::util::Vector<IdEntry> ids;
  /** The sun's shadow view; not valid when no shadow was drawn. */
  ShadowView shadow;
  uint32_t objectsDrawn = 0;
};

class Renderer {
public:
  explicit Renderer(gpu::Device &device);
  /** Destroys its textures and buffers. Caches made with it must be gone first. */
  ~Renderer();
  Renderer(const Renderer &) = delete;
  Renderer &operator=(const Renderer &) = delete;

  /** Compiles the shaders, starts making the pipelines and computes the lookup table. */
  coredcc::Status init();

  /** Draws @p world, with @p cache holding its GPU copies, and reads the outputs back. */
  coredcc::Status render(RenderCache &cache, const RenderWorld &world, const FrameSettings &settings,
                         FrameOutputs *out);

  /** The environment's cubes and harmonics, as the last frame made them. */
  const EnvironmentLighting &environment() const
  {
    return environment_;
  }
  /** The split-sum lookup table, `rgba16float` 128²: A and B in red and green. */
  WGPUTexture brdfLut() const
  {
    return lut_;
  }
  gpu::Device &device()
  {
    return device_;
  }

private:
  struct Targets {
    uint32_t width = 0, height = 0, samples = 0;
    WGPUTexture hdr = nullptr, depth = nullptr, toneMapped = nullptr, display = nullptr;
    WGPUTextureView hdrView = nullptr, depthView = nullptr, toneMappedView = nullptr, displayView = nullptr;
    /* With 4 samples, the main pass draws into these and resolves into `hdr`; `depth` is unused. */
    WGPUTexture msaaColor = nullptr, msaaDepth = nullptr;
    WGPUTextureView msaaColorView = nullptr, msaaDepthView = nullptr;
    /* The prepass's: its own depth, then its three outputs. */
    WGPUTexture prepassDepth = nullptr, linearDepth = nullptr, normal = nullptr, id = nullptr;
    WGPUTextureView prepassDepthView = nullptr, linearDepthView = nullptr, normalView = nullptr, idView = nullptr;
    WGPUBindGroup post = nullptr;
  };

  coredcc::Status makeLut();
  void makePipelines();
  coredcc::Status makeTargets(uint32_t width, uint32_t height, uint32_t samples);
  void releaseTargets();
  coredcc::Status pipelinesReady(double seconds);
  coredcc::Status makeShadowMap(uint32_t size);
  /** Group 0 for the camera's passes and for the shadow pass, with the current shadow map and cubes. */
  coredcc::Status makeViewGroups();
  /** Binds @p viewGroup and the objects, and draws every object with a mesh; returns how many. */
  uint32_t drawObjects(WGPURenderPassEncoder pass, RenderCache &cache, const RenderWorld &world, WGPUBindGroup viewGroup,
                       WGPUBindGroup objectGroup);
  void encodeShadow(WGPUCommandEncoder enc, RenderCache &cache, const RenderWorld &world, WGPUBindGroup objectGroup);
  void encodePrepass(WGPUCommandEncoder enc, RenderCache &cache, const RenderWorld &world, WGPUBindGroup objectGroup);
  uint32_t encodeMain(WGPUCommandEncoder enc, RenderCache &cache, const RenderWorld &world, WGPUBindGroup objectGroup);
  void encodePost(WGPUCommandEncoder enc);

  gpu::Device &device_;
  gpu::ShaderCompiler compiler_;
  gpu::FixedLayout mainLayout_, postLayout_, lutLayout_;
  gpu::PipelineSet pipelines_;
  gpu::ReadbackRing ring_;
  int shadowPipeline_ = -1, prepassPipeline_ = -1, mainPipeline_ = -1, skyPipeline_ = -1, postPipeline_ = -1;
  int mainMsaaPipeline_ = -1, skyMsaaPipeline_ = -1;
  EnvironmentLighting environment_;
  WGPUShaderModule meshModule_ = nullptr, postModule_ = nullptr, iblModule_ = nullptr;
  WGPUTexture lut_ = nullptr;
  WGPUTextureView lutView_ = nullptr;
  WGPUSampler linearClamp_ = nullptr, shadowSampler_ = nullptr;
  WGPUBuffer viewBuffer_ = nullptr, postBuffer_ = nullptr, shadowViewBuffer_ = nullptr;
  /* The shadow map, and a 1×1 depth texture the shadow pass binds in its place (a pass can't sample
   * the texture it draws into). */
  uint32_t shadowMapSize_ = 0;
  WGPUTexture shadowMap_ = nullptr, noShadow_ = nullptr;
  WGPUTextureView shadowMapView_ = nullptr, noShadowView_ = nullptr;
  /* Group 0 for the camera's passes, and for the shadow pass; remade when the map or the cubes change. */
  WGPUBindGroup viewGroup_ = nullptr, shadowViewGroup_ = nullptr, materialGroup_ = nullptr;
  bool viewGroupsStale_ = true;
  Targets targets_;
};

} // namespace forgedcc::render
