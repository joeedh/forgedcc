#pragma once

/** \file
 * Slang to WGSL through Slang's API (S2, docs/plans/2026-12-01-s2-slang-wgsl-dawn.md).
 *
 * One global session for the process's life; sessions hold loaded modules, so a module that
 * many programs import (a node library) is parsed once per session. Call gpu::loadLibraries()
 * first: `slang-compiler.dll` is delay-loaded.
 *
 * A compiled program carries its bindings, from Slang's reflection, so that bind group layouts
 * are never written by hand (gpu/layouts.h). The rules, found by S2's pressure test:
 * - a parameter block's group is its sub-element register space;
 * - a field's binding is its own offset, which already counts the block's uniform buffer at
 *   binding 0 (the pressure test read it as one too low; the probe's check against the WGSL
 *   text says otherwise for Slang 2026.23);
 * - Slang drops resources no entry point uses from the WGSL; their bindings stay in the
 *   reflection, with no stage;
 * - whether a texture filters isn't in the reflection: float textures are filterable, depth
 *   textures are `depth`, samplers filter unless they are comparison samplers;
 * - a storage texture is a `WTexture*` or `RWTexture*` with a `[format(...)]`; its format is the
 *   variable's image format, and its access is the resource's (C2 step 1).
 *
 * With a DiskCache, programs compiled in sessions of embedded files are kept between processes, and Slang starts
 * only when a program isn't there (docs/plans/2026-12-23-renderer-startup.md).
 */

#include "coredcc/base/status.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

#include <webgpu/webgpu.h>

#include <cstdint>

namespace forgedcc::gpu {

enum class BindingKind {
  UniformBuffer,
  StorageBuffer,
  ReadOnlyStorageBuffer,
  Texture,
  DepthTexture,
  StorageTexture,
  Sampler,
  ComparisonSampler,
};

const char *bindingKindName(BindingKind kind);

class DiskCache;
struct EmbeddedFiles;

struct ShaderBinding {
  /** The variable, as `block.field` inside a parameter block. */
  litestl::util::string name;
  uint32_t group = 0;
  uint32_t binding = 0;
  BindingKind kind = BindingKind::UniformBuffer;
  /** For textures and storage textures. */
  WGPUTextureViewDimension dimension = WGPUTextureViewDimension_2D;
  /** For textures: Float, Uint or Sint, from the element type (Depth for depth textures). */
  WGPUTextureSampleType sampleType = WGPUTextureSampleType_Float;
  /** For storage textures: the `[format(...)]`, Undefined if it has none or WebGPU lacks it. */
  WGPUTextureFormat format = WGPUTextureFormat_Undefined;
  /** For storage textures. */
  WGPUStorageTextureAccess access = WGPUStorageTextureAccess_WriteOnly;
  /** For uniform buffers: the uniform data's size, 0 if unknown. */
  uint64_t size = 0;
  /** The stages of the program's entry points that use it. */
  WGPUShaderStage visibility = WGPUShaderStage_None;
  /** Bit i is set when entry point i (CompiledProgram::entryPoints) uses it. */
  uint32_t usedBy = 0;
};

struct EntryPointInfo {
  litestl::util::string name;
  WGPUShaderStage stage = WGPUShaderStage_None;
};

struct CompiledProgram {
  litestl::util::string wgsl;
  litestl::util::Vector<EntryPointInfo> entryPoints;
  /** Sorted by group, then binding. */
  litestl::util::Vector<ShaderBinding> bindings;
};

/**
 * A compiler's sessions: its main one, and one for generated programs (C4's shading networks), which is
 * replaced now and then to return the memory of the modules loaded into it.
 */
enum class SessionKind { Main, Generated };

class ShaderCompiler {
public:
  ShaderCompiler();
  ~ShaderCompiler();
  ShaderCompiler(const ShaderCompiler &) = delete;
  ShaderCompiler &operator=(const ShaderCompiler &) = delete;

  /**
   * Creates the global session and a first session with no search paths. With @p cache, which must outlive this, they
   * and later sessions are made when a program has to be compiled, so it is then that their errors show.
   */
  coredcc::Status init(DiskCache *cache = nullptr);
  /** Slang's build tag, e.g. "2026.23"; "" before the global session is made. */
  const char *buildTag() const;

  /** Replaces the main session: modules loaded so far are dropped. @p searchPaths serve `import`. */
  coredcc::Status newSession(const litestl::util::Vector<litestl::util::string> &searchPaths);
  /**
   * Replaces the session with one that reads only from @p files, compiled into the binary
   * (gpu/embedded_files.h): `import x;` finds `x.slang` by name in whatever directory Slang asks.
   * A name is looked up in the sets in order. @p kind says which session is replaced.
   */
  coredcc::Status newSession(const litestl::util::Vector<const EmbeddedFiles *> &files,
                             SessionKind kind = SessionKind::Main);

  /**
   * Compiles the module @p moduleName, given as @p source, with the given entry points into one
   * WGSL program, in the session @p kind (which must have been made). Warnings are appended to
   * @p diagnostics when it isn't null; a program from the disk cache gives those it was compiled with. A module's
   * name must be new to its session. No other module can import this one, only the session's files.
   */
  coredcc::Result<CompiledProgram> compileSource(const char *moduleName, const char *source,
                                                 const litestl::util::Vector<const char *> &entryPoints,
                                                 litestl::util::string *diagnostics = nullptr,
                                                 SessionKind kind = SessionKind::Main);
  /** The same for a module found on the session's search paths (`<name>.slang`). */
  coredcc::Result<CompiledProgram> compileModule(const char *moduleName,
                                                 const litestl::util::Vector<const char *> &entryPoints,
                                                 litestl::util::string *diagnostics = nullptr);

  /** Programs compiled by Slang, and programs from the disk cache. */
  uint32_t compiled() const;
  uint32_t fromCache() const;

private:
  struct Impl;
  Impl *impl_;
};

} // namespace forgedcc::gpu
