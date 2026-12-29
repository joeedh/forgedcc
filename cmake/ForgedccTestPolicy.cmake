# Tests compile only in RelWithDebInfo (docs/plans/2026-12-16-tests-only-in-relwithdebinfo.md).
# Libraries and forgedcc.node still build in Debug. A test built in Debug is named by hand:
#   cmake --build build/<preset> --config Debug --target <test>
# The exception is FORGEDCC_DEBUG_TESTS: tests that need a Debug-only code path (the write guard).

if(NOT CMAKE_GENERATOR STREQUAL "Ninja Multi-Config")
  message(FATAL_ERROR "The test policy (per-config EXCLUDE_FROM_ALL) needs Ninja Multi-Config, not ${CMAKE_GENERATOR}")
endif()

set(FORGEDCC_DEBUG_TESTS ut_tests_dcc_guard)
set(_forgedcc_not_rwdi "$<NOT:$<CONFIG:RelWithDebInfo>>")

# add_test(NAME <name> <rest>...) registered for RelWithDebInfo only. Each test runs in a folder of its own,
# <build>/test-folders/<name>: ctest runs a case on WARP and on the hardware adapter at the same time, and
# both write files with the same relative names.
#
# What the process's renderer keeps on disk (gpu/disk_cache.h) goes in a folder of the build, not in the user's.
function(forgedcc_add_test)
  set(_args ${ARGV})
  list(POP_FRONT _args _name_keyword _name)
  if("WORKING_DIRECTORY" IN_LIST _args)
    message(FATAL_ERROR "${_name}: forgedcc_add_test sets the working directory itself")
  endif()
  set(_folder "${CMAKE_BINARY_DIR}/test-folders/${_name}")
  file(MAKE_DIRECTORY "${_folder}")
  add_test(${_name_keyword} ${_name} CONFIGURATIONS RelWithDebInfo WORKING_DIRECTORY "${_folder}" ${_args})
  set_tests_properties(${_name} PROPERTIES
    ENVIRONMENT_MODIFICATION "FORGEDCC_RENDER_CACHE=set:${CMAKE_BINARY_DIR}/render-cache")
endfunction()

# forgedcc_gpu_test(<name> <executable> [TIMEOUT <s>] CASES <case>...): the cases run in one process, on one renderer, as
# test <name> on WARP and <name>_hw on the hardware adapter, which is skipped on a machine without one. Making the renderer
# takes longer than most cases. One case by hand: `<executable> <case> warp`.
function(forgedcc_gpu_test name exe)
  cmake_parse_arguments(PARSE_ARGV 2 a "" "TIMEOUT" "CASES")
  if(NOT a_TIMEOUT)
    set(a_TIMEOUT 900)
  endif()
  string(REPLACE ";" "," _cases "${a_CASES}")
  forgedcc_add_test(NAME ${name} COMMAND ${exe} ${_cases} warp)
  forgedcc_add_test(NAME ${name}_hw COMMAND ${exe} ${_cases} hardware)
  set_tests_properties(${name} ${name}_hw PROPERTIES LABELS "render;gpu" TIMEOUT ${a_TIMEOUT})
  set_tests_properties(${name}_hw PROPERTIES SKIP_RETURN_CODE 77)
endfunction()

# Test executables of forgedcc itself: left out of every config but RelWithDebInfo.
function(forgedcc_test_targets)
  foreach(_t IN LISTS ARGV)
    if(TARGET ${_t})
      set_target_properties(${_t} PROPERTIES EXCLUDE_FROM_ALL "${_forgedcc_not_rwdi}")
    endif()
  endforeach()
endfunction()

function(_forgedcc_collect dir targets_var)
  get_property(_targets DIRECTORY "${dir}" PROPERTY BUILDSYSTEM_TARGETS)
  get_property(_subs DIRECTORY "${dir}" PROPERTY SUBDIRECTORIES)
  foreach(_s IN LISTS _subs)
    _forgedcc_collect("${_s}" _t2)
    list(APPEND _targets ${_t2})
  endforeach()
  set(${targets_var} ${_targets} PARENT_SCOPE)
endfunction()

# For coredcc and UberTopo: their test executables (`ut_tests_<group>`, `test_<group>`) and benchmarks are left out of
# every config but RelWithDebInfo, except FORGEDCC_DEBUG_TESTS. Call after add_subdirectory of both.
function(forgedcc_apply_test_policy_to_tree dir)
  get_filename_component(_dir "${dir}" ABSOLUTE)
  _forgedcc_collect("${_dir}" _targets)
  set(_count 0)
  foreach(_t IN LISTS _targets)
    get_target_property(_type ${_t} TYPE)
    if(NOT _type STREQUAL "EXECUTABLE" OR _t IN_LIST FORGEDCC_DEBUG_TESTS)
      continue()
    endif()
    if(_t MATCHES "^(ut_tests|test|bench)_|^ut_bench|^ut_uvlab$")
      set_target_properties(${_t} PROPERTIES EXCLUDE_FROM_ALL "${_forgedcc_not_rwdi}")
      math(EXPR _count "${_count} + 1")
    endif()
  endforeach()
  if(_count LESS 10)
    message(FATAL_ERROR "Only ${_count} test executables under ${_dir}: do their names still begin as "
      "cmake/ForgedccTestPolicy.cmake expects? The others would build in Debug")
  endif()
  message(STATUS "forgedcc: ${_count} test and benchmark executables under ${dir} are RelWithDebInfo only")
endfunction()
