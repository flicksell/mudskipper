# A component whose own dependency nothing provides.
include(CMakeFindDependencyMacro)
find_dependency(SplitNowhere)
add_library(Split::lost INTERFACE IMPORTED)
