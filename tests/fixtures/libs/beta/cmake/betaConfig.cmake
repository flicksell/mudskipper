include(CMakeFindDependencyMacro)
find_dependency(alpha 1.0 CONFIG)
include("${CMAKE_CURRENT_LIST_DIR}/betaTargets.cmake")
