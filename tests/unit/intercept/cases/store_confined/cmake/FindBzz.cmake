find_path(Bzz_INCLUDE_DIR bzz.h)
find_library(Bzz_LIBRARY bzz)
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Bzz REQUIRED_VARS Bzz_LIBRARY Bzz_INCLUDE_DIR)
if(Bzz_FOUND AND NOT TARGET Bzz::Bzz)
  add_library(Bzz::Bzz UNKNOWN IMPORTED)
  set_target_properties(Bzz::Bzz PROPERTIES IMPORTED_LOCATION "${Bzz_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${Bzz_INCLUDE_DIR}")
endif()
