# forgedcc: coredcc, UberTopo and one litestl in one native image (forgedcc.node).
# The layout and the reasons for each step: docs/plans/2026-12-01-s3-one-native-image.md.
cmake_minimum_required(VERSION 3.25)
project(forgedcc C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

# The shared build cache, before any target (it also embeds debug info in the objects).
if(WIN32)
  include(ForgedccCache)
endif()

# No exceptions and no RTTI anywhere in the image, so _HAS_EXCEPTIONS agrees in every TU.
# The same three lines as coredcc's coredcc_disable_exceptions_and_rtti.
if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
  string(REGEX REPLACE "/EHsc|/EHs|/GR( |$)" " " CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/GR-> $<$<COMPILE_LANGUAGE:CXX>:/EHs-c->)
  add_compile_definitions(_HAS_EXCEPTIONS=0)
else()
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions> $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti>)
endif()

# link.exe's incremental linking fails at random with LNK1235 after rebases (coredcc).
if(MSVC)
  foreach(_kind EXE SHARED MODULE)
    foreach(_config DEBUG RELWITHDEBINFO)
      string(APPEND CMAKE_${_kind}_LINKER_FLAGS_${_config} " /INCREMENTAL:NO")
    endforeach()
  endforeach()
endif()

# cl writes every inline function that a file includes to its object, also unused ones; clang-cl doesn't. Without them
# objects and libraries are a third smaller.
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
  add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/Zc:inline>)
endif()

# CMake's RelWithDebInfo has /Ob1, which inlines only what is marked inline; Release's /Ob2 makes cl's tests much faster.
# Not clang-cl: it gains nothing, and test frames merged into one overflow the 1 MB stack (render_extract_faces).
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
  foreach(_lang C CXX)
    string(REPLACE "/Ob1" "/Ob2" CMAKE_${_lang}_FLAGS_RELWITHDEBINFO "${CMAKE_${_lang}_FLAGS_RELWITHDEBINFO}")
  endforeach()
endif()

# /debug turns off the linker's removal of unused functions. With it back on, a test's program and PDB are about a
# fifth smaller, a small test's a third. No ICF: functions keep different addresses.
if(MSVC)
  foreach(_kind EXE SHARED MODULE)
    string(APPEND CMAKE_${_kind}_LINKER_FLAGS_RELWITHDEBINFO " /OPT:REF /OPT:NOICF")
  endforeach()
endif()

# Here, not in a subproject: ctest reads the root's CTestTestfile.
enable_testing()
include(ForgedccTestPolicy)
include(ForgedccPaths)

# Cache variables with FORCE: UberTopo (3.20) and litestl (3.15) run with CMP0126 OLD, so
# their set(... CACHE ...) would drop a normal variable of ours on the first configure.
# The installers (tools/install-*.mjs) put packages in the main checkout's build/deps.
include(ForgedccCheckout)
forgedcc_main_checkout(_forgedcc_main)
if(_forgedcc_main)
  set(FORGEDCC_DEPS "${_forgedcc_main}/build/deps")
else()
  set(FORGEDCC_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/build/deps")
endif()
set(_forgedcc_napi_headers "${FORGEDCC_DEPS}/node-api-headers")
if(NOT EXISTS "${_forgedcc_napi_headers}/include/node_api.h")
  message(FATAL_ERROR "No node-api headers in ${_forgedcc_napi_headers}: run `node tools/install-node-api.mjs`.")
endif()
set(LITESTL_NODE_API_HEADERS "${_forgedcc_napi_headers}" CACHE PATH "" FORCE)
set(COREDCC_NODE_API_HEADERS "${_forgedcc_napi_headers}" CACHE PATH "" FORCE)
set(UBERTOPO_COREDCC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/extern/coredcc" CACHE PATH "" FORCE)
# The write guard in Debug only (litestl's AUTO, a generator expression, so Multi-Config gets it).
# FORCE: a build folder from before litestl ef4af79 has ON cached.
set(LITESTL_WRITE_GUARD AUTO CACHE STRING "" FORCE)
set(UBERTOPO_COREDCC ON CACHE BOOL "" FORCE)
set(UBERTOPO_COREDCC_TESTS ON CACHE BOOL "" FORCE)
set(UT_LITESTL_TESTS OFF CACHE BOOL "" FORCE)
set(COREDCC_NAPI ON CACHE BOOL "" FORCE)
# coredcc's and UberTopo's tests link one DLL each, not the static libraries, so each test's PDB doesn't
# hold the libraries' debug info again (their plans 2026-12-16-tests-on-a-shared-library). Off by default
# in a subdirectory; the DLLs are EXCLUDE_FROM_ALL, so they build only where tests do (RelWithDebInfo).
set(COREDCC_TEST_SHARED ON CACHE BOOL "" FORCE)
set(UT_TESTS_SHARED ON CACHE BOOL "" FORCE)
# coredcc's /W4 /WX on its targets (and forgedcc's): coredcc marks litestl's include roots SYSTEM
# for its own targets, so UberTopo's COREDCC_LITESTL_SYSTEM=OFF no longer costs it /WX.
set(COREDCC_WERROR ON CACHE BOOL "" FORCE)
# Only checked here, never cloned: clear it so that UberTopo's current default applies, not the
# one cached when the build folder was first configured.
unset(UBERTOPO_COREDCC_TAG CACHE)

add_subdirectory(extern/UberTopo)
# Tests compile only in RelWithDebInfo (cmake/ForgedccTestPolicy.cmake); UberTopo's tree holds coredcc's.
forgedcc_apply_test_policy_to_tree(extern/UberTopo)
forgedcc_apply_test_policy_to_tree(extern/coredcc)
# UberTopo's tests have the paths of their data in compile definitions (cmake/ForgedccPaths.cmake). Its tree holds coredcc's too.
forgedcc_rewrite_defined_paths(extern/UberTopo)

# Checks that the image is what the plan says it is.
get_filename_component(_forgedcc_coredcc "${CMAKE_CURRENT_SOURCE_DIR}/extern/coredcc" ABSOLUTE)
get_filename_component(_forgedcc_seen "${coredcc_SOURCE_DIR}" ABSOLUTE)
if(NOT _forgedcc_seen STREQUAL _forgedcc_coredcc)
  message(FATAL_ERROR "coredcc came from '${coredcc_SOURCE_DIR}', not extern/coredcc")
endif()
# extern/coredcc may be newer than UberTopo's tag, but must contain it: UberTopo's dcc tests,
# built and run here, decide whether the newer coredcc works (agreed with UberTopo, 2026-12-01).
execute_process(COMMAND git merge-base --is-ancestor "${UBERTOPO_COREDCC_TAG}" HEAD
  WORKING_DIRECTORY "${_forgedcc_coredcc}" RESULT_VARIABLE _forgedcc_contains)
if(NOT _forgedcc_contains EQUAL 0)
  message(FATAL_ERROR "extern/coredcc doesn't contain ${UBERTOPO_COREDCC_TAG}, the coredcc UberTopo "
    "is tested against (UBERTOPO_COREDCC_TAG). Move the submodule to it or past it.")
endif()
foreach(_t binding_napi coredcc_bind_napi ubertopo_dcc)
  if(NOT TARGET ${_t})
    message(FATAL_ERROR "The image needs the target ${_t}, which wasn't configured")
  endif()
endforeach()

# UberTopo's determinism flags (FP contraction off, and the like) are set in its own directory, and
# forgedcc's targets are outside it: take the same options and definitions, so forgedcc follows
# UberTopo when they change. tools/fp-report.mjs checks that every TU ends up with the same FP flags.
# A subdirectory starts with its parent's options, so only UberTopo's own are added.
get_directory_property(_forgedcc_ut_options DIRECTORY extern/UberTopo COMPILE_OPTIONS)
get_directory_property(_forgedcc_ut_defs DIRECTORY extern/UberTopo COMPILE_DEFINITIONS)
get_directory_property(_forgedcc_own_options COMPILE_OPTIONS)
get_directory_property(_forgedcc_own_defs COMPILE_DEFINITIONS)
if(_forgedcc_own_options)
  list(REMOVE_ITEM _forgedcc_ut_options ${_forgedcc_own_options})
endif()
if(_forgedcc_own_defs)
  list(REMOVE_ITEM _forgedcc_ut_defs ${_forgedcc_own_defs})
endif()
message(STATUS "forgedcc: UberTopo's options for forgedcc's targets: ${_forgedcc_ut_options}; ${_forgedcc_ut_defs}")
add_compile_options(${_forgedcc_ut_options})
add_compile_definitions(${_forgedcc_ut_defs})

# The CRT's dialogs off in UberTopo's test executables, as coredcc's tests have it: a failed
# assert must end the run with a message, not wait for a click. Only in forgedcc's build.
set(FORGEDCC_NO_DIALOGS "${_forgedcc_coredcc}/tests/support/no_dialogs.cc")
get_property(_forgedcc_ut_tests DIRECTORY extern/UberTopo/source/ubertopo/tests PROPERTY BUILDSYSTEM_TARGETS)
foreach(_t IN LISTS _forgedcc_ut_tests)
  get_target_property(_type ${_t} TYPE)
  if(_type STREQUAL "EXECUTABLE")
    target_sources(${_t} PRIVATE "${FORGEDCC_NO_DIALOGS}")
  endif()
endforeach()

include(ForgedccGpu)
include(ForgedccPlugins)
include(ForgedccTestShared)

add_subdirectory(kits/renderkit)
add_subdirectory(source/forgedcc)
if(FORGEDCC_GPU)
  add_subdirectory(spikes/s2)
endif()
add_subdirectory(tests)
# Not extern/: forgedcc_rewrite_defined_paths, above.
forgedcc_check_defined_paths()

# coredcc's test_lib_library_hostile can crash (0xC0000005) when the machine runs out of commit
# beside other tests (forge-planner, 2026-12-01): run it alone. docs/tasklist/known-failures.md.
# (TEST ... DIRECTORY needs CMake 3.28; the presets use 4.x.)
set_property(TEST test_lib_library_hostile DIRECTORY "${PROJECT_SOURCE_DIR}/extern/coredcc/tests"
  PROPERTY RUN_SERIAL TRUE)
# coredcc's testapp_napi takes three places at once, so ctest comes to it when all others are done, and it runs 40 s with
# nothing beside it. A high cost starts it first.
set_property(TEST testapp_napi DIRECTORY "${PROJECT_SOURCE_DIR}/extern/coredcc/tests/napi" PROPERTY COST 200)
