# Bounced light in the renderer (docs/plans/2026-12-24-bounced-light.md, stage 2), each case on WARP and on the hardware
# adapter, which exits 77 (skipped) on a machine without one.
# The second program, run by hand, draws pictures for people and tells what a frame costs.
add_executable(forgedcc_bounced_tests test_bounced.cc test_light.cc test_kept.cc test_with.cc test_copies.cc
  ../placements/copies.cc bench.cc ../harness.cc ../scene.cc ../reference.cc "${FORGEDCC_NO_DIALOGS}")
add_executable(forgedcc_bounced_pictures pictures.cc
  bench.cc ../harness.cc ../scene.cc ../reference.cc "${FORGEDCC_NO_DIALOGS}")
foreach(_target forgedcc_bounced_tests forgedcc_bounced_pictures)
  target_link_libraries(${_target} PRIVATE forgedcc_renderer forgedcc_cut forgedcc_gather_worlds)
  coredcc_target_flags(${_target})
  forgedcc_gpu_runtime(${_target})
  forgedcc_test_targets(${_target})
endforeach()
foreach(_case rooms railings blinds walls sizes parts unchanged changes documents views limits accumulated sky ao scatter
  network transparent soft cut share copies copies_centre copies_warned)
  forgedcc_add_test(NAME render_bounced_${_case} COMMAND forgedcc_bounced_tests ${_case} warp)
  forgedcc_add_test(NAME render_bounced_${_case}_hw COMMAND forgedcc_bounced_tests ${_case} hardware)
  set_tests_properties(render_bounced_${_case} render_bounced_${_case}_hw PROPERTIES LABELS "gpu;render" TIMEOUT 300)
  set_tests_properties(render_bounced_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
endforeach()
