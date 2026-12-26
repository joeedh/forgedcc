# forgedcc's host and forgedcc.node (docs/plans/2026-12-01-s3-one-native-image.md).

add_library(forgedcc_host STATIC host/host.cc host/box.cc host/generated.cc host/materials.cc)
target_include_directories(forgedcc_host PUBLIC "${PROJECT_SOURCE_DIR}/source")
target_link_libraries(forgedcc_host PUBLIC coredcc_bind ubertopo_dcc ubertopo_dcc_proc forgedcc_renderkit
  binding_generators)
coredcc_target_flags(forgedcc_host)

# The delay-load hook lets one binary load in Node and in NW.js. The CRT's dialogs are off:
# an abort must end an agent's run with its message, not wait for a click.
coredcc_napi_addon(forgedcc_napi OUTPUT_NAME forgedcc
  SOURCES napi/addon.cc "${FORGEDCC_NO_DIALOGS}"
  DEPS forgedcc_host)

# The renderer (C2, docs/plans/2026-12-01-c2-offscreen-pbr.md). The render world and the test
# meshes need no GPU.
add_library(forgedcc_render STATIC render/mat4.cc render/world.cc render/placements.cc render/view.cc render/shadow.cc render/gpu_data.cc
  render/environment.cc render/output/readable.cc render/lights/cast_groups.cc render/lights/cube_shadow.cc
  render/lights/samples.cc render/lights/light_points.cc render/lights/environment_points.cc
  render/pages/ranges.cc render/pages/page_plan.cc
  render/images/decode.cc render/images/files.cc render/images/stb_decode.cc render/images/world_images.cc
  render/testing/meshes.cc)
target_include_directories(forgedcc_render PUBLIC "${PROJECT_SOURCE_DIR}/source"
  PRIVATE "${PROJECT_SOURCE_DIR}/third_party")
# stb_image (third_party/stb), vendored: its one translation unit has warnings off.
set_source_files_properties(render/images/stb_decode.cc PROPERTIES COMPILE_OPTIONS "/W0;/WX-"
  COMPILE_DEFINITIONS "_CRT_SECURE_NO_WARNINGS")
target_link_libraries(forgedcc_render PUBLIC coredcc_base)
coredcc_target_flags(forgedcc_render)

# The cut view's geometry (docs/plans/2026-12-19-cut-view.md, stage 1), on UberTopo's triangulator. No GPU.
add_library(forgedcc_cut STATIC render/cut/clip.cc render/cut/closed.cc render/cut/arrange.cc render/cut/blocks.cc
  render/cut/cells.cc render/cut/section.cc render/cut/overlap.cc render/cut/copies.cc render/cut/cut.cc)
target_link_libraries(forgedcc_cut PUBLIC forgedcc_render ubertopo_geom)
coredcc_target_flags(forgedcc_cut)

# Bounced light, gathered on the CPU (docs/plans/2026-12-24-bounced-light.md, stage 1), on coredcc's ray tree. No GPU.
add_library(forgedcc_gather STATIC render/gather/gather.cc render/gather/tree.cc render/gather/scene.cc
  render/gather/copies.cc render/gather/material.cc render/gather/lights.cc render/gather/paths.cc render/gather/points.cc
  render/gather/cells.cc render/gather/blur.cc)
target_link_libraries(forgedcc_gather PUBLIC forgedcc_render coredcc_bvh)
coredcc_target_flags(forgedcc_gather)
# The same, counting what rays do (the prototype of copies in bounced light).
add_library(forgedcc_gather_counted STATIC EXCLUDE_FROM_ALL render/gather/gather.cc render/gather/tree.cc render/gather/scene.cc
  render/gather/copies.cc render/gather/material.cc render/gather/lights.cc render/gather/paths.cc render/gather/points.cc
  render/gather/cells.cc render/gather/blur.cc)
target_link_libraries(forgedcc_gather_counted PUBLIC forgedcc_render coredcc_bvh)
target_compile_definitions(forgedcc_gather_counted PUBLIC FORGEDCC_GATHER_COUNTS)
coredcc_target_flags(forgedcc_gather_counted)

# The extractor (C2): the render world from a document's scene, with the complex's geometry source.
add_library(forgedcc_extract STATIC render/extract/extract.cc render/extract/lights.cc render/extract/camera.cc
  render/extract/complex_facts.cc render/extract/materials.cc render/extract/material_warnings.cc render/extract/read_mesh.cc
  render/extract/instances.cc
  render/network/compile.cc render/network/common.cc render/network/layout.cc render/network/average.cc render/network/emit.cc)
target_link_libraries(forgedcc_extract PUBLIC forgedcc_render ubertopo_dcc ubertopo_uv forgedcc_renderkit)
coredcc_target_flags(forgedcc_extract)

# The GPU code (S2, docs/plans/2026-12-01-s2-slang-wgsl-dawn.md): Dawn behind webgpu.h in
# forgedcc_dawn.dll and Slang, both delay-loaded and loaded by full path (gpu/loader.h).
if(FORGEDCC_GPU)
  add_library(forgedcc_gpu STATIC gpu/loader.cc gpu/device.cc gpu/shader_compiler.cc gpu/layouts.cc
    gpu/embedded_files.cc gpu/pipelines.cc gpu/textures.cc gpu/readback.cc gpu/disk_cache.cc)
  # gpu/'s own shaders, compiled into the binary (gpu/embedded_files.h).
  include(ForgedccEmbed)
  forgedcc_embed_files(forgedcc_gpu SYMBOL gpu_shaders FILES gpu/shaders/mips.slang)
  # Hashed into the keys of what is kept on disk (gpu/disk_cache.h): a change to the pins, or to the code that makes
  # a value, gives it another key.
  forgedcc_embed_files(forgedcc_gpu SYMBOL gpu_pins FILES "${PROJECT_SOURCE_DIR}/tools/gpu-deps.json")
  forgedcc_embed_files(forgedcc_gpu SYMBOL gpu_program_sources FILES gpu/shader_compiler.cc gpu/shader_compiler.h)
  forgedcc_embed_files(forgedcc_gpu SYMBOL gpu_texture_sources FILES gpu/textures.cc)
  target_include_directories(forgedcc_gpu PUBLIC "${PROJECT_SOURCE_DIR}/source"
    "${FORGEDCC_DAWN_INCLUDE}" "${FORGEDCC_SLANG_INCLUDE}")
  target_link_libraries(forgedcc_gpu PUBLIC coredcc_base forgedcc_dawn "${FORGEDCC_SLANG_IMPLIB}" dxgi delayimp.lib)
  target_link_options(forgedcc_gpu INTERFACE
    "LINKER:/DELAYLOAD:forgedcc_dawn.dll" "LINKER:/DELAYLOAD:slang-compiler.dll")
  coredcc_target_flags(forgedcc_gpu)
endif()

# The renderer on the GPU (C2), with its shaders compiled into the binary.
if(FORGEDCC_GPU)
  add_library(forgedcc_renderer STATIC render/cache.cc render/cache/units.cc render/pages/mesh_pages.cc render/renderer.cc render/programs.cc render/ibl.cc render/image_textures.cc
    render/bounced_light.cc
    render/pipeline/plan.cc render/pipeline/targets.cc render/pipeline/records.cc render/pipeline/pipelines.cc
    render/passes/frame.cc render/passes/lists.cc render/passes/shadow.cc render/passes/local_shadows.cc render/passes/prepass.cc
    render/passes/main.cc render/passes/tone_map.cc render/passes/back_faces.cc render/passes/ao.cc render/passes/lines.cc
    render/passes/average.cc render/passes/combine.cc render/passes/samples.cc render/passes/scatter.cc
    render/lights/area_table.cc
    render/output/files.cc render/output/png.cc)
  # stb_image_write (third_party/stb), vendored: its one translation unit has warnings off.
  target_include_directories(forgedcc_renderer PRIVATE "${PROJECT_SOURCE_DIR}/third_party")
  set_source_files_properties(render/output/png.cc PROPERTIES COMPILE_OPTIONS "/W0;/WX-"
    COMPILE_DEFINITIONS "_CRT_SECURE_NO_WARNINGS")
  forgedcc_embed_files(forgedcc_renderer SYMBOL render_shaders FILES render/shaders/brdf.slang
    render/shaders/frame.slang render/shaders/lighting.slang render/shaders/mesh.slang
    render/shaders/mesh_interface.slang render/shaders/nodes.slang render/shaders/post.slang
    render/shaders/ibl.slang render/shaders/sampling.slang render/shaders/equirect.slang
    render/shaders/prefilter.slang render/shaders/ao.slang render/shaders/ao_blur.slang
    render/shaders/lines.slang render/shaders/sharpen.slang render/shaders/cast.slang
    render/shaders/average.slang render/shaders/area.slang
    render/shaders/soft.slang render/shaders/combine.slang render/shaders/scatter.slang
    render/shaders/gathered.slang)
  # Hashed into the prefiltered cube's key, as gpu/'s sources are.
  forgedcc_embed_files(forgedcc_renderer SYMBOL render_ibl_sources FILES render/ibl.cc)
  # The area lights' table, made by tools/fit_ltc (docs/building.md).
  forgedcc_embed_files(forgedcc_renderer SYMBOL render_data FILES render/data/ggx_area_64.bin)
  target_link_libraries(forgedcc_renderer PUBLIC forgedcc_render forgedcc_gpu PRIVATE forgedcc_gather)
  coredcc_target_flags(forgedcc_renderer)
endif()

# forgedcc::gpuProbe in the image (S2 step 6): the spike library, and the GPU DLLs beside the addon.
if(FORGEDCC_GPU)
  # forgedcc::render (C2 step 9): the process's renderer and each document's render state.
  target_sources(forgedcc_host PRIVATE host/render/settings.cc host/render/result.cc host/render/document.cc
    host/render/views.cc host/render/sheet.cc host/render/compare.cc host/render/cut.cc)
  target_link_libraries(forgedcc_host PUBLIC forgedcc_s2 forgedcc_renderer forgedcc_extract forgedcc_cut)
  target_compile_definitions(forgedcc_host PRIVATE FORGEDCC_GPU=1)
  forgedcc_gpu_runtime(forgedcc_napi)
endif()

# C++ plugins (docs/plugins.md). At the end, when forgedcc_host has all that it links. box.cc is compiled with coredcc's,
# UberTopo's and forgedcc's include folders. A plugin has no use for the renderer: Dawn's and Slang's symbols stay out.
forgedcc_plugin_host(forgedcc_napi NAME forgedcc EXPORTS_OF forgedcc_host
  LEAVE_OUT forgedcc_s2 forgedcc_gpu forgedcc_renderer forgedcc_extract forgedcc_cut
  FLAGS_FROM forgedcc_host host/box.cc)
