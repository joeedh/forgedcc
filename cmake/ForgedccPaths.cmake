# Absolute paths in compile definitions. docs/debugging.md, "A test reads another worktree's files".
#
# The shared build cache (tools/cache.mjs) takes the checkouts' folders out of a source's preprocessed text, so that the
# same source in two worktrees has one key. A path in a string literal is compiled into the object all the same, so an
# object with a plain path would be handed to the other worktree with the wrong folder in it.

# Defines <name> for the target's own sources, as a string literal with the absolute <path>.
# "C:/./dev" is the same folder as "C:/dev", but the cache doesn't recognize a checkout in it, so it stays in the key.
# (A second definition with a hash of the checkout would not do: the key has only what the source uses.)
function(forgedcc_define_path target name path)
  string(REGEX REPLACE "^([A-Za-z]:)?/([^/])" "\\1/./\\2" _path "${path}")
  if(_path STREQUAL path)
    message(FATAL_ERROR "forgedcc_define_path(${target} ${name}): not an absolute path with forward slashes: '${path}'")
  endif()
  target_compile_definitions(${target} PRIVATE "${name}=\"${_path}\"")
endfunction()

# For UberTopo and what it adds, which are not ours to edit: writes the plain absolute paths in the compile definitions of
# every target below <dir> as forgedcc_define_path does. Call it after add_subdirectory of them.
function(forgedcc_rewrite_defined_paths dir)
  get_filename_component(_dir "${dir}" ABSOLUTE)
  _forgedcc_collect("${_dir}" _targets _tests)
  set(_count 0)
  foreach(_t IN LISTS _targets)
    foreach(_property COMPILE_DEFINITIONS INTERFACE_COMPILE_DEFINITIONS)
      get_property(_old TARGET ${_t} PROPERTY ${_property})
      string(REGEX REPLACE "=\"([A-Za-z]:)/([^./])" "=\"\\1/./\\2" _new "${_old}")
      if(NOT "${_new}" STREQUAL "${_old}")
        set_property(TARGET ${_t} PROPERTY ${_property} "${_new}")
        math(EXPR _count "${_count} + 1")
      endif()
    endforeach()
  endforeach()
  message(STATUS "forgedcc: ${_count} targets under ${dir} have paths in their compile definitions, kept in the cache's key")
endfunction()

# Stops the configure if one of <values> has a plain absolute path, or an expression that becomes one.
function(_forgedcc_refuse_paths owner)
  foreach(_value IN LISTS ARGN)
    string(TOLOWER "${_value}" _text)
    string(REGEX REPLACE "[/\\]+" "/" _text "${_text}")
    if(_text MATCHES "(^|[^a-z])[a-z]:/[^.]" OR _value MATCHES "\\$<TARGET_[A-Z_]*(FILE|DIR)")
      message(FATAL_ERROR "${owner} has a compile definition with a plain absolute path, which the build cache can "
        "give to another worktree: ${_value}\nUse forgedcc_define_path (cmake/ForgedccPaths.cmake), or give the program the path when it runs.")
    endif()
  endforeach()
endfunction()

# Checks the compile definitions of every target of forgedcc's own (all but extern/'s) and of the targets' sources. It
# doesn't see a path that a script writes into a generated source. Call it at the end of the root.
function(forgedcc_check_defined_paths)
  get_property(_dirs DIRECTORY "${PROJECT_SOURCE_DIR}" PROPERTY SUBDIRECTORIES)
  foreach(_dir IN LISTS _dirs)
    cmake_path(IS_PREFIX PROJECT_SOURCE_DIR "${_dir}" _inside)
    cmake_path(RELATIVE_PATH _dir BASE_DIRECTORY "${PROJECT_SOURCE_DIR}" OUTPUT_VARIABLE _name)
    if(NOT _inside OR _name MATCHES "^extern/")
      continue()
    endif()
    # ForgedccTestPolicy.cmake's: the targets below it too.
    _forgedcc_collect("${_dir}" _targets _tests)
    foreach(_t IN LISTS _targets)
      foreach(_property COMPILE_DEFINITIONS INTERFACE_COMPILE_DEFINITIONS COMPILE_OPTIONS INTERFACE_COMPILE_OPTIONS)
        get_property(_values TARGET ${_t} PROPERTY ${_property})
        if(_property MATCHES "OPTIONS")
          list(FILTER _values INCLUDE REGEX "(^|SHELL:| )[-/]D")
        endif()
        _forgedcc_refuse_paths("${_t}" ${_values})
      endforeach()
      get_property(_sources TARGET ${_t} PROPERTY SOURCES)
      get_property(_base TARGET ${_t} PROPERTY SOURCE_DIR)
      foreach(_source IN LISTS _sources)
        get_filename_component(_source "${_source}" ABSOLUTE BASE_DIR "${_base}")
        get_property(_values SOURCE "${_source}" TARGET_DIRECTORY ${_t} PROPERTY COMPILE_DEFINITIONS)
        _forgedcc_refuse_paths("${_source} of ${_t}" ${_values})
      endforeach()
    endforeach()
  endforeach()
endfunction()
