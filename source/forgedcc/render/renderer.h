#pragma once

/** \file
 * The offscreen renderer (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The shape", 3, and "The
 * frame"): it draws a RenderWorld into targets and reads them back.
 *
 * The frame is a list of passes (pipeline/pass.h; the list is framePasses(), in passes/frame.cc). Each frame plans
 * which of them run (pipeline/plan.h): those that make an output asked for, or what a later running pass uses.
 * The pool (pipeline/targets.h) gives their targets textures, shared between targets whose lives don't overlap.
 * The passes so far (docs/renderer/frame.md):
 * - `sun_shadow`, when the sun is shadowed and something in view can receive: the cache's groups of casters from the
 *   sun (shadow.h's fit) into `depth32float`, reversed, with a depth bias, through cast.slang (stage 4a). Its map is
 *   the renderer's own, bound in group 0. Where its texels would be coarse, it is split into four maps, one for each part
 *   of the view's depth (lights/sun_maps.h);
 * - `local_shadows`, with the picture and a point light that casts (stage 4b, passes/local_shadows.cc): each such
 *   light's cube, fitted to the casters (lights/cube_shadow.h), 6 faces of `depth32float` in the renderer's own cube
 *   array, bound in group 0;
 * - `prepass`, when one of its outputs is asked for or AO is on: one sample, with its own reversed `depth32float`,
 *   into linear view depth (`r32float`), world normals (`rgba16float`) and object ids (`r32uint`, 0 the background);
 * - `ao` and `ao_blur`, when AO is on (stage 3a, passes/ao.cc): GTAO at half size from the prepass's depth and
 *   normals, then a blur that keeps edges, into the renderer's own `rg32float` AO texture, bound in group 0;
 * - `main`, with the picture: the fixed material or a material's own program (C4: Slang from the world's shaders,
 *   found by its text, programs.cc), a sun shadowed by 3×3 filtered taps of the map, point lights and the
 *   environment by the split sum (ibl.h's cubes and harmonics), darkened by AO when it is on, into `rgba16float`
 *   radiance with reversed `depth32float`, 4 samples a pixel by default, resolved; then the background, the
 *   environment where nothing was drawn. The fragment shader runs once a pixel, at its centre;
 * - `prepass_faces` in the prepass's place when lines, face numbers or copies are drawn (stage 3b): the same, with
 *   each pixel's face number plus 1 (`r32uint`) from a third vertex buffer, which copy of a list it is (`r32uint`,
 *   FrameOutputs::copy) and the normal of its triangle (`r32uint`, packed); its depths, normals and ids are the same
 *   bytes;
 * - `average`, in an accumulated frame (stage 5, passes/average.cc): the running sum of the samples' radiance. With a
 *   light that casts a soft shadow (stage 6c, shaders/soft.slang) `main` draws four targets, `average` and
 *   `average_ratio` sum them, and `combine` makes one radiance of the sums; `sun_shadow` and `local_shadows` then
 *   run in every sample, for a sun with an angle and for lights with a size, each from another point of the light;
 * - `environment_shadow`, in an accumulated frame with FrameSettings::environmentShadows (stage 7, passes/shadow.cc):
 *   in every sample the casters along another direction into the environment (lights/environment_points.h), into a map
 *   of the renderer's own. `main` takes the light found blocked from the environment's diffuse light, and `combine`
 *   makes the mean;
 * - `lines`, with outlines or cavity (stage 3b, passes/lines.cc): a factor (`r16float`) from the prepass's outputs;
 * - `tone_map`: exposure and a tone map (ACES fitted, Reinhard for tests, or plain: clipped) into tone-mapped floats,
 *   and sRGB `rgba8unorm`, times the lines' factor when they ran;
 * - `sharpen`, with sharpening (stage 3b): the tone map's sRGB picture (`display_soft`) sharpened into `display`.
 * The outputs asked for are read back.
 *
 * A frame without the picture (FrameSettings::picture false) syncs the cache and may run the prepass, but compiles
 * no program and makes no environment: group 0 binds 1×1 stand-ins until the first picture.
 *
 * Every material program, the fixed one too, has three versions (ProgramVersion), and a frame draws with the least
 * that does: the sized one when a light has a size or a cone (stage 6b), else the full one when AO is on or a point
 * light casts shadows, else the plain one. The version is a specialization constant, set when a pipeline is made, so
 * one module serves all. A pipeline is found by its ProgramKey (pipelineFor) and made
 * when a frame first needs it.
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
#include "forgedcc/render/bounced_light.h"
#include "forgedcc/render/cache.h"
#include "forgedcc/render/ibl.h"
#include "forgedcc/render/image_textures.h"
#include "forgedcc/render/frame_settings.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/lights/cube_shadow.h"
#include "forgedcc/render/lights/environment_points.h"
#include "forgedcc/render/lights/light_points.h"
#include "forgedcc/render/lights/samples.h"
#include "forgedcc/render/lights/sun_maps.h"
#include "forgedcc/render/pipeline/pass.h"
#include "forgedcc/render/pipeline/records.h"
#include "forgedcc/render/pipeline/targets.h"
#include "forgedcc/render/shadow.h"
#include "forgedcc/render/view.h"
#include "forgedcc/render/world.h"

namespace forgedcc::render {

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

  /** Draws @p world, with @p cache holding its GPU copies, and reads the outputs back. A frame that fails after the
   * cache's sync began clears the cache, so the next one uploads everything again. */
  coredcc::Status render(RenderCache &cache, const RenderWorld &world, const FrameSettings &settings,
                         FrameOutputs *out);

  ProgramStats programStats() const;
  const gpu::ShaderCompiler &compiler() const
  {
    return compiler_;
  }
  /** Image Texture nodes' textures, kept for the process; a host calls beginCall() once a call to render. */
  ImageTextures &imageTextures()
  {
    return images_;
  }
  /** The version of the programs the last frame drew with, for tests. */
  ProgramVersion version() const
  {
    return version_;
  }
  /** The target pool's textures, for tests. */
  pipeline::PoolStats poolStats() const
  {
    return pool_.stats();
  }

  /** The frame's passes and targets, in order (passes/frame.cc). No GPU is needed for them. */
  static litestl::util::Vector<pipeline::PassDesc> framePasses();
  static litestl::util::Vector<pipeline::TargetDesc> frameTargets();
  /** The targets an OutputSet can read back, by name ("tone_mapped", "display", "depth" and so on), in a frame of
   * @p accumulate samples. */
  static litestl::util::Vector<const char *> outputNames(const OutputSet &outputs, uint32_t accumulate = 1);
  /** The running sum of "radiance", "factor", "formula", "shadowed" or "unshadowed" that sample @p sample writes (passes/average.cc; stage 5). */
  static const char *sumTarget(const char *name, uint32_t sample);
  /** The target the tone map reads in a frame of @p accumulate samples (passes/tone_map.cc), once the frame's lights
   * have settled whether it has soft shadows. */
  const char *toneMapSource(uint32_t accumulate) const;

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
  /** The main pass's pipeline with @p fragment's `mainFragment`, or `separateFragment` for 4 targets, for @p key's samples and version. */
  int addMainPipeline(WGPUShaderModule fragment, const ProgramKey &key, uint32_t uvSets);
  /** The main pass's pipeline for @p key, made if there is none yet; -1 when its program has no module. */
  int pipelineFor(const ProgramKey &key);
  coredcc::Status pipelinesReady(double seconds);
  /** A depth texture @p size texels square in @p map and @p view, unless it has that size, @p have, already. */
  coredcc::Status makeShadowMap(const char *label, uint32_t size, WGPUTexture *map, WGPUTextureView *view,
                                uint32_t *have);
  /** The samples' submits, the copies of the outputs and their readbacks (stage 5). */
  coredcc::Status submitSamples(pipeline::FrameContext &context, const FrameSettings &settings, bool sunShadow);
  /** The samples' view records and the sun's matrices (passes/samples.cc). */
  coredcc::Status writeSamples(const RenderWorld &world, const FitBoxes &boxes, const ViewMatrices &v,
                               const GpuView &view, const ShadowView &shadow, const FrameSettings &settings,
                               FrameOutputs *out);
  static coredcc::Status checkAccumulate(const FrameSettings &settings);
  /** Group 0 for the camera's passes, with the current shadow map and cubes. */
  coredcc::Status makeViewGroups();
  /* The passes (passes/). */
  static void encodeShadow(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeEnvironmentShadow(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  /** The casters through record @p record, whose matrix is @p seen, into @p map, or into its quarter @p quarter. The
   * first pass into a map clears it. */
  void encodeSunMap(pipeline::FrameContext &c, WGPUCommandEncoder enc, const char *label, WGPUTextureView map,
                    uint32_t record, const Mat4d *seen, int quarter = -1, bool clears = true);
  static void encodePrepass(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodePrepassFaces(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeAnyPrepass(pipeline::FrameContext &c, WGPUCommandEncoder enc, bool faces);
  static void encodeMain(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeToneMap(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeBackFaces(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeAo(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeAoBlur(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeLines(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeSharpen(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  /* The running sums of an accumulated frame (passes/average.cc, stage 5): their layout, module and pipelines. */
  static void encodeAverage(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeAverageLines(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  /* Soft shadows' (stage 6c): two targets at once, and what makes one radiance of the sums. */
  static void encodeAverageRatio(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeTwoSums(pipeline::FrameContext &c, WGPUCommandEncoder enc, const char *first, const char *second);
  static void encodeCombine(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  coredcc::Status initCombine();
  void addCombinePipelines();
  /* Subsurface scattering (passes/scatter.cc): its layout, module, table and pipeline; whether a world has anything that
   * scatters; the view's fields, and a sample's; the pass scatter_light's pipelines by key, made when asked, and the one
   * a list draws with (-1: none); the two passes; and the warning when the distances are under half a pixel. */
  coredcc::Status initScatter();
  void addScatterPipelines();
  static bool worldScatters(const RenderWorld &world);
  static void storeScatter(GpuView *g, const ViewMatrices &v, uint32_t height, bool on, bool colorAfter,
                           uint32_t accumulate);
  static void storeScatterSample(GpuView *g, uint32_t number);
  ProgramKey scatterKey(uint32_t program, uint32_t samples) const;
  void requestScatter(uint32_t program, uint32_t samples);
  int scatterPipelineFor(uint32_t program, PassKind kind);
  static void encodeScatterLight(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeScatterBlur(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  litestl::util::string scatterTooSmall(const RenderWorld &world, const ViewMatrices &v, uint32_t height) const;
  static void encodeAnyAverage(pipeline::FrameContext &c, WGPUCommandEncoder enc, bool lines);
  coredcc::Status initAverage();
  void addAveragePipelines();
  /* Lines and sharpening (passes/lines.cc): their layouts, modules and stand-ins; their pipelines; their settings'
   * check; their uniform. */
  coredcc::Status initLines();
  /* The frame itself. @p synced is set once the cache's sync has begun: a failure from then on leaves it unusable. */
  coredcc::Status drawFrame(RenderCache &cache, const RenderWorld &world, const FrameSettings &settings,
                            FrameOutputs *out, bool *synced);
  /** The casters' layout, module, pipeline and the sun's matrix with its group (passes/shadow.cc, stage 4a). */
  coredcc::Status initCast();
  /* The point lights' cubes (passes/local_shadows.cc, stage 4b): their records, group and stand-in; the cube array,
   * grown to @p cubes cubes of @p size; the fits of a frame (FrameOutputs::cubes) and their faces' records. */
  coredcc::Status initCubes();
  coredcc::Status makeCubes(uint32_t size, uint32_t cubes);
  coredcc::Status fitCubes(const RenderWorld &world, RenderCache &cache, const ViewMatrices &v,
                           const FrameSettings &settings, FrameOutputs *out);
  static void encodeLocalShadows(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  void addCastPipelines();
  void addLinesPipelines();
  static coredcc::Status checkLines(const FrameSettings &settings);
  static GpuLines makeGpuLines(const FrameSettings &settings);
  /* AO (passes/ao.cc): its texture, grown to hold half of @p width by @p height; its view's fields; the warning. */
  coredcc::Status makeAoTexture(uint32_t width, uint32_t height);
  float aoRadius(const RenderWorld &world, const AoSettings &ao) const;
  static void storeAo(GpuView *view, const AoSettings &ao, float radius, uint32_t width, uint32_t height,
                      uint32_t textureWidth, uint32_t textureHeight);
  /** The sentence when AO is on but the environment is too weak to show it; "" otherwise. */
  litestl::util::string aoTooWeak(const RenderWorld &world) const;
  /** Executes the bundles of the lists in view of @p cull, encoding the stale ones; returns their objects. */
  uint32_t drawLists(WGPURenderPassEncoder pass, RenderCache &cache, PassKind kind, const ViewMatrices &cull,
                     FrameOutputs *out);
  WGPURenderBundle encodeBundle(RenderCache &cache, const RenderCache::DrawList &list, PassKind kind, int pipeline);
  /** The same for the groups of casters, into a map of @p kind (stage 4a): one left out only when its bounds are
   * wholly outside one side of @p cull's box. A cube face that sees only some of a group's members draws those
   * alone, without the bundle (docs/plans/2026-12-22-cube-shadow-speed.md). */
  void drawCasts(WGPURenderPassEncoder pass, RenderCache &cache, CastKind kind, const ViewMatrices &cull,
                 FrameOutputs *out);
  WGPURenderBundle encodeCastBundle(RenderCache &cache, const RenderCache::CastGroup &group, CastKind kind,
                                    int pipeline);
  /* Material programs (programs.cc). */
  /**
   * Each of @p world's shaders' program id, adding an entry for a text not seen before without compiling it, and
   * marking each as in this render (and this picture, when @p picture).
   */
  void programIds(const RenderWorld &world, bool picture, litestl::util::Vector<uint32_t> *ids);
  /** Compiles the world's programs not compiled yet, and their pipelines for @p samples and @p version: a picture
   * only. */
  void requestPrograms(const RenderWorld &world, uint32_t samples, ProgramVersion version, FrameOutputs *out);
  /** Releases the programs in neither the last kUnusedRenders renders nor, once compiled, as many pictures. */
  void agePrograms();
  /** The main pass's pipeline for @p program in this frame's version: its own when ready, else the fixed material's. */
  int mainPipelineFor(uint32_t program, PassKind kind);
  /** The pipeline made for @p key, or -1; makes none. */
  int findPipeline(const ProgramKey &key) const;
  /** @p key with the plain version when its program's code doesn't read the version. */
  ProgramKey keyFor(const ProgramKey &key) const;
  /* This frame's key for a program: with shadows from the environment, or bounced light, as the frame has them. */
  ProgramKey frameKey(uint32_t program, ProgramVersion version, uint32_t samples, uint32_t targets) const;
  /** Counts and reports the lists whose programs draw with the fixed material instead. */
  void checkPrograms(RenderCache &cache, uint32_t samples, FrameOutputs *out);

  gpu::Device &device_;
  gpu::ShaderCompiler compiler_;
  gpu::FixedLayout mainLayout_, postLayout_, postMarkedLayout_, lutLayout_, aoLayout_, aoBlurLayout_;
  gpu::PipelineSet pipelines_;
  gpu::ReadbackRing ring_;
  int prepassPipeline_ = -1, mainPipeline_ = -1, skyPipeline_ = -1, postPipeline_ = -1;
  int mainMsaaPipeline_ = -1, skyMsaaPipeline_ = -1, backFacePipeline_ = -1, postMarkedPipeline_ = -1;
  int prepassFacesPipeline_ = -1;
  int aoPipeline_ = -1, aoBlurPipeline_ = -1;
  int linesPipeline_ = -1, postLinesPipeline_ = -1, sharpenPipeline_ = -1;
  int scatterBlurPipeline_ = -1;
  gpu::FixedLayout scatterLayout_;
  WGPUShaderModule scatterModule_ = nullptr;
  pipeline::UniformRecord scatterTable_;
  /* This frame scatters (FrameInfo::scatter), and with the base color after the blur. */
  bool scatter_ = false, scatterTint_ = false;
  gpu::FixedLayout linesLayout_, postLinesLayout_, sharpenLayout_;
  /* Stage 5: [radiance, factor][sample 0, the others]. */
  gpu::FixedLayout averageLayout_;
  WGPUShaderModule averageModule_ = nullptr;
  int averagePipelines_[2][2] = {{-1, -1}, {-1, -1}};
  /* Stage 6c (passes/combine.cc): two targets at once, [sample 0, the others]; and `combine`. */
  gpu::FixedLayout averageTwoLayout_, combineLayout_;
  WGPUShaderModule averageTwoModule_ = nullptr, combineModule_ = nullptr;
  int averageTwoPipelines_[2] = {-1, -1}, combinePipeline_ = -1, skySeparatePipeline_ = -1;
  /* The casters (stage 4a): group 0 the map's matrix, group 1 the cache's object group, made with mainLayout_'s
   * group 2, which is equal to it. */
  gpu::FixedLayout castLayout_;
  WGPUShaderModule castModule_ = nullptr;
  int sunCastPipeline_ = -1;
  pipeline::UniformRecords sunCasts_;
  WGPUBindGroup sunCastGroup_ = nullptr;
  /* This frame's sun's views: one, or one a sample when the sun has an angle (stage 6c). Each has a record in sunCasts_,
   * or with a split map one a quarter. The slices of the view that the quarters are for serve all samples. */
  litestl::util::Vector<ShadowView> sunViews_;
  SunSlices sunSlices_;
  /*
   * The point lights' cubes (stage 4b): a record a face, 6 a light; the cube array, which grows and doesn't shrink,
   * with a view a face for drawing; a 1×1 cube bound before it is made.
   */
  int cubeCastPipeline_ = -1;
  pipeline::UniformRecords cubeCasts_;
  WGPUBindGroup cubeCastGroup_ = nullptr;
  WGPUTexture cubes_ = nullptr, noCube_ = nullptr;
  WGPUTextureView cubesView_ = nullptr, noCubeView_ = nullptr;
  litestl::util::Vector<WGPUTextureView> cubeFaceViews_;
  uint32_t cubeSize_ = 0, cubeCapacity_ = 0;
  /* A cube to draw: its light's place in the list, its place in the cube array, and its fit at the light's point. */
  struct CubeDraw {
    int light = 0;
    uint32_t cube = 0;
    CubeShadow shadow;
    LightPlace place;
  };
  /* This frame's: sample 0 draws every casting light's, castCubes_ of them, and each later sample the softCubes_ of
   * the lights with a size (stage 6c), which follow sample by sample. Draw k's faces are records 6 k to 6 k + 5. */
  litestl::util::Vector<CubeDraw> cubeDraws_;
  uint32_t castCubes_ = 0, softCubes_ = 0;
  uint32_t firstCubeOf(uint32_t sample) const
  {
    return sample == 0 ? 0 : castCubes_ + (sample - 1) * softCubes_;
  }
  std::span<const CubeDraw> cubesOf(uint32_t sample) const
  {
    const uint32_t from = firstCubeOf(sample);
    return std::span<const CubeDraw>(cubeDraws_.data() + from, sample == 0 ? castCubes_ : softCubes_);
  }
  WGPUShaderModule linesModule_ = nullptr, postLinesModule_ = nullptr, sharpenModule_ = nullptr;
  pipeline::UniformRecord lines_;
  /* 1×1 stand-ins: no back faces marked, for the tone map with lines; no copies, for the scattering blur
   * without them. */
  WGPUTexture noMask_ = nullptr, noFace_ = nullptr;
  WGPUTextureView noMaskView_ = nullptr, noFaceView_ = nullptr;
  /*
   * Material programs, found by their source, from 1 (0 is the fixed material's). One not compiled yet has no
   * module and no error; one that failed keeps its error and no module, so it isn't compiled again. `versioned`:
   * its code reads the version; one that doesn't draws every version with the plain pipeline.
   */
  struct Program {
    uint32_t id = 0;
    uint64_t hash = 0;
    litestl::util::string source;
    uint32_t uvSets = 0; /* how many it reads */
    WGPUShaderModule module = nullptr;
    litestl::util::string error;
    bool compiled = false, versioned = false;
    bool scatters = false; /* RenderShader::scatters: it has the pass scatter_light's entry points */
    uint64_t lastRender = 0, lastPicture = 0;
  };
  void releaseProgram(Program &p);
  litestl::util::Vector<Program> programs_;
  /* The main pass's pipelines by key, the fixed material's too; and the version this frame draws with. */
  struct KeyedPipeline {
    ProgramKey key;
    int pipeline = -1;
  };
  litestl::util::Vector<KeyedPipeline> keyed_;
  ProgramVersion version_ = ProgramVersion::Plain;
  /* The main pass's color targets in this frame: 1, or 4 with soft shadows (stage 6c). */
  uint32_t mainTargets_ = 1;
  uint32_t nextProgram_ = 1;
  uint64_t renders_ = 0, pictures_ = 0;
  uint32_t sessionModules_ = 0, sessions_ = 0, modulesMade_ = 0;
  /* Bumped whenever the view's bind groups are made again: bundles bind them. */
  uint64_t viewGeneration_ = 0;
  /* The view's record a sample (stage 5), copied into its small buffer before each sample's passes. */
  pipeline::UniformRecords view_;
  pipeline::UniformRecord post_;
  EnvironmentLighting environment_;
  ImageTextures images_;
  WGPUShaderModule meshModule_ = nullptr, postModule_ = nullptr, postMarkedModule_ = nullptr, iblModule_ = nullptr;
  WGPUShaderModule aoModule_ = nullptr, aoBlurModule_ = nullptr;
  WGPUTexture lut_ = nullptr;
  WGPUTextureView lutView_ = nullptr;
  /* The area lights' table (lights/area_table.h). */
  WGPUTexture areaTable_ = nullptr;
  WGPUTextureView areaTableView_ = nullptr;
  WGPUSampler linearClamp_ = nullptr, shadowSampler_ = nullptr;
  /* The shadow map, made by the first frame with the picture, and a 1×1 depth texture bound in its place before
   * that and by the shadow pass (a pass can't sample the texture it draws into). */
  uint32_t shadowMapSize_ = 0;
  WGPUTexture shadowMap_ = nullptr, noShadow_ = nullptr;
  WGPUTextureView shadowMapView_ = nullptr, noShadowView_ = nullptr;
  /* Stage 7, in a frame with shadows from the environment: its map; its directions, of environment_'s build number
   * environmentPointsOf_; the samples' matrices, whose records in sunCasts_ start at environmentCasts_. */
  bool environmentShadows_ = false;
  WGPUTexture environmentMap_ = nullptr;
  WGPUTextureView environmentMapView_ = nullptr;
  uint32_t environmentMapSize_ = 0, environmentPointsOf_ = 0, environmentCasts_ = 1;
  EnvironmentPoints environmentPoints_;
  litestl::util::Vector<Mat4d> environmentViews_;
  /* Bounced light's textures, and whether this frame reads them. */
  BouncedLight bounced_;
  bool gathered_ = false;
  /* AO's texture, which grows and doesn't shrink, and a 1×1 stand-in bound until it is made; the size in use. */
  WGPUTexture aoTexture_ = nullptr, noAo_ = nullptr;
  WGPUTextureView aoView_ = nullptr, noAoView_ = nullptr;
  uint32_t aoTextureWidth_ = 0, aoTextureHeight_ = 0, aoWidth_ = 0, aoHeight_ = 0;
  /* Group 0 for the camera's passes; remade when the map, the cubes or AO's texture change. The shadow pass has its
   * own layout (sunCastGroup_), so it doesn't use it. */
  WGPUBindGroup viewGroup_ = nullptr;
  bool viewGroupsStale_ = true;
  /* The frame's passes and targets, checked at init, and each target's texture usage. */
  litestl::util::Vector<pipeline::PassDesc> passes_;
  litestl::util::Vector<pipeline::TargetDesc> targets_;
  litestl::util::Vector<WGPUTextureUsage> usages_;
  pipeline::TargetPool pool_;
};

} // namespace forgedcc::render
