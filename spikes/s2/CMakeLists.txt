# S2's probe: Slang to WGSL, run on Dawn (docs/plans/2026-12-01-s2-slang-wgsl-dawn.md).
add_executable(s2_probe s2_probe.cc networks.cc pipelines.cc checks.cc picture.cc timing.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(s2_probe PRIVATE forgedcc_gpu)
target_compile_definitions(s2_probe PRIVATE "S2_SHADER_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/shaders\"")
coredcc_target_flags(s2_probe)
forgedcc_gpu_runtime(s2_probe)
# Step 1; steps 1 to 4 on WARP (and the GPU, where there is one); step 1 and the times, which
# fail only on an error.
add_test(NAME s2_wgsl COMMAND s2_probe wgsl)
add_test(NAME s2_dawn COMMAND s2_probe dawn)
add_test(NAME s2_timing COMMAND s2_probe timing)
set_tests_properties(s2_wgsl s2_dawn s2_timing PROPERTIES LABELS gpu)
