# forgedcc's host and forgedcc.node (docs/plans/2026-12-01-s3-one-native-image.md).

add_library(forgedcc_host STATIC host/host.cc host/box.cc)
target_include_directories(forgedcc_host PUBLIC "${PROJECT_SOURCE_DIR}/source")
target_link_libraries(forgedcc_host PUBLIC coredcc_bind ubertopo_dcc binding_generators)
coredcc_target_flags(forgedcc_host)

# What coredcc_napi_addon does, written out: it names delay_load.cc through
# PROJECT_SOURCE_DIR, which is forgedcc's here. The hook lets one binary load in Node and NW.js.
lt_add_napi_addon(forgedcc_napi
  napi/addon.cc
  "${coredcc_SOURCE_DIR}/source/coredcc/bind/napi/delay_load.cc"
  "${FORGEDCC_NO_DIALOGS}")
target_link_libraries(forgedcc_napi PRIVATE forgedcc_host coredcc_bind_napi)
set_target_properties(forgedcc_napi PROPERTIES OUTPUT_NAME forgedcc)
coredcc_target_flags(forgedcc_napi)
if(WIN32)
  target_link_options(forgedcc_napi PRIVATE "LINKER:/DELAYLOAD:node.exe")
  target_link_libraries(forgedcc_napi PRIVATE delayimp.lib)
endif()
