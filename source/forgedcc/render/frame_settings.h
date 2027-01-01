#pragma once

/** \file
 * What a frame is asked for and what it gives back: the settings of one frame of the renderer (renderer.h), its outputs
 * and counts, and the key of a material's pipeline.
 */

#include "forgedcc/gpu/readback.h"
#include "forgedcc/render/lights/cube_shadow.h"
#include "forgedcc/render/lights/samples.h"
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
  /** `r32uint`: which copy of a list each pixel shows; nothing is read in a scene without copies. */
  bool copy = false;
  /** `r16float`: what the pass `lines` multiplies the picture by (stage 3b); needs outline.on or cavity.on. */
  bool factor = false;
  /** `depth32float`: the sun's shadow map, shadowMapSize texels square, when the frame drew one; its quarters are maps of
   * their own when FrameOutputs::shadow is split (stage 4a; for the tests and forgedcc_render_dump). */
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

/** Ambient occlusion (docs/renderer/frame.md). */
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

/** Subsurface scattering (docs/plans/2026-12-21-subsurface-scattering.md): materials whose Subsurface is above 0
 * spread their diffuse light under the surface, by a blur of the picture along the surface. */
struct ScatterSettings {
  bool on = false;
  /** Multiply by the base color after the blur, so texture stays sharp; else the color is blurred with the light. */
  bool colorAfter = true;
};

/** Bounced light (docs/renderer/bounced-light.md): the light that arrives from the environment, from glowing surfaces and
 * from every surface that light reflects off, gathered on the CPU, in place of the environment's diffuse light. */
struct BouncedLightSettings {
  bool on = false;
  /** From each point over its hemisphere: from 4 to 256. More are exacter and take longer. */
  int rays = 32;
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
  /** Whether that map is split into four, each for a part of the view's depth (lights/sun_maps.h). Auto splits it where
   * its texels are coarse. A frame without the picture draws no map and ignores this. */
  SunShadowSplit sunShadowSplit = SunShadowSplit::Auto;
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
  /** AO darkens the environment's light (never the sun's, a point light's or emission). With bouncedLight only its
   * highlights. */
  AoSettings ao;
  /** It has the environment's shadows in it, so environmentShadows then draws no maps. */
  BouncedLightSettings bouncedLight;
  /**
   * Shadows from the environment (stage 7), with accumulate above 1: the objects' shadow maps along the samples'
   * directions darken its diffuse light in AO's place, and AO still darkens its highlights. A single frame ignores it.
   */
  bool environmentShadows = false;
  /** Their map is this many texels square, as the sun's (B11: at 1024 light leaks under walls on a wide floor). */
  uint32_t environmentShadowSize = 2048;
  /** Stage 3b: with outlines or cavity, `prepass_faces` runs in the prepass's place. */
  OutlineSettings outline;
  CavitySettings cavity;
  SharpenSettings sharpen;
  ScatterSettings scatter;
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
 * whether the environment casts shadows (stage 7). With `scatter`, the pass scatter_light's: `targets` 4 is then the
 * entry point for soft shadows, and `tint` adds the base color's target. */
struct ProgramKey {
  uint32_t program = 0;
  ProgramVersion version = ProgramVersion::Plain;
  uint32_t samples = 1;
  uint32_t targets = 1;
  bool environment = false;
  bool scatter = false;
  bool tint = false;
  /** Reads bounced light. */
  bool gathered = false;
  bool operator==(const ProgramKey &) const = default;
};

/** Values fixed when a renderer is made, which tests and experiments may change before init(). */
struct RendererTuning {
  /** The back-face pass's depth bias, away from the camera (reversed depth, so negative), and its slope part. */
  int32_t backFaceDepthBias = -4;
  float backFaceSlopeBias = -1.0f;
  /** The point lights' cube faces' depth bias and its slope part (stage 4b; reversed depth, so negative). The lookup
   * moves the point along its normal. Experiment B7 found that a surface still shadowed itself under light less than
   * about 9° above it, so the renderer also applies the plan's fallback, a slope bias. */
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
  /** Objects in the lists the main pass drew, each once, however many materials it has. */
  uint32_t objectsDrawn = 0;
  /** Slots of the object buffer: one for each object that changed, or for each part of one with several materials. */
  uint32_t objectsWritten = 0;
  /** Copies whose transforms were written: all of them when any list of copies changed, else none. */
  uint32_t copiesWritten = 0;
  uint32_t meshesUploaded = 0;
  /** Image Texture nodes' images made into textures (image_textures.h). */
  uint32_t imagesUploaded = 0;
  /** Into mesh, object and uniform buffers. */
  uint64_t bytesUploaded = 0;
  /** Buffers the cache made: the meshes' pages, the objects, the copies' transforms and the material values. */
  uint32_t buffersCreated = 0;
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
  /** Objects the pass scatter_light drew: 0 with scattering on means that no material drawn scatters. */
  uint32_t scatterObjects = 0;
  /** Gathering bounced light: its time and rays, 0 in a frame that had it already, and with it off. */
  double gatherMilliseconds = 0.0;
  uint64_t gatherRays = 0;
};

/** The renderer's material programs, for tests. */
struct ProgramStats {
  /** Programs kept, failed ones included. */
  uint32_t live = 0;
  /** Modules in the Slang session for generated programs, and the sessions made so far. */
  uint32_t sessionModules = 0;
  uint32_t sessions = 0;
};

/** Where the rows of a list of copies are among those of all lists of a frame (FrameOutputs::copy). */
struct CopyRows {
  /** RenderPlacements::id. */
  uint64_t list = 0;
  uint32_t first = 0;
  uint32_t count = 0;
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
  /** `r32uint`: 0 where no copy is seen, else 1 + the copy's row, counted through the lists in copyRows. Its place in
   * that list is RenderPlacements::places[row - first]. Empty in a scene without copies. */
  gpu::Readback copy;
  /** The lists drawn, by `first`: each has its rows after those of the one before. */
  litestl::util::Vector<CopyRows> copyRows;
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
  /** Whether the picture has bounced light. False with FrameSettings::bouncedLight on means the scene is too large. */
  bool bouncedLight = false;
  /** The samples averaged into the picture (FrameSettings::accumulate; stage 5). */
  uint32_t samples = 1;
};

} // namespace forgedcc::render
