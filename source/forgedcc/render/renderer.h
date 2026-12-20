#pragma once

/** \file
 * The offscreen renderer (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "The shape", 3, and "The
 * frame"): it draws a RenderWorld into targets and reads them back.
 *
 * The frame is a list of passes (pipeline/pass.h; the list is framePasses(), in passes/frame.cc). Each frame plans
 * which of them run (pipeline/plan.h): those that make an output asked for, or what a later running pass uses.
 * The pool (pipeline/targets.h) gives their targets textures, shared between targets whose lives don't overlap.
 * The passes so far (docs/plans/2026-12-17-renderer-pipeline-implementation.md, stage 1):
 * - `sun_shadow`, when the sun is shadowed and something in view can receive: the cache's groups of casters from the
 *   sun (shadow.h's fit) into `depth32float`, reversed, with a depth bias, through cast.slang (stage 4a). Its map is
 *   the renderer's own, bound in group 0;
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
 * - `prepass_faces` in the prepass's place when face numbers are drawn (stage 3b): the same, with each pixel's face
 *   number plus 1 (`r32uint`) from a third vertex buffer; its depths, normals and ids are the same bytes;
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
#include "forgedcc/render/cache.h"
#include "forgedcc/render/ibl.h"
#include "forgedcc/render/gpu_data.h"
#include "forgedcc/render/lights/cube_shadow.h"
#include "forgedcc/render/lights/environment_points.h"
#include "forgedcc/render/lights/light_points.h"
#include "forgedcc/render/lights/samples.h"
#include "forgedcc/render/pipeline/pass.h"
#include "forgedcc/render/pipeline/records.h"
#include "forgedcc/render/pipeline/targets.h"
#include "forgedcc/render/shadow.h"
#include "forgedcc/render/view.h"
#include "forgedcc/render/world.h"

namespace forgedcc::render {

/** ACES is Stephen Hill's fit of the RRT and ODT (with its sRGB matrices); Reinhard is x / (1 + x) per channel;
 * Plain is the exposed radiance clipped to 1 (stage 3b), so a color comes back as given. */
enum class ToneMap : int32_t { Reinhard, Aces, Plain };

/** Which outputs a frame reads back. */
struct OutputSet {
  bool display = true;
  bool toneMapped = true;
  bool depth = false;
  bool normal = false;
  bool id = false;
  /** `r8uint`: 1 where a back face is the nearest surface; needs FrameSettings::backFaces. */
  bool backMask = false;
  /** `rg32float` at half size (rounded up): AO in red, the linear depth it belongs to in green; needs ao.on. */
  bool ao = false;
  /** `r32uint`: each pixel's face number plus 1, 0 for none or the background (stage 3b). */
  bool face = false;
  /** `r16float`: what the pass `lines` multiplies the picture by (stage 3b); needs outline.on or cavity.on. */
  bool factor = false;
  /** `depth32float`: the sun's shadow map, shadowMapSize texels square, when the frame drew one (stage 4a; for the
   * tests and forgedcc_render_dump). */
  bool sunMap = false;
  /** `rgba16float`: the main pass's radiance before the tone map; sample 0's when accumulating (stage 5). With soft
   * shadows this and radianceSum hold only the pass's first target, shaders/soft.slang's `color`; see radianceMean. */
  bool radiance = false;
  /** `rgba32float`: the sum of the samples' radiance, to divide by the samples; needs accumulate above 1 (stage 5). */
  bool radianceSum = false;
  /** `rgba16float`: the radiance the tone map reads in an accumulated frame with soft shadows, which it needs
   * (stage 6c): a light with a size that casts. */
  bool radianceMean = false;
  /** The radiance the tone map reads, whichever of those it is in this frame (stage 6d): FrameOutputs::hdr. */
  bool hdr = false;
};

/** Ambient occlusion (stage 3a of docs/plans/2026-12-17-renderer-pipeline-implementation.md). */
struct AoSettings {
  bool on = false;
  /** How far it looks, in scene units; 0 is 5% of the diagonal of the drawn objects' bounds. */
  float radius = 0.0f;
  /** From 0 (none) to 1. */
  float strength = 1.0f;
};

/** Outlines (stage 3b): lines where the object, the face or the depth changes; passes/lines.cc says how. */
struct OutlineSettings {
  bool on = false;
  /** From 0 to 1: 1 is black. */
  float strength = 0.85f;
  /** In pixels at a picture height of 512, scaled with the height; from 0.25 to 8. */
  float width = 1.0f;
  /** In radians, from 0 to π/2: between faces that meet at less, the line fades, and is gone at half of it. */
  float smoothAngle = 0.35f;
};

/** Cavity (stage 3b): convex edges lightened and concave ones darkened, from the change of normal. */
struct CavitySettings {
  bool on = false;
  /** From 0 to 1: how much convex and concave edges are lightened and darkened. */
  float ridge = 0.5f;
  float valley = 0.7f;
  /** In pixels at a picture height of 512, scaled with the height; from 0.25 to 8. */
  float width = 1.0f;
};

/** Sharpening of the display picture (stage 3b): 5 taps, kept within the range of those taps. */
struct SharpenSettings {
  bool on = false;
  /** From 0 to 1. */
  float strength = 0.5f;
};

struct FrameSettings {
  uint32_t width = 512;
  uint32_t height = 512;
  /** Multiplies the radiance before the tone map. */
  float exposure = 1.0f;
  ToneMap toneMap = ToneMap::Aces;
  /** Samples a pixel in the main pass: 1 or 4. The prepass always has one (`r32uint` can't be multisampled). With
   * accumulate above 1 the main pass has one, whatever this says. */
  uint32_t samples = 4;
  /**
   * Samples averaged into the picture (stage 5): from 1 to kMaxAccumulate (lights/samples.h). Each moves the picture
   * by less than a pixel and turns AO's directions, and the average of their radiance, and of the lines' factor, is
   * tone-mapped. It replaces `samples`. Ids, depth, normals and the other data outputs are sample 0's, the same for
   * any value. 1 is the ordinary frame.
   */
  uint32_t accumulate = 1;
  /** The number of the first sample drawn: tests draw one sample alone with accumulate 1 and this. */
  uint32_t firstSample = 0;
  /** How long to wait for pipelines still being made: a still image must be complete. */
  double pipelineWaitSeconds = 30.0;
  /** The sun's shadow map is this many texels square. */
  uint32_t shadowMapSize = 2048;
  /** A point light's shadow cube has faces this many texels square: from 128 to 2048 (stage 4b). */
  uint32_t pointShadowSize = 512;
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
  /** AO darkens the environment's light (never the sun's, a point light's or emission). */
  AoSettings ao;
  /**
   * Shadows from the environment (stage 7), with accumulate above 1: the objects' shadow maps along the samples'
   * directions darken its diffuse light in AO's place, and AO still darkens its highlights. A single frame ignores it.
   */
  bool environmentShadows = false;
  /** Their map is this many texels square, as the sun's (B11: at 1024 light leaks under walls on a wide floor). */
  uint32_t environmentShadowSize = 2048;
  /** Stage 3b: outlines draw face numbers, so `prepass_faces` runs in the prepass's place. */
  OutlineSettings outline;
  CavitySettings cavity;
  SharpenSettings sharpen;
  /**
   * The background isn't drawn (stage 6d): toneMapped and display then have straight alpha, the share of the pixel
   * that surfaces cover, and color 0 where it is under half of 1/255. An environment's picture is hidden, and its
   * light stays. The radiance outputs hold the surfaces' light times that share.
   */
  bool transparent = false;
  OutputSet outputs;
};

/** A material program's versions, each with the code of those before it: AO and point lights' shadows in the full one,
 * lights with a size or a cone in the sized one. mesh_interface.slang has the same numbers. */
enum class ProgramVersion : uint32_t { Plain = 0, Full = 1, Sized = 2 };

/** What a main pass's pipeline is made for: a program (0 the fixed material), its version, samples and targets, and
 * whether the environment casts shadows (stage 7). */
struct ProgramKey {
  uint32_t program = 0;
  ProgramVersion version = ProgramVersion::Plain;
  uint32_t samples = 1;
  uint32_t targets = 1;
  bool environment = false;
  bool operator==(const ProgramKey &) const = default;
};

/** Values fixed when a renderer is made, which tests and experiments may change before init(). */
struct RendererTuning {
  /** The back-face pass's depth bias, away from the camera (reversed depth, so negative), and its slope part. */
  int32_t backFaceDepthBias = -4;
  float backFaceSlopeBias = -1.0f;
  /** The point lights' cube faces' depth bias and its slope part (stage 4b; reversed depth, so negative). The lookup
   * moves the point along its normal; B7 found that light under about 9° above a surface still shadowed it, so the
   * plan's fallback, a slope bias, is on. */
  int32_t cubeDepthBias = 0;
  float cubeSlopeBias = -1.5f;
  /** False gives every point light a plain cube, as one among the casters has: for tests of the fit (stage 6c). */
  bool fitCubes = true;
  /** An accumulated call that takes longer than this carries a warning (stage 5; provisional). */
  double slowCallSeconds = 10.0;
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
  /** The prepass's, the main pass's and the shadow maps' bundles. */
  uint32_t bundlesEncoded = 0;
  /** The cache's groups of casters (stage 4a); the casters drawn times the maps and cube faces that drew them; the
   * maps, the sun's and each point light's cube (stage 4b). */
  uint32_t castGroups = 0;
  uint32_t castersDrawn = 0;
  uint32_t shadowMaps = 0;
  /** Point lights that cast shadows: each has a cube. */
  uint32_t shadowedLights = 0;
  /** Material programs drawn with the fixed material instead: not made yet, or failed. */
  uint32_t programsPending = 0;
  uint32_t programsFailed = 0;
  /**
   * Material program versions made this frame (C4 §6): a program compiled from Slang, or one drawn with a version it
   * hadn't been before. And the time it took, with their pipelines.
   */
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
  /** `rg32float`: AO and its depth at half size, when asked for. */
  gpu::Readback ao;
  /** `r32uint`: the face number plus 1, when asked for. */
  gpu::Readback face;
  /** `r16float`: the lines' factor, when asked for. */
  gpu::Readback factor;
  /** `depth32float`: the sun's shadow map, when asked for and drawn. */
  gpu::Readback sunMap;
  /** `rgba16float`: the radiance, sample 0's when accumulating; and `rgba32float`, the sum of the samples' (stage 5). */
  gpu::Readback radiance;
  gpu::Readback radianceSum;
  /** `rgba16float`: the samples' mean with soft shadows, when asked for (stage 6c). */
  gpu::Readback radianceMean;
  /** `rgba16float`, or `rgba32float` for a sum: times hdrScale, the mean radiance that the tone map reads, before
   * FrameSettings::exposure, the lines and the sharpening; when asked for (stage 6d). */
  gpu::Readback hdr;
  float hdrScale = 1.0f;
  /** Every object drawn, in the world's order. */
  litestl::util::Vector<IdEntry> ids;
  /** The sun's shadow view; not valid when no shadow was drawn. */
  ShadowView shadow;
  /** Each drawn point light's cube, in the world's order; not valid for a light that cast no shadow (stage 4b). With
   * soft shadows, sample 0's. */
  litestl::util::Vector<CubeShadow> cubes;
  /** The names of the passes that ran, in order. */
  litestl::util::Vector<const char *> passes;
  FrameCounts counts;
  /** What the frame drew otherwise than asked, one sentence each: a program that failed, say. */
  litestl::util::Vector<litestl::util::string> problems;
  /** The AO radius used, in scene units; 0 with AO off. */
  float aoRadius = 0.0f;
  /** The samples averaged into the picture (FrameSettings::accumulate; stage 5). */
  uint32_t samples = 1;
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
  int addMainPipeline(WGPUShaderModule fragment, const ProgramKey &key);
  /** The main pass's pipeline for @p key, made if there is none yet; -1 when its program has no module. */
  int pipelineFor(const ProgramKey &key);
  coredcc::Status pipelinesReady(double seconds);
  /** A depth texture @p size texels square in @p map and @p view, unless it has that size, @p have, already. */
  coredcc::Status makeShadowMap(const char *label, uint32_t size, WGPUTexture *map, WGPUTextureView *view,
                                uint32_t *have);
  /** The samples' submits, the copies of the outputs and their readbacks (stage 5). */
  coredcc::Status submitSamples(pipeline::FrameContext &context, const FrameSettings &settings, bool sunShadow);
  /** The samples' view records and the sun's matrices (passes/samples.cc). */
  coredcc::Status writeSamples(const RenderWorld &world, const ViewMatrices &v, const GpuView &view,
                               const ShadowView &shadow, const FrameSettings &settings, FrameOutputs *out);
  static coredcc::Status checkAccumulate(const FrameSettings &settings);
  /** Group 0 for the camera's passes, with the current shadow map and cubes. */
  coredcc::Status makeViewGroups();
  /* The passes (passes/). */
  static void encodeShadow(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  static void encodeEnvironmentShadow(pipeline::FrameContext &c, WGPUCommandEncoder enc);
  void encodeSunMap(pipeline::FrameContext &c, WGPUCommandEncoder enc, const char *label, WGPUTextureView map,
                    uint32_t record, const Mat4d *seen);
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
  static void encodeAnyAverage(pipeline::FrameContext &c, WGPUCommandEncoder enc, bool lines);
  coredcc::Status initAverage();
  void addAveragePipelines();
  /* Lines and sharpening (passes/lines.cc): their layouts, modules and stand-ins; their pipelines; their settings'
   * check; their uniform. */
  coredcc::Status initLines();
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
   * wholly outside one side of @p cull's box. */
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
  /* This frame's sun's matrices: one, or one a sample when the sun has an angle (stage 6c). */
  litestl::util::Vector<Mat4d> sunViews_;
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
  /* 1×1 stand-ins: no back faces marked, for the tone map with lines; no face numbers, for lines without them. */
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
    WGPUShaderModule module = nullptr;
    litestl::util::string error;
    bool compiled = false, versioned = false;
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
