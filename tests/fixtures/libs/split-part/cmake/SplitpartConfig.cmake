include(CMakeFindDependencyMacro)
find_dependency(Split COMPONENTS gui)
find_dependency(SplitExtras)
include("${CMAKE_CURRENT_LIST_DIR}/SplitpartTargets.cmake")
