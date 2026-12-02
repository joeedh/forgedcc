# S2's probe: Slang to WGSL, run on Dawn (docs/plans/2026-12-01-s2-slang-wgsl-dawn.md).
add_executable(s2_probe s2_probe.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(s2_probe PRIVATE forgedcc_gpu)
coredcc_target_flags(s2_probe)
forgedcc_gpu_runtime(s2_probe)
add_test(NAME s2_probe COMMAND s2_probe)
set_tests_properties(s2_probe PROPERTIES LABELS gpu)
