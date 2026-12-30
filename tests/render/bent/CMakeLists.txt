# Lines on bent, twisted and smoothed meshes (docs/plans/2026-12-28-shading-bent-meshes.md), each case on WARP and on the
# hardware adapter, which exits 77 (skipped) on a machine without one.
add_executable(forgedcc_bent_tests test_bent_lines.cc shapes.cc judge.cc ../solids.cc ../scene.cc ../harness.cc
  ../reference.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_bent_tests PRIVATE forgedcc_renderer)
coredcc_target_flags(forgedcc_bent_tests)
forgedcc_gpu_runtime(forgedcc_bent_tests)
forgedcc_test_targets(forgedcc_bent_tests)
forgedcc_gpu_test(bent forgedcc_bent_tests CASES shapes crests far cavity)
