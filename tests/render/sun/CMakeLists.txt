# The sun's shadow on ground that reaches far (docs/plans/2026-12-26-sun-shadows-on-large-objects.md). First its fit: no GPU.
add_executable(forgedcc_sun_fit_tests test_fit.cc tile.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_sun_fit_tests PRIVATE forgedcc_render)
coredcc_target_flags(forgedcc_sun_fit_tests)
forgedcc_test_targets(forgedcc_sun_fit_tests)
foreach(_case covers steady switch slices groups)
  forgedcc_add_test(NAME render_sun_${_case} COMMAND forgedcc_sun_fit_tests ${_case})
  set_tests_properties(render_sun_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()
# The same fit as the plain one, to the bit.
add_executable(forgedcc_sun_same_tests test_same_fit.cc plain_fit.cc tile.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_sun_same_tests PRIVATE forgedcc_render)
coredcc_target_flags(forgedcc_sun_same_tests)
forgedcc_test_targets(forgedcc_sun_same_tests)
forgedcc_add_test(NAME render_sun_same COMMAND forgedcc_sun_same_tests worlds)
set_tests_properties(render_sun_same PROPERTIES LABELS render TIMEOUT 60)
if(NOT FORGEDCC_GPU)
  return()
endif()

# Drawn, against rays, on WARP and on the hardware adapter. The second program, run by hand, has its tables and times
# (docs/building.md).
add_executable(forgedcc_sun_tests test_sun_shadows.cc plain_fit.cc bench.cc truth.cc tile.cc ../harness.cc ../reference.cc
  "${FORGEDCC_NO_DIALOGS}")
add_executable(forgedcc_sun_times sun_times.cc bench.cc truth.cc tile.cc "${FORGEDCC_NO_DIALOGS}")
foreach(_target forgedcc_sun_tests forgedcc_sun_times)
  target_link_libraries(${_target} PRIVATE forgedcc_renderer forgedcc_gather)
  coredcc_target_flags(${_target})
  forgedcc_gpu_runtime(${_target})
  forgedcc_test_targets(${_target})
endforeach()
forgedcc_gpu_test(render_sun forgedcc_sun_tests CASES tile scenes wide square wall again kept)
