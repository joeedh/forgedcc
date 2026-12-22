#pragma once

/** \file
 * A pass's description (docs/plans/2026-12-17-renderer-pipeline-implementation.md, stage 1): which targets it
 * uses and how, when it is on, and how it is encoded. The frame is a list of these; plan.h picks the ones that
 * run, and targets.h gives them textures.
 *
 * Names are strings, because kits will one day describe passes in the same way (the design's item 10).
 */

#include "coredcc/base/status.h"

#include "litestl/util/vector.h"

#include <webgpu/webgpu.h>

#include <cstdint>
#include <span>

namespace forgedcc::render {

class Renderer;
class RenderCache;
struct FrameOutputs;
struct ViewMatrices;

namespace pipeline {

class TargetPool;
struct FramePlan;

/** What a frame's plan depends on, from the settings and the scene. Each later stage adds its switches. */
struct FrameInfo {
  /** The picture is drawn: the main pass, the material programs and the environment. */
  bool picture = true;
  /** The sun's map is drawn: a picture, with the sun shadowed and something in view to receive it. */
  bool sunShadow = false;
  /** Point lights' cubes are drawn: a picture, with a light that casts shadows (stage 4b). */
  bool localShadows = false;
  /** Stage 6c, with accumulate above 1: the sun has an angle, so its map is drawn in each sample; and a light with a
   * size casts, so the main pass draws four targets and that light's cube is drawn in each sample. */
  bool sunTurns = false;
  bool softShadows = false;
  /** Stage 7, with accumulate above 1: each sample draws a map along a direction into the environment. */
  bool environmentShadows = false;
  /** The main pass's samples a pixel: 1 or 4. */
  uint32_t samples = 4;
  /** Back faces are marked: the pass `back_faces` runs, and the tone map paints its mask (stage 2b). */
  bool backFaces = false;
  /** AO is on: the passes `ao` and `ao_blur` run, and the main pass reads it (stage 3a). */
  bool ao = false;
  /** Face numbers are drawn: `prepass_faces` runs instead of `prepass` and makes `face` too (stage 3b). */
  bool faces = false;
  /** Outlines or cavity: the pass `lines` runs, and the tone map multiplies by its factor (stage 3b). */
  bool lines = false;
  /** The tone map makes `display_soft`, which the pass `sharpen` makes `display` from (stage 3b). */
  bool sharpen = false;
  /** Samples accumulated (stage 5): above 1, the passes `average` and `average_lines` run, and lives stretch. */
  uint32_t accumulate = 1;
  /** Scattering is on and something drawn scatters: `scatter_light` and `scatter_blur` run; with `scatterTint`, the
   * base color comes after the blur, in a target of its own. */
  bool scatter = false;
  bool scatterTint = false;
};

/**
 * How often a pass runs in an accumulated frame (stage 5): once, before or after the samples; in every sample; or in
 * sample 0 only. With one sample, every pass runs once, in the list's order.
 */
enum class PassRate { Once, PerSample, FirstSample };

/* Needs: can't run without it. Reads: uses it when it is there. Makes: first writer. Changes: reads and writes. */
enum class UseKind { Needs, Reads, Makes, Changes };

struct TargetDesc {
  const char *name;          /* "radiance", "ao" */
  WGPUTextureFormat format;
  int divisor = 1;           /* 2: half the picture's size, rounded up */
  bool multisampled = false; /* has the frame's samples, else 1 */
  bool pooled = true;        /* false: the renderer keeps it, and group 0 binds it */
  bool carries = false;      /* keeps its content from sample to sample, as a running sum (stage 5) */
};

struct PassUse {
  const char *target;
  UseKind kind;
  bool (*when)(const FrameInfo &) = nullptr; /* null: always */
  /** The pass's depth attachment, read only: not bound in a group, so a pass that draws bundles may use it. */
  bool attachment = false;
};

/** What an encode gets: the renderer, the cache, the views, and the frame's targets by name. */
struct FrameContext {
  Renderer &renderer;
  RenderCache &cache;
  const ViewMatrices &camera;
  const ViewMatrices &sun;
  FrameOutputs *out;
  const FramePlan &plan;
  std::span<const TargetDesc> targets;
  TargetPool &pool;
  uint32_t samples = 1;
  /** The running pass's position in the plan. */
  int position = 0;
  /** The samples accumulated, and the one being drawn, from 0 (stage 5). */
  uint32_t accumulate = 1;
  uint32_t sample = 0;
  /** FrameSettings::transparent (stage 6d): the main pass draws no background. */
  bool transparent = false;

  /** The texture view of the pooled target named @p name; null when this frame doesn't have it. */
  WGPUTextureView view(const char *name) const;
  /** Store when a later pass or an output uses @p name, else discard it at the end of this pass. */
  WGPUStoreOp store(const char *name) const;
};

struct PassDesc {
  const char *name;
  PassRate rate = PassRate::Once;
  /** When set, the rate in this frame, in place of `rate`. */
  PassRate (*rateIn)(const FrameInfo &) = nullptr;
  litestl::util::Vector<PassUse> uses;
  bool (*on)(const FrameInfo &) = nullptr; /* from the settings and the scene; null: always */
  void (*encode)(FrameContext &, WGPUCommandEncoder) = nullptr;
  /** Draws the cache's lists through render bundles, which hold group 0: so it may not read a pooled target. */
  bool bundles = false;
};

/**
 * The passes that run and their targets' lives. With accumulate above 1 (stage 5) the positions from `firstSample` to
 * `lastSample` repeat once a sample, so a life that crosses a sample's end covers all of them: a target that carries,
 * one used both in the samples and outside them, and one made in sample 0 only. An output made in the samples (that
 * doesn't carry) is copied at the end of sample 0 (`early`), so its life ends with the samples.
 */
struct FramePlan {
  litestl::util::Vector<int> passes; /* that run, in order */
  litestl::util::Vector<PassRate> rates; /* each one's, in this frame */
  /** The positions of the first and the last pass that isn't Once; -1 when every pass is. */
  int firstSample = -1, lastSample = -1;
  struct Life {
    int target, first, last; /* positions in `passes`; an output's last is passes.size() */
    /** Read but made by no pass that runs: a 1×1 texture of its format stands in. */
    bool standIn = false;
    /** An output copied at the end of sample 0, with accumulate above 1. */
    bool early = false;
  };
  litestl::util::Vector<Life> targets; /* that exist, with their first and last pass */

  /** The life of target @p target, or null. */
  const Life *life(int target) const
  {
    for (const Life &l : targets) {
      if (l.target == target) {
        return &l;
      }
    }
    return nullptr;
  }
};

/** A Vector as a span, for the functions here that take spans. */
template <typename T> std::span<const T> spanOf(const litestl::util::Vector<T> &v)
{
  return std::span<const T>(v.data(), v.size());
}

} // namespace pipeline
} // namespace forgedcc::render
