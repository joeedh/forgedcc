#pragma once

/* The renderer that all the benches of one process draw with (node_bench.h). Its program's main ends it. */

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

} // namespace rtest
