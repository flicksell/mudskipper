# A library and a header of the platform's, on every system.
find_library(SplitPlatform_LIBRARY NAMES m ws2_32)
find_path(SplitPlatform_INCLUDE_DIR NAMES math.h)
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(SplitPlatform
  REQUIRED_VARS SplitPlatform_LIBRARY SplitPlatform_INCLUDE_DIR)
if(SplitPlatform_FOUND AND NOT TARGET SplitPlatform::platform)
  add_library(SplitPlatform::platform UNKNOWN IMPORTED)
  set_target_properties(SplitPlatform::platform PROPERTIES
    IMPORTED_LOCATION "${SplitPlatform_LIBRARY}")
endif()
