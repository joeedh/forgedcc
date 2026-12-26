# Relief from normal maps and heights (docs/plans/2026-12-26-normal-and-height-maps.md), each case on WARP and on the
# hardware adapter, which exits 77 (skipped) on a machine without one.
add_executable(forgedcc_relief_tests main.cc test_normal_map.cc test_light.cc test_frames.cc test_bump_step.cc test_bump.cc
  test_bump_stack.cc test_distance.cc relief_reference.cc
  ../node_reference.cc ../reference.cc ../harness.cc ../images/writers.cc "${FORGEDCC_NO_DIALOGS}")
# As in ../../CMakeLists.txt, whose properties hold only for its own folder's targets.
set_source_files_properties(../images/writers.cc PROPERTIES COMPILE_OPTIONS "/W0;/WX-"
  COMPILE_DEFINITIONS "_CRT_SECURE_NO_WARNINGS")
target_link_libraries(forgedcc_relief_tests PRIVATE forgedcc_host)
target_include_directories(forgedcc_relief_tests PRIVATE "${PROJECT_SOURCE_DIR}/third_party")
# UberTopo's test access, which writes UV layouts.
target_include_directories(forgedcc_relief_tests SYSTEM PRIVATE
  "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/ubertopo/tests" "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/litestl/tests")
coredcc_target_flags(forgedcc_relief_tests)
forgedcc_gpu_runtime(forgedcc_relief_tests)
forgedcc_test_targets(forgedcc_relief_tests)
# Pictures for people, and times, both run by hand (docs/building.md).
foreach(_program pictures times)
  add_executable(forgedcc_relief_${_program} ${_program}.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_relief_${_program} PRIVATE forgedcc_host)
  coredcc_target_flags(forgedcc_relief_${_program})
  forgedcc_gpu_runtime(forgedcc_relief_${_program})
  forgedcc_test_targets(forgedcc_relief_${_program})
endforeach()
foreach(_case box blend flat through notes lit odd mixed same soft sky bounced
    angles heights waves streaks stack finite bump_notes growth lost distant polished)
  forgedcc_add_test(NAME relief_${_case} COMMAND forgedcc_relief_tests ${_case} warp)
  forgedcc_add_test(NAME relief_${_case}_hw COMMAND forgedcc_relief_tests ${_case} hardware)
  set_tests_properties(relief_${_case} relief_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 180)
  set_tests_properties(relief_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
endforeach()
