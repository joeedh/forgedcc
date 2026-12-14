#pragma once

/** \file
 * The offscreen renderer (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The shape", 3, and "The
 * frame"): it draws a RenderWorld into targets and reads them back.
 *
 * The frame so far (steps 3 to 8):
 * - the sun's shadow map, when the sun is shadowed and something in view can receive: the meshes
 *   from the sun (shadow.h's fit) into `depth32float`, reversed, with a depth bias;
 * - the prepass, when one of its outputs is asked for: one sample, with its own reversed
 *   `depth32float`, into linear view depth (`r32float`), world normals (`rgba16float`) and object
 *   ids (`r32uint`, 0 the background);
 * - the main pass: the fixed material or a material's own program (C4: Slang from the world's shaders,
 *   found by its text, programs.cc), a sun shadowed by 3×3 filtered taps of the map, point lights and
 *   the environment by the split sum (ibl.h's cubes and harmonics), into `rgba16float` radiance with
 *   reversed `depth32float`, 4 samples a pixel by default, resolved; then the background, the environment
 *   where nothing was drawn. The fragment shader runs once a pixel, at its centre;
 * - post: exposure and a tone map (ACES fitted, or Reinhard for tests) into tone-mapped floats, and sRGB
 *   `rgba8unorm`.
 * The outputs asked for are read back.
 *
 * Each pass draws the cache's lists (cache.h), each culled as a whole by its bounds, through a render
 * bundle kept per list and pass. A bundle is encoded again when its list's version changes, when the view's
 * bind groups are made again, or when the pipeline it uses changes. The view's and post's uniforms are
 * written only when their bytes change. FrameCounts says what a frame did.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/pipelines.h"
#include "forgedcc/gpu/readback.h"
#include "forgedcc/gpu/shader_compiler.h"
#include "forgedcc/render/cache.h"
#include "forgedcc/render/ibl.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/shadow.h"
#include "forgedcc/render/view.h"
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

/** What one frame did. */
struct FrameCounts {
  /** Objects in the lists the main pass drew. */
  uint32_t objectsDrawn = 0;
  uint32_t objectsWritten = 0;
  uint32_t meshesUploaded = 0;
  /** Into mesh, object and uniform buffers. */
  uint64_t bytesUploaded = 0;
  uint32_t lists = 0;
  /** Lists the main pass left out, as outside the view. */
  uint32_t listsCulled = 0;
  uint32_t bundlesEncoded = 0;
  /** Material programs drawn with the fixed material instead: not made yet, or failed. */
  uint32_t programsPending = 0;
  uint32_t programsFailed = 0;
  /** Material programs compiled from Slang this frame (C4 §6), and the time it took, with their pipelines. */
  uint32_t programsCompiled = 0;
  double compileMilliseconds = 0.0;
};

/** The renderer's material programs, for tests. */
struct ProgramStats {
  /** Programs kept, failed ones included. */
  uint32_t live = 0;
  /** Modules in the Slang session for generated programs, and the sessions made so far. */
  uint32_t sessionModules = 0;
  uint32_t sessions = 0;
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
  FrameCounts counts;
  /** What the frame drew otherwise than asked, one sentence each: a program that failed, say. */
  litestl::util::Vector<litestl::util::string> problems;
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

  ProgramStats programStats() const;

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
  /** The main pass's pipeline with @p fragment's `mainFragment`, for @p samples samples. */
  int addMainPipeline(WGPUShaderModule fragment, uint32_t samples, const char *label);
  coredcc::Status makeTargets(uint32_t width, uint32_t height, uint32_t samples);
  void releaseTargets();
  coredcc::Status pipelinesReady(double seconds);
  coredcc::Status makeShadowMap(uint32_t size);
  /** Group 0 for the camera's passes and for the shadow pass, with the current shadow map and cubes. */
  coredcc::Status makeViewGroups();
  /* The passes (passes.cc). */
  void encodeShadow(WGPUCommandEncoder enc, RenderCache &cache, const ViewMatrices &sun, FrameOutputs *out);
  void encodePrepass(WGPUCommandEncoder enc, RenderCache &cache, const ViewMatrices &v, FrameOutputs *out);
  void encodeMain(WGPUCommandEncoder enc, RenderCache &cache, const ViewMatrices &v, FrameOutputs *out);
  void encodePost(WGPUCommandEncoder enc);
  /** Executes the bundles of the lists in view of @p cull, encoding the stale ones; returns their objects. */
  uint32_t drawLists(WGPURenderPassEncoder pass, RenderCache &cache, PassKind kind, const ViewMatrices &cull,
                     FrameOutputs *out);
  WGPURenderBundle encodeBundle(RenderCache &cache, const RenderCache::DrawList &list, PassKind kind, int pipeline);
  /* Material programs (programs.cc). */
  /** Each of @p world's shaders' program, compiling those not seen before; releases those long unused. */
  void resolvePrograms(const RenderWorld &world, uint32_t samples, litestl::util::Vector<uint32_t> *programs,
                       FrameOutputs *out);
  /** The main pass's pipeline for @p program: its own when ready, else the fixed material's. */
  int mainPipelineFor(uint32_t program, bool msaa);
  /** Counts and reports the lists whose programs draw with the fixed material instead. */
  void checkPrograms(RenderCache &cache, FrameOutputs *out);
  /** Writes @p bytes of @p data to @p buffer unless @p last already holds them. */
  void writeUniform(WGPUBuffer buffer, void *last, bool *valid, const void *data, size_t bytes, FrameOutputs *out);

  gpu::Device &device_;
  gpu::ShaderCompiler compiler_;
  gpu::FixedLayout mainLayout_, postLayout_, lutLayout_;
  gpu::PipelineSet pipelines_;
  gpu::ReadbackRing ring_;
  int shadowPipeline_ = -1, prepassPipeline_ = -1, mainPipeline_ = -1, skyPipeline_ = -1, postPipeline_ = -1;
  int mainMsaaPipeline_ = -1, skyMsaaPipeline_ = -1;
  /*
   * Material programs, found by their source, from 1 (0 is the fixed material's). One that failed keeps its
   * error and no module, so it isn't compiled again. A pipeline is made for a sample count when first drawn.
   */
  struct Program {
    uint32_t id = 0;
    uint64_t hash = 0;
    litestl::util::string source;
    WGPUShaderModule module = nullptr;
    int main = -1, mainMsaa = -1;
    litestl::util::string error;
    uint64_t lastUsed = 0;
  };
  void releaseProgram(Program &p);
  litestl::util::Vector<Program> programs_;
  uint32_t nextProgram_ = 1;
  uint64_t renders_ = 0;
  uint32_t sessionModules_ = 0, sessions_ = 0, modulesMade_ = 0;
  /* Bumped whenever the view's bind groups are made again: bundles bind them. */
  uint64_t viewGeneration_ = 0;
  /* What the uniforms hold. */
  GpuView lastView_ = {}, lastSunView_ = {};
  GpuPost lastPost_ = {};
  bool lastViewValid_ = false, lastSunViewValid_ = false, lastPostValid_ = false;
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
  WGPUBindGroup viewGroup_ = nullptr, shadowViewGroup_ = nullptr;
  bool viewGroupsStale_ = true;
  Targets targets_;
};

} // namespace forgedcc::render
