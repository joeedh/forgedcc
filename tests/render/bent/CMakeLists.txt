# Lines on bent, twisted and smoothed meshes (docs/plans/2026-12-28-shading-bent-meshes.md), each case on WARP and on the
# hardware adapter, which exits 77 (skipped) on a machine without one.
add_executable(forgedcc_bent_tests test_bent_lines.cc shapes.cc judge.cc ../solids.cc ../scene.cc ../harness.cc
  ../reference.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_bent_tests PRIVATE forgedcc_renderer)
coredcc_target_flags(forgedcc_bent_tests)
forgedcc_gpu_runtime(forgedcc_bent_tests)
forgedcc_test_targets(forgedcc_bent_tests)
foreach(_case shapes crests far cavity)
  forgedcc_add_test(NAME bent_${_case} COMMAND forgedcc_bent_tests ${_case} warp)
  forgedcc_add_test(NAME bent_${_case}_hw COMMAND forgedcc_bent_tests ${_case} hardware)
  set_tests_properties(bent_${_case} bent_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 180)
  set_tests_properties(bent_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
endforeach()
