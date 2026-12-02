#pragma once

/** \file
 * Slang to WGSL through Slang's API (S2, docs/plans/2026-12-01-s2-slang-wgsl-dawn.md).
 *
 * One global session for the process's life; sessions hold loaded modules, so a module that
 * many programs import (a node library) is parsed once per session. Call gpu::loadLibraries()
 * first: `slang-compiler.dll` is delay-loaded.
 */

#include "coredcc/base/status.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

namespace forgedcc::gpu {

class ShaderCompiler {
public:
  ShaderCompiler();
  ~ShaderCompiler();
  ShaderCompiler(const ShaderCompiler &) = delete;
  ShaderCompiler &operator=(const ShaderCompiler &) = delete;

  /** Creates the global session and a first session with no search paths. */
  coredcc::Status init();
  /** Slang's build tag, e.g. "2026.23". */
  const char *buildTag() const;

  /** Replaces the session: modules loaded so far are dropped. @p searchPaths serve `import`. */
  coredcc::Status newSession(const litestl::util::Vector<litestl::util::string> &searchPaths);

  /**
   * Compiles the module @p moduleName with source @p source and the given entry points into one
   * WGSL program. Warnings go to @p diagnostics when it isn't null.
   */
  coredcc::Result<litestl::util::string> compileWgsl(const char *moduleName, const char *source,
                                                     const litestl::util::Vector<const char *> &entryPoints,
                                                     litestl::util::string *diagnostics = nullptr);

private:
  struct Impl;
  Impl *impl_;
};

} // namespace forgedcc::gpu
