# forgedcc's own tests (docs/plans/2026-12-01-s3-one-native-image.md).
find_program(FORGEDCC_NODE node REQUIRED)

# forgedcc.node under plain Node, through coredcc's TS layer. Needs `npm ci` in tests/node,
# or it exits 77 (not run), which tools/s3.mjs counts as a failure.
add_test(NAME forgedcc_smoke
  COMMAND "${FORGEDCC_NODE}" "${CMAKE_CURRENT_SOURCE_DIR}/node/run.mjs"
    --addon $<TARGET_FILE:forgedcc_napi>
    --out "${CMAKE_CURRENT_BINARY_DIR}/smoke/$<CONFIG>")
set_tests_properties(forgedcc_smoke PROPERTIES LABELS forgedcc SKIP_RETURN_CODE 77 TIMEOUT 300)
