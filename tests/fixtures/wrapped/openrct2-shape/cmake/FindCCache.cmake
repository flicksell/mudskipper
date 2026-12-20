# As OpenRCT2's own module: the ccache program, when the machine has one.
find_program(CCache_EXECUTABLE ccache)
include(FindPackageHandleStandardArgs)
find_package_handle_standard_args(CCache DEFAULT_MSG CCache_EXECUTABLE)
