cmake_minimum_required(VERSION 3.28)
project(library_config LANGUAGES NONE)
# As qtbase finds QtBuildInternals: a prefix in its own tree, the config file a level down.
list(PREPEND CMAKE_PREFIX_PATH "${DECOY}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
find_package(OwnBuild CMAKE_FIND_ROOT_PATH_BOTH REQUIRED)
message(STATUS "R OwnBuild_FOUND=${OwnBuild_FOUND}")
find_package(OwnPaths CONFIG REQUIRED PATHS "${CMAKE_CURRENT_SOURCE_DIR}/paths")
message(STATUS "R OwnPaths_FOUND=${OwnPaths_FOUND}")
# <Name>_DIR in the build tree.
file(WRITE "${CMAKE_BINARY_DIR}/gen/OwnGenConfig.cmake" "set(OwnGen_MARK generated)\n")
set(OwnGen_DIR "${CMAKE_BINARY_DIR}/gen")
find_package(OwnGen QUIET)
message(STATUS "R OwnGen_FOUND=${OwnGen_FOUND} ${OwnGen_MARK}")
# The library's folder and one outside it: only the library's is searched.
find_package(Both QUIET PATHS "${DECOY}" "${CMAKE_CURRENT_SOURCE_DIR}/both")
message(STATUS "R Both_FOUND=${Both_FOUND} ${Both_WHERE}")
# Outside the trees, by PATHS, by CMAKE_PREFIX_PATH and by <Name>_DIR.
find_package(Outside QUIET PATHS "${DECOY}")
message(STATUS "R Outside_FOUND=${Outside_FOUND}")
find_package(Ghost QUIET)
message(STATUS "R Ghost_FOUND=${Ghost_FOUND}")
set(OutDir_DIR "${DECOY}/lib/cmake/OutDir")
find_package(OutDir QUIET PATHS "${CMAKE_CURRENT_SOURCE_DIR}/paths")
message(STATUS "R OutDir_FOUND=${OutDir_FOUND}")
# Its own copy does not satisfy the call: not found, and CMake's own search does not go on.
find_package(OwnOld 2.0 QUIET PATHS "${CMAKE_CURRENT_SOURCE_DIR}/paths" "${DECOY}")
message(STATUS "R OwnOld_FOUND=${OwnOld_FOUND}")
# A folder of its own that does not hold the package.
find_package(OwnMissing QUIET PATHS "${CMAKE_CURRENT_SOURCE_DIR}/paths")
message(STATUS "R OwnMissing_FOUND=${OwnMissing_FOUND}")
