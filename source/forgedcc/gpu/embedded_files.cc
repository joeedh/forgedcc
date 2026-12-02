#include "forgedcc/gpu/embedded_files.h"

#include <cstring>

namespace forgedcc::gpu {

const EmbeddedFile *EmbeddedFiles::find(const char *name) const
{
  for (int i = 0; i < count; i++) {
    if (strcmp(files[i].name, name) == 0) {
      return &files[i];
    }
  }
  return nullptr;
}

} // namespace forgedcc::gpu
