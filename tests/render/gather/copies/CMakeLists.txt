# Bounced light with copies (docs/plans/2026-12-26-copies-in-bounced-light.md). No GPU. The second program, run by hand, tells
# how long it takes (docs/building.md).
set(_shared forest.cc mixed.cc ../../placements/copies.cc ../../placements/power_line.cc ../../harness.cc ../../scene.cc
  ../../reference.cc "${FORGEDCC_NO_DIALOGS}")
add_executable(forgedcc_gather_copies_tests test_copies.cc test_rays.cc test_light.cc test_kept.cc test_limits.cc ${_shared})
add_executable(forgedcc_gathered_copies_times times.cc ${_shared})
foreach(_target forgedcc_gather_copies_tests forgedcc_gathered_copies_times)
  target_link_libraries(${_target} PRIVATE forgedcc_host forgedcc_renderer forgedcc_gather_worlds)
  coredcc_target_flags(${_target})
  forgedcc_gpu_runtime(${_target})
  forgedcc_test_targets(${_target})
endforeach()
foreach(_case rays parents thin light forest paths chance threads kept planes limits flat)
  forgedcc_add_test(NAME render_gather_copies_${_case} COMMAND forgedcc_gather_copies_tests ${_case})
  set_tests_properties(render_gather_copies_${_case} PROPERTIES LABELS render TIMEOUT 300)
endforeach()
