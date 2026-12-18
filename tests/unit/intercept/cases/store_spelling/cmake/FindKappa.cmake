set(Kappa_MODULE "${CMAKE_CURRENT_LIST_FILE}")
find_path(Kappa_INCLUDE_DIR kappa.h)
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Kappa REQUIRED_VARS Kappa_INCLUDE_DIR)
