message(STATUS "R own FindDoxygen ran")
find_program(DOXYGEN_EXECUTABLE cvs)
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(Doxygen REQUIRED_VARS DOXYGEN_EXECUTABLE)
