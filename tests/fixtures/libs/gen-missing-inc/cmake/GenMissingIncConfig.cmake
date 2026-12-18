get_filename_component(_prefix "${CMAKE_CURRENT_LIST_DIR}/../../.." ABSOLUTE)
if(NOT TARGET gen-missing-inc::gen-missing-inc)
  add_library(gen-missing-inc::gen-missing-inc STATIC IMPORTED)
  set_target_properties(gen-missing-inc::gen-missing-inc PROPERTIES
    IMPORTED_LOCATION "${_prefix}/lib/${CMAKE_STATIC_LIBRARY_PREFIX}gen_missing_inc${CMAKE_STATIC_LIBRARY_SUFFIX}"
    INTERFACE_INCLUDE_DIRECTORIES "${_prefix}/include/missing")
endif()
