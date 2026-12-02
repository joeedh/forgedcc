#pragma once

/** \file
 * Files compiled into the binary, such as Slang modules, so that forgedcc.node needs no shader
 * files beside it (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md, "Shaders").
 *
 * The build makes them: `forgedcc_embed_files(<target> SYMBOL <name> FILES ...)`
 * (cmake/ForgedccEmbed.cmake) generates a source file that defines
 * `forgedcc::embedded::<name>`. Declare it with FORGEDCC_EMBEDDED_FILES(name) where it's used.
 */

#include <cstddef>

namespace forgedcc::gpu {

struct EmbeddedFile {
  /** The file's name, without its directory. */
  const char *name;
  /** Its bytes, followed by a zero that isn't counted in size. */
  const unsigned char *data;
  size_t size;

  const char *text() const
  {
    return reinterpret_cast<const char *>(data);
  }
};

struct EmbeddedFiles {
  const EmbeddedFile *files;
  int count;

  /** The file called @p name (no directory), or null. */
  const EmbeddedFile *find(const char *name) const;
};

} // namespace forgedcc::gpu

#define FORGEDCC_EMBEDDED_FILES(name) \
  namespace forgedcc::embedded { \
  extern const ::forgedcc::gpu::EmbeddedFiles name; \
  }
