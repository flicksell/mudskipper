# A library and a header of the platform's. On Windows a system library is linked by its name:
# there is no folder to find it in.
if(WIN32)
  set(SplitPlatform_LIBRARY ws2_32)
  set(SplitPlatform_INCLUDE_DIR "not looked for")
else()
  find_library(SplitPlatform_LIBRARY NAMES m)
  find_path(SplitPlatform_INCLUDE_DIR NAMES math.h)
endif()
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(SplitPlatform
  REQUIRED_VARS SplitPlatform_LIBRARY SplitPlatform_INCLUDE_DIR)
if(SplitPlatform_FOUND AND NOT TARGET SplitPlatform::platform)
  add_library(SplitPlatform::platform INTERFACE IMPORTED)
  set_target_properties(SplitPlatform::platform PROPERTIES
    INTERFACE_LINK_LIBRARIES "${SplitPlatform_LIBRARY}")
endif()
