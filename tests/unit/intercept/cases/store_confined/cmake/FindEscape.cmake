# Steps around the search roots, as a careless Find module might.
find_library(Escape_LIBRARY escape NO_CMAKE_FIND_ROOT_PATH)
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Escape REQUIRED_VARS Escape_LIBRARY)
if(Escape_FOUND AND NOT TARGET Escape::Escape)
  add_library(Escape::Escape UNKNOWN IMPORTED)
  set_target_properties(Escape::Escape PROPERTIES IMPORTED_LOCATION "${Escape_LIBRARY}")
endif()
