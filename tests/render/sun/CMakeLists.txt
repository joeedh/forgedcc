# The sun's shadow on ground that reaches far (docs/plans/2026-12-26-sun-shadows-on-large-objects.md). First its fit: no GPU.
add_executable(forgedcc_sun_fit_tests test_fit.cc tile.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_sun_fit_tests PRIVATE forgedcc_render)
coredcc_target_flags(forgedcc_sun_fit_tests)
forgedcc_test_targets(forgedcc_sun_fit_tests)
foreach(_case covers steady switch slices groups)
  forgedcc_add_test(NAME render_sun_${_case} COMMAND forgedcc_sun_fit_tests ${_case})
  set_tests_properties(render_sun_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()
