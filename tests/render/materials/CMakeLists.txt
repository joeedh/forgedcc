# Materials by name (docs/materials.md). First, what the extractor makes of a mesh whose triangles have names: no GPU.
add_executable(forgedcc_named_parts_tests test_named_parts.cc "${FORGEDCC_NO_DIALOGS}")
forgedcc_link_host(forgedcc_named_parts_tests forgedcc_extract)
coredcc_target_flags(forgedcc_named_parts_tests)
forgedcc_test_targets(forgedcc_named_parts_tests)
foreach(_case parts rule plain shared edits unused assigned limits failing uvs lines)
  forgedcc_add_test(NAME render_named_parts_${_case} COMMAND forgedcc_named_parts_tests ${_case})
  set_tests_properties(render_named_parts_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()

# Pictures of such objects through forgedcc::render, on WARP and on the hardware adapter.
if(FORGEDCC_GPU)
  add_executable(forgedcc_scene_materials_tests test_scene_materials.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_scene_materials_tests)
  coredcc_target_flags(forgedcc_scene_materials_tests)
  forgedcc_gpu_runtime(forgedcc_scene_materials_tests)
  forgedcc_test_targets(forgedcc_scene_materials_tests)
  forgedcc_gpu_test(scene_materials forgedcc_scene_materials_tests CASES whole cut)
endif()
