# Relies on CMP0074 (<Name>_ROOT) rather than CMAKE_PREFIX_PATH.
find_path(IxOldMod_INCLUDE_DIR NAMES basic_leaf.hpp NO_CMAKE_PATH)
find_library(IxOldMod_LIBRARY NAMES basic-leaf NO_CMAKE_PATH)

include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(IxOldMod REQUIRED_VARS IxOldMod_INCLUDE_DIR IxOldMod_LIBRARY)
