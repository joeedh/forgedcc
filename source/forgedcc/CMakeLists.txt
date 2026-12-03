# forgedcc's host and forgedcc.node (docs/plans/2026-12-01-s3-one-native-image.md).

add_library(forgedcc_host STATIC host/host.cc host/box.cc)
target_include_directories(forgedcc_host PUBLIC "${PROJECT_SOURCE_DIR}/source")
target_link_libraries(forgedcc_host PUBLIC coredcc_bind ubertopo_dcc binding_generators)
coredcc_target_flags(forgedcc_host)

# The delay-load hook lets one binary load in Node and in NW.js. The CRT's dialogs are off:
# an abort must end an agent's run with its message, not wait for a click.
coredcc_napi_addon(forgedcc_napi OUTPUT_NAME forgedcc
  SOURCES napi/addon.cc "${FORGEDCC_NO_DIALOGS}"
  DEPS forgedcc_host)

# The renderer (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md). The render world and the test
# meshes need no GPU.
add_library(forgedcc_render STATIC render/mat4.cc render/world.cc render/view.cc render/shadow.cc render/gpu_data.cc
  render/environment.cc
  render/testing/meshes.cc)
target_include_directories(forgedcc_render PUBLIC "${PROJECT_SOURCE_DIR}/source")
target_link_libraries(forgedcc_render PUBLIC coredcc_base)
coredcc_target_flags(forgedcc_render)

# The GPU code (S2, docs/plans/2026-12-01-s2-slang-wgsl-dawn.md): Dawn behind webgpu.h in
# forgedcc_dawn.dll and Slang, both delay-loaded and loaded by full path (gpu/loader.h).
if(FORGEDCC_GPU)
  add_library(forgedcc_gpu STATIC gpu/loader.cc gpu/device.cc gpu/shader_compiler.cc gpu/layouts.cc
    gpu/embedded_files.cc gpu/pipelines.cc gpu/textures.cc gpu/readback.cc)
  # gpu/'s own shaders, compiled into the binary (gpu/embedded_files.h).
  include(ForgedccEmbed)
  forgedcc_embed_files(forgedcc_gpu SYMBOL gpu_shaders FILES gpu/shaders/mips.slang)
  target_include_directories(forgedcc_gpu PUBLIC "${PROJECT_SOURCE_DIR}/source"
    "${FORGEDCC_DAWN_INCLUDE}" "${FORGEDCC_SLANG_INCLUDE}")
  target_link_libraries(forgedcc_gpu PUBLIC coredcc_base forgedcc_dawn "${FORGEDCC_SLANG_IMPLIB}" dxgi delayimp.lib)
  target_link_options(forgedcc_gpu INTERFACE
    "LINKER:/DELAYLOAD:forgedcc_dawn.dll" "LINKER:/DELAYLOAD:slang-compiler.dll")
  coredcc_target_flags(forgedcc_gpu)
endif()

# The renderer on the GPU (C2), with its shaders compiled into the binary.
if(FORGEDCC_GPU)
  add_library(forgedcc_renderer STATIC render/cache.cc render/renderer.cc render/passes.cc render/ibl.cc)
  forgedcc_embed_files(forgedcc_renderer SYMBOL render_shaders FILES render/shaders/brdf.slang
    render/shaders/frame.slang render/shaders/lighting.slang render/shaders/mesh.slang render/shaders/post.slang
    render/shaders/ibl.slang render/shaders/sampling.slang render/shaders/equirect.slang
    render/shaders/prefilter.slang)
  target_link_libraries(forgedcc_renderer PUBLIC forgedcc_render forgedcc_gpu)
  coredcc_target_flags(forgedcc_renderer)
endif()

# forgedcc::gpuProbe in the image (S2 step 6): the spike library, and the GPU DLLs beside the addon.
if(FORGEDCC_GPU)
  target_link_libraries(forgedcc_host PUBLIC forgedcc_s2)
  target_compile_definitions(forgedcc_host PRIVATE FORGEDCC_GPU=1)
  forgedcc_gpu_runtime(forgedcc_napi)
endif()
