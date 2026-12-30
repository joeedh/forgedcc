# Lists of copies from a document's blocks (docs/renderer/copies.md), with a test block. First, what the extractor makes of
# them: no GPU.
add_executable(forgedcc_instances_tests test_instances.cc "${FORGEDCC_NO_DIALOGS}")
forgedcc_link_host(forgedcc_instances_tests forgedcc_extract)
coredcc_target_flags(forgedcc_instances_tests)
forgedcc_test_targets(forgedcc_instances_tests)
foreach(_case rule parts shared uvs changes own empty bad failing limits worlds listed)
  forgedcc_add_test(NAME render_instances_${_case} COMMAND forgedcc_instances_tests ${_case})
  set_tests_properties(render_instances_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()

# Their pictures through forgedcc::render, on WARP and on the hardware adapter.
if(FORGEDCC_GPU)
  add_executable(forgedcc_scene_instances_tests test_scene_instances.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_scene_instances_tests)
  coredcc_target_flags(forgedcc_scene_instances_tests)
  forgedcc_gpu_runtime(forgedcc_scene_instances_tests)
  forgedcc_test_targets(forgedcc_scene_instances_tests)
  forgedcc_gpu_test(scene_instances forgedcc_scene_instances_tests CASES drawn cut empty left_out)

  # Which copy a pixel shows: against coredcc's pick, in compared renders, and in outlines, cavity and scattering.
  add_executable(forgedcc_which_copy_tests test_which_copy.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_which_copy_tests)
  coredcc_target_flags(forgedcc_which_copy_tests)
  forgedcc_gpu_runtime(forgedcc_which_copy_tests)
  forgedcc_test_targets(forgedcc_which_copy_tests)
  forgedcc_gpu_test(which_copy forgedcc_which_copy_tests CASES pick compare lines scatter)

  # Copies in the cut view.
  add_executable(forgedcc_cut_instances_tests test_cut_instances.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_cut_instances_tests)
  coredcc_target_flags(forgedcc_cut_instances_tests)
  forgedcc_gpu_runtime(forgedcc_cut_instances_tests)
  forgedcc_test_targets(forgedcc_cut_instances_tests)
  forgedcc_gpu_test(cut_instances forgedcc_cut_instances_tests CASES pick compare lines scatter turns)

  # Its times, run by hand (docs/building.md).
  add_executable(forgedcc_instances_times instances_times.cc ../placements/copies.cc ../placements/power_line.cc ../harness.cc
    ../scene.cc ../reference.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_instances_times forgedcc_extract forgedcc_renderer)
  coredcc_target_flags(forgedcc_instances_times)
  forgedcc_gpu_runtime(forgedcc_instances_times)
  forgedcc_test_targets(forgedcc_instances_times)

  # Pictures of a cut through many copies, for people.
  add_executable(forgedcc_cut_copies_pictures pictures.cc "${FORGEDCC_NO_DIALOGS}")
  forgedcc_link_host(forgedcc_cut_copies_pictures)
  coredcc_target_flags(forgedcc_cut_copies_pictures)
  forgedcc_gpu_runtime(forgedcc_cut_copies_pictures)
  forgedcc_test_targets(forgedcc_cut_copies_pictures)
endif()
