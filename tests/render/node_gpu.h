#pragma once

/* The renderer that all the benches of one process draw with (node_bench.h). Its program's main ends it. */

#include "forgedcc/render/images/files.h"
#include "forgedcc/render/renderer.h"

#include <memory>

namespace rtest {

struct NodeGpu {
  forgedcc::gpu::Device dev;
  std::unique_ptr<forgedcc::render::Renderer> renderer;

  ~NodeGpu()
  {
    renderer.reset();
  }
};

inline std::unique_ptr<NodeGpu> nodeGpu;

/* The process's image files, as forgedcc::render has them: a renderer knows an image by the number they give it, so two
 * of these beside one renderer would give two images the same number. */
inline forgedcc::render::images::ImageFiles &imageFiles()
{
  static forgedcc::render::images::ImageFiles files;
  return files;
}

} // namespace rtest
