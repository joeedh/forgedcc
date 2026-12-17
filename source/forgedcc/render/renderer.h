#pragma once

/** \file
 * The offscreen renderer (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The shape", 3, and "The
 * frame"): it draws a RenderWorld into targets and reads them back.
 *
 * The frame is a list of passes (pipeline/pass.h; the list is framePasses(), in passes/frame.cc). Each frame plans
 * which of them run (pipeline/plan.h): those that make an output asked for, or what a later running pass uses.
 * The pool (pipeline/targets.h) gives their targets textures, shared between targets whose lives don't overlap.
 * The passes so far (docs/plans/2026-12-17-renderer-pipeline-implementation.md, stage 1):
 * - `sun_shadow`, when the sun is shadowed and something in view can receive: the meshes from the sun (shadow.h's
 *   fit) into `depth32float`, reversed, with a depth bias. Its map is the renderer's own, bound in group 0;
 * - `prepass`, when one of its outputs is asked for: one sample, with its own reversed `depth32float`, into linear
 *   view depth (`r32float`), world normals (`rgba16float`) and object ids (`r32uint`, 0 the background);
 * - `main`, with the picture: the fixed material or a material's own program (C4: Slang from the world's shaders,
 *   found by its text, programs.cc), a sun shadowed by 3×3 filtered taps of the map, point lights and the
 *   environment by the split sum (ibl.h's cubes and harmonics), into `rgba16float` radiance with reversed
 *   `depth32float`, 4 samples a pixel by default, resolved; then the background, the environment where nothing was
 *   drawn. The fragment shader runs once a pixel, at its centre;
 * - `tone_map`: exposure and a tone map (ACES fitted, or Reinhard for tests) into tone-mapped floats, and sRGB
 *   `rgba8unorm`.
 * The outputs asked for are read back.
 *
 * A frame without the picture (FrameSettings::picture false) syncs the cache and may run the prepass, but compiles
 * no program and makes no environment: group 0 binds 1×1 stand-ins until the first picture.
 *
 * Each drawing pass draws the cache's lists (cache.h), each culled as a whole by its bounds, through a render
 * bundle kept per list and pass. A bundle is encoded again when its list's version changes, when the view's
 * bind groups are made again, or when the pipeline it uses changes. The view's and post's uniforms are
 * written only when their bytes change (pipeline/records.h). FrameCounts says what a frame did.
 */

#include "forgedcc/gpu/device.h"
#include "forgedcc/gpu/layouts.h"
#include "forgedcc/gpu/pipelines.h"
#include "forgedcc/gpu/readback.h"
#include "forgedcc/gpu/shader_compiler.h"
#include "forgedcc/render/cache.h"
#include "forgedcc/render/ibl.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/pipeline/pass.h"
#include "forgedcc/render/pipeline/records.h"
#include "forgedcc/render/pipeline/targets.h"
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
  /** `r8uint`: 1 where a back face is the nearest surface; needs FrameSettings::backFaces. */
  bool backMask = false;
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
  /**
   * Draw the picture. False skips the main pass, the material programs and the environment; the prepass's outputs
   * can still be asked for, `display` and `toneMapped` can't.
   */
  bool picture = true;
  /**
   * Mark back faces: the pass `back_faces` finds where a back face is nearer than every front face, and the tone
   * map paints those pixels pure magenta in the display (stage 2b of the renderer's pipeline). Ids, depth, normals
   * and the main pass are as without it.
   */
  bool backFaces = false;
  OutputSet outputs;
};

/** Values fixed when a renderer is made, which tests and experiments may change before init(). */
struct RendererTuning {
  /** The back-face pass's depth bias, away from the camera (reversed depth, so negative), and its slope part. */
  int32_t backFaceDepthBias = -4;
  float backFaceSlopeBias = -1.0f;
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
  /** `r8uint`: the back-face mask, when asked for. */
  gpu::Readback backMask;
  /** Every object drawn, in the world's order. */
  litestl::util::Vector<IdEntry> ids;
  /** The sun's shadow view; not valid when no shadow was drawn. */
  ShadowView shadow;
  /** The names of the passes that ran, in order. */
  litestl::util::Vector<const char *> passes;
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
  /** Read by init(): set it before. */
  RendererTuning tuning;

  /** Draws @p world, with @p cache holding its GPU copies, and reads the outputs back. */
  coredcc::Status render(RenderCache &cache, const RenderWorld &world, const FrameSettings &settings,
                         FrameOutputs *out);

  ProgramStats programStats() const;
  /** The target pool's textures, for tests. */
  pipeline::PoolStats poolStats() const
  {
    return pool_.stats();
  }

  /** The frame's passes and targets, in order (passes/frame.cc). No GPU is needed for them. */
  static litestl::util::Vector<pipeline::PassDesc> framePasses();
  static litestl::util::Vector<pipeline::TargetDesc> frameTargets();
  /** The targets an OutputSet can read back, by name: "tone_mapped", "display", "depth", "normal", "id",
   * "back_mask". */
  static litestl::util::Vector<const char *> outputNames(const OutputSet &outputs);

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
  coredcc::Status makeLut();
  /* pipeline/pipelines.cc */
  void makePipelines();
  /** The main pass's pipeline with @p fragment's `mainFragment`, for @p samples samples. */
  int addMainPipeline(WGPUShaderModule fragment, uint32_t samples, const char *label);
  coredcc::Status pipelinesReady(double seconds);
  coredcc::Status makeShadowMap(uint32_t size);
  /** Group 0 for the camera's passes and for the shadow pass, with the current shadow map and cubes. */
  coredcc::Status makeViewGroups();
  /* The passes (passes/). */
  static void encodeShadow(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodePrepass(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeMain(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeToneMap(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeBackFaces(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  /** Executes the bundles of the lists in view of @p cull, encoding the stale ones; returns their objects. */
  uint32_t drawLists(WGPURenderPassEncoder pass, RenderCache &cache, PassKind kind, const ViewMatrices &cull,
                     FrameOutputs *out);
  WGPURenderBundle encodeBundle(RenderCache &cache, const RenderCache::DrawList &list, PassKind kind, int pipeline);
  /* Material programs (programs.cc). */
  /**
   * Each of @p world's shaders' program id, adding an entry for a text not seen before without compiling it, and
   * marking each as in this render (and this picture, when @p picture).
   */
  void programIds(const RenderWorld &world, bool picture, litestl::util::Vector<uint32_t> *ids);
  /** Compiles the world's programs not compiled yet, and their pipelines for @p samples: a picture only. */
  void requestPrograms(const RenderWorld &world, uint32_t samples, FrameOutputs *out);
  /** Releases the programs in neither the last kUnusedRenders renders nor, once compiled, as many pictures. */
  void agePrograms();
  /** The main pass's pipeline for @p program: its own when ready, else the fixed material's. */
  int mainPipelineFor(uint32_t program, bool msaa);
  /** Counts and reports the lists whose programs draw with the fixed material instead. */
  void checkPrograms(RenderCache &cache, uint32_t samples, FrameOutputs *out);

  gpu::Device &device_;
  gpu::ShaderCompiler compiler_;
  gpu::FixedLayout mainLayout_, postLayout_, postMarkedLayout_, lutLayout_;
  gpu::PipelineSet pipelines_;
  gpu::ReadbackRing ring_;
  int shadowPipeline_ = -1, prepassPipeline_ = -1, mainPipeline_ = -1, skyPipeline_ = -1, postPipeline_ = -1;
  int mainMsaaPipeline_ = -1, skyMsaaPipeline_ = -1, backFacePipeline_ = -1, postMarkedPipeline_ = -1;
  /*
   * Material programs, found by their source, from 1 (0 is the fixed material's). One not compiled yet has no
   * module and no error; one that failed keeps its error and no module, so it isn't compiled again. A pipeline is
   * made for a sample count when first drawn.
   */
  struct Program {
    uint32_t id = 0;
    uint64_t hash = 0;
    litestl::util::string source;
    WGPUShaderModule module = nullptr;
    int main = -1, mainMsaa = -1;
    litestl::util::string error;
    bool compiled = false;
    uint64_t lastRender = 0, lastPicture = 0;
  };
  void releaseProgram(Program &p);
  litestl::util::Vector<Program> programs_;
  uint32_t nextProgram_ = 1;
  uint64_t renders_ = 0, pictures_ = 0;
  uint32_t sessionModules_ = 0, sessions_ = 0, modulesMade_ = 0;
  /* Bumped whenever the view's bind groups are made again: bundles bind them. */
  uint64_t viewGeneration_ = 0;
  pipeline::UniformRecord view_, sunView_, post_;
  EnvironmentLighting environment_;
  WGPUShaderModule meshModule_ = nullptr, postModule_ = nullptr, postMarkedModule_ = nullptr, iblModule_ = nullptr;
  WGPUTexture lut_ = nullptr;
  WGPUTextureView lutView_ = nullptr;
  WGPUSampler linearClamp_ = nullptr, shadowSampler_ = nullptr;
  /* The shadow map, made by the first frame with the picture, and a 1×1 depth texture bound in its place before
   * that and by the shadow pass (a pass can't sample the texture it draws into). */
  uint32_t shadowMapSize_ = 0;
  WGPUTexture shadowMap_ = nullptr, noShadow_ = nullptr;
  WGPUTextureView shadowMapView_ = nullptr, noShadowView_ = nullptr;
  /* Group 0 for the camera's passes, and for the shadow pass; remade when the map or the cubes change. */
  WGPUBindGroup viewGroup_ = nullptr, shadowViewGroup_ = nullptr;
  bool viewGroupsStale_ = true;
  /* The frame's passes and targets, checked at init, and each target's texture usage. */
  litestl::util::Vector<pipeline::PassDesc> passes_;
  litestl::util::Vector<pipeline::TargetDesc> targets_;
  litestl::util::Vector<WGPUTextureUsage> usages_;
  pipeline::TargetPool pool_;
};

} // namespace forgedcc::render
