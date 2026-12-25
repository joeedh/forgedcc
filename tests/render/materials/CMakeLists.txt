# Materials by name (docs/materials.md): what the extractor makes of a mesh whose triangles have names. No GPU.
add_executable(forgedcc_named_parts_tests test_named_parts.cc "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_named_parts_tests PRIVATE forgedcc_host forgedcc_extract)
coredcc_target_flags(forgedcc_named_parts_tests)
forgedcc_test_targets(forgedcc_named_parts_tests)
foreach(_case parts rule plain shared edits unused assigned limits failing uvs lines)
  forgedcc_add_test(NAME render_named_parts_${_case} COMMAND forgedcc_named_parts_tests ${_case})
  set_tests_properties(render_named_parts_${_case} PROPERTIES LABELS render TIMEOUT 60)
endforeach()
