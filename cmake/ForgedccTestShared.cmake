# forgedcc's tests that need the whole host link one DLL, forgedcc_tests_shared, not the static libraries: each had
# 150 MB of the libraries' debug info in its own PDB (docs/building.md, "Tests on a DLL"). The functions that make the
# DLL are UberTopo's (source/ubertopo/tests/test_dll.cmake).
option(FORGEDCC_TESTS_SHARED "Link the tests that use forgedcc_host to one DLL" ON)

# Call it once, when forgedcc_host has all that it links. The DLL goes to <dir>/<config>, where the tests must be too.
function(forgedcc_define_test_dll dir)
  if(FORGEDCC_TESTS_SHARED)
    ut_add_test_dll(forgedcc_tests_shared OUTPUT_DIRECTORY "${dir}" LIBRARIES forgedcc_host platform
      forgedcc_extract forgedcc_gather) # these two: without the GPU the host doesn't link them
    if(FORGEDCC_GPU)
      forgedcc_gpu_runtime(forgedcc_tests_shared)
    endif()
  endif()
endfunction()

# forgedcc_link_host(<target> [<library>...]): forgedcc_host, and other libraries that it links.
function(forgedcc_link_host target)
  if(FORGEDCC_TESTS_SHARED)
    ut_link_test_dll(${target} forgedcc_tests_shared forgedcc_host ${ARGN})
    if(FORGEDCC_GPU)
      # Some call Dawn themselves.
      target_link_libraries(${target} PRIVATE forgedcc_dawn)
    endif()
  else()
    target_link_libraries(${target} PRIVATE forgedcc_host ${ARGN})
  endif()
endfunction()
