#pragma once

/** \file
 * Which passes run in a frame, and the lives of the targets they use (stage 1 of
 * docs/plans/2026-12-17-renderer-pipeline-implementation.md). No GPU: the tests run it alone.
 */

#include "forgedcc/render/pipeline/pass.h"

namespace forgedcc::render::pipeline {

/**
 * The plan of one frame. Uses whose `when` is false are dropped first; then the list is walked backwards, and a pass
 * runs if it is on and it makes or changes a target that an output or a later running pass uses.
 * - Fails, naming both, when a running pass needs or changes a target that no earlier running pass makes, and when
 *   two running passes make one target. An output that no running pass makes fails too.
 * - `Reads` of a target that nothing makes gives it a stand-in.
 * - Every target that a running pass makes exists. One that no later pass and no output uses is discarded at the end
 *   of its pass (FrameContext::store).
 */
coredcc::Result<FramePlan> planFrame(std::span<const PassDesc> passes, std::span<const TargetDesc> targets,
                                     const FrameInfo &info, std::span<const char *const> outputs);

/**
 * What doesn't depend on the frame, checked once at startup. Refuses:
 * - a use of a target that isn't described;
 * - two makers of one target when neither use has a `when`;
 * - a use before the target is made, and a need or change of a target that no pass makes;
 * - a pass other than `prepass` that makes or changes `depth`, `normal`, `id` or `face`;
 * - a pass that draws through bundles and reads a pooled target (bundles hold group 0, which can't change with the
 *   pool's textures).
 */
coredcc::Status checkPasses(std::span<const PassDesc> passes, std::span<const TargetDesc> targets);

/** The index of the target named @p name, or -1. */
int targetIndex(std::span<const TargetDesc> targets, const char *name);

/**
 * Each target's texture usage, the same in every frame so that textures can be reused: attachment; texture binding
 * when a pass needs or reads it; copy source when it is one of @p outputs. Pooled targets of one format and sample
 * count then get the union of their usages, so that the pool can give them one texture.
 */
litestl::util::Vector<WGPUTextureUsage> targetUsages(std::span<const PassDesc> passes,
                                                    std::span<const TargetDesc> targets,
                                                    std::span<const char *const> outputs);

} // namespace forgedcc::render::pipeline
