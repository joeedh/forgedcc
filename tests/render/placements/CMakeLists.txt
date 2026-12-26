# Many copies of a mesh in one object (docs/renderer/copies.md). First, how a list becomes clumps: no GPU.
add_executable(forgedcc_placements_tests test_placements.cc copies.cc ../harness.cc ../scene.cc ../reference.cc
  "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_placements_tests PRIVATE forgedcc_host forgedcc_renderer)
coredcc_target_flags(forgedcc_placements_tests)
forgedcc_gpu_runtime(forgedcc_placements_tests)
forgedcc_test_targets(forgedcc_placements_tests)
foreach(_case groups clumps far refused readers)
  forgedcc_add_test(NAME render_placements_${_case} COMMAND forgedcc_placements_tests ${_case})
  set_tests_properties(render_placements_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()

# Drawn, against an object for each copy, on WARP and on the hardware adapter.
add_executable(forgedcc_copies_tests test_copies.cc copies.cc power_line.cc ../harness.cc ../scene.cc ../reference.cc
  "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_copies_tests PRIVATE forgedcc_host forgedcc_renderer)
coredcc_target_flags(forgedcc_copies_tests)
forgedcc_gpu_runtime(forgedcc_copies_tests)
forgedcc_test_targets(forgedcc_copies_tests)
foreach(_case match counts box flat shadows rules random power_line guards)
  forgedcc_add_test(NAME render_copies_${_case} COMMAND forgedcc_copies_tests ${_case} warp)
  forgedcc_add_test(NAME render_copies_${_case}_hw COMMAND forgedcc_copies_tests ${_case} hardware)
  set_tests_properties(render_copies_${_case} render_copies_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 300)
  set_tests_properties(render_copies_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
endforeach()

# The prototype of copies in bounced light, run by hand; the second counts what rays do.
foreach(_kind "" _counted)
  set(_exe forgedcc_gathered_copies_times${_kind})
  add_executable(${_exe} gathered_copies_times.cc copies.cc power_line.cc ../harness.cc ../scene.cc ../reference.cc
    "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(${_exe} PRIVATE forgedcc_gather${_kind} forgedcc_host forgedcc_renderer)
  coredcc_target_flags(${_exe})
  forgedcc_gpu_runtime(${_exe})
  forgedcc_test_targets(${_exe})
endforeach()

# The pressure test of the plan for copies in bounced light, run by hand.
add_executable(forgedcc_pressure_copies pressure_copies.cc copies.cc power_line.cc ../harness.cc ../scene.cc ../reference.cc
  "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_pressure_copies PRIVATE forgedcc_gather forgedcc_host forgedcc_renderer)
coredcc_target_flags(forgedcc_pressure_copies)
forgedcc_gpu_runtime(forgedcc_pressure_copies)
forgedcc_test_targets(forgedcc_pressure_copies)

# Their times, uncut and cut, run by hand (docs/building.md).
foreach(_exe copies_times cut_copies_times)
  add_executable(forgedcc_${_exe} ${_exe}.cc copies.cc power_line.cc ../harness.cc ../scene.cc ../reference.cc
    "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_${_exe} PRIVATE forgedcc_host forgedcc_renderer)
  coredcc_target_flags(forgedcc_${_exe})
  forgedcc_gpu_runtime(forgedcc_${_exe})
  forgedcc_test_targets(forgedcc_${_exe})
endforeach()
