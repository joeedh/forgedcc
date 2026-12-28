# The kit `render` (C3 step 2) in a bare coredcc Runtime: no forgedcc host, no UberTopo.
add_executable(forgedcc_renderkit_tests test_renderkit.cc test_light_units.cc test_light_area.cc test_nothing_to_do.cc
  ../render/lights_v1.cc "${FORGEDCC_NO_DIALOGS}")
# coredcc_bind for the catalog, which light_alias reads.
target_link_libraries(forgedcc_renderkit_tests PRIVATE forgedcc_renderkit coredcc_bind)
forgedcc_define_path(forgedcc_renderkit_tests FORGEDCC_TEST_DATA "${PROJECT_SOURCE_DIR}/tests/data")
coredcc_target_flags(forgedcc_renderkit_tests)
foreach(_case kit material discard save assign object_shadows duplicate light light_v1 light_alias light_v2 light_area camera network nodes
    newNetwork image nothing_to_do)
  forgedcc_add_test(NAME renderkit_${_case} COMMAND forgedcc_renderkit_tests ${_case})
  set_tests_properties(renderkit_${_case} PROPERTIES LABELS renderkit TIMEOUT 60)
endforeach()

# render.MaterialSlot's materials by name (docs/plans/2026-12-24-object-materials.md, stage 2).
add_executable(forgedcc_material_names_tests test_material_names.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_material_names_tests PRIVATE forgedcc_renderkit)
forgedcc_define_path(forgedcc_material_names_tests FORGEDCC_TEST_DATA "${PROJECT_SOURCE_DIR}/tests/data")
coredcc_target_flags(forgedcc_material_names_tests)
foreach(_case rule missing assign remembered path v1 save damaged copies)
  forgedcc_add_test(NAME renderkit_names_${_case} COMMAND forgedcc_material_names_tests ${_case})
  set_tests_properties(renderkit_names_${_case} PROPERTIES LABELS renderkit TIMEOUT 60)
endforeach()

# render.SmoothNormals, the limit for averaged normals.
add_executable(forgedcc_renderkit_smooth_tests test_smooth_normals.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_renderkit_smooth_tests PRIVATE forgedcc_renderkit)
coredcc_target_flags(forgedcc_renderkit_smooth_tests)
foreach(_case command refused save)
  forgedcc_add_test(NAME renderkit_smooth_${_case} COMMAND forgedcc_renderkit_smooth_tests ${_case})
  set_tests_properties(renderkit_smooth_${_case} PROPERTIES LABELS renderkit TIMEOUT 60)
endforeach()

# Its sources include nothing of forgedcc or UberTopo; the planted directory proves the scan can fail.
forgedcc_add_test(NAME renderkit_scan COMMAND "${CMAKE_COMMAND}" "-DDIR=${PROJECT_SOURCE_DIR}/kits/renderkit"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/scan_includes.cmake")
forgedcc_add_test(NAME renderkit_scan_planted COMMAND "${CMAKE_COMMAND}" "-DDIR=${CMAKE_CURRENT_SOURCE_DIR}/planted"
  -P "${CMAKE_CURRENT_SOURCE_DIR}/scan_includes.cmake")
set_tests_properties(renderkit_scan renderkit_scan_planted PROPERTIES LABELS renderkit TIMEOUT 60)
set_tests_properties(renderkit_scan_planted PROPERTIES WILL_FAIL TRUE)

# Test executables build only in RelWithDebInfo (cmake/ForgedccTestPolicy.cmake).
forgedcc_test_targets(forgedcc_renderkit_tests forgedcc_material_names_tests forgedcc_renderkit_smooth_tests)
