#pragma once

/** \file
 * Loading the GPU DLLs by full path (S2, docs/plans/2026-12-01-s2-slang-wgsl-dawn.md).
 *
 * forgedcc imports `forgedcc_dawn.dll` (Dawn, behind webgpu.h) and `slang-compiler.dll` with
 * delay-loading, and ships them beside the module that holds this code: `forgedcc.node`, or a
 * test executable. loadLibraries() loads both from that directory before the first call, so
 * that a missing DLL is a Status rather than a module that won't load, and so that `PATH` can't
 * supply another copy (the Vulkan SDK ships a `slang-compiler.dll` of another version).
 */

#include "coredcc/base/status.h"

#include "litestl/util/string.h"
#include "litestl/util/vector.h"

namespace forgedcc::gpu {

struct LoadedLibrary {
  litestl::util::string name;
  /** The full path it was loaded from. */
  litestl::util::string path;
};

/**
 * Loads `forgedcc_dawn.dll` and `slang-compiler.dll` from this module's directory. Fails if
 * either is missing there, or is already loaded from somewhere else. Call it before any other
 * GPU function; calling it again is free.
 */
coredcc::Status loadLibraries();

/** What loadLibraries() loaded, in order. Empty before it succeeds. */
const litestl::util::Vector<LoadedLibrary> &loadedLibraries();

/** The full path of a loaded module by its file name, or "" if it isn't loaded. */
litestl::util::string modulePath(const char *name);

} // namespace forgedcc::gpu
