# forgedcc's host and forgedcc.node (docs/plans/2026-12-01-s3-one-native-image.md).

add_library(forgedcc_host STATIC host/host.cc host/box.cc)
target_include_directories(forgedcc_host PUBLIC "${PROJECT_SOURCE_DIR}/source")
target_link_libraries(forgedcc_host PUBLIC coredcc_bind ubertopo_dcc binding_generators)
coredcc_target_flags(forgedcc_host)

# The delay-load hook lets one binary load in Node and in NW.js. The CRT's dialogs are off:
# an abort must end an agent's run with its message, not wait for a click.
coredcc_napi_addon(forgedcc_napi OUTPUT_NAME forgedcc
  SOURCES napi/addon.cc "${FORGEDCC_NO_DIALOGS}"
  DEPS forgedcc_host)
