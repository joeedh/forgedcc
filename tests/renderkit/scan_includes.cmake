# Fails when a source under DIR includes forgedcc or UberTopo headers, or what reads files: the kit `render` needs only
# coredcc, and a host reads its images.
#   cmake -DDIR=<directory> -P scan_includes.cmake
file(GLOB_RECURSE _files "${DIR}/*.h" "${DIR}/*.cc")
set(_bad "")
foreach(_f IN LISTS _files)
  file(STRINGS "${_f}" _lines REGEX "^[ \t]*#[ \t]*include[ \t]*[\"<](forgedcc/|ubertopo/|stb|fstream|filesystem|windows\\.h|cstdio)")
  if(_lines)
    list(APPEND _bad "${_f}: ${_lines}")
  endif()
endforeach()
list(LENGTH _files _count)
if(_bad)
  message(FATAL_ERROR "Includes outside coredcc, or of what reads files:\n${_bad}")
endif()
message(STATUS "${_count} files, none includes forgedcc, UberTopo or what reads files")
