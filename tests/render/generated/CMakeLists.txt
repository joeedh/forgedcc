# Generated objects through forgedcc::render (docs/plans/2026-12-25-generated-output.md), on WARP and on the hardware
# adapter. They read documents that UberTopo keeps.
add_executable(forgedcc_generated_tests document.cc test_bodies.cc test_cut.cc test_faces.cc test_generated.cc test_wires.cc "${FORGEDCC_NO_DIALOGS}")
forgedcc_link_host(forgedcc_generated_tests)
forgedcc_define_path(forgedcc_generated_tests FORGEDCC_KEPT_DOCUMENTS
  "${PROJECT_SOURCE_DIR}/extern/UberTopo/source/ubertopo/tests/data/proc/kept/documents")
coredcc_target_flags(forgedcc_generated_tests)
forgedcc_gpu_runtime(forgedcc_generated_tests)
forgedcc_test_targets(forgedcc_generated_tests)
forgedcc_gpu_test(scene_generated forgedcc_generated_tests CASES kept same states undo bounced wires wires_cut two_documents
  faces faces_line face_versions cut cut_poles cut_mirrored bodies)
