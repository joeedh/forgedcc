# Bounced light, gathered on the CPU (docs/plans/2026-12-24-bounced-light.md, stage 1). No GPU. The first program, run by
# hand, tells how long it takes and how exact it is; the second has the tests.
add_library(forgedcc_gather_worlds STATIC EXCLUDE_FROM_ALL maker.cc worlds.cc
  reference.cc)
target_link_libraries(forgedcc_gather_worlds PUBLIC forgedcc_gather)
coredcc_target_flags(forgedcc_gather_worlds)
add_executable(forgedcc_gather_times times.cc checks.cc "${FORGEDCC_NO_DIALOGS}")
add_executable(forgedcc_gather_tests test_gather.cc test_known.cc test_rooms.cc
  test_walls.cc test_objects.cc test_kept.cc "${FORGEDCC_NO_DIALOGS}")
foreach(_target forgedcc_gather_times forgedcc_gather_tests)
  target_link_libraries(${_target} PRIVATE forgedcc_gather_worlds)
  coredcc_target_flags(${_target})
  forgedcc_test_targets(${_target})
endforeach()
foreach(_case box plane lamps picture exposure windows panels hanging small_panels sized units house walls gap hidden parts shadowless mirrored open
  sphere kept threads limits)
  forgedcc_add_test(NAME render_gather_${_case} COMMAND forgedcc_gather_tests ${_case})
  set_tests_properties(render_gather_${_case} PROPERTIES LABELS render TIMEOUT 300)
endforeach()
# `forgedcc_gather_tests long`, by hand: the rooms with ten times the paths, 14 minutes on GitHub's machines.
# A shading network's average colors, from a document's network to the surface that a ray meets. No GPU.
add_executable(forgedcc_gather_average_tests test_average.cc "${FORGEDCC_NO_DIALOGS}")
forgedcc_link_host(forgedcc_gather_average_tests forgedcc_extract forgedcc_gather)
coredcc_target_flags(forgedcc_gather_average_tests)
forgedcc_test_targets(forgedcc_gather_average_tests)
forgedcc_add_test(NAME render_gather_networks COMMAND forgedcc_gather_average_tests)
set_tests_properties(render_gather_networks PROPERTIES LABELS render TIMEOUT 60)
