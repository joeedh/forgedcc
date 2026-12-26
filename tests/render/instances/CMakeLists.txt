# Lists of copies from a document's blocks (docs/renderer/copies.md), with a test block. First, what the extractor makes of
# them: no GPU.
add_executable(forgedcc_instances_tests test_instances.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_instances_tests PRIVATE forgedcc_host forgedcc_extract)
coredcc_target_flags(forgedcc_instances_tests)
forgedcc_test_targets(forgedcc_instances_tests)
foreach(_case rule parts shared uvs changes own empty bad failing limits worlds listed)
  forgedcc_add_test(NAME render_instances_${_case} COMMAND forgedcc_instances_tests ${_case})
  set_tests_properties(render_instances_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()

# Their pictures through forgedcc::render, on WARP and on the hardware adapter.
if(FORGEDCC_GPU)
  add_executable(forgedcc_scene_instances_tests test_scene_instances.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_scene_instances_tests PRIVATE forgedcc_host)
  coredcc_target_flags(forgedcc_scene_instances_tests)
  forgedcc_gpu_runtime(forgedcc_scene_instances_tests)
  forgedcc_test_targets(forgedcc_scene_instances_tests)
  foreach(_case drawn cut empty left_out)
    forgedcc_add_test(NAME scene_instances_${_case} COMMAND forgedcc_scene_instances_tests ${_case} warp)
    forgedcc_add_test(NAME scene_instances_${_case}_hw COMMAND forgedcc_scene_instances_tests ${_case} hardware)
    set_tests_properties(scene_instances_${_case} scene_instances_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 120)
    set_tests_properties(scene_instances_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()

  # Which copy a pixel shows: against coredcc's pick, in compared renders, and in outlines, cavity and scattering.
  add_executable(forgedcc_which_copy_tests test_which_copy.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_which_copy_tests PRIVATE forgedcc_host)
  coredcc_target_flags(forgedcc_which_copy_tests)
  forgedcc_gpu_runtime(forgedcc_which_copy_tests)
  forgedcc_test_targets(forgedcc_which_copy_tests)
  foreach(_case pick compare lines scatter)
    forgedcc_add_test(NAME which_copy_${_case} COMMAND forgedcc_which_copy_tests ${_case} warp)
    forgedcc_add_test(NAME which_copy_${_case}_hw COMMAND forgedcc_which_copy_tests ${_case} hardware)
    set_tests_properties(which_copy_${_case} which_copy_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 120)
    set_tests_properties(which_copy_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()

  # Copies in the cut view.
  add_executable(forgedcc_cut_instances_tests test_cut_instances.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_cut_instances_tests PRIVATE forgedcc_host)
  coredcc_target_flags(forgedcc_cut_instances_tests)
  forgedcc_gpu_runtime(forgedcc_cut_instances_tests)
  forgedcc_test_targets(forgedcc_cut_instances_tests)
  foreach(_case pick compare lines scatter turns)
    forgedcc_add_test(NAME cut_instances_${_case} COMMAND forgedcc_cut_instances_tests ${_case} warp)
    forgedcc_add_test(NAME cut_instances_${_case}_hw COMMAND forgedcc_cut_instances_tests ${_case} hardware)
    set_tests_properties(cut_instances_${_case} cut_instances_${_case}_hw PROPERTIES LABELS "render;gpu" TIMEOUT 120)
    set_tests_properties(cut_instances_${_case}_hw PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()

  # Its times, run by hand (docs/building.md).
  add_executable(forgedcc_instances_times instances_times.cc ../placements/copies.cc ../placements/power_line.cc ../harness.cc
    ../scene.cc ../reference.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_instances_times PRIVATE forgedcc_host forgedcc_extract forgedcc_renderer)
  coredcc_target_flags(forgedcc_instances_times)
  forgedcc_gpu_runtime(forgedcc_instances_times)
  forgedcc_test_targets(forgedcc_instances_times)

  # Pictures of a cut through many copies, for people.
  add_executable(forgedcc_cut_copies_pictures pictures.cc "${FORGEDCC_NO_DIALOGS}")
  target_link_libraries(forgedcc_cut_copies_pictures PRIVATE forgedcc_host)
  coredcc_target_flags(forgedcc_cut_copies_pictures)
  forgedcc_gpu_runtime(forgedcc_cut_copies_pictures)
  forgedcc_test_targets(forgedcc_cut_copies_pictures)
endif()
