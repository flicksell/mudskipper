# The names a component's config file needs are data, skipped once found. NO_DEFAULT_PATH: every
# component is expected beside this one.
macro(split_find_dependencies names)
  foreach(_split_name IN LISTS ${names})
    if(NOT ${_split_name}_FOUND)
      find_dependency(${_split_name} PATHS "${CMAKE_CURRENT_LIST_DIR}/.." NO_DEFAULT_PATH)
    endif()
  endforeach()
endmacro()
