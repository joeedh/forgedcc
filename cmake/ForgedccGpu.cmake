# Dawn, DXC and Slang, prebuilt and pinned in tools/gpu-deps.json (S2,
# docs/plans/2026-12-01-s2-slang-wgsl-dawn.md). Defines, when FORGEDCC_GPU is on:
# - forgedcc_dawn: Dawn's static library linked into a DLL that exports webgpu.h's functions,
#   built with the release CRT in every configuration (Dawn's objects need it);
# - FORGEDCC_DAWN_INCLUDE, FORGEDCC_SLANG_INCLUDE, FORGEDCC_SLANG_IMPLIB;
# - forgedcc_gpu_runtime(<target>): copies the DLLs a GPU target loads beside it.

option(FORGEDCC_GPU "Build the GPU code: Dawn, DXC and Slang (run node tools/install-gpu-deps.mjs)" ON)
if(NOT FORGEDCC_GPU)
  return()
endif()
if(NOT WIN32)
  message(FATAL_ERROR "FORGEDCC_GPU: the pinned packages are Windows builds")
endif()

file(READ "${PROJECT_SOURCE_DIR}/tools/gpu-deps.json" _gpu_pins)
foreach(_pkg dawn dxc slang)
  string(JSON _dir GET "${_gpu_pins}" ${_pkg} dir)
  string(JSON _sha GET "${_gpu_pins}" ${_pkg} sha256)
  set(_root "${FORGEDCC_DEPS}/${_dir}")
  set(_marker "")
  if(EXISTS "${_root}/.pin.json")
    file(READ "${_root}/.pin.json" _marker)
  endif()
  if(NOT _marker MATCHES "${_sha}")
    message(FATAL_ERROR "The GPU package '${_pkg}' isn't installed at ${_root}, or is another version: "
      "run `node tools/install-gpu-deps.mjs` (or configure with -DFORGEDCC_GPU=OFF).")
  endif()
  string(TOUPPER ${_pkg} _up)
  set(FORGEDCC_${_up}_ROOT "${_root}")
endforeach()

# A newer MSVC than the toolset can leave Dawn's STL references unresolved.
string(JSON _dawn_msvc GET "${_gpu_pins}" dawn msvc)
string(REGEX REPLACE "^([0-9]+)\\.([0-9]+)\\..*$" "\\1\\2" _dawn_msc_ver "${_dawn_msvc}")
if(MSVC_VERSION LESS _dawn_msc_ver)
  message(FATAL_ERROR "Dawn was built by MSVC ${_dawn_msvc}; this toolset is _MSC_VER ${MSVC_VERSION}. "
    "Update Visual Studio, or pin a Dawn built by an older one.")
endif()

set(FORGEDCC_DAWN_INCLUDE "${FORGEDCC_DAWN_ROOT}/include")
set(FORGEDCC_SLANG_INCLUDE "${FORGEDCC_SLANG_ROOT}/include")
set(FORGEDCC_SLANG_IMPLIB "${FORGEDCC_SLANG_ROOT}/lib/slang-compiler.lib")

# The exports: every function webgpu.h declares (the library defines all of them).
file(STRINGS "${FORGEDCC_DAWN_INCLUDE}/dawn/webgpu.h" _decls REGEX "^WGPU_EXPORT .*wgpu[A-Za-z0-9_]+\\(")
set(_def "LIBRARY forgedcc_dawn\nEXPORTS\n")
foreach(_d IN LISTS _decls)
  string(REGEX MATCH "wgpu[A-Za-z0-9_]+\\(" _name "${_d}")
  string(REPLACE "(" "" _name "${_name}")
  string(APPEND _def "  ${_name}\n")
endforeach()
list(LENGTH _decls _count)
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/gpu/forgedcc_dawn.def" CONTENT "${_def}" @ONLY)
message(STATUS "forgedcc: Dawn ${FORGEDCC_DAWN_ROOT}, ${_count} webgpu.h exports")

# No source of its own: Dawn's objects bring the release CRT, and nothing here asks for the debug one.
add_library(forgedcc_dawn SHARED "${CMAKE_BINARY_DIR}/gpu/forgedcc_dawn.def")
set_target_properties(forgedcc_dawn PROPERTIES
  LINKER_LANGUAGE CXX
  MSVC_RUNTIME_LIBRARY MultiThreadedDLL
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/gpu/$<CONFIG>"
  ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/gpu/$<CONFIG>")
target_link_libraries(forgedcc_dawn PRIVATE "${FORGEDCC_DAWN_ROOT}/lib/webgpu_dawn.lib" dxguid onecore_apiset user32)
# The objects name PDBs on Dawn's build machine, which the package doesn't ship.
target_link_options(forgedcc_dawn PRIVATE "LINKER:/IGNORE:4099")

set(FORGEDCC_GPU_RUNTIME_FILES
  "${FORGEDCC_DXC_ROOT}/bin/x64/dxcompiler.dll"
  "${FORGEDCC_DXC_ROOT}/bin/x64/dxil.dll"
  "${FORGEDCC_SLANG_ROOT}/bin/slang-compiler.dll")

# Dawn looks for the HLSL compiler beside its own module, and forgedcc loads Dawn and Slang from
# its own directory: everything goes beside the target. Targets with one RUNTIME_OUTPUT_DIRECTORY share one copy.
function(forgedcc_gpu_runtime target)
  get_target_property(_dir ${target} RUNTIME_OUTPUT_DIRECTORY)
  if(NOT _dir)
    add_dependencies(${target} forgedcc_dawn)
    add_custom_command(TARGET ${target} POST_BUILD
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:forgedcc_dawn>" ${FORGEDCC_GPU_RUNTIME_FILES} "$<TARGET_FILE_DIR:${target}>"
      VERBATIM)
    return()
  endif()
  string(MD5 _id "${_dir}")
  string(SUBSTRING "${_id}" 0 8 _id)
  set(_copy forgedcc_gpu_runtime_${_id})
  if(NOT TARGET ${_copy})
    add_custom_target(${_copy}
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${_dir}/$<CONFIG>"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:forgedcc_dawn>" ${FORGEDCC_GPU_RUNTIME_FILES} "${_dir}/$<CONFIG>"
      VERBATIM)
    add_dependencies(${_copy} forgedcc_dawn)
  endif()
  add_dependencies(${target} ${_copy})
endfunction()
