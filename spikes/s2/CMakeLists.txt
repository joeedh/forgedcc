# S2's probe: Slang to WGSL, run on Dawn (docs/plans/2026-12-01-s2-slang-wgsl-dawn.md).
# forgedcc_s2 is the spike code; forgedcc.node links it for forgedcc::gpuProbe (step 6).
add_library(forgedcc_s2 STATIC networks.cc checks.cc picture.cc timing.cc gpu_probe.cc)
target_include_directories(forgedcc_s2 PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(forgedcc_s2 PUBLIC forgedcc_gpu coredcc_bind)
coredcc_target_flags(forgedcc_s2)

add_executable(s2_probe s2_probe.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(s2_probe PRIVATE forgedcc_s2)
forgedcc_define_path(s2_probe S2_SHADER_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
coredcc_target_flags(s2_probe)
# With the tests, which have the GPU's DLLs in their folder.
set_target_properties(s2_probe PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/tests")
forgedcc_gpu_runtime(s2_probe)
# Step 1; steps 1 to 4 on WARP (and the GPU, where there is one); step 1 and the times, which
# fail only on an error.
forgedcc_add_test(NAME s2_wgsl COMMAND s2_probe wgsl)
forgedcc_add_test(NAME s2_dawn COMMAND s2_probe dawn)
forgedcc_add_test(NAME s2_timing COMMAND s2_probe timing)
set_tests_properties(s2_wgsl s2_dawn s2_timing PROPERTIES LABELS gpu)
forgedcc_test_targets(s2_probe)
