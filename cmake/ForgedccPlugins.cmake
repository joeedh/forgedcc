# C++ plugins for forgedcc.node (docs/plugins.md): the image exports its symbols, and coredcc writes its build description.

# Sets <out> to the targets that compile the static libraries that <target> links, itself too. It doesn't go into the
# targets of <leave_out>.
function(_forgedcc_linked_libraries out target leave_out)
  set(_todo ${target})
  set(_seen)
  set(_libraries)
  while(_todo)
    list(POP_FRONT _todo _item)
    if(_item MATCHES "^\\$<LINK_ONLY:(.*)>$")
      set(_item "${CMAKE_MATCH_1}")
    endif()
    if(NOT TARGET "${_item}" OR _item IN_LIST _seen OR _item IN_LIST leave_out)
      continue()
    endif()
    list(APPEND _seen ${_item})
    get_target_property(_type ${_item} TYPE)
    if(_type STREQUAL "STATIC_LIBRARY")
      # coredcc makes its libraries of the objects of another target.
      get_target_property(_compiled ${_item} COREDCC_OBJECTS)
      if(NOT _compiled)
        set(_compiled ${_item})
      endif()
      list(APPEND _libraries ${_compiled})
    endif()
    # A static library has its private dependencies here too, as LINK_ONLY.
    get_target_property(_next ${_item} INTERFACE_LINK_LIBRARIES)
    if(_next)
      list(APPEND _todo ${_next})
    endif()
  endwhile()
  set(${out} ${_libraries} PARENT_SCOPE)
endfunction()

# forgedcc_plugin_host(<target> NAME <name> EXPORTS_OF <library> [LEAVE_OUT <library>...] FLAGS_FROM <target> <source>)
#
# Lets plugins link to <target>, a MODULE: exports the symbols of the static library EXPORTS_OF and of all that it links,
# except LEAVE_OUT and what only those link, and calls coredcc_plugin_host, which has NAME and FLAGS_FROM. Call it when
# the libraries have all that they link.
#
# It acts where coredcc_plugin_host does: with clang-cl, in RelWithDebInfo. Every other build is linked as without it.
function(forgedcc_plugin_host target)
  cmake_parse_arguments(ARG "" "NAME;EXPORTS_OF" "LEAVE_OUT;FLAGS_FROM" ${ARGN})
  # The name in the import library is that of /out:, so plugins look for <target>'s own file name.
  set(_implib "$<PATH:REMOVE_EXTENSION,LAST_ONLY,$<TARGET_FILE:${target}>>.lib")
  coredcc_plugin_host(${target} NAME "${ARG_NAME}" FLAGS_FROM ${ARG_FLAGS_FROM} IMPORT_LIBRARY "${_implib}")
  get_property(_description TARGET ${target} PROPERTY COREDCC_PLUGIN_HOST_DESCRIPTION)
  if(NOT _description)
    return()
  endif()

  # What WINDOWS_EXPORT_ALL_SYMBOLS does for a SHARED library: a .def file of the symbols in the object files.
  _forgedcc_linked_libraries(_libraries ${ARG_EXPORTS_OF} "${ARG_LEAVE_OUT}")
  list(TRANSFORM _libraries REPLACE "(.+)" "$<TARGET_OBJECTS:\\1>" OUTPUT_VARIABLE _objects)
  set(_list "${CMAKE_CURRENT_BINARY_DIR}/${target}-exports-$<CONFIG>.txt")
  set(_def "${CMAKE_CURRENT_BINARY_DIR}/${target}-exports-$<CONFIG>.def")
  file(GENERATE OUTPUT "${_list}" CONTENT "$<JOIN:${_objects},\n>\n")
  set(_rwdi "$<CONFIG:RelWithDebInfo>")
  # __create_def keeps a file that is newer than the objects, also when the list of them has changed.
  add_custom_command(TARGET ${target} PRE_LINK VERBATIM COMMAND_EXPAND_LISTS
    COMMAND "$<${_rwdi}:${CMAKE_COMMAND};-E;rm;-f;${_def}>"
    COMMAND "$<${_rwdi}:${CMAKE_COMMAND};-E;__create_def;${_def};${_list};--nm=${CMAKE_NM}>")
  set_property(TARGET ${target} APPEND PROPERTY LINK_DEPENDS "${_list}")
  target_link_options(${target} PRIVATE "$<${_rwdi}:LINKER:/DEF:${_def}>" "$<${_rwdi}:LINKER:/IMPLIB:${_implib}>")
endfunction()
