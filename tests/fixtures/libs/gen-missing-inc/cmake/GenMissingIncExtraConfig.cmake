get_filename_component(_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
if(NOT TARGET GenMissingIncExtra::extra)
  add_library(GenMissingIncExtra::extra STATIC IMPORTED)
  set_target_properties(GenMissingIncExtra::extra PROPERTIES
    IMPORTED_LOCATION "${_prefix}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}gen_missing_inc_extra${CMAKE_STATIC_LIBRARY_SUFFIX}"
    INTERFACE_INCLUDE_DIRECTORIES "${_prefix}/include")
endif()
