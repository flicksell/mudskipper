# Its own header in its prefix, its dependency's in that one's.
find_path(Omega_INCLUDE_DIR omega.h)
find_path(Omega_ALPHA_DIR alpha.h)
# A system package, looked up the way the library asked.
find_package(Sys CONFIG QUIET)
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Omega REQUIRED_VARS Omega_INCLUDE_DIR Omega_ALPHA_DIR)
if(Omega_FOUND AND NOT TARGET Omega::Omega)
  add_library(Omega::Omega INTERFACE IMPORTED)
  set_target_properties(Omega::Omega PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "${Omega_INCLUDE_DIR};${Omega_ALPHA_DIR}")
endif()
