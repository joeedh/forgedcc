# forgedcc's own tests (docs/plans/2026-12-01-s3-one-native-image.md).
find_program(FORGEDCC_NODE node REQUIRED)

# All test programs in one folder, also those of the subfolders, with one copy of the GPU's DLLs (74 MB).
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
forgedcc_define_test_dll("${CMAKE_CURRENT_BINARY_DIR}")

# forgedcc.node under plain Node, through coredcc's TS layer. Needs `npm ci` in tests/node,
# or it exits 77 (not run), which tools/s3.mjs counts as a failure.
forgedcc_add_test(NAME forgedcc_smoke
  COMMAND "${FORGEDCC_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/node/run.mjs"
    --addon $<TARGET_FILE:forgedcc_napi>
    --out "${CMAKE_CURRENT_BINARY_DIR}/smoke/$<CONFIG>")
if(FORGEDCC_GPU)
  # The smoke test runs forgedcc::gpuProbe on these shaders.
  set_tests_properties(forgedcc_smoke PROPERTIES ENVIRONMENT "FORGEDCC_S2_SHADERS=${PROJECT_SOURCE_DIR}/spikes/s2/shaders")
endif()
set_tests_properties(forgedcc_smoke PROPERTIES LABELS forgedcc SKIP_RETURN_CODE 77 TIMEOUT 300)

# The script geometry suites (docs/plans/2026-12-22-script-geometry.md): views, making and editing
# complexes from TS. A run of their own, so forgedcc_smoke stays within its limit.
set(FORGEDCC_GEOMETRY_SUITES topology.test.ts geometry.test.ts bending.test.ts house.test.ts object_save.test.ts steps.test.ts
  materials.test.ts shading.test.ts crossing.test.ts)
list(JOIN FORGEDCC_GEOMETRY_SUITES "," _suites)
forgedcc_add_test(NAME forgedcc_script_geometry
  COMMAND "${FORGEDCC_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/node/run.mjs"
    --addon $<TARGET_FILE:forgedcc_napi>
    --out "${CMAKE_CURRENT_BINARY_DIR}/script_geometry/$<CONFIG>"
    --suites "${_suites}")
if(FORGEDCC_GPU)
  # house.test.ts renders the house it builds (stage 6)
  set_tests_properties(forgedcc_script_geometry PROPERTIES ENVIRONMENT "FORGEDCC_S2_SHADERS=${PROJECT_SOURCE_DIR}/spikes/s2/shaders")
endif()
set_tests_properties(forgedcc_script_geometry PROPERTIES LABELS forgedcc SKIP_RETURN_CODE 77 TIMEOUT 300)

# A building that a script makes with a procedural graph, and forgedcc draws (docs/plans/2026-12-25-generated-output.md),
# repeated bodies that are drawn as copies, a small wood with plants of many sizes, and a fenced site whose gate opens.
forgedcc_add_test(NAME forgedcc_procedural
  COMMAND "${FORGEDCC_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/node/run.mjs"
    --addon $<TARGET_FILE:forgedcc_napi>
    --out "${CMAKE_CURRENT_BINARY_DIR}/procedural/$<CONFIG>"
    --suites procedural.test.ts,bodies.test.ts,stand.test.ts,site.test.ts)
if(FORGEDCC_GPU)
  set_tests_properties(forgedcc_procedural PROPERTIES ENVIRONMENT "FORGEDCC_S2_SHADERS=${PROJECT_SOURCE_DIR}/spikes/s2/shaders")
endif()
set_tests_properties(forgedcc_procedural PROPERTIES LABELS forgedcc SKIP_RETURN_CODE 77 TIMEOUT 300)

# Wires between masts that are copies: each at its insulators, and an edit of one mast moves only its wires.
forgedcc_add_test(NAME forgedcc_procedural_wires
  COMMAND "${FORGEDCC_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/node/run.mjs"
    --addon $<TARGET_FILE:forgedcc_napi>
    --out "${CMAKE_CURRENT_BINARY_DIR}/procedural_wires/$<CONFIG>"
    --suites mast_line.test.ts)
if(FORGEDCC_GPU)
  set_tests_properties(forgedcc_procedural_wires PROPERTIES ENVIRONMENT "FORGEDCC_S2_SHADERS=${PROJECT_SOURCE_DIR}/spikes/s2/shaders")
endif()
set_tests_properties(forgedcc_procedural_wires PROPERTIES LABELS forgedcc SKIP_RETURN_CODE 77 TIMEOUT 300)

# Shapes that a graph twists and bends: a tower and a terrace, their picked faces, their averaged normals, and placed parts that follow them.
forgedcc_add_test(NAME forgedcc_procedural_bent
  COMMAND "${FORGEDCC_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/node/run.mjs"
    --addon $<TARGET_FILE:forgedcc_napi>
    --out "${CMAKE_CURRENT_BINARY_DIR}/procedural_bent/$<CONFIG>"
    --suites bent_shapes.test.ts,placed_parts.test.ts)
if(FORGEDCC_GPU)
  set_tests_properties(forgedcc_procedural_bent PROPERTIES ENVIRONMENT "FORGEDCC_S2_SHADERS=${PROJECT_SOURCE_DIR}/spikes/s2/shaders")
endif()
set_tests_properties(forgedcc_procedural_bent PROPERTIES LABELS forgedcc SKIP_RETURN_CODE 77 TIMEOUT 300)

# C++ plugins (docs/plugins.md), compiled for the image and loaded by script; or why this build has none.
get_target_property(_plugins forgedcc_napi COREDCC_PLUGIN_HOST_DESCRIPTION)
set(_env "FORGEDCC_PLUGINS=$<AND:$<BOOL:${_plugins}>,$<CONFIG:RelWithDebInfo>>")
if(FORGEDCC_GPU)
  list(APPEND _env "FORGEDCC_S2_SHADERS=${PROJECT_SOURCE_DIR}/spikes/s2/shaders")
endif()
forgedcc_add_test(NAME forgedcc_plugins
  COMMAND "${FORGEDCC_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/node/run.mjs"
    --addon $<TARGET_FILE:forgedcc_napi>
    --out "${CMAKE_CURRENT_BINARY_DIR}/plugins/$<CONFIG>"
    --suites plugin.test.ts)
set_tests_properties(forgedcc_plugins PROPERTIES LABELS forgedcc SKIP_RETURN_CODE 77 TIMEOUT 300 ENVIRONMENT "${_env}")

# The headless mode (docs/plans/2026-12-23-headless-mode.md): a client starts tools/headless.mjs and
# drives it through its pipes. The sessions load the addon, not the suite's own process.
forgedcc_add_test(NAME forgedcc_headless
  COMMAND "${FORGEDCC_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/node/run.mjs"
    --addon $<TARGET_FILE:forgedcc_napi>
    --out "${CMAKE_CURRENT_BINARY_DIR}/headless/$<CONFIG>"
    --suites headless.test.ts)
set_tests_properties(forgedcc_headless PROPERTIES LABELS forgedcc SKIP_RETURN_CODE 77 TIMEOUT 300 ENVIRONMENT "FORGEDCC_ADAPTER=warp")

# The MCP server (docs/mcp.md), driven the same way by the SDK's client.
forgedcc_add_test(NAME forgedcc_mcp
  COMMAND "${FORGEDCC_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/node/run.mjs"
    --addon $<TARGET_FILE:forgedcc_napi>
    --out "${CMAKE_CURRENT_BINARY_DIR}/mcp/$<CONFIG>"
    --suites mcp.test.ts)
set_tests_properties(forgedcc_mcp PROPERTIES LABELS forgedcc SKIP_RETURN_CODE 77 TIMEOUT 300 ENVIRONMENT "FORGEDCC_ADAPTER=warp")

# C++ plugins through both front ends (docs/plugins.md). They compile, so each has a run of its own.
foreach(_front headless mcp)
  forgedcc_add_test(NAME forgedcc_${_front}_plugins
    COMMAND "${FORGEDCC_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/node/run.mjs"
      --addon $<TARGET_FILE:forgedcc_napi>
      --out "${CMAKE_CURRENT_BINARY_DIR}/${_front}_plugins/$<CONFIG>"
      --suites ${_front}_plugins.test.ts)
  set_tests_properties(forgedcc_${_front}_plugins PROPERTIES LABELS forgedcc SKIP_RETURN_CODE 77 TIMEOUT 300
    ENVIRONMENT "${_env};FORGEDCC_ADAPTER=warp")
endforeach()

# The document host (C3 step 1): its kits, and the collection of its scenes. No GPU.
add_executable(forgedcc_host_tests host/test_host.cc "${FORGEDCC_NO_DIALOGS}")
forgedcc_link_host(forgedcc_host_tests)
coredcc_target_flags(forgedcc_host_tests)
foreach(_case kits scenes generated)
  forgedcc_add_test(NAME host_${_case} COMMAND forgedcc_host_tests ${_case})
  set_tests_properties(host_${_case} PROPERTIES LABELS forgedcc TIMEOUT 60)
endforeach()

# The kit `render` in a bare coredcc Runtime: no forgedcc host, no UberTopo.
add_subdirectory(renderkit)

# The area lights' table (renderer pipeline, stage 6b): the tool that fits it, run by hand (docs/building.md), and the
# check of the committed one. No GPU, and only the standard library.
add_executable(forgedcc_fit_ltc "${PROJECT_SOURCE_DIR}/tools/fit_ltc/main.cc" "${PROJECT_SOURCE_DIR}/tools/fit_ltc/fit.cc")
coredcc_target_flags(forgedcc_fit_ltc)
add_executable(forgedcc_area_table_tests render/test_area_table.cc "${PROJECT_SOURCE_DIR}/tools/fit_ltc/fit.cc"
  "${FORGEDCC_NO_DIALOGS}")
target_include_directories(forgedcc_area_table_tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/fit_ltc")
forgedcc_define_path(forgedcc_area_table_tests FORGEDCC_AREA_TABLE
  "${PROJECT_SOURCE_DIR}/source/forgedcc/render/data/ggx_area_64.bin")
coredcc_target_flags(forgedcc_area_table_tests)
foreach(_case fit errors)
  forgedcc_add_test(NAME area_table_${_case} COMMAND forgedcc_area_table_tests ${_case})
  set_tests_properties(area_table_${_case} PROPERTIES LABELS render TIMEOUT 180)
endforeach()

# The render world and the test meshes (C2 step 2): no GPU.
add_executable(forgedcc_render_world_tests render/test_render_world.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_render_world_tests PRIVATE forgedcc_render)
coredcc_target_flags(forgedcc_render_world_tests)
foreach(_case mat4 bounds meshes validate parts view shadow frame lookat)
  forgedcc_add_test(NAME render_world_${_case} COMMAND forgedcc_render_world_tests ${_case})
  set_tests_properties(render_world_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()

# The groups of casters (renderer pipeline, stage 4a): render/lights/cast_groups.h's rules. No GPU.
add_executable(forgedcc_cast_groups_tests render/test_cast_groups.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_cast_groups_tests PRIVATE forgedcc_render)
coredcc_target_flags(forgedcc_cast_groups_tests)
forgedcc_add_test(NAME render_cast_groups COMMAND forgedcc_cast_groups_tests cast_groups)
set_tests_properties(render_cast_groups PROPERTIES LABELS render TIMEOUT 60)

# A point light's fitted cube (stage 4b): render/lights/cube_shadow.h. No GPU.
add_executable(forgedcc_cube_fit_tests render/test_cube_fit.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_cube_fit_tests PRIVATE forgedcc_render)
coredcc_target_flags(forgedcc_cube_fit_tests)
forgedcc_add_test(NAME render_cube_fit COMMAND forgedcc_cube_fit_tests cube_fit)
set_tests_properties(render_cube_fit PROPERTIES LABELS render TIMEOUT 60)

# The accumulated samples' sequences (renderer pipeline, stage 5): render/lights/samples.h and shiftedView. No GPU.
add_executable(forgedcc_samples_tests render/test_samples.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_samples_tests PRIVATE forgedcc_render)
coredcc_target_flags(forgedcc_samples_tests)
forgedcc_add_test(NAME render_samples COMMAND forgedcc_samples_tests samples)
set_tests_properties(render_samples PROPERTIES LABELS render TIMEOUT 60)

# Meshes as ranges of shared pages (docs/plans/2026-12-24-mesh-gpu-packing.md, stage 1): render/pages/. No GPU.
add_executable(forgedcc_mesh_pages_tests render/test_mesh_pages.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_mesh_pages_tests PRIVATE forgedcc_render)
coredcc_target_flags(forgedcc_mesh_pages_tests)
foreach(_case ranges rules random counts)
  forgedcc_add_test(NAME render_mesh_pages_${_case} COMMAND forgedcc_mesh_pages_tests ${_case})
  set_tests_properties(render_mesh_pages_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()

# The extractor (C2 step 9): a document's scene as a render world. No GPU.
add_executable(forgedcc_extract_tests render/test_extract.cc "${FORGEDCC_NO_DIALOGS}")
forgedcc_link_host(forgedcc_extract_tests forgedcc_extract)
coredcc_target_flags(forgedcc_extract_tests)
foreach(_case mesh versions objects materials lights reading faces face_paths)
  forgedcc_add_test(NAME render_extract_${_case} COMMAND forgedcc_extract_tests ${_case})
  set_tests_properties(render_extract_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()
# UV sets (C4b stage 4a), written through UberTopo's test access.
add_executable(forgedcc_extract_uvs_tests render/test_extract_uvs.cc "${FORGEDCC_NO_DIALOGS}")
forgedcc_link_host(forgedcc_extract_uvs_tests forgedcc_extract)
target_include_directories(forgedcc_extract_uvs_tests SYSTEM PRIVATE
  "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/ubertopo/tests" "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/litestl/tests")
coredcc_target_flags(forgedcc_extract_uvs_tests)
foreach(_case corners shapes missing shared edits refused active)
  forgedcc_add_test(NAME render_extract_uvs_${_case} COMMAND forgedcc_extract_uvs_tests ${_case})
  set_tests_properties(render_extract_uvs_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()
# Meshes read through coredcc's RenderGeometry, on UberTopo's own test shapes.
add_executable(forgedcc_read_mesh_tests render/test_read_mesh.cc "${FORGEDCC_NO_DIALOGS}")
forgedcc_link_host(forgedcc_read_mesh_tests forgedcc_extract)
target_include_directories(forgedcc_read_mesh_tests SYSTEM PRIVATE
  "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/ubertopo/tests" "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/litestl/tests")
coredcc_target_flags(forgedcc_read_mesh_tests)
foreach(_case shapes blocks unreadable edits)
  forgedcc_add_test(NAME render_read_mesh_${_case} COMMAND forgedcc_read_mesh_tests ${_case})
  set_tests_properties(render_read_mesh_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()
# A timing check: alone, so the long tests beside it on CI don't decide it.
set_tests_properties(render_extract_face_paths PROPERTIES RUN_SERIAL TRUE)

# The cut view's geometry (docs/plans/2026-12-19-cut-view.md, stage 1): render/cut/. No GPU.
foreach(_exe cut cut_arrange cut_copies cut_overlap cut_random cut_spaces cut_times)
  set(_source render/cut/test_${_exe}.cc)
  if(_exe STREQUAL "cut_times")
    set(_source render/cut/times.cc) # run by hand
  else()
    set(_exe ${_exe}_tests)
  endif()
  add_executable(forgedcc_${_exe} ${_source} render/cut/cut_cases.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_${_exe} PRIVATE forgedcc_cut)
  coredcc_target_flags(forgedcc_${_exe})
  forgedcc_test_targets(forgedcc_${_exe})
endforeach()
# UberTopo's own generators of complexes and its CSG.
foreach(_exe forgedcc_cut_random_tests forgedcc_cut_spaces_tests forgedcc_cut_times)
  target_include_directories(${_exe} SYSTEM PRIVATE
    "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/ubertopo/tests" "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/litestl/tests")
  target_link_libraries(${_exe} PRIVATE ubertopo_csg)
endforeach()
foreach(_case box clip parts cells inside open junctions placed kept errors)
  forgedcc_add_test(NAME render_cut_${_case} COMMAND forgedcc_cut_tests ${_case})
  set_tests_properties(render_cut_${_case} PROPERTIES LABELS render TIMEOUT 180)
endforeach()
foreach(_case outlines order frame corners sweeps crossings rounds)
  forgedcc_add_test(NAME render_cut_arrange_${_case} COMMAND forgedcc_cut_arrange_tests ${_case})
  set_tests_properties(render_cut_arrange_${_case} PROPERTIES LABELS render TIMEOUT 180)
endforeach()
foreach(_case known random touching long copies)
  forgedcc_add_test(NAME render_cut_overlap_${_case} COMMAND forgedcc_cut_overlap_tests ${_case})
  set_tests_properties(render_cut_overlap_${_case} PROPERTIES LABELS render TIMEOUT 180)
endforeach()
# An object's copies (docs/renderer/copies.md).
foreach(_case objects touching attached once first empty limit triangles dense kept bad)
  forgedcc_add_test(NAME render_cut_copies_${_case} COMMAND forgedcc_cut_copies_tests ${_case})
  set_tests_properties(render_cut_copies_${_case} PROPERTIES LABELS render TIMEOUT 180)
endforeach()
# Spaces marked solid, empty or not at all (docs/plans/2026-12-20-cut-view-open-rooms.md).
foreach(_case rooms crossing nested repeated lost warnings group csg copies bad)
  forgedcc_add_test(NAME render_cut_spaces_${_case} COMMAND forgedcc_cut_spaces_tests ${_case})
  set_tests_properties(render_cut_spaces_${_case} PROPERTIES LABELS render TIMEOUT 180)
endforeach()
foreach(_case turned prisms complexes csg)
  forgedcc_add_test(NAME render_cut_random_${_case} COMMAND forgedcc_cut_random_tests ${_case})
  set_tests_properties(render_cut_random_${_case} PROPERTIES LABELS render TIMEOUT 180)
endforeach()

# Bounced light, gathered on the CPU. No GPU.
add_subdirectory(render/gather)
# The sun's shadow on ground that reaches far. Its pictures need the GPU.
add_subdirectory(render/sun)
add_subdirectory(render/materials)
add_subdirectory(render/instances)
add_subdirectory(render/smooth)

# The readable outputs (renderer pipeline, stage 2a): id colors and the depth as grey. No GPU.
add_executable(forgedcc_output_tests render/test_output.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_output_tests PRIVATE forgedcc_render)
coredcc_target_flags(forgedcc_output_tests)
foreach(_case id_colors depth_png)
  forgedcc_add_test(NAME output_${_case} COMMAND forgedcc_output_tests ${_case})
  set_tests_properties(output_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()

# Image-based lighting's CPU half (C2 step 6): the .hdr reader, the harmonics, fitting and half floats.
add_executable(forgedcc_environment_tests render/test_environment.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_environment_tests PRIVATE forgedcc_render)
coredcc_target_flags(forgedcc_environment_tests)
foreach(_case hdr sh fit prepare)
  forgedcc_add_test(NAME environment_${_case} COMMAND forgedcc_environment_tests ${_case})
  set_tests_properties(environment_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()

# Image files as pixels (C4b stage 1): render/images/. No GPU. Its files go to the temporary folder, in one
# place, so paths and kept don't run beside each other.
add_executable(forgedcc_image_tests render/images/test_images.cc render/images/writers.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_image_tests PRIVATE forgedcc_render)
target_include_directories(forgedcc_image_tests PRIVATE "${PROJECT_SOURCE_DIR}/third_party")
set_source_files_properties(render/images/writers.cc PROPERTIES COMPILE_OPTIONS "/W0;/WX-"
  COMPILE_DEFINITIONS "_CRT_SECURE_NO_WARNINGS")
coredcc_target_flags(forgedcc_image_tests)
foreach(_case formats colors refused paths kept)
  forgedcc_add_test(NAME images_${_case} COMMAND forgedcc_image_tests ${_case})
  set_tests_properties(images_${_case} PROPERTIES LABELS render TIMEOUT 120)
endforeach()
set_tests_properties(images_paths images_kept PROPERTIES RESOURCE_LOCK image_test_files)

# forgedcc's gpu/ code (C2 step 1, docs/plans/2026-12-01-c2-offscreen-pbr.md): each case on WARP,
# and again on the hardware adapter, which exits 77 (skipped) on a machine without one.
if(FORGEDCC_GPU)
  add_executable(forgedcc_gpu_tests gpu/test_gpu.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_gpu_tests PRIVATE forgedcc_gpu)
  forgedcc_embed_files(forgedcc_gpu_tests SYMBOL gpu_test_shaders FILES
    gpu/shaders/chain_base.slang gpu/shaders/chain_mid.slang gpu/shaders/reflect.slang gpu/shaders/subsets.slang)
  coredcc_target_flags(forgedcc_gpu_tests)
  forgedcc_gpu_runtime(forgedcc_gpu_tests)
  foreach(_case reflection upload mips pipelines ring)
    forgedcc_add_test(NAME gpu_${_case} COMMAND forgedcc_gpu_tests ${_case} warp)
    forgedcc_add_test(NAME gpu_${_case}_hw COMMAND forgedcc_gpu_tests ${_case} hardware)
    set_tests_properties(gpu_${_case} gpu_${_case}_hw PROPERTIES LABELS gpu TIMEOUT 120)
    set_tests_properties(gpu_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()

  # Results kept on disk (gpu/disk_cache.h): no GPU.
  add_executable(forgedcc_disk_cache_tests gpu/test_disk_cache.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_disk_cache_tests PRIVATE forgedcc_gpu)
  forgedcc_embed_files(forgedcc_disk_cache_tests SYMBOL cache_test_shaders FILES gpu/shaders/warns.slang)
  coredcc_target_flags(forgedcc_disk_cache_tests)
  forgedcc_gpu_runtime(forgedcc_disk_cache_tests)
  foreach(_case files damage trim threads refused programs)
    forgedcc_add_test(NAME disk_cache_${_case} COMMAND forgedcc_disk_cache_tests ${_case})
    set_tests_properties(disk_cache_${_case} PROPERTIES LABELS render TIMEOUT 60)
  endforeach()

  # The renderer (C2 step 3 on), on WARP and on the hardware adapter as above.
  add_executable(forgedcc_render_tests render/test_renderer.cc render/test_ibl.cc render/test_post.cc render/test_rules.cc render/test_rules_cast.cc render/test_programs.cc render/test_frame.cc render/test_back_faces.cc render/test_ao.cc render/test_faces.cc render/test_lines.cc render/test_cubes.cc render/test_cube_draws.cc render/test_average.cc render/test_area.cc render/test_area_rules.cc render/area_reference.cc
    render/test_soft.cc render/test_soft_rules.cc render/test_transparent.cc
    render/test_sky.cc render/test_sky_rules.cc render/test_scatter.cc render/test_cached_frames.cc
    "${PROJECT_SOURCE_DIR}/tools/fit_ltc/fit.cc" render/solids.cc render/harness.cc
    render/scene.cc render/reference.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_render_tests PRIVATE forgedcc_renderer)
  # The lobe in double, for area_reference.cc.
  target_include_directories(forgedcc_render_tests PRIVATE "${PROJECT_SOURCE_DIR}/tools/fit_ltc")
  coredcc_target_flags(forgedcc_render_tests)
  forgedcc_gpu_runtime(forgedcc_render_tests)

  # Bounced light in the renderer.
  add_subdirectory(render/bounced)

  # C2 step 10: forgedcc::render's times for a number of boxes. Run by hand; not a test.
  # The scene's lights through forgedcc::render (C3 step 4), on WARP and on the hardware adapter.
  add_executable(forgedcc_scene_tests render/test_scene.cc render/test_scene_inspect.cc render/test_scene_compare.cc render/test_scene_shadows.cc
    render/test_scene_lights.cc render/test_scene_area.cc render/test_scene_hdr.cc render/test_scene_sky.cc render/test_scene_bounced.cc render/lights_v1.cc render/materials_v1.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_scene_tests)
  forgedcc_define_path(forgedcc_scene_tests FORGEDCC_TEST_DATA "${CMAKE_CURRENT_SOURCE_DIR}/data")
  coredcc_target_flags(forgedcc_scene_tests)
  forgedcc_gpu_runtime(forgedcc_scene_tests)
  foreach(_case match mirror dark camera_match camera_fallback picture_off position camera_again faces preset
      compare_moved compare_same compare_triangulation compare_tolerance compare_small_move compare_grazing
      compare_edges compare_refused shadows_off sun_split lights_v1 lights_v2 materials_v1 area_units area_scale area_left_out area_soft
      hdr transparent sky bounced bounced_large)
    forgedcc_add_test(NAME scene_${_case} COMMAND forgedcc_scene_tests ${_case} warp)
    forgedcc_add_test(NAME scene_${_case}_hw COMMAND forgedcc_scene_tests ${_case} hardware)
    set_tests_properties(scene_${_case} scene_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 120)
    set_tests_properties(scene_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()

  # Views, hiding and sheets through forgedcc::render (renderer pipeline, stage 2b), on WARP and the hardware adapter.
  add_executable(forgedcc_view_tests render/test_views.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_view_tests)
  coredcc_target_flags(forgedcc_view_tests)
  forgedcc_gpu_runtime(forgedcc_view_tests)
  foreach(_case views hide sheet unreadable)
    forgedcc_add_test(NAME scene_${_case} COMMAND forgedcc_view_tests ${_case} warp)
    forgedcc_add_test(NAME scene_${_case}_hw COMMAND forgedcc_view_tests ${_case} hardware)
    set_tests_properties(scene_${_case} scene_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 120)
    set_tests_properties(scene_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()

  # The cut view through forgedcc::render (docs/plans/2026-12-19-cut-view.md, stage 2), on WARP and the hardware adapter.
  add_executable(forgedcc_cut_view_tests render/cut_view/test_cut_view.cc render/cut_view/parts.cc
    render/cut_view/pictures.cc render/cut_view/test_cut_rays.cc render/cut_view/test_cut_result.cc
    render/cut_view/test_cut_light.cc render/cut_view/test_cut_rooms.cc render/cut_view/test_cut_uvs.cc
    render/cut_view/test_cut_linked.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_cut_view_tests)
  target_include_directories(forgedcc_cut_view_tests SYSTEM PRIVATE
    "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/ubertopo/tests" "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/litestl/tests")
  coredcc_target_flags(forgedcc_cut_view_tests)
  forgedcc_gpu_runtime(forgedcc_cut_view_tests)
  foreach(_case settings result most warnings again sheet compare whole rays gaps far mirrored shadow look soft sky rooms
                rooms_by_point uvs hidden_edit linked linked_places linked_overlap)
    forgedcc_add_test(NAME cut_view_${_case} COMMAND forgedcc_cut_view_tests ${_case} warp)
    forgedcc_add_test(NAME cut_view_${_case}_hw COMMAND forgedcc_cut_view_tests ${_case} hardware)
    set_tests_properties(cut_view_${_case} cut_view_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 180)
    set_tests_properties(cut_view_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()

  # Generated objects, which procedural graphs make.
  add_subdirectory(render/generated)
  # Many copies of a mesh in one object.
  add_subdirectory(render/placements)
  add_subdirectory(render/gather/copies)
  add_subdirectory(render/relief)
  add_subdirectory(render/bent)

  # The render cache's pages (docs/plans/2026-12-24-mesh-gpu-packing.md, stage 2), on WARP and on the hardware adapter.
  add_executable(forgedcc_page_tests render/test_pages.cc render/harness.cc render/scene.cc render/reference.cc
    "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_page_tests forgedcc_renderer)
  coredcc_target_flags(forgedcc_page_tests)
  forgedcc_gpu_runtime(forgedcc_page_tests)
  foreach(_case random random_shadows random_cuts second_cut failed_frame)
    forgedcc_add_test(NAME render_pages_${_case} COMMAND forgedcc_page_tests ${_case} warp)
    forgedcc_add_test(NAME render_pages_${_case}_hw COMMAND forgedcc_page_tests ${_case} hardware)
    set_tests_properties(render_pages_${_case} render_pages_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 300)
    set_tests_properties(render_pages_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()

  # Objects in several materials (docs/plans/2026-12-24-object-materials.md, stage 1).
  add_executable(forgedcc_parts_tests render/test_parts.cc render/harness.cc render/scene.cc render/reference.cc
    "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_parts_tests forgedcc_renderer)
  coredcc_target_flags(forgedcc_parts_tests)
  forgedcc_gpu_runtime(forgedcc_parts_tests)
  foreach(_case pictures rotated rules random cut)
    forgedcc_add_test(NAME render_parts_${_case} COMMAND forgedcc_parts_tests ${_case} warp)
    forgedcc_add_test(NAME render_parts_${_case}_hw COMMAND forgedcc_parts_tests ${_case} hardware)
    set_tests_properties(render_parts_${_case} render_parts_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 300)
    set_tests_properties(render_parts_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()

  # Shading networks drawn (C4 N4): `compile` without a GPU, the rest on WARP and on the hardware adapter.
  add_executable(forgedcc_network_tests render/test_network.cc render/test_nodes.cc render/test_image_nodes.cc render/test_uv_nodes.cc render/node_reference.cc
    render/images/writers.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_network_tests)
  target_include_directories(forgedcc_network_tests PRIVATE "${PROJECT_SOURCE_DIR}/third_party")
  # UberTopo's test access, which writes UV layouts.
  target_include_directories(forgedcc_network_tests SYSTEM PRIVATE
    "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/ubertopo/tests" "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/litestl/tests")
  coredcc_target_flags(forgedcc_network_tests)
  forgedcc_gpu_runtime(forgedcc_network_tests)
  forgedcc_add_test(NAME network_compile COMMAND forgedcc_network_tests compile)
  forgedcc_add_test(NAME network_kept COMMAND forgedcc_network_tests kept)
  set_tests_properties(network_compile network_kept PROPERTIES LABELS render TIMEOUT 60)
  foreach(_case equal soft clamped casts group black versions nodes_geometry nodes_math nodes_vector nodes_mixcolor nodes_ramp
    nodes_noise nodes_values nodes_mix nodes_image nodes_image_sides nodes_image_blend nodes_image_missing
    nodes_image_transparent nodes_image_kept nodes_image_range nodes_image_clip_edge nodes_uv nodes_uv_image nodes_uv_shared nodes_uv_soft)
    forgedcc_add_test(NAME network_${_case} COMMAND forgedcc_network_tests ${_case} warp)
    forgedcc_add_test(NAME network_${_case}_hw COMMAND forgedcc_network_tests ${_case} hardware)
    set_tests_properties(network_${_case} network_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 120)
    set_tests_properties(network_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()

  # Subsurface scattering, stage 1: the members and the split (docs/plans/2026-12-21-subsurface-scattering.md).
  add_executable(forgedcc_scatter_tests render/test_scatter_split.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_scatter_tests)
  forgedcc_define_path(forgedcc_scatter_tests FORGEDCC_TEST_DATA "${CMAKE_CURRENT_SOURCE_DIR}/data")
  coredcc_target_flags(forgedcc_scatter_tests)
  forgedcc_gpu_runtime(forgedcc_scatter_tests)
  forgedcc_add_test(NAME scatter_members COMMAND forgedcc_scatter_tests members)
  forgedcc_add_test(NAME scatter_compile COMMAND forgedcc_scatter_tests compile)
  set_tests_properties(scatter_members scatter_compile PROPERTIES LABELS render TIMEOUT 60)
  forgedcc_add_test(NAME scatter_unchanged COMMAND forgedcc_scatter_tests unchanged warp)
  forgedcc_add_test(NAME scatter_unchanged_hw COMMAND forgedcc_scatter_tests unchanged hardware)
  forgedcc_add_test(NAME scatter_drawn COMMAND forgedcc_scatter_tests drawn warp)
  forgedcc_add_test(NAME scatter_drawn_hw COMMAND forgedcc_scatter_tests drawn hardware)
  set_tests_properties(scatter_unchanged scatter_unchanged_hw scatter_drawn scatter_drawn_hw
    PROPERTIES LABELS "render;gpu" TIMEOUT 120)
  set_tests_properties(scatter_unchanged_hw scatter_drawn_hw PROPERTIES SKIP_RETURN_CODE 77)

  add_executable(forgedcc_render_times render/times.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_render_times)
  coredcc_target_flags(forgedcc_render_times)
  forgedcc_gpu_runtime(forgedcc_render_times)
  # Several materials in one object against separate objects, run by hand.
  add_executable(forgedcc_parts_times render/parts_times.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_parts_times PRIVATE forgedcc_renderer)
  coredcc_target_flags(forgedcc_parts_times)
  forgedcc_gpu_runtime(forgedcc_parts_times)
  # Experiment B1 (renderer pipeline, stage 2b): the back-face pass's depth bias. Run by hand; not a test.
  # B16 of the scattering plan, run by hand: the two color modes side by side.
  add_executable(forgedcc_experiment_b16 render/experiment_b16.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_experiment_b16 PRIVATE forgedcc_renderer)
  coredcc_target_flags(forgedcc_experiment_b16)
  forgedcc_gpu_runtime(forgedcc_experiment_b16)
  add_executable(forgedcc_experiment_b1 render/experiment_b1.cc render/solids.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_experiment_b1 PRIVATE forgedcc_renderer)
  coredcc_target_flags(forgedcc_experiment_b1)
  forgedcc_gpu_runtime(forgedcc_experiment_b1)
  # Experiment B8 (renderer pipeline, stage 5): submitting 64 samples at 4096². Run by hand; not a test.
  add_executable(forgedcc_experiment_b8 render/experiment_b8.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_experiment_b8 PRIVATE forgedcc_gpu psapi)
  coredcc_target_flags(forgedcc_experiment_b8)
  forgedcc_gpu_runtime(forgedcc_experiment_b8)
  # Experiments B12 to B15 of the subsurface scattering plan: a prototype of its blur. Run by hand; not a test.
  add_executable(forgedcc_experiment_scatter render/experiment_scatter.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_experiment_scatter PRIVATE forgedcc_gpu)
  coredcc_target_flags(forgedcc_experiment_scatter)
  forgedcc_gpu_runtime(forgedcc_experiment_scatter)
  # The plan of a frame and the pool's sharing (renderer pipeline, stage 1): the renderer's pass list, no device.
  add_executable(forgedcc_pipeline_tests render/test_pipeline.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_pipeline_tests PRIVATE forgedcc_renderer)
  coredcc_target_flags(forgedcc_pipeline_tests)
  foreach(_case plan combinations lives samples)
    forgedcc_add_test(NAME pipeline_${_case} COMMAND forgedcc_pipeline_tests ${_case})
    set_tests_properties(pipeline_${_case} PROPERTIES LABELS render TIMEOUT 60)
  endforeach()

  # The pictures each renderer stage keeps (docs/renderer/README.md). Run by
  # hand before and after a change; docs/building.md says how.
  add_executable(forgedcc_render_dump render/dump.cc render/lights_v1.cc render/materials_v1.cc render/harness.cc render/scene.cc
    render/reference.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_render_dump forgedcc_renderer)
  forgedcc_define_path(forgedcc_render_dump FORGEDCC_TEST_DATA "${CMAKE_CURRENT_SOURCE_DIR}/data")
  coredcc_target_flags(forgedcc_render_dump)
  forgedcc_gpu_runtime(forgedcc_render_dump)

  foreach(_case lut main prepass shadow ibl_constant ibl_image ibl_bright msaa aces
    rules_unchanged rules_move rules_camera rules_mesh rules_membership rules_grow rules_program rules_destroy
    rules_cast rules_lights rules_quarters programs_equal programs_share programs_values programs_release programs_sessions
    programs_own_constant
    outputs_kept picture_off pool back_faces mirrored ao_plane ao_corner ao_direct ao_rod ao_settings
    faces_prepass lines_outline lines_smooth lines_cavity lines_sharpen lines_width post_plain
    cube_faces cube_small cube_far cube_graze cube_above cube_room cube_draws
    average_exact average_one average_rules average_data average_edge average_wide average_again
    area_light area_small area_sides area_switch area_odd area_version spot_edge
    soft_panel soft_low soft_contact soft_fit soft_many soft_near soft_spot soft_leak
    soft_rules soft_switch soft_same soft_data soft_sun soft_odd soft_again
    transparent_edge transparent_paths transparent_lines transparent_none hdr_mean hdr_file
    sky_even sky_gradient sky_spot sky_open sky_ao sky_soft sky_below sky_surfaces sky_stale sky_odd sky_output
    sky_again scatter_off scatter_even scatter_edge scatter_thin scatter_touching scatter_folded scatter_rim scatter_data
    scatter_again scatter_small scatter_parts scatter_parts_failed cached_frames)
    forgedcc_add_test(NAME render_${_case} COMMAND forgedcc_render_tests ${_case} warp)
    forgedcc_add_test(NAME render_${_case}_hw COMMAND forgedcc_render_tests ${_case} hardware)
    set_tests_properties(render_${_case} render_${_case}_hw PROPERTIES LABELS "gpu;render" TIMEOUT 180)
    set_tests_properties(render_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()
  # The cube cases check pixels against rays in C++, on two threads, skipping objects a ray can't reach: 8-22 s
  # here with clang, four at once (2026-12-22). Before that, over 180 s on CI's MSVC runner, where both adapters
  # are WARP; 600 s until CI has times for the new code (docs/plans/2026-12-22-cube-shadow-speed.md).
  foreach(_case cube_faces cube_small cube_far cube_graze cube_above cube_room)
    set_tests_properties(render_${_case} render_${_case}_hw PROPERTIES TIMEOUT 600)
  endforeach()
  # So do the soft shadow and sky cases, over many samples: at most 28 s here, up to 180 s there.
  foreach(_case soft_panel soft_low soft_many soft_odd soft_near soft_switch soft_sun sky_stale sky_open sky_soft
    sky_spot sky_odd sky_even sky_gradient)
    set_tests_properties(render_${_case} render_${_case}_hw PROPERTIES TIMEOUT 600)
  endforeach()
  # Five renderers one after the other, three of them compiling everything: 70 s here.
  set_tests_properties(render_cached_frames render_cached_frames_hw PROPERTIES TIMEOUT 600)
endif()

# Test executables build only in RelWithDebInfo (cmake/ForgedccTestPolicy.cmake).
forgedcc_test_targets(forgedcc_host_tests forgedcc_render_world_tests
  forgedcc_extract_tests forgedcc_extract_uvs_tests forgedcc_read_mesh_tests forgedcc_environment_tests forgedcc_gpu_tests forgedcc_disk_cache_tests forgedcc_render_tests forgedcc_image_tests
  forgedcc_scene_tests forgedcc_network_tests forgedcc_scatter_tests forgedcc_render_times forgedcc_render_dump
  forgedcc_pipeline_tests forgedcc_output_tests forgedcc_experiment_b1 forgedcc_experiment_b16 forgedcc_experiment_b8 forgedcc_experiment_scatter forgedcc_view_tests
  forgedcc_cast_groups_tests forgedcc_cube_fit_tests forgedcc_samples_tests forgedcc_mesh_pages_tests forgedcc_fit_ltc
  forgedcc_area_table_tests forgedcc_cut_view_tests forgedcc_page_tests forgedcc_parts_tests forgedcc_parts_times)

# The DLL and its tests must not each have their own copy of a variable (UberTopo's docs/building.md).
if(FORGEDCC_TESTS_SHARED)
  ut_scan_test_dll(forgedcc_check_shared_symbols forgedcc_tests_shared)
endif()
